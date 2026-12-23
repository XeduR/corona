//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxSimulator.h"
#include "Rtt_Display.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxSimulatorView.h"
#include "Rtt_LinuxDialogBuild.h"
#include "Rtt_LinuxSampleProjects.h"
#include "Rtt_FileSystem.h"
#include "Rtt_LuaContext.h"
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/un.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <netinet/ip.h> 
#include <signal.h>
#include <string.h>
#include <algorithm>
#include <filesystem>
#include <fstream>

#if defined(Rtt_SIMULATOR)
#include "resource/simulator.xpm"
#endif

using namespace std;

// global
Rtt::SolarSimulator* solarSimulator = NULL;

namespace Rtt
{
	//
	// SolarSimulator
	//

	// Returns the folder of the project at the path of a folder or a main.lua. Without a project there, returns an empty string and the reason.
	static string FindProjectFolder(const string& path, string& error)
	{
		error_code errorCode;
		filesystem::path projectPath = filesystem::absolute(path, errorCode).lexically_normal();

		if (filesystem::is_directory(projectPath, errorCode))
		{
			projectPath /= "main.lua";
		}

		if (!filesystem::exists(projectPath, errorCode))
		{
			error = projectPath.string() + " was not found.";
			return "";
		}

		if (projectPath.filename() != "main.lua")
		{
			error = "Only main.lua can be opened";
			return "";
		}

		return projectPath.parent_path().string();
	}

	static const char kCrashMessage[] = "Solar2D Simulator crashed last time it was run\n\n"
		"This can happen because the system or the video driver need to be updated.  "
		"If it crashes again, make sure the software for your video card is up to date (you "
		"may need to visit the manufacturer's web site to check this) and ensure that all "
		"available system updates have been installed.\n\n"
		"If the problem persists, contact support@solar2d.com including as much detail as possible.";

	SolarSimulator::SolarSimulator(const string& resourceFolder, const LinuxSimulatorOptions& options)
		: SolarApp(resourceFolder + "/homescreen")
		, fOptions(options)
		, fExitCallback(options.isLuaExitAllowed)
		, fBlankScreenFolder(resourceFolder + "/blankscreen")
		, fMenu(this)
		, fIsInDemoMode(false)
		, fIsProjectOpen(false)
		, fIsRuntimeErrorShown(false)
		, fHasProjectChanged(false)
		, fWatchTime(0)
		, fIsWindowPlaced(false)
		, fDevice(fConfig)
		, fShakeCount(0)
		, fShakeTime(0)
		, fShakeOrigin()
	{
		app = this;
		solarSimulator = this;		// save

		const char* homeDir = GetHomePath();
		string buildPath(homeDir);
		string projectCreationPath(homeDir);

		// create default directories if missing

		buildPath.append("/Documents/Solar2D Built Apps");
		projectCreationPath.append("/Documents/Solar2D Projects");
		if (!Rtt_IsDirectory(buildPath.c_str()))
		{
			Rtt_MakeDirectory(buildPath.c_str());
		}
		if (!Rtt_IsDirectory(projectCreationPath.c_str()))
		{
			Rtt_MakeDirectory(projectCreationPath.c_str());
		}

		// shell.lua keeps its catalog of downloaded plugins there
		if (!Rtt_IsDirectory(GetPluginsPath().c_str()))
		{
			Rtt_MakeDirectory(GetPluginsPath().c_str());
		}

		// the preferences are saved there, also when the home screen has never been open
		if (!Rtt_IsDirectory(GetSandboxPath(HOMESCREEN_ID).c_str()))
		{
			MakePrivateDirectory(GetSandboxPath(HOMESCREEN_ID));
		}
	}

	SolarSimulator::~SolarSimulator()
	{
		// ends a running build, and still uses the context
		CloseDialogs();

		if (fIsWindowPlaced)
		{
			int x;
			int y;
			SDL_GetWindowPosition(fWindow, &x, &y);
			fConfig["x"] = x;
			fConfig["y"] = y;
		}

		if (fContext != NULL)
		{
			CloseAlerts();
		}

		// An applicationExit listener can still ask for the simulated device.
		fContext = NULL;
	}

	bool SolarSimulator::Init()
	{
		// The other instance has to end before its preferences are read.
		if (fOptions.isSingleInstance && !fSingleInstance.Replace("Solar2DSimulator"))
		{
			Rtt_LogException("WARNING: The Simulator that was started earlier is still running.\n");
		}

		// A video driver can already end the Simulator when the window is made.
		bool isCrashUnreported = fCrashDetector.Start(GetSandboxPath(HOMESCREEN_ID));

		if (isCrashUnreported)
		{
			Rtt_LogException("WARNING: %s\n", kCrashMessage);

			// Nobody may be there to close a dialog.
			if (!fOptions.isConsoleEnabled || fOptions.isLuaExitAllowed)
			{
				fCrashDetector.OnReported();
				isCrashUnreported = false;
			}
		}

		if (!InitSDL())
		{
			return false;
		}

		// Closing the terminal asks the Simulator to end, as SDL does for SIGTERM. nohup ignores the signal.
		if (signal(SIGHUP, [](int) { raise(SIGTERM); }) == SIG_IGN)
		{
			signal(SIGHUP, SIG_IGN);
		}

		// load Config, default values
		fConfig["showRuntimeErrors"] = true;
		fConfig["showWelcome"] = true;
		fConfig["openLastProject"] = false;
		fConfig["debugBuildProcess"] = 0;
		fConfig["debugWelcomeProcess"] = 0;
		fConfig["hideCrashReport"] = false;
		fConfig["relaunchOnFileChange"] = "Ask";
		fConfig.Load(GetConfigPath(HOMESCREEN_ID));

		fDevice.Load(fOptions.skinName);

		// saved passwords
		fPwdStore.Load(GetKeystorePath(HOMESCREEN_ID), true);

		// encrypts the passwords of an older version with the key of this user
		fPwdStore.Save();

		if (!OpenFirstProject())
		{
			return false;
		}

		if (isCrashUnreported)
		{
			ReportCrash();
		}

		return true;
	}

	bool SolarSimulator::OpenFirstProject()
	{
		string error;

		if (!fOptions.projectPath.empty())
		{
			string folder = FindProjectFolder(fOptions.projectPath, error);

			if (!folder.empty() && LoadApp(folder))
			{
				return true;
			}

			error = error.empty() ? "Failed to load Corona project." : error;
			Rtt_LogException("ERROR: %s\n", error.c_str());

			auto isReplaced = [this]()
			{
				LinuxSingleInstance::Launch launch;
				return fSingleInstance.Receive(launch);
			};

			DlgMessage::ShowAndWait("Warning", error, isReplaced);
			return false;
		}

		string lastProjectFolder = fConfig["lastProjectDirectory"].to_string();

		if (fConfig["openLastProject"].to_bool() && !fOptions.isDebuggerEnabled && !lastProjectFolder.empty())
		{
			lastProjectFolder = FindProjectFolder(lastProjectFolder, error);

			if (!lastProjectFolder.empty() && LoadApp(lastProjectFolder))
			{
				return true;
			}
		}

		return LoadApp(GetStartScreen());
	}

	void SolarSimulator::ReportCrash()
	{
		if (fConfig["hideCrashReport"].to_bool())
		{
			fCrashDetector.OnReported();
			return;
		}

		auto listener = [this](int, bool isChecked)
		{
			if (isChecked)
			{
				fConfig["hideCrashReport"] = true;
				fConfig.Save();
			}
		};

		fCrashReport = new DlgMessage("Solar2D Simulator", kCrashMessage, { "OK" }, listener, "In the future, do not show me this dialog box");
		ShowMessage(fCrashReport);
	}

	void SolarSimulator::OnApplicationOpen(const LinuxSingleInstance::Launch& launch)
	{
		PushEvent(SDL_QUIT);
	}

	void SolarSimulator::ExitCallback::operator()(int code)
	{
		if (fIsExitAllowed)
		{
			SolarApp::Exit(code);
		}

		Rtt_Log("Simulation Terminated: Lua script called os.exit() with status: %d\n", code);
		app->PushProjectEvent(sdl::OnCloseProject);
	}

	// Reports what is wrong in build.settings and config.lua, which the project starts without.
	static void CheckBuildSettings(const LinuxPlatform& platform, const string& projectFolder)
	{
		PlatformSimulator::ValidateSettings(platform);

		const string path = projectFolder + "/build.settings";

		if (!Rtt_FileExists(path.c_str()))
		{
			return;
		}

		lua_State* L = luaL_newstate();
		luaL_openlibs(L);

		if (luaL_loadfile(L, path.c_str()) != 0 || lua_pcall(L, 0, 0, 0) != 0)
		{
			platform.RuntimeErrorNotification("build.settings error", lua_tostring(L, -1), NULL);
		}

		lua_close(L);
	}

	bool SolarSimulator::LoadApp(const string& ppath)
	{
#ifdef Rtt_SIMULATOR
		//		SetIcon(simulator_xpm);
#endif

		fConfig.Save();
		string path(ppath);	// keep alive

		if (fContext != NULL)
		{
			CloseAlerts();

			if (path != GetAppPath())
			{
				fBuildPasswords.clear();
			}
		}

		// They are about the project that ends here.
		fMessages.clear();

		fIsProjectOpen = path != fResourceDir && path != fBlankScreenFolder;
		fIsRuntimeErrorShown = false;
		fHasProjectChanged = false;
		fWatcher.Stop();
		fIsSuspendedScreenVisible = true;
		fCursorRegions.clear();
		fContext = new SolarAppContext(fWindow, path == fResourceDir ? NULL : &fDevice.GetNextConfig());
		fDevice.UseNext();

		// Like on Windows, the log is about projects. The last one has written its last lines now.
		if (fIsProjectOpen || fConfig["debugWelcomeProcess"].to_int() != 0)
		{
			Rtt_LogEnable();
		}
		else
		{
			Rtt_LogDisable();
		}

		fScreenBuffer.Release();
		ResetNativeUI();

		if (fIsProjectOpen)
		{
			AdoptSandbox(path);
		}

		if (fContext->LoadApp(path))
		{
			// The config.lua of the project is known now.
			fScreenBuffer.SetAntialiased(GetRuntime()->GetDisplay().IsAntialiased());
			Window::SetStyle();

			bool showErrors = fConfig["showRuntimeErrors"].to_bool();
			GetRuntime()->SetProperty(Rtt::Runtime::kShowRuntimeErrorsSet, true);
			GetRuntime()->SetProperty(Rtt::Runtime::kShowRuntimeErrors, showErrors);

			if (!fIsProjectOpen)
			{
				SetTitle("Solar2D Simulator");
			}
			else
			{
				SetTitle(GetAppName() + " - Solar2D Simulator");
				CheckBuildSettings(*GetPlatform(), path);
				UpdateRecentDocs(GetAppName(), path + "/main.lua");
				fConfig["lastProjectDirectory"] = fContext->GetAppPath();
				fConfig.Save();

				fWatcher.Start(path);
			}

			PlaceWindow();

			Rtt_Log("Loading project from: %s\n", fContext->GetAppPath().c_str());
			Rtt_Log("Project sandbox folder: %s\n", GetSandboxPath(fContext->GetSandboxName()).c_str());
			return true;
		}

		Rtt_LogException("Failed to load app %s\n", path.c_str());
		return false;
}

	void SolarSimulator::DiscardEvent(const SDL_Event& event)
	{
		if (event.type == sdl::OnRuntimeError)
		{
			char** data = (char**)event.user.data1;
			free(data[0]);
			free(data[1]);
			free(data[2]);
			delete[] data;
		}
	}

	void SolarSimulator::SolarEvent(const SDL_Event& e)
	{
		//Rtt_Log("SolarEvent %d\n", e.type);
		if (IsFromEndedProject(e))
		{
			DiscardEvent(e);
			return;
		}

		if (fDlg && fDlg->IsModal() && HoldEvent(e))
		{
			return;
		}

		const bool isProjectCommand = e.type == sdl::OnOpenInEditor || e.type == sdl::OnShowProjectFiles || e.type == sdl::OnShowProjectSandbox;

		// The welcome screen sends these together with a project to open, which can fail.
		if (isProjectCommand && !fIsProjectOpen)
		{
			return;
		}

		switch (e.type)
		{
		case sdl::OnNewProject:
		{
			fDlg = new DlgNewProject("New Project", 680, 370);
			break;
		}

		case sdl::OnPreferencesChanged:
		{
			bool showErrors = fConfig["showRuntimeErrors"].to_bool();
			GetRuntime()->SetProperty(Rtt::Runtime::kShowRuntimeErrorsSet, true);
			GetRuntime()->SetProperty(Rtt::Runtime::kShowRuntimeErrors, showErrors);
			break;
		}
		case sdl::OnRuntimeError:
		{
			char** data = (char**)e.user.data1;
			OnRuntimeError(data[1], data[2]);
			DiscardEvent(e);
			break;
		}

		case sdl::OnOpenProject:
		{
			if (e.user.data1)
			{
				string path = (const char*)e.user.data1;
				free(e.user.data1);
				OnOpen(path);
			}
			else
			{
				// The other projects are next to the last one.
				string folder = filesystem::path(fConfig["lastProjectDirectory"].to_string()).parent_path().string();

				if (!Rtt_IsDirectory(folder.c_str()))
				{
					folder = string(GetHomePath()) + "/Documents/Solar2D Projects";
				}

				fDlg = new DlgOpen("Open Project", 640, 480, folder);
			}
			break;
		}

		case SDL_DROPFILE:
			if (!IsDialogOpen())
			{
				OnOpen(e.drop.file);
			}

			SDL_free(e.drop.file);
			break;

		case sdl::OnRelaunch:
			OnRelaunch();
			break;

		case sdl::OnShake:
			OnShake();
			break;

		case sdl::OnNavigateBack:
			OnNavigateBack();
			break;

		case sdl::OnSuspendResume:
			OnSuspendResume(e.user.code == 0);
			break;

		case sdl::OnShowWelcomeScreen:
			LoadApp(fResourceDir);
			break;

		case sdl::OnOpenInEditor:
		{
			if (!OpenInEditor(GetAppPath()))
			{
				ShowMessage(new DlgMessage("Warning", "Please associate .lua files with an editor in the settings of your desktop, then try again."));
			}
			break;
		}

		case sdl::OnCloseProject:
			fDlg = NULL;
			OnClose();
			break;

		case sdl::OnOpenDocumentation:
		{
			const string page = e.user.data1 ? (const char*)e.user.data1 : "https://docs.coronalabs.com/guide";
			free(e.user.data1);
			OpenOnDesktop(page);
			break;
		}

		case sdl::OnOpenSampleProjects:
		{
			string samplesPath = GetStartupPath(NULL);
			samplesPath.append("/Resources/SampleCode");

			if (DlgSampleProjects::HasProjects(samplesPath))
			{
				fDlg = new DlgSampleProjects(samplesPath);
			}
			else
			{
				ShowMessage(new DlgMessage("Warning", "Unable to find the Solar2D's sample projects directory."));
			}
			break;
		}
		case sdl::OnAbout:
			fDlg = new DlgAbout("About Solar2D Simulator", 480, 240);
			break;

		case sdl::OnFileBrowserSelected:
		{
			string path = (const char*)e.user.data1;
			free(e.user.data1);

			fDlg = NULL;
			OnOpen(path);
			break;
		}

		case sdl::OnShowProjectFiles:
			OpenOnDesktop(GetAppPath());
			break;

		case sdl::OnShowProjectSandbox:
		{
			OpenOnDesktop(GetSandboxPath(fContext->GetSandboxName()));
			break;
		}

		case sdl::OnClearProjectSandbox:
			OnClearProjectSandbox(e.user.code != 0);
			break;

		case sdl::OnRelaunchLastProject:
		{
			vector<pair<string, string>> recentDocs;

			if (fIsProjectOpen)
			{
				OnRelaunch();
			}
			else if (ReadRecentDocs(recentDocs))
			{
				OnOpen(recentDocs[0].second, true);
			}
			else
			{
				ShowMessage(new DlgMessage("Solar2D Simulator", "There is no recent project to relaunch."));
			}
			break;
		}

		case sdl::OnOpenPreferences:
			fDlg = new DlgPreferences("Solar2D Simulator Preferences", 400, 380);
			break;

		case sdl::onCloseDialog:
			fDlg = NULL;
			OnDialogClosed();
			break;

		case sdl::OnBuildLinux:
			fDlg = new DlgLinuxBuild("Linux Build Setup", 640, 260);
			break;

		case sdl::OnBuildAndroid:
			fDlg = new DlgAndroidBuild("Android Build Setup", 640, 400);
			break;

		case sdl::OnBuildHTML5:
			fDlg = new DlgHTML5Build("HTML5 Build Setup", 640, 284);
			break;

#if defined(Rtt_SIMULATOR)
		case sdl::OnBuildWindows:
			fDlg = new DlgWindowsBuild("Windows Build Setup", 640, 320);
			break;
#endif

		case sdl::OnStyleColorsLight:
			ImGui::StyleColorsLight();
			break;
		case sdl::OnStyleColorsClassic:
			ImGui::StyleColorsClassic();
			break;
		case sdl::OnStyleColorsDark:
			ImGui::StyleColorsDark();
			break;

		case sdl::OnSetFocusConsole:
			LinuxConsole::Show();
			break;

		case sdl::OnOpenLiveServer:
		{
			const string project = e.user.data1 ? (const char*)e.user.data1 : "";
			free(e.user.data1);
			OpenLiveServer(project);
			break;
		}

		case sdl::OnViewAs:
			fDlg = new DlgViewAs("View As", 400, 560, fDevice.GetSkin());
			break;

		case sdl::OnCustomDevice:
			fDlg = new DlgCustomDevice("Custom Device", 440, 160);
			break;

		case sdl::OnChangeView:
			OnViewAsChanged((TargetDevice::Skin)e.user.code);
			break;

		case sdl::OnRotateLeft:
			OnRotate(false);
			break;

		case sdl::OnRotateRight:
			OnRotate(true);
			break;

		case sdl::OnFold:
			OnFold();
			break;

		case sdl::OnZoomIn:
			OnZoomIn();
			break;

		case sdl::OnZoomOut:
			OnZoomOut();
			break;

		case sdl::OnStartDemoMode:
			StartDemoMode();
			break;

		default:
			break;
		}
	}

	bool SolarSimulator::HoldEvent(const SDL_Event& e)
	{
		switch (e.type)
		{
		case sdl::onCloseDialog:
			return !fDlg->CanClose();

		case sdl::OnOpenProject:
			if (e.user.data1)
			{
				fHeldEvents.push_back(e);
			}
			return true;

		case sdl::OnRuntimeError:
		case sdl::OnCloseProject:
			fHeldEvents.push_back(e);
			return true;

		case sdl::OnRelaunchLastProject:
			if (none_of(fHeldEvents.begin(), fHeldEvents.end(), [](const SDL_Event& other) { return other.type == sdl::OnRelaunchLastProject; }))
			{
				fHeldEvents.push_back(e);
			}
			return true;

		// These can come from the menu in the frame that opens the window.
		case sdl::OnNewProject:
		case sdl::OnRelaunch:
		case sdl::OnShowWelcomeScreen:
		case sdl::OnOpenSampleProjects:
		case sdl::OnAbout:
		case sdl::OnClearProjectSandbox:
		case sdl::OnOpenPreferences:
		case sdl::OnBuildLinux:
		case sdl::OnBuildAndroid:
		case sdl::OnBuildHTML5:
		case sdl::OnBuildWindows:
		case sdl::OnViewAs:
			return true;

		default:
			return false;
		}
	}

	void SolarSimulator::OnDialogClosed()
	{
		for (SDL_Event& event : fHeldEvents)
		{
			SDL_PushEvent(&event);
		}
		fHeldEvents.clear();
	}

	void SolarSimulator::OnRelaunch()
	{
		if (fIsProjectOpen)
		{
			OnOpen(string(GetAppPath()), true);
		}
	}

	bool SolarSimulator::CanRelaunch() const
	{
		vector<pair<string, string>> recentDocs;
		return fIsProjectOpen || ReadRecentDocs(recentDocs);
	}

	void SolarSimulator::OnShake()
	{
		if (!IsProjectRunning())
		{
			return;
		}

		double instant[] = { 1.5, 1.5, 1.5 };
		double gravity[] = { 0, 0, 0 };

		switch (fContext->GetOrientation())
		{
		case DeviceOrientation::kUpsideDown:
			gravity[1] = 1;
			break;

		case DeviceOrientation::kSidewaysLeft:
			gravity[0] = 1;
			break;

		case DeviceOrientation::kSidewaysRight:
			gravity[0] = -1;
			break;

		default:
			gravity[1] = -1;
			break;
		}

		GetRuntime()->DispatchEvent(AccelerometerEvent(gravity, instant, instant, true, 0.1));

		if (fShakeCount == 0)
		{
			SDL_GetWindowPosition(fWindow, &fShakeOrigin.x, &fShakeOrigin.y);
		}

		fShakeCount = 7;
	}

	void SolarSimulator::ShakeWindow()
	{
		const Uint32 kPeriod = 80;
		const int kDistance = 5;

		if (fShakeCount == 0 || SDL_GetTicks() - fShakeTime < kPeriod)
		{
			return;
		}

		fShakeTime = SDL_GetTicks();
		--fShakeCount;

		const int offset = fShakeCount == 0 ? 0 : (fShakeCount % 2 == 0 ? kDistance : -2 * kDistance);
		SDL_SetWindowPosition(fWindow, fShakeOrigin.x + offset, fShakeOrigin.y);
	}

	void SolarSimulator::OnFrame()
	{
		ShakeWindow();
		UpdateCursorRegion();
		CheckProjectFiles();

		// Without a display, SDL draws the windows where nobody sees them.
		if (fCrashReport && fCrashReport->IsShown() && strcmp(SDL_GetCurrentVideoDriver(), "offscreen") != 0)
		{
			fCrashDetector.OnReported();
			fCrashReport = NULL;
		}
	}

	void SolarSimulator::SetCursorRegion(const string& cursorName, const SDL_Rect& region)
	{
		auto isSameRegion = [&region](const pair<SDL_Rect, string>& item) { return SDL_RectEquals(&item.first, &region); };
		fCursorRegions.erase(remove_if(fCursorRegions.begin(), fCursorRegions.end(), isSameRegion), fCursorRegions.end());

		if (cursorName == "arrow" || cursorName == "crosshair" || cursorName == "notAllowed" || cursorName == "pointingHand")
		{
			fCursorRegions.push_back({ region, cursorName });
		}

		SetCursor("arrow");
	}

	void SolarSimulator::UpdateCursorRegion()
	{
		if (fCursorRegions.empty())
		{
			return;
		}

		SDL_Point mouse;
		SDL_GetMouseState(&mouse.x, &mouse.y);

		const Display& display = GetRuntime()->GetDisplay();
		mouse.x = mouse.x * display.GetSx() - display.GetXOriginOffset();
		mouse.y = (mouse.y - GetMenuHeight()) * display.GetSy() - display.GetYOriginOffset();

		auto isMouseInside = [&mouse](const pair<SDL_Rect, string>& item) { return SDL_PointInRect(&mouse, &item.first); };
		const auto item = find_if(fCursorRegions.begin(), fCursorRegions.end(), isMouseInside);
		SetCursor(item == fCursorRegions.end() ? "arrow" : item->second);
	}

	void SolarSimulator::CheckProjectFiles()
	{
		const Uint32 kPeriod = 500;

		if (SDL_GetTicks() - fWatchTime < kPeriod)
		{
			return;
		}

		fWatchTime = SDL_GetTicks();
		fHasProjectChanged |= fWatcher.HasChanged();

		if (!fHasProjectChanged || !IsProjectRunning() || IsDialogOpen())
		{
			return;
		}

		fHasProjectChanged = false;
		const string preference = fConfig["relaunchOnFileChange"].to_string();

		if (preference == "Always")
		{
			OnRelaunch();
		}
		else if (preference == "Ask")
		{
			auto listener = [this](int buttonIndex, bool isChecked)
			{
				const bool isRelaunching = buttonIndex == 0;

				if (isChecked)
				{
					fConfig["relaunchOnFileChange"] = isRelaunching ? "Always" : "Never";
					fConfig.Save();
				}

				if (isRelaunching)
				{
					OnRelaunch();
				}
			};

			const string message = "Solar2D project has been modified\n\nWould you like to relaunch the Simulator?";
			ShowMessage(new DlgMessage("Solar2D Simulator", message, { "Relaunch Simulator", "Ignore" }, listener, "Remember my preference"));
		}
	}

	void SolarSimulator::PlaceWindow()
	{
		int x = SDL_WINDOWPOS_CENTERED;
		int y = SDL_WINDOWPOS_CENTERED;
		int width;
		int height;
		int top = 0;
		SDL_Rect screen;

		if (fIsWindowPlaced)
		{
			SDL_GetWindowPosition(fWindow, &x, &y);
		}
		else if (fConfig.HasItem("x") && fConfig.HasItem("y"))
		{
			x = fConfig["x"].to_int();
			y = fConfig["y"].to_int();
		}

		if (!fIsWindowPlaced)
		{
			SDL_SetWindowPosition(fWindow, x, y);
			SDL_ShowWindow(fWindow);

			// The size of the title bar is known now.
			SDL_PumpEvents();
		}

		if (SDL_WINDOWPOS_ISCENTERED(x))
		{
			SDL_GetWindowPosition(fWindow, &x, &y);
		}

		SDL_GetWindowSize(fWindow, &width, &height);
		SDL_GetWindowBordersSize(fWindow, &top, NULL, NULL, NULL);

		if (SDL_GetDisplayUsableBounds(Max(SDL_GetWindowDisplayIndex(fWindow), 0), &screen) == 0)
		{
			x = Max(Min(x, screen.x + screen.w - width), screen.x);
			y = Max(Min(y, screen.y + screen.h - height), screen.y + top);
		}

		int currentX;
		int currentY;
		SDL_GetWindowPosition(fWindow, &currentX, &currentY);

		if (!fIsWindowPlaced || x != currentX || y != currentY)
		{
			SDL_SetWindowPosition(fWindow, x, y);
		}

		fIsWindowPlaced = true;
	}

	bool SolarSimulator::CanNavigateBack() const
	{
		return IsProjectRunning() && fDevice.GetConfig().supportsKeyEvents && fDevice.GetConfig().supportsBackKey;
	}

	void SolarSimulator::OnNavigateBack()
	{
		if (!CanNavigateBack())
		{
			return;
		}

		GetRuntime()->DispatchEvent(KeyEvent(NULL, KeyEvent::kDown, "back", SDLK_AC_BACK, false, false, false, false));

		KeyEvent keyUp(NULL, KeyEvent::kUp, "back", SDLK_AC_BACK, false, false, false, false);
		GetRuntime()->DispatchEvent(keyUp);

		// Android closes an app that does not handle the key.
		if (!keyUp.GetResult())
		{
			PushProjectEvent(sdl::OnCloseProject);
		}
	}

	void SolarSimulator::OnSuspendResume(bool isSuspendedScreenVisible)
	{
		if (IsSuspended())
		{
			fContext->Resume();
		}
		else if (fIsProjectOpen)
		{
			fIsSuspendedScreenVisible = isSuspendedScreenVisible;
			fContext->Pause();
		}
	}

	bool SolarSimulator::PauseForBuild()
	{
		if (IsSuspended())
		{
			return false;
		}

		fIsSuspendedScreenVisible = true;
		fContext->Pause(false);
		return true;
	}

	void SolarSimulator::ResumeAfterBuild()
	{
		fContext->Resume(false);
	}

	void SolarSimulator::OnClearProjectSandbox(bool isShiftDown)
	{
		if (!fIsProjectOpen)
		{
			return;
		}

		// The settings file ends a name at the first "=".
		string key = "CPS-" + fContext->GetSandboxName();
		replace(key.begin(), key.end(), '=', '_');

		if (fConfig[key].to_bool() && !isShiftDown)
		{
			ClearProjectSandbox();
			return;
		}

		fConfig[key] = false;

		auto listener = [this, key](int buttonIndex, bool isChecked)
		{
			if (buttonIndex == 0)
			{
				fConfig[key] = isChecked;
				fConfig.Save();
				ClearProjectSandbox();
			}
		};

		const string message = "Are you sure you want to delete the contents of the sandbox for '" + GetAppName() + "'?\n\nThis will also clear any app preferences and restart the project";
		ShowMessage(new DlgMessage("Clear Project Sandbox", message, { "Yes", "No" }, listener, "In the future, do not show me this dialog box"));
	}

	void SolarSimulator::ClearProjectSandbox()
	{
		const string projectFolder = GetAppPath();
		const string sandboxName = fContext->GetSandboxName();
		const string sandboxPath = GetSandboxPath(sandboxName);

		// Without a name, this would be the folder of every sandbox.
		if (sandboxName.empty())
		{
			return;
		}

		// The project saves into its sandbox when it ends.
		CloseAlerts();
		fContext = NULL;

		error_code errorCode;
		filesystem::remove_all(sandboxPath, errorCode);

		if (errorCode)
		{
			Rtt_LogException("ERROR: Failed to clear the project sandbox: %s\n", errorCode.message().c_str());
		}
		else
		{
			Rtt_Log("Project sandbox and preferences cleared\n");
		}

		// Without its folder, the project would adopt another sandbox.
		MakePrivateDirectory(sandboxPath);

		OnOpen(projectFolder, true);
	}

	void SolarSimulator::AdoptSandbox(const string& projectFolder)
	{
		const string name = filesystem::path(projectFolder).filename().string();

		// The Simulator keeps its settings and passwords in the sandbox of the welcome screen.
		if (name.empty() || name == HOMESCREEN_ID)
		{
			return;
		}

		const string source = GetSandboxPath(name);
		const string target = GetSandboxPath(GetProjectSandboxName(projectFolder));
		error_code error;

		if (filesystem::exists(target, error) || !filesystem::is_directory(source, error))
		{
			return;
		}

		ifstream config(GetConfigPath(name));

		for (string line; getline(config, line);)
		{
			// Only a built app saves this. It has its sandbox under its own name in the same folder.
			if (line.compare(0, 5, "mode=") == 0)
			{
				Rtt_Log("The sandbox %s belongs to a built app, so the project gets a new one.\n", source.c_str());
				return;
			}
		}

		filesystem::rename(source, target, error);

		if (error)
		{
			Rtt_LogException("ERROR: Failed to move the project sandbox %s to %s: %s\n", source.c_str(), target.c_str(), error.message().c_str());
		}
		else
		{
			Rtt_Log("The project sandbox %s was moved to %s\n", source.c_str(), target.c_str());
		}
	}

	void SolarSimulator::OpenOnDesktop(const string& url)
	{
		if (!OpenURL(url))
		{
			ShowMessage(new DlgMessage("Warning", "Your desktop has no program that opens " + url));
		}
	}

	void SolarSimulator::OpenLiveServer(const string& argument)
	{
		const string problem = GetLiveServerProblem();

		if (!problem.empty())
		{
			ShowMessage(new DlgMessage("Warning", problem));
		}
		else if (!::OpenLiveServer(argument))
		{
			ShowMessage(new DlgMessage("Warning", "Corona Live Server could not be started."));
		}
	}

	DeviceView SolarSimulator::StartSimulatedDevice(const ProjectSettings& settings, DeviceOrientation::Type& orientation)
	{
		if (fIsProjectOpen)
		{
			orientation = settings.GetDefaultOrientation();

			// The order in which the Windows Simulator tries the supported orientations
			for (DeviceOrientation::Type type : { DeviceOrientation::kUpright, DeviceOrientation::kUpsideDown, DeviceOrientation::kSidewaysRight, DeviceOrientation::kSidewaysLeft })
			{
				if (!DeviceOrientation::IsInterfaceOrientation(orientation) && settings.IsSupported(type))
				{
					orientation = type;
				}
			}

			if (!DeviceOrientation::IsInterfaceOrientation(orientation))
			{
				orientation = DeviceOrientation::kUpright;
			}
		}
		else
		{
			// Without a project, the device stays turned as it was.
			orientation = fDevice.GetOrientation();
		}

		fDevice.Start(orientation, GetAvailableSize());
		return PrepareView();
	}

	SDL_Point SolarSimulator::GetAvailableSize() const
	{
		SDL_Rect screen;
		int top = 0;

		if (SDL_GetDisplayUsableBounds(Max(SDL_GetWindowDisplayIndex(fWindow), 0), &screen) != 0)
		{
			screen = { 0, 0, 0, 0 };
		}

		SDL_GetWindowBordersSize(fWindow, &top, NULL, NULL, NULL);
		return { screen.w, screen.h - top - GetMenuHeight() };
	}

	DeviceView SolarSimulator::PrepareView()
	{
		const DeviceView view = fDevice.GetView();

		if (fDevice.GetFrame().IsLoaded())
		{
			fScreenBuffer.Create(view.screen.w, view.screen.h);
		}
		else
		{
			// Without a picture, the project fills the window.
			fScreenBuffer.Release();
		}

		return view;
	}

	void SolarSimulator::RenderGUI()
	{
		fScreenBuffer.Unbind();
		SolarApp::RenderGUI();
		fScreenBuffer.Bind();
	}

	void SolarSimulator::DrawBackground()
	{
		if (!GetSimulatedDevice() || !fDevice.GetFrame().IsLoaded())
		{
			return;
		}

		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
		const SDL_Rect screen = fContext->GetScreenArea();
		const int menuHeight = GetMenuHeight();
		const SDL_Point size = fDevice.GetView().size;

		fDevice.GetFrame().Draw(drawList, { 0, menuHeight, size.x, size.y }, fDevice.GetPictureOrientation());

		if (IsSuspended() && IsSuspendedScreenVisible())
		{
			const ImVec2 start((float)screen.x, (float)(screen.y + menuHeight));
			drawList.AddRectFilled(start, ImVec2(start.x + screen.w, start.y + screen.h), IM_COL32_BLACK);
		}
		else
		{
			fScreenBuffer.Draw(drawList, screen.x, screen.y + menuHeight);
		}
	}

	void SolarSimulator::UpdateZoom()
	{
		const float previousScale = fContext->GetZoomScale();

		fContext->SetView(PrepareView());
		GetRuntime()->GetDisplay().Invalidate();
		ScaleNativeObjects(fContext->GetZoomScale() / previousScale);
	}

	void SolarSimulator::StartDemoMode()
	{
		if (fIsInDemoMode)
		{
			return;
		}

		fIsInDemoMode = true;
		fMenu.Close();
		SDL_SetWindowBordered(fWindow, SDL_FALSE);
		UpdateZoom();
	}

	void SolarSimulator::DrawMenu()
	{
		if (!fIsInDemoMode)
		{
			fMenu.Draw();
		}
	}

	void SolarSimulator::OnZoomIn()
	{
		if (!IsHomeScreenOpen() && CanZoomIn())
		{
			fDevice.ZoomIn();
			UpdateZoom();
		}
	}

	void SolarSimulator::OnZoomOut()
	{
		if (!IsHomeScreenOpen() && CanZoomOut())
		{
			fDevice.ZoomOut();
			UpdateZoom();
		}
	}

	void SolarSimulator::OnRotate(bool isClockwise)
	{
		if (IsHomeScreenOpen() || !fDevice.GetConfig().supportsScreenRotation)
		{
			return;
		}

		int orientation = fDevice.GetOrientation() + (isClockwise ? -1 : 1);

		if (orientation < DeviceOrientation::kUpright)
		{
			orientation = DeviceOrientation::kSidewaysLeft;
		}
		else if (orientation > DeviceOrientation::kSidewaysLeft)
		{
			orientation = DeviceOrientation::kUpright;
		}

		fDevice.SetOrientation((DeviceOrientation::Type)orientation);
		fContext->Rotate(fDevice.GetOrientation(), PrepareView());
	}

	void SolarSimulator::OnFold()
	{
		if (!CanFold())
		{
			return;
		}

		// Display::DeviceSizeChanged() cannot repeat a rotation to an orientation that the project does not support.
		const DeviceOrientation::Type orientation = fContext->GetContentOrientation();
		const bool isClockwise = DeviceOrientation::CalculateRotation(fDevice.GetOrientation(), orientation) != 90;

		for (int i = 0; i < 3 && fDevice.GetOrientation() != orientation; i++)
		{
			OnRotate(isClockwise);
		}

		string error;

		if (!fDevice.Fold(GetAvailableSize(), error))
		{
			ShowMessage(new DlgMessage("Warning", error));
			return;
		}

		const DeviceView view = PrepareView();
		fScreenBuffer.SetAntialiased(GetRuntime()->GetDisplay().IsAntialiased());
		fContext->ChangeScreen(fDevice.GetConfig(), view);
		PlaceWindow();
	}

	void SolarSimulator::OnViewAsChanged(TargetDevice::Skin skin)
	{
		string error;

		if (!fDevice.Select(skin, error))
		{
			ShowMessage(new DlgMessage("Warning", error));
			return;
		}

		PushEvent(sdl::onCloseDialog);

		if (fIsProjectOpen)
		{
			OnRelaunch();
		}
		else
		{
			LoadApp(GetAppPath());
		}
	}

	void SolarSimulator::OnOpen(const string& path, bool isRelaunch)
	{
		string error;
		string folder = FindProjectFolder(path, error);

		if (folder.empty())
		{
			RemoveRecentDoc(path);
			RemoveRecentDoc((filesystem::path(path) / "main.lua").string());

			// Clearing the sandbox has already ended the project.
			if (fContext == NULL)
			{
				OnClose();
			}

			ShowMessage(new DlgMessage("Solar2D Simulator", error));
			return;
		}

		// Like on macOS, each project that is opened starts on the device of -skin, and a relaunch keeps the current one.
		if (!isRelaunch && !fOptions.skinName.empty())
		{
			fDevice.SelectByName(fOptions.skinName);
		}

		if (!LoadApp(folder))
		{
			OnClose();
			ShowMessage(new DlgMessage("Warning", "Failed to load Corona project."));
		}
	}

	void SolarSimulator::OnClose()
	{
		LoadApp(GetStartScreen());
	}

	const string& SolarSimulator::GetStartScreen() const
	{
		return fOptions.isDebuggerEnabled || !fConfig["showWelcome"].to_bool() ? fBlankScreenFolder : fResourceDir;
	}

	void SolarSimulator::OnRuntimeError(const string& message, const string& stackTrace)
	{
		// The project raises the same error in every frame until it is suspended.
		if (fIsRuntimeErrorShown)
		{
			return;
		}

		fIsRuntimeErrorShown = true;
		fIsSuspendedScreenVisible = false;
		fContext->Pause(false);

		string text = message + stackTrace;
		const string projectFolder = GetAppPath() + "/";

		for (size_t i = text.find(projectFolder); i != string::npos; i = text.find(projectFolder, i))
		{
			text.erase(i, projectFolder.size());
		}

		auto listener = [this](int buttonIndex, bool)
		{
			fIsRuntimeErrorShown = false;

			if (buttonIndex == 0)
			{
				OnRelaunch();
			}
		};

		ShowMessage(new DlgMessage("Solar2D Runtime Error", text + "\n\nDo you want to relaunch the project?", { "Yes", "No" }, listener));
	}
}
