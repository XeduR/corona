//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#define _chdir chdir
#include <string.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include "Core/Rtt_Build.h"
#include "Core/Rtt_Time.h"
#include "Rtt_Runtime.h"
#include "Rtt_LuaContext.h"
#include "Core/Rtt_Types.h"
#include "Rtt_LinuxContext.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_LinuxRuntimeDelegate.h"
#include "Rtt_LuaFile.h"
#include "Core/Rtt_FileSystem.h"
#include "Rtt_Archive.h"
#include "Display/Rtt_Display.h"
#include "Display/Rtt_DisplayDefaults.h"
#include "Rtt_Freetype.h"
#include "Rtt_LuaLibSimulator.h"
#include "Rtt_LinuxSimulatorView.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_MPlatformServices.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_HTTPClient.h"
#include "Rtt_LinuxWebProcess.h"
#include "NetworkLibrary.h"
#include <curl/curl.h>
#include <utility>		// for pairs
#include "lua.h"
#include "lauxlib.h"

using namespace Rtt;
using namespace std;

extern "C"
{
	static int print2console(lua_State* L)
	{
		return SolarAppContext::Print(L);
	}
}

namespace Rtt
{

	static Uint32 sLastContextId = 0;

	SolarAppContext::SolarAppContext(SDL_Window* window, const DeviceConfig* simulatedDevice)
		: fId(++sLastContextId)
		, fRuntime(NULL)
		, fRuntimeDelegate(new LinuxRuntimeDelegate())
		, fPlatform(NULL)
		, fTouchDeviceExist(false)
		, fIsDebApp(false)
		, fLinuxSimulatorServices(NULL)
		, fProjectSettings(new ProjectSettings())
		, fSimulatedDevice(simulatedDevice)
		, fContentOrientation(DeviceOrientation::kUpright)
		, fView()
		, fWindow(window)
		, fAppWindow(NULL)
		, fBeginRunLoop(true)
	{
	}

	SolarAppContext::~SolarAppContext()
	{
		if (fAppWindow)
		{
			fAppWindow->Save(fConfig);
		}

		delete fRuntime;
		delete fRuntimeDelegate;
		delete fPlatform;
		delete fLinuxSimulatorServices;
		delete fAppWindow;
		delete fProjectSettings;

		setGlyphProvider(NULL);
	}

	void SolarAppContext::Init()
	{
		string appDir = GetSandboxPath(fSandboxName);
		if (!Rtt_IsDirectory(appDir.c_str()))
		{
			MakePrivateDirectory(appDir);
		}

		string documentsDir(appDir);
		string temporaryDir(appDir);
		string cachesDir(appDir);
		string systemCachesDir(appDir);
		string skinDir(GetStartupPath(NULL));

		// setup directory paths
		documentsDir.append("/Documents");
		temporaryDir.append("/TemporaryFiles");
		cachesDir.append("/CachedFiles");
		systemCachesDir.append("/.system");
		skinDir.append("/Resources/Skins");

		if (!Rtt_IsDirectory(documentsDir.c_str()))
		{
			MakePrivateDirectory(documentsDir);
		}

		if (!Rtt_IsDirectory(systemCachesDir.c_str()))
		{
			MakePrivateDirectory(systemCachesDir);
		}

		if (!Rtt_IsDirectory(temporaryDir.c_str()))
		{
			MakePrivateDirectory(temporaryDir);
		}

		if (!Rtt_IsDirectory(cachesDir.c_str()))
		{
			MakePrivateDirectory(cachesDir);
		}

		setGlyphProvider(new glyph_freetype_provider(fPathToApp.c_str()));
		fPlatform = new LinuxPlatform(fPathToApp.c_str(), documentsDir.c_str(), temporaryDir.c_str(), cachesDir.c_str(), systemCachesDir.c_str(), skinDir.c_str(), GetStartupPath(NULL));
		static_cast<LinuxDevice&>(fPlatform->GetDevice()).SetSimulatedDevice(fSimulatedDevice);
		fRuntime = new LinuxRuntime(*fPlatform, NULL);
		fRuntime->SetDelegate(fRuntimeDelegate);

		if (app->IsRunningOnSimulator())
		{
			// it can launch main.lua
			fRuntime->SetProperty(Runtime::kLinuxMaskSet | Runtime::kIsApplicationNotArchived, true);
		}
		else
		{
			fRuntime->SetProperty(Runtime::kLinuxMaskSet, true);
		}

		fProjectSettings->ResetBuildSettings();
		fProjectSettings->ResetConfigLuaSettings();
		fProjectSettings->LoadFromDirectory(fPathToApp.c_str());

		if (!app->IsRunningOnSimulator())
		{
			DeviceOrientation::Type defaultOrientation = fProjectSettings->GetDefaultOrientation();

			if (DeviceOrientation::IsInterfaceOrientation(defaultOrientation))
			{
				fRuntimeDelegate->fOrientation = defaultOrientation;
			}

			SDL_SetWindowTitle(fWindow, fAppName.c_str());
			fAppWindow = new LinuxAppWindow(fWindow, *fProjectSettings);
			fAppWindow->Show(fConfig);

			int width;
			int height;
			SDL_GetWindowSize(fWindow, &width, &height);
			fRuntimeDelegate->SetWidth(width);
			fRuntimeDelegate->SetHeight(height);
		}
		else if (fSimulatedDevice)
		{
			SetView(app->StartSimulatedDevice(*fProjectSettings, fRuntimeDelegate->fOrientation));
		}

		fPlatform->setWindow(this);
		SetOrientation(fRuntimeDelegate->fOrientation);
		fContentOrientation = fRuntimeDelegate->fOrientation;

		if (fPlatform->GetDevice().HasEventSource(MPlatformDevice::kInputDeviceStatusEvent))
		{
			GetInputDeviceManager().Start();
		}
	}

	// global.print()
	int SolarAppContext::Print(lua_State* L)
	{
		if (!Rtt_LogIsEnabled())
		{
			return 0;
		}

		membuf mb;
		int n = lua_gettop(L);  // number of arguments
		lua_getglobal(L, "tostring");
		for (int i = 1; i <= n; i++)
		{
			const char* s;
			lua_pushvalue(L, -1);  // function to be called 
			lua_pushvalue(L, i);   // value to print 
			lua_call(L, 1, 1);
			s = lua_tostring(L, -1);  // get result 
			if (s == NULL)
				return luaL_error(L, LUA_QL("tostring") " must return a string to " LUA_QL("print"));

			if (i > 1)
			{
				mb.append('\t');
			}
			mb.append(s);

			lua_pop(L, 1);  // pop result 
		}

		mb.append('\n');
		fwrite(mb.data(), 1, mb.size(), stdout);
		return 0;
	}

	bool SolarAppContext::LoadApp(const string& appPath)
	{
		fPathToApp = appPath;

		// appName

		const char* homeDir = GetHomePath();
		fSaveFolder.append(homeDir);
		fSaveFolder.append("/Documents/Solar2D Built Apps");

		fAppName = filesystem::path(appPath).filename().string();

		// appName = exeFileName for standalone apps
		if (fAppName == "Resources")
		{
			GetStartupPath(&fAppName);
		}

		// set workdir

		if (Rtt_FileExists((fPathToApp + "/resource.car").c_str()))
		{
			chdir(GetAppPath().c_str());
		}
		else
			if (Rtt_FileExists((fPathToApp + "/main.lua").c_str()))
			{
				chdir(GetAppPath().c_str());
			}
			else
			{
				Rtt_LogException("There is no main.lua in %s\n", fPathToApp.c_str());
				return false;
			}

		// load app

		// The welcome screen and a built app have the only sandbox of their name.
		fSandboxName = app->IsRunningOnSimulator() && app->IsProjectOpen() ? GetProjectSandboxName(fPathToApp) : fAppName;

		// It holds the window of a built app.
		if (!app->IsRunningOnSimulator())
		{
			fConfig.Load(GetConfigPath(fSandboxName));
		}

		Init();

		if (app->IsRunningOnSimulator() && fProjectSettings->HasBuildSettings())
		{
			// shell.lua downloads them before it starts main.lua
			fRuntime->FindDownloadablePlugins("linux-sim");
		}

		U32 launchOptions = Runtime::kLinuxLaunchOption;

		if (app->IsDebuggerEnabled())
		{
			launchOptions |= Runtime::kConnectToDebugger;
		}

		if (Runtime::kSuccess != fRuntime->LoadApplication(launchOptions, fRuntimeDelegate->fOrientation))
		{
			return false;
		}

		// add Resources to LUA_PATH
		string luapath(getenv("LUA_PATH"));
		luapath.append(GetStartupPath(NULL));
		luapath.append("/Resources/?.lua;");

		setenv("LUA_PATH", luapath.c_str(), true);

		if (fRuntimeDelegate->fOrientation == DeviceOrientation::kSidewaysRight || fRuntimeDelegate->fOrientation == DeviceOrientation::kSidewaysLeft)
		{
			// Swap(fRuntimeDelegate->fContentWidth, fRuntimeDelegate->fContentHeight);
		}

		// Its functions open projects and change the preferences of the Simulator, which only the welcome screen does.
		if (app->IsRunningOnSimulator() && !app->IsProjectOpen())
		{
			fLinuxSimulatorServices = new LinuxSimulatorServices();
			lua_State* luaStatePointer = fRuntime->VMContext().L();
			lua_pushlightuserdata(luaStatePointer, fLinuxSimulatorServices);
			Rtt::LuaContext::RegisterModuleLoader(luaStatePointer, Rtt::LuaLibSimulator::kName, Rtt::LuaLibSimulator::Open, 1);
		}

		// re-define
		lua_State* L = fRuntime->VMContext().L();
		lua_pushcfunction(L, print2console);
		lua_setglobal(L, "print");

		// The welcome screen has the size of its content.
		if (!fAppWindow && !fSimulatedDevice)
		{
			SetSize(GetWidth(), GetHeight());
		}

		return true;
	}

	// timer callback
	LinuxInputDeviceManager& SolarAppContext::GetInputDeviceManager() const
	{
		return static_cast<LinuxInputDeviceManager&>(fPlatform->GetDevice().GetInputDeviceManager());
	}

	void SolarAppContext::advance()
	{
		if (fBeginRunLoop)
		{
			fBeginRunLoop = false;
			fRuntime->BeginRunLoop();
		}

		{
			RuntimeGuard guard(*fRuntime);
			NetworkLibrary::ProcessAllRequests();
		}

		if (LinuxWebProcess* webProcess = fPlatform->GetWebProcess())
		{
			webProcess->SetSuspended(fRuntime->IsSuspended());
		}

		if (fRuntime->IsSuspended())
		{
			if (app->IsSuspendedScreenVisible())
			{
				// render only GUI
				Flush();
			}
			else
			{
				fRuntime->GetDisplay().Invalidate();
				fRuntime->Render();
			}
			return;
		}

		if (LinuxWebProcess* webProcess = fPlatform->GetWebProcess())
		{
			RuntimeGuard guard(*fRuntime);
			webProcess->Update();
		}

		GetInputDeviceManager().Update(*fRuntime);

		// advance engine
		(*fRuntime)();
	}

	void SolarAppContext::Flush()
	{
		app->RenderGUI();
		fRuntime->GetDisplay().Invalidate();
		SDL_GL_SwapWindow(fWindow);
	}

	void SolarAppContext::Pause(bool sendApplicationEvents)
	{
		if (!fRuntime->IsSuspended())
		{
			fRuntime->Suspend(sendApplicationEvents);
		}
	}

	void SolarAppContext::Resume(bool sendApplicationEvents)
	{
		if (GetRuntime()->IsSuspended())
		{
			fRuntime->Resume(sendApplicationEvents);
		}
	}

	void SolarAppContext::RestartRenderer()
	{
		fRuntime->GetDisplay().WindowSizeChanged();
		fRuntime->RestartRenderer(fRuntimeDelegate->fOrientation);
		fRuntime->GetDisplay().Invalidate();
		fRuntime->DispatchEvent(ResizeEvent());
	}

	int SolarAppContext::GetWidth() const
	{
		return fRuntimeDelegate->GetWidth();
	}

	void SolarAppContext::SetWidth(int val)
	{
		fRuntimeDelegate->SetWidth(val);
	}

	int SolarAppContext::GetHeight() const
	{
		return fRuntimeDelegate->GetHeight();
	}

	void SolarAppContext::SetHeight(int val)
	{
		fRuntimeDelegate->SetHeight(val);
	}

	void SolarAppContext::SetOrientation(DeviceOrientation::Type orientation)
	{
		fRuntimeDelegate->fOrientation = orientation;
		static_cast<LinuxDevice&>(fPlatform->GetDevice()).SetOrientation(orientation);
	}

	void SolarAppContext::SetSize(int w, int h)
	{
		SetView({ { w, h }, { 0, 0, w, h } });
		RestartRenderer();

		// todo: refresh native elements
	}

	void SolarAppContext::SetView(const DeviceView& view)
	{
		fView = view;
		SetWidth(view.screen.w);
		SetHeight(view.screen.h);
		SDL_SetWindowSize(fWindow, view.size.x, view.size.y + app->GetMenuHeight());
	}

	SDL_Rect SolarAppContext::GetScreenArea() const
	{
		return { fView.screen.x, fView.screen.y, GetWidth(), GetHeight() };
	}

	bool SolarAppContext::HasDeviceFrame() const
	{
		return fView.size.x != fView.screen.w || fView.size.y != fView.screen.h;
	}

	void SolarAppContext::Rotate(DeviceOrientation::Type orientation, const DeviceView& view)
	{
		const DeviceOrientation::Type previousOrientation = GetOrientation();
		const bool isSupported = fProjectSettings->IsSupported(orientation);
		const float previousScale = GetZoomScale();

		if (isSupported)
		{
			fContentOrientation = orientation;
		}

		SetOrientation(orientation);
		SetView(view);
		fRuntime->GetDisplay().WindowDidRotate(orientation, isSupported);
		fRuntime->GetDisplay().Invalidate();

		// The listeners of the events can already make native objects for the new scale.
		app->ScaleNativeObjects(GetZoomScale() / previousScale);
		fRuntime->DispatchEvent(OrientationEvent(orientation, previousOrientation));

		if (isSupported)
		{
			fRuntime->DispatchEvent(ResizeEvent());
		}
	}

	void SolarAppContext::ChangeScreen(const DeviceConfig& device, const DeviceView& view)
	{
		const float previousScale = GetZoomScale();

		fSimulatedDevice = &device;
		static_cast<LinuxDevice&>(fPlatform->GetDevice()).SetSimulatedDevice(fSimulatedDevice);
		SetView(view);
		fRuntime->GetDisplay().DeviceSizeChanged();
		fRuntime->GetDisplay().Invalidate();
		app->ScaleNativeObjects(GetZoomScale() / previousScale);

		// It goes first, so that a listener to "resize" can already lay out for the hinge.
		DispatchFoldEvent();
		fRuntime->DispatchEvent(ResizeEvent());
	}

	void SolarAppContext::DispatchFoldEvent()
	{
#ifdef Rtt_AUTHORING_SIMULATOR
		if (!fSimulatedDevice || !fSimulatedDevice->isFoldable || !fPlatform->GetDevice().DoesNotify(MPlatformDevice::kFoldEvent))
		{
			return;
		}

		MPlatform::ReservedRegion hinge;
		bool isVertical = false;

		if (!fSimulatedDevice->GetHinge(fContentOrientation, hinge, isVertical))
		{
			fRuntime->DispatchEvent(FoldEvent(FoldEvent::kClosed, FoldEvent::kUnknownOrientation, Rtt_REAL_0));
			return;
		}

		FoldEvent event(FoldEvent::kOpen, isVertical ? FoldEvent::kVertical : FoldEvent::kHorizontal, Rtt_FloatToReal(M_PI));
		event.SetBounds(hinge.x, hinge.y, hinge.width, hinge.height);
		fRuntime->DispatchEvent(event);
#endif
	}

	float SolarAppContext::GetZoomScale() const
	{
		if (!fSimulatedDevice || fSimulatedDevice->screenWidth <= 0)
		{
			return 1;
		}

		return (DeviceOrientation::IsSideways(GetOrientation()) ? GetHeight() : GetWidth()) / fSimulatedDevice->screenWidth;
	}

	void SolarAppContext::ConvertToDevicePoint(int& x, int& y) const
	{
		if (!fSimulatedDevice)
		{
			return;
		}

		const int screenX = x - fView.screen.x;
		const int screenY = y - fView.screen.y;

		// They differ while the device is turned to an orientation that the project does not support.
		switch (fRuntime->GetDisplay().GetRelativeOrientation())
		{
		case DeviceOrientation::kSidewaysRight:
			x = screenY;
			y = GetWidth() - screenX;
			break;

		case DeviceOrientation::kSidewaysLeft:
			x = GetHeight() - screenY;
			y = screenX;
			break;

		case DeviceOrientation::kUpsideDown:
			x = GetWidth() - screenX;
			y = GetHeight() - screenY;
			break;

		default:
			x = screenX;
			y = screenY;
			break;
		}

		x = (int)(x / GetZoomScale());
		y = (int)(y / GetZoomScale());
	}

	void SolarAppContext::UpdateSurfaceSize()
	{
		if (!fAppWindow || fAppWindow->GetMode() == NativeWindowMode::kMinimized)
		{
			return;
		}

		int width;
		int height;
		SDL_GetWindowSize(fWindow, &width, &height);

		// The renderer needs a surface of at least one pixel.
		SetWidth(Max(width, 1));
		SetHeight(Max(height, 1));

		if (fRuntime->GetDisplay().HasWindowSizeChanged())
		{
			RestartRenderer();
		}
	}

	string SolarAppContext::GetTitle() const
	{
		return SDL_GetWindowTitle(fWindow);
	}

	void SolarAppContext::SetTitle(const string& title)
	{
		SDL_SetWindowTitle(fWindow, title.c_str());
	}

} // namespace Rtt

