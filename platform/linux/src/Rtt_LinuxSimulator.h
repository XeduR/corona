//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxCrashDetector.h"
#include "Rtt_LinuxProjectWatcher.h"
#include "Rtt_LinuxSimulatedDevice.h"
#include "Rtt_LinuxSimulatorMenu.h"
#include "Rtt_LinuxSimulatorOptions.h"
#include "Rtt_LinuxSimulatorView.h"
#include <climits>
#include <map>

namespace Rtt
{
	struct SolarSimulator : public SolarApp
	{
		SolarSimulator(const std::string& resourceFolder, const LinuxSimulatorOptions& options);
		virtual ~SolarSimulator();

		/// Opens a project by its folder or its main.lua. When that fails, the user sees why and the open project stays.
		void OnOpen(const std::string& path, bool isRelaunch = false);

		/// Closes the project and shows the welcome screen.
		void OnClose();
		void OnRuntimeError(const std::string& message, const std::string& stackTrace);
		void OnRelaunch();
		void OnShake();
		void OnNavigateBack();
		void OnSuspendResume(bool isSuspendedScreenVisible);
		void OnClearProjectSandbox(bool isShiftDown);
		void OnZoomIn();
		void OnZoomOut();
		void OnViewAsChanged(TargetDevice::Skin skin);

		void SetCursorRegion(const std::string& cursorName, const SDL_Rect& region) override;

		void OnRotate(bool isClockwise);

		/// Folds or unfolds the device while the project goes on.
		void OnFold();
		bool LoadApp(const std::string& path) override;
		void SolarEvent(const SDL_Event& e) override;
		bool IsRunningOnSimulator() override { return true; }

		bool IsDebuggerEnabled() const override { return fOptions.isDebuggerEnabled && fIsProjectOpen; }
		PlatformExitCallback* GetExitCallback() override { return &fExitCallback; }

		bool IsProjectOpen() const override { return fIsProjectOpen; }
		bool IsHomeScreenOpen() const { return GetAppPath() == fResourceDir; }
		bool IsProjectRunning() const { return fIsProjectOpen && !IsSuspended(); }
		bool CanRelaunch() const;
		bool CanNavigateBack() const;
		bool CanFold() const { return fIsProjectOpen && fDevice.GetConfig().isFoldable; }
		bool IsUnfolded() const { return fDevice.GetConfig().isUnfolded; }
		bool CanZoomIn() const { return fDevice.CanZoomIn(); }
		bool CanZoomOut() const { return fDevice.CanZoomOut(); }
		DeviceView StartSimulatedDevice(const ProjectSettings& settings, DeviceOrientation::Type& orientation) override;
		bool Init() override;
		void RenderGUI() override;

		virtual int GetMenuHeight() const { return fIsInDemoMode ? 0 : DlgMenu::GetHeight(fContext ? fContext->GetViewWidth() : INT_MAX); }

		/// Opens a URL, file or folder in the desktop's program for it, and tells the user when there is none.
		void OpenOnDesktop(const std::string& url);

		/// Shows Corona Live Server. The argument is a project to serve, "html5:" and the folder of an app to show in the browser, or empty.
		void OpenLiveServer(const std::string& argument);

		/// Suspends the project behind a build dialog without telling it. Returns false when it was suspended already.
		bool PauseForBuild();
		void ResumeAfterBuild();

		/// The passwords that the user entered to build the open project, by the names that they have in the password store
		std::map<std::string, std::string>& GetBuildPasswords() { return fBuildPasswords; }

	protected:

		void OnApplicationOpen(const LinuxSingleInstance::Launch& launch) override;
		void DrawMenu() override;
		void DrawBackground() override;
		bool OnKeyDown(const SDL_KeyboardEvent& event) override { return fMenu.ProcessKey(event, !fIsInDemoMode); }
		bool IsMenuOpen() const override { return fMenu.IsOpen(); }
		void OnFrame() override;

	private:

		/// os.exit() closes the project, unless the Simulator was started with -allowluaexit.
		struct ExitCallback : public PlatformExitCallback
		{
			ExitCallback(bool isExitAllowed) : fIsExitAllowed(isExitAllowed) {}

			void operator()() override { (*this)(0); }
			void operator()(int code) override;

			const bool fIsExitAllowed;
		};

		/// Frees what an event that is not handled carries.
		static void DiscardEvent(const SDL_Event& event);

		/// The folder of what is shown while no project is open
		const std::string& GetStartScreen() const;

		/// Returns true for an event that must not be handled while a modal window is open.
		bool HoldEvent(const SDL_Event& e);
		void OnDialogClosed();

		void ClearProjectSandbox();

		/// Opens the project of the command line, the last project or the start screen.
		bool OpenFirstProject();

		/// Shows the report, unless the preferences hide it.
		void ReportCrash();

		/// Moves a sandbox that is named after the project's folder alone to the project, when the project has none yet.
		static void AdoptSandbox(const std::string& projectFolder);

		void ShakeWindow();
		void UpdateCursorRegion();

		/// Relaunches a project whose files have changed, or asks the user, as the preferences say.
		void CheckProjectFiles();

		/// Shows the window where it was when the Simulator ended, and moves it back onto the screen.
		void PlaceWindow();

		/// The room for the device on the screen, without the title bar and the menu
		SDL_Point GetAvailableSize() const;

		/// Returns the place of the simulated device in the window, after making its screen ready to be drawn there.
		DeviceView PrepareView();

		/// Shows the simulated device at the zoom that it has now.
		void UpdateZoom();

		/// Shows only the device, without the menu and the border of the window, until the Simulator ends.
		void StartDemoMode();

		const LinuxSimulatorOptions fOptions;
		ExitCallback fExitCallback;
		LinuxCrashDetector fCrashDetector;

		/// The report until it is on the screen
		smart_ptr<DlgMessage> fCrashReport;
		std::string fBlankScreenFolder;
		DlgMenu fMenu;
		bool fIsInDemoMode;
		bool fIsProjectOpen;
		bool fIsRuntimeErrorShown;
		LinuxProjectWatcher fWatcher;
		bool fHasProjectChanged;
		Uint32 fWatchTime;
		bool fIsWindowPlaced;
		std::vector<SDL_Event> fHeldEvents;
		std::map<std::string, std::string> fBuildPasswords;
		LinuxSimulatedDevice fDevice;

		/// Exists while the device has a frame.
		LinuxScreenBuffer fScreenBuffer;
		std::vector<std::pair<SDL_Rect, std::string>> fCursorRegions;

		/// The number of window moves left, and the time of the last one
		int fShakeCount;
		Uint32 fShakeTime;
		SDL_Point fShakeOrigin;
	};
}

extern Rtt::SolarSimulator* solarSimulator;


