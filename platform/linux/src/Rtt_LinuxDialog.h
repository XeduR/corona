//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxContainer.h"
#include "Rtt_LinuxDialogFont.h"

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include "imgui/imgui_impl_sdl.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imfilebrowser.h"

#include <SDL.h>
#include <SDL_opengl.h>
#include "Rtt_TargetDevice.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

#define BUTTON_WIDTH 100

namespace Rtt
{
	/// Draws the activity indicator around a point of the window.
	void DrawActivity(const ImVec2& center);

	/// Makes a texture of a PNG file in the current OpenGL context.
	bool LoadTextureFromFile(const char* filename, GLuint* out_texture, int* w, int* h);

	//
	// base class
	//

	struct Window : public ref_counted
	{
		Window(const std::string& title, int w, int h, Uint32 flags = 0);
		virtual ~Window();

		virtual void Draw() = 0;

		// The rest of the Simulator waits until a modal window is closed.
		virtual bool IsModal() const { return false; }
		virtual bool CanClose() const { return true; }

		virtual void ProcessEvent(const SDL_Event& evt);
		SDL_Window* GetWindow() const { return fWindow; }
		void GetWindowSize(int* w, int* h);
		static void MoveToCenter();
		static void FocusHere();
		static void SetStyle();

	protected:

		void begin();
		void end();

		LinuxDialogFont fFont;

	private:

		SDL_Window* fWindow;
		SDL_GLContext fGLcontext;
		ImGuiContext* fImCtx;

		// for state saving 
		SDL_Window* window;
		SDL_GLContext glcontext;
		ImGuiContext* imctx;
	};

	struct DlgAbout : public Window
	{
		DlgAbout(const std::string& title, int w, int h);
		virtual ~DlgAbout();
		void Draw() override;

		GLuint tex_id;
		int width;
		int height;
	};

	struct DlgOpen : public Window
	{
		DlgOpen(const std::string& title, int w, int h, const std::string& startFolder);
		virtual ~DlgOpen();

		void Draw() override;

		ImGui::FileBrowser fileDialog;
	};

	struct DlgNewProject : public Window
	{
		DlgNewProject(const std::string& title, int w, int h);
		void Draw() override;

	private:

		/// Creates the project and opens it, or tells the user why that cannot be done. Asks before it replaces files.
		void CreateProject();
		void CreateProjectFiles(const std::string& projectPath);
		bool CopyTemplate(const std::string& projectPath) const;
		std::string GetTemplateFolder() const;

		/// The files of the folder that the template has too, as paths within the folder
		std::vector<std::string> FindFilesToReplace(const std::string& projectPath) const;
		std::string GetProjectPath() const;
		void SelectScreenSize(int index);

		/// Gives the keyboard to the next input field if it is the one that shall have it.
		void TakeFocus(const char* input);

		ImGui::FileBrowser fileDialog;
		std::string fRootFolder;

		/// The input field that gets the keyboard in the next frame
		const char* fFocusedInput;

		char fApplicationNameInput[33];
		int fTemplateIndex;
		int fSizeIndex;
		int fOrientationIndex;
		char fWidthInput[6];
		char fHeightInput[6];
	};

	struct DlgPreferences : public Window
	{
		DlgPreferences(const std::string& title, int w, int h);
		virtual ~DlgPreferences();

		void Draw() override;

	private:

		int fRelaunchIndex;
		bool fHidesWelcome;
		bool fShowErrors;
		bool fOpenlastProject;
		int fStyleIndex;
		bool fDebugBuildProcess;
	};

#ifdef Rtt_AUTHORING_SIMULATOR
	/// The devices of the Windows menu "View As", which a small Simulator window has no room for
	struct DlgViewAs : public Window
	{
		DlgViewAs(const std::string& title, int w, int h, TargetDevice::Skin currentSkin);

		void Draw() override;

	private:

		void DrawSkins();
		void DrawSkin(int skin);

		/// Marks the last item when it is the current device, and shows it when the dialog opens.
		void MarkCurrent(bool isCurrent);

		const TargetDevice::Skin fCurrentSkin;
	};

	struct DlgCustomDevice : public Window
	{
		DlgCustomDevice(const std::string& title, int w, int h);

		void Draw() override;

	private:

		void Save();

		char fNameInput[256];
		char fWidthInput[6];
		char fHeightInput[6];
		int fPlatformIndex;
	};
#endif

	class LuaResource;
	struct DlgAlert : public Window
	{
		/// The alert stays above the parent window. Unless it is cancellable, the user can only close it with its buttons.
		DlgAlert(SDL_Window* parent, const char* title, const char* msg, const char** buttonLabels, int numButtons, bool isButtonOrderRightToLeft, bool isCancellable, LuaResource* resource);
		virtual ~DlgAlert();

		void Draw() override;
		void ProcessEvent(const SDL_Event& evt) override;

		/// Closes the alert as if the button with this zero-based index was pressed. Any other index cancels it.
		void Close(int buttonIndex);

		bool IsClosed() const { return fIsClosed; }

		/// Reports how the alert was closed to its Lua listener. The listener may show the next alert.
		void DispatchResult();

	private:

		/// Sizes the window to its text and buttons, within the screen of the parent window.
		void SetSizeToFit(SDL_Window* parent);

		std::string fMsg;
		std::vector<std::string> fButtons;

		/// The indices of the buttons in each row, in the order they are shown
		std::vector<std::vector<int>> fButtonRows;
		std::vector<float> fButtonWidths;
		float fTextHeight;
		bool fIsEnterPressed;
		LuaResource* fCallback;
		bool fIsButtonOrderRightToLeft;
		bool fIsCancellable;
		bool fIsClosed;
		int fPressedButton;
	};

	/// A message of the Simulator, which blocks every other window until the user answers it
	struct DlgMessage : public Window
	{
		/// Receives the zero-based index of the pressed button, or -1 when the message was closed in another way.
		typedef std::function<void(int buttonIndex, bool isChecked)> Listener;

		/// The first button is the one for the Enter key. An empty checkbox label shows no checkbox.
		DlgMessage(const std::string& title, const std::string& message, const std::vector<std::string>& buttons = { "OK" }, Listener listener = Listener(), const std::string& checkboxLabel = "");

		void Draw() override;
		void ProcessEvent(const SDL_Event& evt) override;

		bool IsClosed() const { return fIsClosed; }

		/// The window appears with the second frame.
		bool IsShown() const { return fFrameCount > 1; }

		void SetListener(Listener listener) { fListener = listener; }
		void NotifyListener();

		/// Closes the message without telling the listener.
		void Cancel();

		/// Shows a field that the user can enter a line of text into.
		void AddInput(const std::string& text);
		std::string GetInput() const { return fInput.empty() ? "" : fInput.data(); }

		/// Shows a message with an OK button and returns when the user has closed it or isCanceled returns true.
		static void ShowAndWait(const std::string& title, const std::string& message, const std::function<bool()>& isCanceled);

	protected:

		void Close(int buttonIndex);

	private:

		std::string fMessage;
		std::vector<std::string> fButtons;
		Listener fListener;
		std::string fCheckboxLabel;
		bool fIsChecked;
		bool fIsClosed;
		int fPressedButton;
		int fFrameCount;

		/// Empty without an input field
		std::vector<char> fInput;
	};

	/// Lets the user choose files or a folder for a web page. The listener gets the button 0 when something was chosen.
	struct DlgChooseFiles : public DlgMessage
	{
		/// The extensions are written like ".png". Without any, all files are shown.
		DlgChooseFiles(const std::string& title, bool isMultiple, bool isFolder, const std::vector<std::string>& extensions);

		void Draw() override;

		const std::vector<std::string>& GetPaths() const { return fPaths; }

	private:

		ImGui::FileBrowser fFileBrowser;
		std::vector<std::string> fPaths;
		bool fIsShown;
	};

}
