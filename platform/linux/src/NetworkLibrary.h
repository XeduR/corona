//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef _NetworkLibrary_H__
#define _NetworkLibrary_H__

#include <chrono>
#include <vector>

#include "Corona/CoronaLua.h"
#include "Rtt_LinuxContainer.h"

class NetworkRequestOperation;

namespace Rtt
{

	class NetworkLibrary
	{
	public:
		typedef NetworkLibrary Self;

		NetworkLibrary();
		~NetworkLibrary();

		static int Open(lua_State *L);

		// Moves all requests forward and calls their listeners. The main loop calls this in every frame, also while the app is suspended.
		static void ProcessAllRequests();

		// Sleeps until the next frame and moves the data of the requests meanwhile, so their speed does not depend on the frame rate.
		static void TransferAndSleep(std::chrono::steady_clock::time_point sleepEnd);

	private:
		typedef std::vector< smart_ptr<NetworkRequestOperation> > RequestList;

		static int Finalizer(lua_State *L);
		static Self *ToLibrary(lua_State *L);
		static int request(lua_State *L);
		static int cancel(lua_State *L);
		static int getConnectionStatus(lua_State *L);
		static int ProcessSystemEvent(lua_State *L);
		static int AddSystemEventListener(lua_State *L, NetworkLibrary *networkLibrary);
		static int RemoveSystemEventListener(lua_State *L, int systemEventListenerRef);

		void onExiting(lua_State *L);

		void ProcessRequests();
		bool ContinueTransfers();
		void AbortAllRequests();

		int fSystemEventListener;
		bool fIsProcessingRequests;
		RequestList fRequests;
	};

} // namespace Rtt

#endif // _NetworkLibrary_H__
