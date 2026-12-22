//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include <string.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include "Core/Rtt_Build.h"
#include "Core/Rtt_Time.h"
#include "Rtt_Runtime.h"
#include "Rtt_LuaContext.h"
#include "Core/Rtt_Types.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxOpenGL.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_LinuxScreenSurface.h"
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
#include "Rtt_MPlatformServices.h"
#include "Rtt_HTTPClient.h"
#include "Rtt_LinuxKeyListener.h"
#include "Rtt_KeyName.h"
#include "imgui/imgui_internal.h"
#include "NetworkLibrary.h"
#include "Rtt_BitmapUtils.h"
#include <curl/curl.h>
#include <utility>		// for pairs
#include "lua.h"
#include "lauxlib.h"

using namespace Rtt;
using namespace std;

//#define Rtt_DEBUG_TOUCH 1

namespace Rtt
{

	/// Returns the window of a mouse or finger event
	static Uint32 GetWindowIDOf(const SDL_Event& event)
	{
		const bool isFinger = event.type == SDL_FINGERDOWN || event.type == SDL_FINGERUP || event.type == SDL_FINGERMOTION;
		return isFinger ? event.tfinger.windowID : event.window.windowID;
	}

	/// Returns the point of the window that a mouse event is about
	static SDL_Point GetMousePointOf(const SDL_Event& event)
	{
		SDL_Point point;

		switch (event.type)
		{
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			point = { event.button.x, event.button.y };
			break;

		case SDL_MOUSEMOTION:
			point = { event.motion.x, event.motion.y };
			break;

		default:
			SDL_GetMouseState(&point.x, &point.y);
			break;
		}

		return point;
	}

	static SDL_Point GetFingerPointOf(const SDL_Event& event, SDL_Window* window)
	{
		int width;
		int height;
		SDL_GetWindowSize(window, &width, &height);
		return { (int)(event.tfinger.x * width), (int)(event.tfinger.y * height) };
	}

	static bool IsSideButtonEvent(const SDL_Event& event)
	{
		const bool isButton = event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP;
		return isButton && (event.button.button == SDL_BUTTON_X1 || event.button.button == SDL_BUTTON_X2);
	}

	SolarApp::SolarApp(const string& resourceDir)
		: fResourceDir(resourceDir)
		, fWindow(NULL)
		, fGLcontext(NULL)
		, fIsInForeground(true)
		, fImCtx(NULL)
		, fAreAlertsAllowed(true)
		, fIsSuspendedScreenVisible(true)
		, fIsCursorVisible(true)
		, fCursorStyle(SDL_SYSTEM_CURSOR_ARROW)
		, fHeldButtons(0)
		, fIsPressInGUI(false)
		, fIsPointerOnScreen(false)
		, fActivityIndicator(false)
		, fFocusedObject(NULL)
		, fIsNativeMenuRequested(false)
		, fIsNativeMenuOpen(false)
		, fIsKeyDown(false)
		, fKeyDownObject(NULL)
	{
		fMouse = new LinuxMouseListener();
	}

	SolarApp::~SolarApp()
	{
		if (fContext != NULL)
		{
			CloseAlerts();
		}

		fContext = NULL;
		curl_global_cleanup();

		if (!fWindow)
		{
			return;
		}

		// Cleanup
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplSDL2_Shutdown();
		ImGui::DestroyContext();

		for (const auto& cursor : fCursors)
		{
			SDL_FreeCursor(cursor.second);
		}

		SDL_GL_DeleteContext(fGLcontext);
		SDL_DestroyWindow(fWindow);
		SDL_Quit();
	}


	void SolarApp::Exit(int code)
	{
		// exit() destroys the static tables of the engine before the global app, whose runtime still uses them.
		app = NULL;
		exit(code);
	}

	bool SolarApp::InitSDL()
	{
		curl_global_init(CURL_GLOBAL_ALL);

		// SDL keeps the screen on by default, but system.setIdleTimer() decides about it.
		SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");

		// SDL would end the app after a close request that the project has disabled.
		SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");

		// Windows' distance for the two presses of a double click, in pixels
		SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, "2");

		// Initialize SDL (Note: video is required to start event loop) 
		if (SDL_Init(SDL_INIT_VIDEO) < 0)
		{
			Rtt_LogException("Couldn't initialize SDL: %s\n", SDL_GetError());
			return false;
		}

		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

		if (!CreateMainWindow())
		{
			return false;
		}

		SetIcon();
		SDL_GL_MakeCurrent(fWindow, fGLcontext);
		SDL_GL_SetSwapInterval(1); // Enable vsync

		// Setup Dear ImGui context

		IMGUI_CHECKVERSION();
		fImCtx = ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO(); (void)io;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;       // Enable Keyboard Controls
		io.IniFilename = NULL;		// the working folder is the project's
		fFont.Init();

		// Setup Platform/Renderer backends
		ImGui_ImplSDL2_InitForOpenGL(fWindow, fGLcontext);
		const char* glsl_version = "#version 120";
		ImGui_ImplOpenGL3_Init(glsl_version);

		return true;
	}

	bool SolarApp::CreateMainWindow()
	{
		const uint32_t style = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN;
		LinuxOpenGL openGL;

		for (int samples = LinuxScreenSurface::kMaxSamples; samples >= 0 && !fGLcontext; samples--)
		{
			SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 0 ? 1 : 0);
			SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);

			fWindow = SDL_CreateWindow("", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 0, 0, style);
			fGLcontext = fWindow ? openGL.CreateContext(fWindow) : NULL;

			if (fWindow && !fGLcontext)
			{
				SDL_DestroyWindow(fWindow);
				fWindow = NULL;
			}
		}

		// The dialogs draw their own smooth edges.
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
		SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);

		if (!fGLcontext)
		{
			openGL.ReportError(IsRunningOnSimulator(), true);
			return false;
		}

		return true;
	}

	void SolarApp::SetIcon()
	{
		int image_width = 0;
		int image_height = 0;
		string icon_path = GetStartupPath(NULL);
		icon_path.append("/Resources/solar2d.png");

		FILE* f = fopen(icon_path.c_str(), "rb");
		if (f)
		{
			unsigned char* img = bitmapUtil::loadPNG(f, image_width, image_height);
			fclose(f);

			if (img)
			{
				// Set up the pixel format color masks for RGB(A) byte arrays.
				// Only STBI_rgb (3) and STBI_rgb_alpha (4) are supported here!
				Uint32 rmask, gmask, bmask, amask;
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
				int shift = (req_format == STBI_rgb) ? 8 : 0;
				rmask = 0xff000000 >> shift;
				gmask = 0x00ff0000 >> shift;
				bmask = 0x0000ff00 >> shift;
				amask = 0x000000ff >> shift;
#else // little endian, like x86
				rmask = 0x000000ff;
				gmask = 0x0000ff00;
				bmask = 0x00ff0000;
				amask = 0xff000000;
#endif

				int depth = 32;
				int pitch = 4 * image_width;
				SDL_Surface* icon = SDL_CreateRGBSurfaceFrom(img, image_width, image_height, depth, pitch, rmask, gmask, bmask, amask);
				SDL_SetWindowIcon(fWindow, icon);
				SDL_FreeSurface(icon);

				free(img);
			}
		}
	}

	bool SolarApp::Init()
	{
		// linuxPackageApp.lua writes this file.
		ifstream versionFile(fResourceDir + "/app.version");
		getline(versionFile, fVersion);

		string appName;
		GetStartupPath(&appName);

		LinuxProjectSettings projectSettings;
		projectSettings.LoadFromDirectory(fResourceDir.c_str());

		if (projectSettings.IsSingleInstanceEnabled())
		{
			// Empty when the folder has been deleted
			error_code error;
			LinuxSingleInstance::Launch launch = { filesystem::current_path(error).string(), fLaunchArguments };

			// The sandbox belongs to one app, whichever copy of it runs.
			if (!fSingleInstance.Start(GetSandboxPath(appName), launch))
			{
				return false;
			}
		}

		if (InitSDL())
		{
			return LoadApp(fResourceDir);
		}
		return false;
	}

	void SolarApp::SetLaunchArguments(const vector<string>& arguments)
	{
		if (!IsRunningOnSimulator())
		{
			fLaunchArguments = arguments;
		}
	}

	void SolarApp::OnApplicationOpen(const LinuxSingleInstance::Launch& launch)
	{
		if (SDL_GetWindowFlags(fWindow) & SDL_WINDOW_MINIMIZED)
		{
			SDL_RestoreWindow(fWindow);
		}

		SDL_RaiseWindow(fWindow);
		fContext->Resume();

		if (launch.arguments.empty())
		{
			return;
		}

		vector<const char*> arguments;

		for (const string& argument : launch.arguments)
		{
			arguments.push_back(argument.c_str());
		}

		string url = FindLaunchURL(launch.arguments);
		SystemOpenEvent event(url.c_str());
		event.SetCommandLineArgs((int)arguments.size(), arguments.data());
		event.SetCommandLineDir(launch.workingDirectory.c_str());
		GetRuntime()->DispatchEvent(event);
	}

	bool SolarApp::LoadApp(const string& path)
	{
		fContext = new SolarAppContext(fWindow);
		ResetNativeUI();
		return fContext->LoadApp(fResourceDir);
	}

	bool SolarApp::PollEvents()
	{
		// The events are handled after all of them have changed the state that SDL keeps.
		int modifierState = SDL_GetModState();

		vector<SDL_Event> events;
		SDL_Event evt;
		while (SDL_PollEvent(&evt))
		{
			// GUI
			ImGui_ImplSDL2_ProcessEvent(&evt);

			if (!fMessages.empty())
			{
				fMessages.back()->ProcessEvent(evt);

				// The key that opened the message is still down for the dialog behind it.
				if (fDlg && evt.type == SDL_KEYUP)
				{
					fDlg->ProcessEvent(evt);
				}
			}
			else
			{
				if (fDlg)
					fDlg->ProcessEvent(evt);

				for (const auto& alert : fAlerts)
				{
					alert->ProcessEvent(evt);
				}
			}

			if (evt.type == SDL_MOUSEBUTTONDOWN && evt.button.windowID == SDL_GetWindowID(fWindow))
			{
				RaiseAlerts();
			}

			if (evt.type == SDL_QUIT)
				return false;
			if (evt.type == SDL_WINDOWEVENT && evt.window.windowID == SDL_GetWindowID(fWindow) && !OnWindowEvent(evt.window))
				return false;

			events.push_back(evt);
		}

		for (int i = 0; i < events.size(); i++)
		{
			//SDL_Log("SDL_EVENT %d\n", event.type);
			//U64 start_time = Rtt_AbsoluteToMilliseconds(Rtt_GetAbsoluteTime());
			const SDL_Event& evt = events[i];
			switch (evt.type)
			{
			case SDL_APP_WILLENTERFOREGROUND:
			{
				fContext->Resume();
				break;
			}
			case SDL_APP_WILLENTERBACKGROUND:
			{
				fContext->Pause();
				break;
			}

			case SDL_FINGERDOWN:
			case SDL_FINGERUP:
			case SDL_FINGERMOTION:
			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP:
			case SDL_MOUSEMOTION:
			case SDL_MOUSEWHEEL:
			{
				const bool isForProject = GetWindowIDOf(evt) == SDL_GetWindowID(fWindow) && !IsCapturedByGUI(evt) && !IsCapturedByFrame(evt);

				if (isForProject && IsInputAllowed())
				{
					// focus is in native objects ?
					if (!DispathNativeObjectsEvent(evt))
					{
						if (!IsSideButtonEvent(evt))
						{
							fMouse->OnEvent(evt, fWindow, modifierState);
						}
						else if (evt.type == SDL_MOUSEBUTTONUP)
						{
							OnSideButtonUp(evt.button, modifierState);
						}
					}
				}
				else
				{
					fMouse->OnReleaseElsewhere(evt);
				}
				break;
			}

			case SDL_TEXTINPUT:
			case SDL_TEXTEDITING:
				DispatchNativeKeyboardEvent(evt);
				break;

			case SDL_KEYDOWN:
			case SDL_KEYUP:
				modifierState = evt.key.keysym.mod;
				OnKeyEvent(evt);
				break;

			default:
				if (!fContext->GetInputDeviceManager().OnEvent(evt, *GetRuntime()))
				{
					SolarEvent(evt);
				}
				break;
			}

			//int advance_time = (int)(Rtt_AbsoluteToMilliseconds(Rtt_GetAbsoluteTime()) - start_time);
			//	Rtt_Log("event %x, advance time %d\n", event.type, advance_time);
		}
		return true;
	}

	bool SolarApp::IsInputAllowed() const
	{
		return !IsDialogOpen() && fAlerts.empty() && !fActivityIndicator && !IsSuspended();
	}

	bool SolarApp::IsCapturedByGUI(const SDL_Event& evt)
	{
		Uint32 heldButtons = fHeldButtons;

		switch (evt.type)
		{
		case SDL_FINGERDOWN:
		{
			const SDL_Point point = GetFingerPointOf(evt, fWindow);
			return IsGUIAt(point.x, point.y);
		}

		case SDL_FINGERMOTION:
		case SDL_FINGERUP:
			return false;

		case SDL_MOUSEBUTTONDOWN:
			heldButtons |= SDL_BUTTON(evt.button.button);
			break;

		case SDL_MOUSEBUTTONUP:
			heldButtons &= ~SDL_BUTTON(evt.button.button);
			break;

		case SDL_MOUSEMOTION:
			heldButtons = evt.motion.state;
			break;
		}

		if (fHeldButtons == 0)
		{
			const SDL_Point point = GetMousePointOf(evt);
			fIsPressInGUI = IsGUIAt(point.x, point.y);
		}

		fHeldButtons = heldButtons;
		return fIsPressInGUI;
	}

	bool SolarApp::IsGUIAt(int x, int y) const
	{
		// ImGui's own WantCaptureMouse is about where the pointer was in the last frame.
		if (fImCtx->OpenPopupStack.Size > 0)
		{
			return true;
		}

		for (const ImGuiWindow* window : fImCtx->Windows)
		{
			const bool takesMouse = window->Active && !window->Hidden && !(window->Flags & ImGuiWindowFlags_NoMouseInputs);

			if (takesMouse && window->OuterRectClipped.Contains(ImVec2((float)x, (float)y)))
			{
				return true;
			}
		}

		return false;
	}

	bool SolarApp::IsFrameAt(int x, int y) const
	{
		const SDL_Rect screen = fContext->GetScreenArea();
		const SDL_Point point = { x, y - GetMenuHeight() };
		return fContext->HasDeviceFrame() && !SDL_PointInRect(&point, &screen);
	}

	bool SolarApp::IsCapturedByFrame(const SDL_Event& evt)
	{
		if (evt.type == SDL_FINGERDOWN)
		{
			const SDL_Point point = GetFingerPointOf(evt, fWindow);
			return IsFrameAt(point.x, point.y);
		}

		// They belong to where the finger went down.
		if (evt.type == SDL_FINGERMOTION || evt.type == SDL_FINGERUP)
		{
			return false;
		}

		const SDL_Point point = GetMousePointOf(evt);
		const bool isOnFrame = IsFrameAt(point.x, point.y);

		if (evt.type == SDL_MOUSEBUTTONDOWN && evt.button.button == SDL_BUTTON_LEFT)
		{
			fIsPointerOnScreen = !isOnFrame;
			return isOnFrame;
		}

		if (evt.type == SDL_MOUSEMOTION && !(evt.motion.state & SDL_BUTTON_LMASK))
		{
			// The button may have been released where no window of the app has seen it.
			fIsPointerOnScreen = false;
		}

		const bool isForScreen = !isOnFrame || fIsPointerOnScreen;

		if (evt.type == SDL_MOUSEBUTTONUP && evt.button.button == SDL_BUTTON_LEFT)
		{
			fIsPointerOnScreen = false;
		}

		return !isForScreen;
	}

	void SolarApp::OnKeyEvent(const SDL_Event& evt)
	{
		const SDL_KeyboardEvent& event = evt.key;
		const bool isDown = event.type == SDL_KEYDOWN;
		const bool isMainWindow = event.windowID == SDL_GetWindowID(fWindow);

		if (isDown && event.repeat == 0 && fAlerts.empty() && isMainWindow && !IsDialogOpen() && OnKeyDown(event))
		{
			return;
		}

		// A key that went down elsewhere, such as in a dialog, does not come up here.
		const bool isExpected = isDown ? event.repeat == 0 : fPressedKeys.erase(event.keysym.scancode) > 0;

		const bool isForNativeObject = DispatchNativeKeyboardEvent(evt);

		// Like on Windows, a key that moved the focus away from a native object comes up here.
		if (isForNativeObject && isDown)
		{
			fPressedKeys.insert(event.keysym.scancode);
		}

		if (isForNativeObject || !isExpected || !isMainWindow || !IsInputAllowed())
		{
			return;
		}

		if (isDown)
		{
			fPressedKeys.insert(event.keysym.scancode);
		}

		SendKey(event.keysym, isDown);
	}

	void SolarApp::OnSideButtonUp(const SDL_MouseButtonEvent& event, int modifierState)
	{
		// Windows sends a browser command when the button comes up, which becomes a whole key press.
		SDL_Keysym keysym = {};
		keysym.scancode = event.button == SDL_BUTTON_X1 ? SDL_SCANCODE_AC_BACK : SDL_SCANCODE_AC_FORWARD;
		keysym.sym = event.button == SDL_BUTTON_X1 ? SDLK_AC_BACK : SDLK_AC_FORWARD;
		keysym.mod = (Uint16)modifierState;

		SendKey(keysym, true);
		SendKey(keysym, false);
	}

	void SolarApp::SendKey(const SDL_Keysym& keysym, bool isDown)
	{
		const char* keyName = GetKeyName(keysym);
		const PlatformSimulator::Config* device = GetSimulatedDevice();
		const bool isBackKey = device && device->supportsBackKey && strcmp(keyName, KeyName::kBack) == 0;

		if (device && (!device->supportsKeyEvents || (!device->supportsKeyEventsFromKeyboard && !isBackKey)))
		{
			return;
		}

		const ModifierKeys modifiers(keysym.mod);
		KeyEvent keyEvent(NULL, isDown ? KeyEvent::kDown : KeyEvent::kUp, keyName, keysym.sym,
			modifiers.isShiftDown, modifiers.isAltDown, modifiers.isCtrlDown, modifiers.isCommandDown);
		GetRuntime()->DispatchEvent(keyEvent);

		// The back key of a device leaves an app that does not handle it.
		if (isBackKey && !isDown && !keyEvent.GetResult())
		{
			PushProjectEvent(sdl::OnCloseProject);
		}
	}

	bool SolarApp::OnWindowEvent(const SDL_WindowEvent& event)
	{
		const ProjectSettings* settings = fContext->GetProjectSettings();

		switch (event.event)
		{
		case SDL_WINDOWEVENT_CLOSE:
			return !settings->IsWindowCloseButtonEnabled() && !IsRunningOnSimulator();

		case SDL_WINDOWEVENT_FOCUS_GAINED:
		case SDL_WINDOWEVENT_FOCUS_LOST:
		{
			bool isInForeground = event.event == SDL_WINDOWEVENT_FOCUS_GAINED;

			if (isInForeground)
			{
				RaiseAlerts();
			}
			else
			{
				SetNativeFocus(NULL);
			}

			if (!IsRunningOnSimulator() && isInForeground != fIsInForeground)
			{
				fIsInForeground = isInForeground;
				GetRuntime()->DispatchEvent(WindowStateEvent(isInForeground));
			}
			break;
		}

		case SDL_WINDOWEVENT_MINIMIZED:
			if (!IsRunningOnSimulator() && settings->SuspendWhenMinimized())
			{
				fContext->Pause();
			}
			break;

		case SDL_WINDOWEVENT_MAXIMIZED:
		case SDL_WINDOWEVENT_RESTORED:
			if (!IsRunningOnSimulator() && settings->SuspendWhenMinimized())
			{
				fContext->Resume();
			}
			break;

		case SDL_WINDOWEVENT_SIZE_CHANGED:
			fContext->UpdateSurfaceSize();
			break;

		default:
			break;
		}

		return true;
	}

	bool SolarApp::DispathNativeObjectsEvent(const SDL_Event& evt)
	{
		if (fFocusedObject && fFocusedObject->IsMouseCaptured() && fFocusedObject->ProcessEvent(evt))
		{
			return true;
		}

		for (int i = 0; i < fNativeObjects.size(); i++)
		{
			if (fNativeObjects[i]->ProcessEvent(evt))
			{
				// focus is in native object
				return true;
			}
		}
		return false;
	}

	bool SolarApp::DispatchNativeKeyboardEvent(const SDL_Event& evt)
	{
		// The fields of all keyboard events start with the same members.
		if (evt.key.windowID != SDL_GetWindowID(fWindow))
		{
			return false;
		}

		LinuxDisplayObject* object = fFocusedObject;

		if (evt.type == SDL_KEYDOWN)
		{
			fIsKeyDown = true;
			fKeyDownObject = object;
		}
		else if (evt.type == SDL_KEYUP)
		{
			fIsKeyDown = false;
		}
		else if (fIsKeyDown && fKeyDownObject != object)
		{
			// The listener of this key press moved the focus, and its text belongs to where the focus was.
			return false;
		}

		if (!object)
		{
			return false;
		}

		// Like on Windows, the activity indicator blocks the keys but not the text an input method composes.
		bool isBlocked = !fAlerts.empty() || IsDialogOpen() || fIsNativeMenuOpen || IsMenuOpen() || (fActivityIndicator && evt.type != SDL_TEXTEDITING);
		return isBlocked || object->ProcessKeyboardEvent(evt);
	}

	void SolarApp::SetNativeFocus(LinuxDisplayObject* object)
	{
		LinuxDisplayObject* previous = fFocusedObject;

		if (object == previous)
		{
			return;
		}

		fFocusedObject = object;

		if (previous)
		{
			// The input method would enter its unfinished text into the next object.
			SDL_ClearComposition();
			previous->OnLostFocus();
		}

		// The listener may have moved the focus on, or removed the object.
		if (object && fFocusedObject == object)
		{
			object->OnGainedFocus();
		}
	}

	void SolarApp::MoveNativeFocus(bool isBackwards)
	{
		int count = (int)fNativeObjects.size();
		int current = (int)(find(fNativeObjects.begin(), fNativeObjects.end(), fFocusedObject) - fNativeObjects.begin());

		for (int step = 1; step <= count; step++)
		{
			int index = (current + (isBackwards ? count - step : step)) % count;

			if (fNativeObjects[index]->IsTabStop())
			{
				SetNativeFocus(fNativeObjects[index]);
				return;
			}
		}
	}

	bool SolarApp::IsNativeObject(const PlatformDisplayObject* object) const
	{
		return find(fNativeObjects.begin(), fNativeObjects.end(), object) != fNativeObjects.end();
	}

	void SolarApp::OpenNativeMenu()
	{
		fIsNativeMenuRequested = true;
		fIsNativeMenuOpen = true;
	}

	void SolarApp::DrawNativeMenu()
	{
		static const char kMenuName[] = "##NativeMenu";

		if (fIsNativeMenuRequested)
		{
			fIsNativeMenuRequested = false;
			ImGui::OpenPopup(kMenuName);
		}

		fIsNativeMenuOpen = ImGui::BeginPopup(kMenuName);

		if (!fIsNativeMenuOpen)
		{
			return;
		}

		if (fFocusedObject && !fActivityIndicator)
		{
			fFocusedObject->DrawMenu();
		}
		else
		{
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void SolarApp::Run()
	{
		chrono::steady_clock::time_point nextFrameTime = chrono::steady_clock::now();

		// main app loop
		while (1)
		{
			// Whole milliseconds, as on Windows. The rate is that of the project that is open now.
			const chrono::milliseconds interval(1000 / fContext->GetFPS());
			const auto delay = chrono::steady_clock::now() - nextFrameTime;

			// The frames keep to one schedule, however late they start and however long they take.
			nextFrameTime += interval * (delay / interval + 1);

			if (!PollEvents())
				break;

			LinuxSingleInstance::Launch launch;

			while (fSingleInstance.Receive(launch))
			{
				OnApplicationOpen(launch);
			}

			LinuxConsole::Update();
			OnFrame();

			if (LinuxAppWindow* window = fContext->GetAppWindow())
			{
				window->Update();
			}

			fContext->advance();

			if (fDlg)
				fDlg->Draw();

			UpdateAlerts();
			UpdateMessages();
			UpdateCursor();

			if (IsSuspended())
			{
				SetNativeFocus(NULL);
			}

			if (fFocusedObject)
			{
				fFocusedObject->OnFrame();
			}

			// It also keeps this from hogging the CPU.
			NetworkLibrary::TransferAndSleep(nextFrameTime);
		}
	}

	void SolarApp::RenderGUI()
	{
		if (fImCtx == NULL)
			return;

		SDL_GL_MakeCurrent(fWindow, fGLcontext);
		ImGui::SetCurrentContext(fImCtx);

		// Only the project draws with several samples per pixel. The engine turns them on again when its config.lua asks for them.
		glDisable(GL_MULTISAMPLE);

		// The arrow keys belong to the object with the focus, unless its menu is open.
		ImGuiIO& io = ImGui::GetIO();

		if (fFocusedObject && !fIsNativeMenuOpen && !IsMenuOpen())
		{
			io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
		}
		else
		{
			io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		}

		// draw GUI
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		const SDL_Rect screen = fContext->GetScreenArea();
		const ImVec2 screenStart((float)screen.x, (float)(screen.y + GetMenuHeight()));
		const ImVec2 screenEnd(screenStart.x + screen.w, screenStart.y + screen.h);
		const ImVec2 screenCenter((screenStart.x + screenEnd.x) / 2, (screenStart.y + screenEnd.y) / 2);

		if (IsSuspended() && fIsSuspendedScreenVisible)
		{
			glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
			glClear(GL_COLOR_BUFFER_BIT);

			ImGui::SetNextWindowPos(screenCenter, ImGuiCond_Always, ImVec2(0.5f, 0.5f));

			if (ImGui::Begin("##Suspended", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs))
			{
				ImGui::Text("Suspended");
				ImGui::End();
			}
		}

		DrawBackground();

		// disable main menu if there is a popup window 
		ImGui::BeginDisabled(IsDialogOpen());
		DrawMenu();
		ImGui::EndDisabled();

		const bool areNativeObjectsVisible = !IsSuspended() || !fIsSuspendedScreenVisible;

		// They draw into these lists, and what is outside of the screen of a device does not go over its frame.
		ImGui::GetBackgroundDrawList()->PushClipRect(screenStart, screenEnd);
		ImGui::GetForegroundDrawList()->PushClipRect(screenStart, screenEnd);

		// Like on Windows, the object that was created first is on top.
		for (size_t i = fNativeObjects.size(); i > 0 && areNativeObjectsVisible; i--)
		{
			fNativeObjects[i - 1]->Draw();
		}

		ImGui::GetBackgroundDrawList()->PopClipRect();
		ImGui::GetForegroundDrawList()->PopClipRect();

		DrawNativeMenu();

		// Activity Indicator
		if (fActivityIndicator)
		{
			DrawActivity(screenCenter);
		}

		ImGui::EndFrame();

		ImGui::Render();
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

		// The next frame shows them.
		fFont.AddMissingLetters();
	}

	void SolarApp::ScaleNativeObjects(float factor)
	{
		for (LinuxDisplayObject* object : fNativeObjects)
		{
			object->OnViewScaled(factor);
		}
	}

	void SolarApp::AddDisplayObject(LinuxDisplayObject* obj)
	{
		fNativeObjects.push_back(obj);

		// sanity check
		Rtt_ASSERT(fNativeObjects.size() < 1000);
	}

	void SolarApp::BringToFront(LinuxDisplayObject* object)
	{
		const auto it = find(fNativeObjects.begin(), fNativeObjects.end(), object);

		if (it != fNativeObjects.end())
		{
			rotate(fNativeObjects.begin(), it, it + 1);
		}
	}

	void SolarApp::RemoveDisplayObject(LinuxDisplayObject* obj)
	{
		const auto& it = find(fNativeObjects.begin(), fNativeObjects.end(), obj);
		if (it != fNativeObjects.end())
		{
			fNativeObjects.erase(it);
		}

		if (fFocusedObject == obj)
		{
			fFocusedObject = NULL;
			SDL_ClearComposition();
		}
	}

	NativeAlertRef SolarApp::ShowNativeAlert(const char* title, const char* msg, const char** buttonLabels, U32 numButtons, LuaResource* resource)
	{
		if (!fAreAlertsAllowed)
		{
			CoronaLuaError(GetRuntime()->VMContext().L(), "Cannot display a native alert while the Corona runtime is terminating.");
			delete resource;
			return NULL;
		}

		const PlatformSimulator::Config* device = GetSimulatedDevice();

		if (device && !device->supportsMultipleAlerts && !fAlerts.empty())
		{
			CoronaLuaWarning(GetRuntime()->VMContext().L(), "Device \"%s\" cannot display multiple alerts at the same time.", device->displayName.GetString());
			delete resource;
			return NULL;
		}

		smart_ptr<DlgAlert> alert = new DlgAlert(fWindow, title, msg, buttonLabels, numButtons, device && device->isAlertButtonOrderRightToLeft, device && device->supportsBackKey, resource);
		fAlerts.push_back(alert);
		return (NativeAlertRef)alert.get();
	}

	void SolarApp::CancelNativeAlert(NativeAlertRef alertReference, int buttonIndex)
	{
		for (const auto& alert : fAlerts)
		{
			if ((NativeAlertRef)alert.get() == alertReference)
			{
				alert->Close(buttonIndex);
			}
		}
	}

	void SolarApp::UpdateAlerts()
	{
		// A listener may show another alert, which moves the elements.
		vector<smart_ptr<DlgAlert>> alerts = fAlerts;

		for (const auto& alert : alerts)
		{
			if (!alert->IsClosed())
			{
				alert->Draw();
			}

			// The listener hears about it after the runtime has resumed.
			if (alert->IsClosed() && !IsSuspended())
			{
				fAlerts.erase(find(fAlerts.begin(), fAlerts.end(), alert));
				alert->DispatchResult();
			}
		}
	}

	void SolarApp::RaiseAlerts()
	{
		for (const auto& alert : fAlerts)
		{
			if (!alert->IsClosed())
			{
				SDL_RaiseWindow(alert->GetWindow());
			}
		}
	}

	void SolarApp::CloseAlerts()
	{
		fAreAlertsAllowed = false;
		vector<smart_ptr<DlgAlert>> alerts;
		alerts.swap(fAlerts);

		for (const auto& alert : alerts)
		{
			alert->Close(-1);

			if (!IsSuspended())
			{
				alert->DispatchResult();
			}
		}
	}

	void SolarApp::CloseDialogs()
	{
		fDlg = NULL;
		fMessages.clear();
	}

	void SolarApp::PushProjectEvent(int type, void* data)
	{
		SDL_Event event = {};
		event.type = type;
		event.user.data1 = data;

		// While a project ends, its context is still the current one.
		event.user.windowID = fContext->GetId();
		SDL_PushEvent(&event);
	}

	bool SolarApp::IsFromEndedProject(const SDL_Event& event) const
	{
		const bool isUserEvent = event.type >= SDL_USEREVENT && event.type < SDL_LASTEVENT;
		return isUserEvent && event.user.windowID != 0 && event.user.windowID != fContext->GetId();
	}

	void SolarApp::UpdateMessages()
	{
		if (fMessages.empty())
		{
			return;
		}

		smart_ptr<DlgMessage> message = fMessages.back();

		if (!message->IsClosed())
		{
			message->Draw();
		}

		if (message->IsClosed())
		{
			fMessages.erase(find(fMessages.begin(), fMessages.end(), message));
			message->NotifyListener();
		}
	}

	void SolarApp::ResetNativeUI()
	{
		fAreAlertsAllowed = true;
		fActivityIndicator = false;
		fIsCursorVisible = true;
		fCursorStyle = SDL_SYSTEM_CURSOR_ARROW;
		fMouse->Reset();
		fPressedKeys.clear();
	}

	void SolarApp::SetActivityIndicator(bool visible)
	{
		if (visible && !fActivityIndicator)
		{
			fActivityIndicator = true;
			fMouse->CancelTouches();
			SetNativeFocus(NULL);
		}

		fActivityIndicator = visible;
	}

	// SDL has no cursor like this one of Windows.
	static const SDL_SystemCursor kUpArrowCursor = SDL_NUM_SYSTEM_CURSORS;

	static SDL_Cursor* CreateUpArrowCursor()
	{
		// X is black and O is white.
		static const char* const kRows[] = {
			"    X   ",
			"   XOX  ",
			"  XOOOX ",
			" XOOOOOX",
			" XXXOXXX",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XOX  ",
			"   XXX  "
		};

		const int height = sizeof(kRows) / sizeof(kRows[0]);
		Uint8 black[height] = { 0 };
		Uint8 opaque[height] = { 0 };

		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < 8; x++)
			{
				const Uint8 bit = 0x80 >> x;
				black[y] |= kRows[y][x] == 'X' ? bit : 0;
				opaque[y] |= kRows[y][x] != ' ' ? bit : 0;
			}
		}

		return SDL_CreateCursor(black, opaque, 8, height, 4, 0);
	}

	void SolarApp::SetCursor(const string& name)
	{
		static const map<string, SDL_SystemCursor> kStyles = {
			{ "appStarting", SDL_SYSTEM_CURSOR_WAITARROW },
			{ "arrow", SDL_SYSTEM_CURSOR_ARROW },
			{ "crosshair", SDL_SYSTEM_CURSOR_CROSSHAIR },
			{ "pointingHand", SDL_SYSTEM_CURSOR_HAND },
			{ "beam", SDL_SYSTEM_CURSOR_IBEAM },
			{ "notAllowed", SDL_SYSTEM_CURSOR_NO },
			{ "resizeAll", SDL_SYSTEM_CURSOR_SIZEALL },
			{ "resizeNorthEastSouthWest", SDL_SYSTEM_CURSOR_SIZENESW },
			{ "resizeUpDown", SDL_SYSTEM_CURSOR_SIZENS },
			{ "resizeNorthWestSouthEast", SDL_SYSTEM_CURSOR_SIZENWSE },
			{ "resizeLeftRight", SDL_SYSTEM_CURSOR_SIZEWE },
			{ "upArrow", kUpArrowCursor },
			{ "hourglass", SDL_SYSTEM_CURSOR_WAIT },
		};

		auto it = kStyles.find(name);
		fCursorStyle = it == kStyles.end() ? SDL_SYSTEM_CURSOR_ARROW : it->second;
	}

	void SolarApp::UpdateCursor()
	{
		ImGui::SetCurrentContext(fImCtx);
		ImGuiIO& io = ImGui::GetIO();

		// ImGui sets the cursor in every frame, which is only right over the widgets it draws.
		if (SDL_GetMouseFocus() != fWindow || (io.WantCaptureMouse && !fActivityIndicator))
		{
			io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
			return;
		}

		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

		bool isOverNativeObject = false;
		int x, y;
		SDL_GetMouseState(&x, &y);

		// The cursor of the project is only for its screen.
		const bool isOverFrame = !fIsPointerOnScreen && IsFrameAt(x, y);
		SDL_SystemCursor style = isOverFrame ? SDL_SYSTEM_CURSOR_ARROW : fActivityIndicator ? SDL_SYSTEM_CURSOR_WAIT : fCursorStyle;

		if (fFocusedObject && fFocusedObject->IsMouseCaptured() && !isOverFrame && !fActivityIndicator)
		{
			isOverNativeObject = fFocusedObject->GetCursorAt(x, y - GetMenuHeight(), style);
		}

		for (size_t i = 0; i < fNativeObjects.size() && !isOverFrame && !fActivityIndicator && !isOverNativeObject; i++)
		{
			isOverNativeObject = fNativeObjects[i]->GetCursorAt(x, y - GetMenuHeight(), style);
		}

		SDL_Cursor*& cursor = fCursors[style];

		if (!cursor)
		{
			cursor = style == kUpArrowCursor ? CreateUpArrowCursor() : SDL_CreateSystemCursor(style);
		}

		if (cursor && SDL_GetCursor() != cursor)
		{
			SDL_SetCursor(cursor);
		}

		int visibility = fIsCursorVisible || isOverNativeObject || isOverFrame ? SDL_ENABLE : SDL_DISABLE;

		if (SDL_ShowCursor(SDL_QUERY) != visibility)
		{
			SDL_ShowCursor(visibility);
		}
	}

	//
	// Config
	//

	Config::Config()
	{
	}

	Config::Config(const string& path, bool crypted)
	{
		fIsCrypted = crypted;
		Load(path);
	}

	Config::~Config()
	{
		Save();
	}

	void Config::Load(const string& path, bool crypted)
	{
		fIsCrypted = crypted;
		fPath = path;		// save
		fSavedValues = ReadFile();

		for (const auto& it : fSavedValues)
		{
			fConfig[it.first] = it.second;

			// load to env
			if (it.first == "debugBuildProcess" && !it.second.empty())
			{
				setenv(it.first.c_str(), it.second.c_str(), true);
			}
		}
	}

	map<string, string> Config::ReadFile() const
	{
		map<string, string> values;
		FILE* f = fopen(fPath.c_str(), "r");
		if (f)
		{
			char* line = NULL;
			size_t capacity = 0;
			while (getline(&line, &capacity, f) != -1)
			{
				string s = line;
				s = trim(s);

				if (fIsCrypted)
				{
					s = Decrypt(s);
					if (s.empty())
					{
						continue;
					}
				}

				if (!s.empty())
				{
					// a value can contain the separator
					const size_t separator = s.find('=');
					string name = s.substr(0, separator);
					values[trim(name)] = separator != string::npos ? s.substr(separator + 1) : "";
				}
			}
			free(line);
			fclose(f);
		}

		return values;
	}

	// load & join & save
	void Config::Save()
	{
		if (fPath.empty())
		{
			return;
		}

		// Without the key the saved passwords look like none, and saving would delete them.
		if (fIsCrypted && IsPasswordKeyUnreadable())
		{
			Rtt_LogException("ERROR: Failed to save %s: the key of the passwords cannot be read: %s\n", fPath.c_str(), strerror(errno));
			return;
		}

		// Another Simulator may have changed the file, so only what was changed here is written over it.
		map<string, string> values = ReadFile();

		for (const auto& it : fConfig)
		{
			const string value = it.second.to_string();
			const auto savedValue = fSavedValues.find(it.first);

			if (savedValue == fSavedValues.end() || savedValue->second != value)
			{
				values[it.first] = value;
			}
		}

		const string temporaryPath = fPath + "." + to_string(getpid());
		FILE* f = fopen(temporaryPath.c_str(), "w");
		if (!f)
		{
			Rtt_LogException("ERROR: Failed to save %s: %s\n", fPath.c_str(), strerror(errno));
		}
		else
		{
			for (const auto& it : values)
			{
				string s = it.first;
				s.append("=");
				s.append(it.second);

				if (fIsCrypted)
				{
					s = Encrypt(s);
					if (s.empty())
					{
						Rtt_LogException("ERROR: Failed to save %s: a password could not be encrypted\n", fPath.c_str());
						fclose(f);
						remove(temporaryPath.c_str());
						return;
					}
				}

				fprintf(f, "%s\n", s.c_str());

				// save to env
				if (it.first == "debugBuildProcess")
				{
					setenv(it.first.c_str(), it.second.c_str(), true);
				}
			}

			const bool isWritten = ferror(f) == 0;

			if (fclose(f) != 0 || !isWritten || rename(temporaryPath.c_str(), fPath.c_str()) != 0)
			{
				Rtt_LogException("ERROR: Failed to save %s: %s\n", fPath.c_str(), strerror(errno));
				remove(temporaryPath.c_str());
				return;
			}

			fSavedValues = values;

			for (const auto& it : values)
			{
				fConfig[it.first] = it.second;
			}
		}
	}

	as_value& Config::operator[](const string& name)
	{
		auto it = fConfig.find(name);
		if (it == fConfig.end())
		{
			fConfig[name] = as_value();
			it = fConfig.find(name);
		}
		return it->second;
	}

	const as_value& Config::operator[](const string& name) const
	{
		static as_value undefined;
		undefined.set_undefined();

		const auto& it = fConfig.find(name);
		if (it == fConfig.end())
			return undefined;
		else
			return it->second;
	}

}	// Rtt
