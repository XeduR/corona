//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxDisplayObject.h"
#include "Rtt_LinuxDialog.h"
#include "Rtt_LinuxWebChannel.h"
#include <SDL_opengl.h>
#include <string>
#include <vector>

namespace Rtt
{
	class LinuxWebProcess;

	/// A web page in the window of the app: the part that web views and the web popup share.
	/// The browser itself runs in the program Solar2DWebView.
	class LinuxWebBrowser : public LinuxDisplayObject
	{
	public:
		typedef LinuxDisplayObject Super;

		LinuxWebBrowser(LinuxWebProcess& process, const Rect& bounds);
		virtual ~LinuxWebBrowser();

		/// Loads a URL or the absolute path of a file.
		void NavigateTo(const std::string& address);
		void StopLoading();
		void Reload();
		void NavigateBack();
		void NavigateForward();
		void DeleteCookies();
		bool CanNavigateBack() const { return fCanNavigateBack; }
		bool CanNavigateForward() const { return fCanNavigateForward; }

		virtual bool Initialize() override;
		virtual bool SetValueForKey(lua_State* L, const char key[], int valueIndex) override;

		virtual void Draw() override;
		virtual bool ProcessEvent(const SDL_Event& evt) override;
		virtual bool ProcessKeyboardEvent(const SDL_Event& evt) override;
		virtual bool IsTabStop() const override { return IsNativeVisible(); }
		virtual bool IsMouseCaptured() const override { return fIsDropDownOpen; }
		virtual void OnGainedFocus() override;
		virtual void OnLostFocus() override;
		virtual bool GetCursorAt(int x, int y, SDL_SystemCursor& outCursor) const override;
		virtual void DrawMenu() override;
		virtual void OnFrame() override;

		// Called by LinuxWebProcess
		void HandleMessage(WebMessage& message);
		void OnPicture(WebPicture type, int width, int height, const SDL_Rect& changedPart, int file);
		void OnUnavailable(const std::string& url, const char* message);

		/// Forgets the page that has ended together with its program.
		void OnProcessEnded();

		/// Returns the URL of the page that was open when the program ended, and an empty string from then on.
		std::string TakeLostURL();

	protected:
		// The listeners of the project may delete this object, so nothing is done after these calls.
		virtual void OnNavigating(const std::string& url) = 0;
		virtual void OnNavigated(const std::string& url) = 0;
		virtual void OnNavigationFailed(const std::string& url, const std::string& message, int code) = 0;

		/// Sets fNativeBounds before the page is drawn, for an object outside of the scene.
		virtual void UpdatePageBounds() {}

		LinuxWebProcess& fProcess;

	private:
		struct Picture
		{
			GLuint texture;
			int textureWidth;
			int textureHeight;

			const uint8_t* pixels;
			int width;
			int height;

			/// Not empty until the app has read the changes
			SDL_Rect changedPart;
		};

		struct MenuEntry
		{
			int command;
			std::string label;
			bool isEnabled;
		};

		WebMessage MakeCommand(WebCommand command) const { return WebMessage(command).Add(fId); }
		void Send(const WebMessage& message);
		void AddBounds(WebMessage& message);
		void SendBounds();
		SDL_Rect GetArea() const;

		/// The area as the page and its drop-down lists know it, which is the same with and without a frame of the device
		SDL_Rect GetAreaOnScreen() const;
		SDL_Rect GetDropDownArea() const;

		/// Whether a point of the window below the menu is on the page or its drop-down list
		bool Contains(int x, int y) const;

		void SendMouseMove(int x, int y, bool hasLeft);
		void SendMouseButton(const SDL_MouseButtonEvent& button);
		void SendKey(WebKeyEvent type, const SDL_Keysym& key, bool isRepeated);
		void EnterText(const char* text);

		void FreePixels(Picture& picture);
		void UpdateTexture(WebPicture type);
		void DrawPicture(ImDrawList& drawList, WebPicture type, int x, int y);

		void ShowDialog(WebMessage& message);
		void ShowFileDialog(WebMessage& message);
		void ShowPageMenu(WebMessage& message);
		void AddDialog(DlgMessage* dialog);
		void CloseDialogs();
		void SendMenuResult(int command);

		const int fId;

		/// Whether the browser program has a page for this object, which it gets with the first URL
		bool fIsOpen;
		std::string fURL;
		std::string fLostURL;

		/// Whether the page has closed its window and no new one is there yet
		bool fIsPageClosed;
		bool fCanNavigateBack;
		bool fCanNavigateForward;

		SDL_Rect fSentArea;
		SDL_Point fSentWindowSize;

		Picture fPictures[(int)WebPicture::kCount];
		bool fIsDropDownOpen;
		SDL_Rect fDropDownBounds;

		SDL_SystemCursor fCursor;
		bool fIsHovered;
		Uint32 fPressedButtons;

		bool fIsShortcut;
		bool fIsComposing;

		std::vector<smart_ptr<DlgMessage>> fDialogs;
		int fMenuId;
		std::vector<MenuEntry> fMenuEntries;
	};
}; // namespace Rtt
