//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include "Corona/CoronaLibrary.h"
#include "Corona/CoronaLua.h"
#include "NetworkLibrary.h"
#include "NetworkRequestOperation.h"
#include "NetworkSupport.h"

namespace Rtt
{

int luaload_network(lua_State *L);

// ----------------------------------------------------------------------------

static std::vector<NetworkLibrary*> sLibraries;

// The least time that a frame gives to requests with data to move, for apps whose frames leave no time to sleep.
static const std::chrono::milliseconds kMinTransferTime(3);

// Finds the interface of the default route. Returns false when there is none.
static bool FindDefaultInterface(std::string& interfaceName)
{
	std::string line;

	std::ifstream routes("/proc/net/route");
	while (std::getline(routes, line))
	{
		std::string name, destination, gateway, flags, references, uses, metric, mask;
		std::istringstream fields(line);
		if ((fields >> name >> destination >> gateway >> flags >> references >> uses >> metric >> mask) && destination == "00000000" && mask == "00000000")
		{
			interfaceName = name;
			return true;
		}
	}

	std::ifstream routesIPv6("/proc/net/ipv6_route");
	while (std::getline(routesIPv6, line))
	{
		std::string destination, prefixLength, field, name;
		std::istringstream fields(line);
		fields >> destination >> prefixLength;
		while (fields >> field)
		{
			name = field;
		}

		if (prefixLength == "00" && destination.find_first_not_of('0') == std::string::npos && name != "lo")
		{
			interfaceName = name;
			return true;
		}
	}

	return false;
}

NetworkLibrary::NetworkLibrary()
	: fSystemEventListener(LUA_REFNIL)
	, fIsProcessingRequests(false)
{
	sLibraries.push_back(this);
}

NetworkLibrary::~NetworkLibrary()
{
	sLibraries.erase(std::remove(sLibraries.begin(), sLibraries.end(), this), sLibraries.end());
	AbortAllRequests();
}

void NetworkLibrary::onExiting(lua_State *L)
{
	fSystemEventListener = NetworkLibrary::RemoveSystemEventListener(L, fSystemEventListener);
	AbortAllRequests();
}

void NetworkLibrary::ProcessAllRequests()
{
	const std::vector<NetworkLibrary*> libraries = sLibraries;
	for (NetworkLibrary* library : libraries)
	{
		library->ProcessRequests();
	}
}

void NetworkLibrary::TransferAndSleep(std::chrono::steady_clock::time_point sleepEnd)
{
	typedef std::chrono::steady_clock Clock;

	const Clock::time_point transferEnd = std::max(sleepEnd, Clock::now() + kMinTransferTime);

	while (true)
	{
		bool hasRequests = false;
		bool hasMoreData = false;
		for (NetworkLibrary* library : sLibraries)
		{
			hasRequests = hasRequests || !library->fRequests.empty();
			hasMoreData = library->ContinueTransfers() || hasMoreData;
		}

		const Clock::time_point currentTime = Clock::now();
		if (currentTime >= (hasMoreData ? transferEnd : sleepEnd))
		{
			return;
		}

		if (!hasRequests)
		{
			std::this_thread::sleep_until(sleepEnd);
			return;
		}

		if (!hasMoreData)
		{
			std::this_thread::sleep_until(std::min(sleepEnd, currentTime + std::chrono::milliseconds(1)));
		}
	}
}

bool NetworkLibrary::ContinueTransfers()
{
	bool hasMoreData = false;
	for (const smart_ptr<NetworkRequestOperation>& operation : fRequests)
	{
		hasMoreData = operation->ContinueTransfer() || hasMoreData;
	}

	return hasMoreData;
}

void NetworkLibrary::ProcessRequests()
{
	// A listener can start and cancel requests, and can run the main loop.
	if (fIsProcessingRequests)
	{
		return;
	}
	fIsProcessingRequests = true;

	const RequestList requests = fRequests;
	for (const smart_ptr<NetworkRequestOperation>& operation : requests)
	{
		operation->Process();
	}

	fRequests.erase(std::remove_if(fRequests.begin(), fRequests.end(), [](const smart_ptr<NetworkRequestOperation>& operation) { return !operation->IsExecuting(); }), fRequests.end());

	fIsProcessingRequests = false;
}

void NetworkLibrary::AbortAllRequests()
{
	const RequestList requests = fRequests;
	fRequests.clear();

	for (const smart_ptr<NetworkRequestOperation>& operation : requests)
	{
		operation->Cancel();
	}
}

int NetworkLibrary::Open(lua_State *L)
{
	// Register __gc callback
	const char kMetatableName[] = __FILE__; // Globally unique string to prevent collision
	CoronaLuaInitializeGCMetatable(L, kMetatableName, Finalizer);

	NetworkRequestOperation::RegisterRequestId(L);

	// Functions in library
	const luaL_Reg kVTable[] =
	{
		{"request_native", request},
		{"cancel", cancel},
		{"getConnectionStatus", getConnectionStatus},

		{NULL, NULL}
	};

	// Set library as upvalue for each library function
	Self *library = new Self;

	library->fSystemEventListener = NetworkLibrary::AddSystemEventListener(L, library);

	// Store the library singleton in the registry so it persists
	// using kMetatableName as the unique key.
	CoronaLuaPushUserdata(L, library, kMetatableName);
	lua_pushstring(L, kMetatableName);
	lua_settable(L, LUA_REGISTRYINDEX);

	// Leave "library" on top of stack
	// Set library as upvalue for each library function
	lua_CFunction factory = Corona::Lua::Open < Rtt::luaload_network > ;
	return CoronaLibraryNewWithFactory(L, factory, kVTable, library);
}

int
NetworkLibrary::Finalizer(lua_State *L)
{
	Self *library = (Self *)CoronaLuaToUserdata(L, 1);
	delete library;
	return 0;
}

NetworkLibrary* NetworkLibrary::ToLibrary(lua_State *L)
{
	// library is pushed as part of the closure
	Self *library = (Self *)lua_touserdata(L, lua_upvalueindex(1));
	return library;
}

// [Lua] network.request( )
int NetworkLibrary::request(lua_State *L)
{
	Self* library = NetworkLibrary::ToLibrary(L);

	smart_ptr<NetworkRequestParameters> parameters = new NetworkRequestParameters(L);
	if (!parameters->isValid())
	{
		return 0;
	}

	smart_ptr<NetworkRequestOperation> operation = new NetworkRequestOperation(parameters);
	library->fRequests.push_back(operation);
	operation->Start();

	return operation->PushRequestId(L);
}

// [Lua] network.cancel( )
int NetworkLibrary::cancel(lua_State *L)
{
	NetworkRequestOperation* operation = NetworkRequestOperation::ToOperation(L, 1);
	if (!operation)
	{
		paramValidationFailure(L, "network.cancel() expects a requestId returned from a call to network.request()");
		return 0;
	}

	operation->Cancel();
	lua_pushboolean(L, true);
	return 1;
}

// [Lua] network.getConnectionStatus( )
int NetworkLibrary::getConnectionStatus(lua_State *L)
{
	std::string interfaceName;
	const bool isConnected = FindDefaultInterface(interfaceName);
	const bool isMobile = isConnected && (interfaceName.compare(0, 2, "ww") == 0 || interfaceName.compare(0, 3, "ppp") == 0);

	lua_createtable(L, 0, 2);
	int luaTableStackIndex = lua_gettop(L);

	lua_pushboolean(L, isConnected);
	lua_setfield(L, luaTableStackIndex, "isConnected");

	lua_pushboolean(L, isMobile);
	lua_setfield(L, luaTableStackIndex, "isMobile");
	return 1;
}

// This static method receives "system" event messages from Corona, at which point it determines the instance
// that registered the listener and dispatches the system events to that instance.
//
int NetworkLibrary::ProcessSystemEvent(lua_State *luaState)
{
	void *ud = lua_touserdata(luaState, lua_upvalueindex(1));
	NetworkLibrary *networkLibrary = (NetworkLibrary *)ud;

	lua_getfield(luaState, 1, "type");
	const char *eventType = lua_tostring(luaState, -1);
	lua_pop(luaState, 1);

	if (eventType && 0 == strcmp("applicationExit", eventType))
	{
		networkLibrary->onExiting(luaState);
	}
	return 0;
}

int NetworkLibrary::AddSystemEventListener(lua_State *L, NetworkLibrary *networkLibrary)
{
	int ref = LUA_REFNIL;

	// Does the equivalent of the following Lua code:
	//   Runtime:addEventListener( "system", ProcessSystemEvent )
	// which is equivalent to:
	//   local f = Runtime.addEventListener
	//   f( Runtime, "system", ProcessSystemEvent )
	CoronaLuaPushRuntime(L); // push 'Runtime'

	if (lua_type(L, -1) == LUA_TTABLE)
	{
		lua_getfield(L, -1, "addEventListener"); // push 'f', i.e. Runtime.addEventListener
		lua_insert(L, -2); // swap so 'f' is below 'Runtime'
		lua_pushstring(L, "system");

		// Push ProcessSystemEvent as closure so it has access to 'networkLibrary'
		lua_pushlightuserdata(L, networkLibrary); // Assumes 'networkLibrary' lives for lifetime of plugin
		lua_pushcclosure(L, &NetworkLibrary::ProcessSystemEvent, 1);

		// Register reference to C closure so we can use later when we need to remove the listener
		ref = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);

		// Lua stack order (from lowest index to highest):
		// f
		// Runtime
		// "system"
		// ProcessSystemEvent (closure)
		CoronaLuaDoCall(L, 3, 0);
	}
	else
	{
		lua_pop(L, 1); // pop nil
	}
	return ref;
}

int NetworkLibrary::RemoveSystemEventListener(lua_State *L, int systemEventListenerRef)
{
	// Does the equivalent of the following Lua code:
	//   Runtime:removeEventListener( "system", ProcessSystemEvent )
	// which is equivalent to:
	//   local f = Runtime.removeEventListener
	//   f( Runtime, "system", ProcessSystemEvent )
	CoronaLuaPushRuntime(L); // push 'Runtime'

	if (lua_type(L, -1) == LUA_TTABLE)
	{
		lua_getfield(L, -1, "removeEventListener"); // push 'f', i.e. Runtime.removeEventListener
		lua_insert(L, -2); // swap so 'f' is below 'Runtime'
		lua_pushstring(L, "system");

		// Push reference to the C closure that was used in "addEventListener"
		lua_rawgeti(L, LUA_REGISTRYINDEX, systemEventListenerRef);

		// Lua stack order (from lowest index to highest):
		// f
		// Runtime
		// "system"
		// ProcessSystemEvent (closure)
		CoronaLuaDoCall(L, 3, 0);

		luaL_unref(L, LUA_REGISTRYINDEX, systemEventListenerRef);
	}
	else
	{
		lua_pop(L, 1); // pop nil
	}
	return LUA_REFNIL;
}

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------

CORONA_EXPORT int luaopen_network(lua_State *L)
{
	return Rtt::NetworkLibrary::Open(L);
}
