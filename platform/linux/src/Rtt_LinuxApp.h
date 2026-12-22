//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef Rtt_LINUX_APP_H
#define Rtt_LINUX_APP_H

#include "Rtt_Event.h"
#include "Core/Rtt_Types.h"
#include "Rtt_Runtime.h"
#include "Rtt_PlatformExitCallback.h"
#include "Core/Rtt_Math.h"
#include "Core/Rtt_Array.h"
#include "shared/Rtt_ProjectSettings.h"
#include "shared/Rtt_NativeWindowMode.h"
#include "Rtt_LinuxInputDeviceManager.h"
#include "Rtt_LinuxSimulatorServices.h"
#include "Rtt_LinuxRuntime.h"
#include "Rtt_LinuxRuntimeDelegate.h"
#include "Rtt_LinuxKeyListener.h"
#include "Rtt_LinuxMouseListener.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_LinuxContext.h"
#include "Rtt_LinuxContainer.h"
#include "Rtt_LinuxDialog.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxConsole.h"
#include "Rtt_LinuxDisplayObject.h"
#include "Rtt_LinuxSingleInstance.h"
#include <set>

enum sdl
{
	OnOpenProject = SDL_USEREVENT + 1,
	OnNewProject,
	OnBuild,
	OnOpenInEditor,
	OnRelaunch,
	OnCloseProject,
	onCloseDialog,
	OnOpenDocumentation,
	OnOpenSampleProjects,
	OnAbout,
	OnShowProjectFiles,
	OnShowProjectSandbox,
	OnClearProjectSandbox,
	OnRelaunchLastProject,
	OnOpenPreferences,
	OnFileBrowserSelected,
	OnBuildLinux,
	OnBuildAndroid,
	OnBuildHTML5,
	OnBuildWindows,
	OnRotateLeft,
	OnRotateRight,
	OnShake,
	OnZoomIn,
	OnZoomOut,
	OnSetFocusConsole,
	OnStyleColorsLight,
	OnStyleColorsClassic,
	OnStyleColorsDark,
	OnViewAs,
	OnChangeView,
	OnRuntimeError,
	OnPreferencesChanged,
	OnNavigateBack,
	OnSuspendResume,
	OnShowWelcomeScreen,
	OnCustomDevice,
	OnOpenLiveServer,
	OnStartDemoMode
};

namespace Rtt
{
	void PushEvent(int evt);

	struct SolarApp : public ref_counted
	{
		SolarApp(const std::string& resourceDir);
		virtual ~SolarApp();

		/// Ends the program from within a project.
		static void Exit(int code);

		bool InitSDL();
		virtual bool Init();
		virtual bool LoadApp(const std::string& path);
		void Run();
		bool PollEvents();

		Runtime* GetRuntime() const { return fContext ? fContext->GetRuntime() : NULL; }
		LinuxPlatform* GetPlatform() const { return fContext ? fContext->GetPlatform() : NULL; }

		SolarAppContext* GetContext() const { return fContext; }

		virtual bool IsRunningOnSimulator() { return false; }

		/// Returns false while the Simulator shows its welcome screen or no project.
		virtual bool IsProjectOpen() const { return true; }

		/// The device the Simulator shows, or NULL in a built app and on the welcome screen
		const PlatformSimulator::Config* GetSimulatedDevice() const { return fContext ? fContext->GetSimulatedDevice() : NULL; }

		/// Chooses the orientation of the simulated device for a project that starts. Returns its place in the window.
		virtual DeviceView StartSimulatedDevice(const ProjectSettings& settings, DeviceOrientation::Type& orientation) { return DeviceView(); }

		/// Moves the native objects of a simulated device whose size in the window has changed by the factor.
		void ScaleNativeObjects(float factor);

		/// Whether a project connects to a Lua debugger when it starts
		virtual bool IsDebuggerEnabled() const { return false; }

		/// Handles os.exit() in place of the C library, unless it is NULL
		virtual PlatformExitCallback* GetExitCallback() { return NULL; }

		/// The version given in the build dialog. Empty in the Simulator.
		const std::string& GetVersion() const { return fVersion; }

		/// The arguments a built app was started with. Empty in the Simulator, whose arguments are not the project's.
		const std::vector<std::string>& GetLaunchArguments() const { return fLaunchArguments; }
		void SetLaunchArguments(const std::vector<std::string>& arguments);
		bool IsSuspended() const { return GetRuntime()->IsSuspended(); }

		inline bool IsHomeScreen(const std::string& appName) { return appName.compare(HOMESCREEN_ID) == 0; }

		virtual void RenderGUI();

		/// Whether a suspended project is hidden behind the word "Suspended"
		bool IsSuspendedScreenVisible() const { return fIsSuspendedScreenVisible; }
		void SetActivityIndicator(bool visible);
		bool IsActivityIndicatorVisible() const { return fActivityIndicator; }

		inline Config& GetConfig() { return fConfig; }
		inline Config& GetPwdStore() { return fPwdStore; }

		void AddDisplayObject(LinuxDisplayObject* obj);
		void RemoveDisplayObject(LinuxDisplayObject* obj);

		/// Puts a native object above the others, which stay in their order.
		void BringToFront(LinuxDisplayObject* object);

		/// The native object that receives the keyboard, or NULL while the project's key listeners do
		LinuxDisplayObject* GetNativeFocus() const { return fFocusedObject; }
		void SetNativeFocus(LinuxDisplayObject* object);
		void MoveNativeFocus(bool isBackwards);
		bool IsNativeObject(const PlatformDisplayObject* object) const;

		/// Opens the menu of the object with the focus at the mouse.
		void OpenNativeMenu();
		bool IsNativeMenuOpen() const { return fIsNativeMenuOpen; }

		NativeAlertRef ShowNativeAlert(const char* title, const char* msg, const char** buttonLabels, U32 numButtons, LuaResource* resource);

		/// Closes an alert as if the button with this zero-based index was pressed. Any other index cancels it.
		void CancelNativeAlert(NativeAlertRef alert, int buttonIndex);

		bool IsCursorVisible() const { return fIsCursorVisible; }
		void SetCursorVisible(bool isVisible) { fIsCursorVisible = isVisible; }

		/// Sets the cursor by its name in native.setProperty("mouseCursor"). An unknown name gives the arrow.
		void SetCursor(const std::string& name);

		/// Shows a mouse cursor over a part of the welcome screen, in content units. An unknown name such as "none" removes the region.
		virtual void SetCursorRegion(const std::string& cursorName, const SDL_Rect& region) {}
		const std::string& GetAppPath() const { return fContext->GetAppPath(); }
		const std::string& GetAppName() const { return fContext->GetAppName(); }
		const std::string& GetSaveFolder() const { return fContext->GetSaveFolder(); }

		/// Opens the window with as many samples per pixel as the driver allows.
		bool CreateMainWindow();

		void SetIcon();

		std::string GetTitle() const { return fContext->GetTitle(); }
		void SetTitle(const std::string& name) { fContext->SetTitle(name); }

		/// Queues an event that is only meant for the project that runs now.
		void PushProjectEvent(int type, void* data = NULL);

		virtual int GetMenuHeight() const { return 0; }

		/// Shows a message that blocks every other window until the user answers it.
		void ShowMessage(DlgMessage* message) { fMessages.push_back(message); }

		/// Whether a dialog waits for the user
		bool IsDialogOpen() const { return fDlg != NULL || !fMessages.empty(); }

	protected:

		virtual void SolarEvent(const SDL_Event& e) {}

		/// Draws the menu bar of the main window.
		virtual void DrawMenu() {}

		/// Draws what is behind the menu, the native objects and the other parts of the GUI.
		virtual void DrawBackground() {}

		/// Handles a key before the project gets it. Returns true to keep it from the project.
		virtual bool OnKeyDown(const SDL_KeyboardEvent& event) { return false; }

		/// Whether a menu of the menu bar has the keyboard
		virtual bool IsMenuOpen() const { return false; }

		/// Called once per frame.
		virtual void OnFrame() {}

		bool DispathNativeObjectsEvent(const SDL_Event& e);
		bool DispatchNativeKeyboardEvent(const SDL_Event& evt);
		void DrawNativeMenu();
		virtual void OnApplicationOpen(const LinuxSingleInstance::Launch& launch);

		/// Handles an event of the main window. Returns false if the app has to end.
		bool OnWindowEvent(const SDL_WindowEvent& event);
		void OnKeyEvent(const SDL_Event& evt);
		void OnSideButtonUp(const SDL_MouseButtonEvent& event, int modifierState);
		void SendKey(const SDL_Keysym& keysym, bool isDown);

		/// Returns false while a dialog, the activity indicator or the suspension keeps the input from the app
		bool IsInputAllowed() const;

		/// Returns true if the menu, and not the project, gets this mouse or finger event
		bool IsCapturedByGUI(const SDL_Event& evt);
		bool IsGUIAt(int x, int y) const;

		/// Returns true if the frame of the simulated device, and not the project, gets this mouse or finger event
		bool IsCapturedByFrame(const SDL_Event& evt);

		/// Whether a point of the window is beside the screen of the simulated device
		bool IsFrameAt(int x, int y) const;

		void UpdateAlerts();
		void UpdateMessages();
		void UpdateCursor();

		/// Whether an event comes from a project that has ended since
		bool IsFromEndedProject(const SDL_Event& event) const;

		/// Closes the dialog and the messages without an answer. A dialog still uses the project.
		void CloseDialogs();

		/// Brings the open alerts back above the main window.
		void RaiseAlerts();

		/// Closes the alerts of the running project and refuses new ones, before another one is loaded or the app ends.
		void CloseAlerts();

		/// Gives a new project the state that the previous one may have changed until its end.
		void ResetNativeUI();

		smart_ptr<SolarAppContext> fContext;
		SDL_Window* fWindow;
		SDL_GLContext fGLcontext;
		bool fIsInForeground;

		std::string fResourceDir;
		std::string fVersion;
		std::vector<std::string> fLaunchArguments;
		LinuxSingleInstance fSingleInstance;
		Config fConfig;
		Config fPwdStore;
		smart_ptr<LinuxMouseListener> fMouse;

		/// The keys whose "down" the app has been told of
		std::set<SDL_Scancode> fPressedKeys;

		// The menu keeps the pointer from its press to its release, and so does the project.
		Uint32 fHeldButtons;
		bool fIsPressInGUI;

		/// Like on Windows, the screen of the simulated device keeps the pointer while the left button is down.
		bool fIsPointerOnScreen;

		// GUI
		ImGuiContext* fImCtx;
		LinuxDialogFont fFont;
		smart_ptr<Window> fDlg;
		std::vector<smart_ptr<DlgAlert>> fAlerts;
		std::vector<smart_ptr<DlgMessage>> fMessages;
		bool fAreAlertsAllowed;
		bool fIsSuspendedScreenVisible;
		bool fIsCursorVisible;
		SDL_SystemCursor fCursorStyle;
		std::map<SDL_SystemCursor, SDL_Cursor*> fCursors;
		bool fActivityIndicator;
		std::vector<LinuxDisplayObject*> fNativeObjects;
		LinuxDisplayObject* fFocusedObject;
		bool fIsNativeMenuRequested;
		bool fIsNativeMenuOpen;

		// Where the key that is down went, since the text it types follows as an event of its own
		bool fIsKeyDown;
		LinuxDisplayObject* fKeyDownObject;
	};

}

extern smart_ptr<Rtt::SolarApp> app;


#endif // Rtt_LINUX_CONTEXT_H
