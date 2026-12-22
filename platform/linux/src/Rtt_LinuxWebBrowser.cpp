//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxWebBrowser.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxKeyCodes.h"
#include "Rtt_LinuxTextEditor.h"
#include "Rtt_LinuxWebProcess.h"
#include "Rtt_FileSystem.h"
#include "imgui/imgui_internal.h"
#include <SDL_opengl_glext.h>
#include <algorithm>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>

using namespace std;

namespace Rtt
{
	static const int kBytesPerPixel = 4;
	static const int kPixelsPerWheelStep = 120;
	static const ImU32 kEmptyColor = IM_COL32(255, 255, 255, 255);

	static ImVec2 ToWindow(int x, int y)
	{
		return ImVec2((float)x, (float)(y + app->GetMenuHeight()));
	}

	static uint32_t GetModifiers(Uint16 keyModifiers, Uint32 mouseButtons)
	{
		uint32_t modifiers = 0;
		modifiers |= (keyModifiers & KMOD_CAPS) ? WebModifiers::kCapsLock : 0;
		modifiers |= (keyModifiers & KMOD_NUM) ? WebModifiers::kNumLock : 0;
		modifiers |= (keyModifiers & KMOD_SHIFT) ? WebModifiers::kShift : 0;
		modifiers |= (keyModifiers & KMOD_CTRL) ? WebModifiers::kCtrl : 0;
		modifiers |= (keyModifiers & KMOD_LALT) ? WebModifiers::kAlt : 0;

		if (keyModifiers & (KMOD_RALT | KMOD_MODE))
		{
			// A layout without AltGr uses the key as a second Alt.
			const bool isAltGr = (keyModifiers & KMOD_MODE) || SDL_GetKeyFromScancode(SDL_SCANCODE_RALT) != SDLK_RALT;
			modifiers |= isAltGr ? WebModifiers::kAltGr : WebModifiers::kAlt;
		}

		modifiers |= (mouseButtons & SDL_BUTTON_LMASK) ? WebModifiers::kLeftButton : 0;
		modifiers |= (mouseButtons & SDL_BUTTON_MMASK) ? WebModifiers::kMiddleButton : 0;
		modifiers |= (mouseButtons & SDL_BUTTON_RMASK) ? WebModifiers::kRightButton : 0;
		return modifiers;
	}

	static bool IsInside(const SDL_Rect& area, int x, int y)
	{
		return x >= area.x && x < area.x + area.w && y >= area.y && y < area.y + area.h;
	}

	/// Makes a URL from the path of a file. The path may end with a query or an anchor for the page.
	static string GetFileURL(const string& path)
	{
		static const char kUnescaped[] = "/-_.~!$&'()*+,;=:@";
		static const char kHexDigits[] = "0123456789ABCDEF";

		size_t end = path.size();

		if (!Rtt_FileExists(path.c_str()))
		{
			const size_t suffix = path.find_first_of("?#");

			if (suffix != string::npos && Rtt_FileExists(path.substr(0, suffix).c_str()))
			{
				end = suffix;
			}
		}

		string url = "file://";

		for (size_t i = 0; i < end; i++)
		{
			const unsigned char character = path[i];

			if (isalnum(character) || strchr(kUnescaped, character))
			{
				url += (char)character;
			}
			else
			{
				url += '%';
				url += kHexDigits[character >> 4];
				url += kHexDigits[character & 15];
			}
		}

		return url + path.substr(end);
	}

	LinuxWebBrowser::LinuxWebBrowser(LinuxWebProcess& process, const Rect& bounds)
		: Super(bounds)
		, fProcess(process)
		, fId(process.AddBrowser(this))
		, fIsOpen(false)
		, fIsPageClosed(false)
		, fCanNavigateBack(false)
		, fCanNavigateForward(false)
		, fSentArea()
		, fSentWindowSize()
		, fPictures()
		, fIsDropDownOpen(false)
		, fDropDownBounds()
		, fCursor(SDL_SYSTEM_CURSOR_ARROW)
		, fIsHovered(false)
		, fPressedButtons(0)
		, fIsShortcut(false)
		, fIsComposing(false)
		, fMenuId(0)
	{
		app->BringToFront(this);
	}

	LinuxWebBrowser::~LinuxWebBrowser()
	{
		CloseDialogs();
		Send(MakeCommand(WebCommand::kClose));
		fProcess.RemoveBrowser(fId);

		for (Picture& picture : fPictures)
		{
			FreePixels(picture);

			if (picture.texture)
			{
				glDeleteTextures(1, &picture.texture);
			}
		}
	}

	bool LinuxWebBrowser::Initialize()
	{
		// A page that is requested right away gets its size from the start.
		UpdateNativeBounds();
		fProcess.Start();
		return true;
	}

	//
	// Navigation
	//

	void LinuxWebBrowser::Send(const WebMessage& message)
	{
		if (fIsOpen)
		{
			fProcess.Send(message);
		}
	}

	void LinuxWebBrowser::NavigateTo(const string& address)
	{
		if (address.empty())
		{
			return;
		}

		const string url = address[0] == '/' ? GetFileURL(address) : address;

		if (!fProcess.Start())
		{
			fProcess.FailLater(fId, url);
			return;
		}

		if (fIsOpen)
		{
			Send(MakeCommand(WebCommand::kNavigate).Add(url));
			return;
		}

		fIsOpen = true;
		fURL = url;

		WebMessage message = MakeCommand(WebCommand::kOpen);
		message.Add(url);
		AddBounds(message);
		message.Add(IsNativeVisible());
		Send(message);

		if (app->GetNativeFocus() == this)
		{
			Send(MakeCommand(WebCommand::kSetFocus).Add(true));
		}
	}

	void LinuxWebBrowser::StopLoading()
	{
		Send(MakeCommand(WebCommand::kStop));
	}

	void LinuxWebBrowser::Reload()
	{
		Send(MakeCommand(WebCommand::kReload));
	}

	void LinuxWebBrowser::NavigateBack()
	{
		Send(MakeCommand(WebCommand::kGoBack));
	}

	void LinuxWebBrowser::NavigateForward()
	{
		Send(MakeCommand(WebCommand::kGoForward));
	}

	void LinuxWebBrowser::DeleteCookies()
	{
		// The cookies of earlier runs can be deleted before the first page is loaded.
		if (fProcess.Start())
		{
			fProcess.Send(MakeCommand(WebCommand::kDeleteCookies));
		}
	}

	void LinuxWebBrowser::HandleMessage(WebMessage& message)
	{
		switch (message.GetEvent())
		{
		case WebEvent::kNavigating:
			OnNavigating(message.ReadString());
			break;

		case WebEvent::kNavigated:
			fURL = message.ReadString();
			OnNavigated(fURL);
			break;

		case WebEvent::kNavigationFailed:
		{
			const string url = message.ReadString();
			const int code = message.ReadInt();
			OnNavigationFailed(url, message.ReadString(), code);
			break;
		}

		case WebEvent::kHistory:
			fCanNavigateBack = message.ReadBool();
			fCanNavigateForward = message.ReadBool();
			break;

		case WebEvent::kDropDown:
			fIsDropDownOpen = message.ReadBool();
			fDropDownBounds.x = message.ReadInt();
			fDropDownBounds.y = message.ReadInt();
			fDropDownBounds.w = message.ReadInt();
			fDropDownBounds.h = message.ReadInt();
			break;

		case WebEvent::kCursor:
			fCursor = (SDL_SystemCursor)min(max(message.ReadInt(), 0), SDL_NUM_SYSTEM_CURSORS - 1);
			break;

		case WebEvent::kFocusLeft:
			if (app->GetNativeFocus() == this)
			{
				app->MoveNativeFocus(!message.ReadBool());
			}
			break;

		case WebEvent::kDialog:
			ShowDialog(message);
			break;

		case WebEvent::kFileDialog:
			ShowFileDialog(message);
			break;

		case WebEvent::kDialogsClosed:
			CloseDialogs();
			break;

		case WebEvent::kMenu:
			ShowPageMenu(message);
			break;

		case WebEvent::kClosed:
			fIsPageClosed = true;
			fIsDropDownOpen = false;
			fMenuId = 0;
			fCursor = SDL_SYSTEM_CURSOR_ARROW;
			CloseDialogs();
			break;

		default:
			break;
		}
	}

	void LinuxWebBrowser::OnUnavailable(const string& url, const char* message)
	{
		OnNavigationFailed(url, message, WebError::kCannotInstantiateObject);
	}

	void LinuxWebBrowser::OnProcessEnded()
	{
		fLostURL = fIsOpen ? fURL : "";
		fIsOpen = false;
		fIsPageClosed = false;
		fURL.clear();
		fCanNavigateBack = false;
		fCanNavigateForward = false;
		fIsDropDownOpen = false;
		fMenuId = 0;
		fCursor = SDL_SYSTEM_CURSOR_ARROW;
		CloseDialogs();

		for (Picture& picture : fPictures)
		{
			FreePixels(picture);
			picture.textureWidth = 0;
			picture.textureHeight = 0;
		}
	}

	string LinuxWebBrowser::TakeLostURL()
	{
		string url;
		url.swap(fLostURL);
		return url;
	}

	bool LinuxWebBrowser::SetValueForKey(lua_State* L, const char key[], int valueIndex)
	{
		const bool wasVisible = IsNativeVisible();
		const bool result = Super::SetValueForKey(L, key, valueIndex);

		if (IsNativeVisible() != wasVisible)
		{
			Send(MakeCommand(WebCommand::kSetVisible).Add(IsNativeVisible()));
		}

		return result;
	}

	//
	// Drawing
	//

	SDL_Rect LinuxWebBrowser::GetArea() const
	{
		SDL_Rect area;
		area.x = (int)fNativeBounds.xMin;
		area.y = (int)fNativeBounds.yMin;
		area.w = (int)fNativeBounds.xMax - area.x;
		area.h = (int)fNativeBounds.yMax - area.y;
		return area;
	}

	SDL_Rect LinuxWebBrowser::GetAreaOnScreen() const
	{
		const SDL_Rect screen = app->GetContext()->GetScreenArea();
		SDL_Rect area = GetArea();
		area.x -= screen.x;
		area.y -= screen.y;
		return area;
	}

	SDL_Rect LinuxWebBrowser::GetDropDownArea() const
	{
		SDL_Rect area = fDropDownBounds;
		area.x += (int)fNativeBounds.xMin;
		area.y += (int)fNativeBounds.yMin;
		return area;
	}

	bool LinuxWebBrowser::Contains(int x, int y) const
	{
		return !fIsPageClosed && (IsInside(GetArea(), x, y) || (fIsDropDownOpen && IsInside(GetDropDownArea(), x, y)));
	}

	void LinuxWebBrowser::AddBounds(WebMessage& message)
	{
		fSentArea = GetAreaOnScreen();
		fSentWindowSize.x = app->GetContext()->GetWidth();
		fSentWindowSize.y = app->GetContext()->GetHeight();
		message.Add(fSentArea.x).Add(fSentArea.y).Add(fSentArea.w).Add(fSentArea.h).Add(fSentWindowSize.x).Add(fSentWindowSize.y);
	}

	void LinuxWebBrowser::SendBounds()
	{
		const SDL_Rect area = GetAreaOnScreen();
		const bool hasWindowChanged = fSentWindowSize.x != app->GetContext()->GetWidth() || fSentWindowSize.y != app->GetContext()->GetHeight();

		if (fIsOpen && (hasWindowChanged || !SDL_RectEquals(&area, &fSentArea)))
		{
			WebMessage message = MakeCommand(WebCommand::kSetBounds);
			AddBounds(message);
			Send(message);
		}
	}

	void LinuxWebBrowser::OnPicture(WebPicture type, int width, int height, const SDL_Rect& changedPart, int file)
	{
		if (type >= WebPicture::kCount || width <= 0 || height <= 0)
		{
			return;
		}

		Picture& picture = fPictures[(int)type];
		fIsPageClosed = false;

		if (file >= 0)
		{
			FreePixels(picture);

			const size_t size = (size_t)width * height * kBytesPerPixel;
			struct stat info;

			// Reading a file that the other program made smaller would crash the app. Only a file in memory has seals, any other gives -1.
			const int seals = fcntl(file, F_GET_SEALS);

			if (fstat(file, &info) != 0 || (size_t)info.st_size < size || seals < 0 || !(seals & F_SEAL_SHRINK))
			{
				Rtt_LogException("ERROR: The picture of a web view cannot be used.\n");
				return;
			}

			void* pixels = mmap(NULL, size, PROT_READ, MAP_SHARED, file, 0);

			if (pixels == MAP_FAILED)
			{
				Rtt_LogException("ERROR: The picture of a web view cannot be used. %s\n", strerror(errno));
				return;
			}

			picture.pixels = (const uint8_t*)pixels;
			picture.width = width;
			picture.height = height;
		}

		const SDL_Rect whole = { 0, 0, picture.width, picture.height };

		if (picture.pixels)
		{
			SDL_IntersectRect(&changedPart, &whole, &picture.changedPart);
		}
	}

	void LinuxWebBrowser::FreePixels(Picture& picture)
	{
		if (picture.pixels)
		{
			munmap(const_cast<uint8_t*>(picture.pixels), (size_t)picture.width * picture.height * kBytesPerPixel);
			picture.pixels = NULL;
			picture.changedPart = {};
		}
	}

	void LinuxWebBrowser::UpdateTexture(WebPicture type)
	{
		Picture& picture = fPictures[(int)type];

		if (SDL_RectEmpty(&picture.changedPart))
		{
			return;
		}

		GLint previousTexture;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);

		if (!picture.texture)
		{
			glGenTextures(1, &picture.texture);
			glBindTexture(GL_TEXTURE_2D, picture.texture);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}

		glBindTexture(GL_TEXTURE_2D, picture.texture);

		// The engine leaves the alignment of its last upload.
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

		if (picture.textureWidth != picture.width || picture.textureHeight != picture.height)
		{
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, picture.width, picture.height, 0, GL_BGRA, GL_UNSIGNED_BYTE, picture.pixels);
			picture.textureWidth = picture.width;
			picture.textureHeight = picture.height;
		}
		else
		{
			const SDL_Rect& part = picture.changedPart;
			glPixelStorei(GL_UNPACK_ROW_LENGTH, picture.width);
			glTexSubImage2D(GL_TEXTURE_2D, 0, part.x, part.y, part.w, part.h, GL_BGRA, GL_UNSIGNED_BYTE,
				picture.pixels + ((size_t)part.y * picture.width + part.x) * kBytesPerPixel);
			glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		}

		glBindTexture(GL_TEXTURE_2D, previousTexture);
		picture.changedPart = {};
		Send(MakeCommand(WebCommand::kPictureRead).Add((uint32_t)type));
	}

	void LinuxWebBrowser::DrawPicture(ImDrawList& drawList, WebPicture type, int x, int y)
	{
		const Picture& picture = fPictures[(int)type];

		if (picture.textureWidth > 0)
		{
			drawList.AddImage((ImTextureID)(intptr_t)picture.texture, ToWindow(x, y), ToWindow(x + picture.textureWidth, y + picture.textureHeight));
		}
	}

	void LinuxWebBrowser::Draw()
	{
		UpdatePageBounds();
		SendBounds();

		if (!IsNativeVisible())
		{
			return;
		}

		UpdateTexture(WebPicture::kPage);
		UpdateTexture(WebPicture::kDropDown);

		if (fIsPageClosed)
		{
			return;
		}

		// Menus and other windows of ImGui stay in front of this list.
		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
		const SDL_Rect area = GetArea();
		const ImVec2 topLeft = ToWindow(area.x, area.y);
		const ImVec2 bottomRight = ToWindow(area.x + area.w, area.y + area.h);

		// After a change of the size, the last picture stays until the new one arrives.
		drawList.PushClipRect(topLeft, bottomRight, true);
		drawList.AddRectFilled(topLeft, bottomRight, kEmptyColor);
		DrawPicture(drawList, WebPicture::kPage, area.x, area.y);
		drawList.PopClipRect();

		const Picture& dropDown = fPictures[(int)WebPicture::kDropDown];

		// The list goes over the edge of the page and over its neighbours. The first picture may still be the one of another list.
		if (fIsDropDownOpen && dropDown.textureWidth == fDropDownBounds.w && dropDown.textureHeight == fDropDownBounds.h)
		{
			const SDL_Rect listArea = GetDropDownArea();
			DrawPicture(*ImGui::GetForegroundDrawList(), WebPicture::kDropDown, listArea.x, listArea.y);
		}

		if (fIsHovered && !fPressedButtons)
		{
			int x, y;
			SDL_GetMouseState(&x, &y);

			if (!SDL_GetMouseFocus() || !Contains(x, y - app->GetMenuHeight()))
			{
				SendMouseMove(x, y - app->GetMenuHeight(), true);
			}
		}
	}

	//
	// Mouse
	//

	void LinuxWebBrowser::SendMouseMove(int x, int y, bool hasLeft)
	{
		const SDL_Rect area = GetArea();
		fIsHovered = !hasLeft;
		Send(MakeCommand(WebCommand::kMouseMove).Add(x - area.x).Add(y - area.y).Add(GetModifiers(SDL_GetModState(), fPressedButtons)).Add(hasLeft));
	}

	void LinuxWebBrowser::SendMouseButton(const SDL_MouseButtonEvent& button)
	{
		const bool isReleased = button.type == SDL_MOUSEBUTTONUP;

		// These go back and forward in Internet Explorer.
		if (button.button == SDL_BUTTON_X1 || button.button == SDL_BUTTON_X2)
		{
			if (isReleased)
			{
				button.button == SDL_BUTTON_X1 ? NavigateBack() : NavigateForward();
			}
			return;
		}

		const WebMouseButton type = button.button == SDL_BUTTON_LEFT ? WebMouseButton::kLeft : (button.button == SDL_BUTTON_MIDDLE ? WebMouseButton::kMiddle : WebMouseButton::kRight);
		const SDL_Rect area = GetArea();
		Send(MakeCommand(WebCommand::kMouseButton).Add(button.x - area.x).Add(button.y - app->GetMenuHeight() - area.y)
			.Add(GetModifiers(SDL_GetModState(), fPressedButtons)).Add((uint32_t)type).Add(isReleased).Add(max((int)button.clicks, 1)));
	}

	bool LinuxWebBrowser::ProcessEvent(const SDL_Event& evt)
	{
		if (!IsNativeVisible() || app->IsSuspended())
		{
			fPressedButtons = 0;
			return false;
		}

		const int menuHeight = app->GetMenuHeight();

		switch (evt.type)
		{
		case SDL_MOUSEBUTTONDOWN:
			if (!fPressedButtons && !Contains(evt.button.x, evt.button.y - menuHeight))
			{
				if (fIsDropDownOpen)
				{
					Send(MakeCommand(WebCommand::kCloseDropDown));
				}
				return false;
			}

			fPressedButtons |= SDL_BUTTON(evt.button.button);
			app->SetNativeFocus(this);
			SendMouseButton(evt.button);
			return true;

		case SDL_MOUSEBUTTONUP:
			if (!(fPressedButtons & SDL_BUTTON(evt.button.button)))
			{
				return false;
			}

			fPressedButtons &= ~SDL_BUTTON(evt.button.button);
			SendMouseButton(evt.button);
			return true;

		case SDL_MOUSEMOTION:
		{
			const int x = evt.motion.x;
			const int y = evt.motion.y - menuHeight;

			if (evt.motion.state == 0)
			{
				// The button was released over an alert or a dialog.
				fPressedButtons = 0;
			}

			// A touch that began outside goes on over the page.
			if (fPressedButtons || (evt.motion.state == 0 && Contains(x, y)))
			{
				SendMouseMove(x, y, false);
				return true;
			}

			return false;
		}

		case SDL_MOUSEWHEEL:
		{
			int x, y;
			SDL_GetMouseState(&x, &y);
			y -= menuHeight;

			if (!Contains(x, y))
			{
				return false;
			}

			const SDL_Rect area = GetArea();
			Send(MakeCommand(WebCommand::kMouseWheel).Add(x - area.x).Add(y - area.y).Add(GetModifiers(SDL_GetModState(), fPressedButtons))
				.Add(-evt.wheel.x * kPixelsPerWheelStep).Add(evt.wheel.y * kPixelsPerWheelStep));
			return true;
		}

		case SDL_FINGERDOWN:
		{
			// SDL also sends a touch as a mouse press, which is the one that is handled.
			int width, height;
			SDL_GetWindowSize(SDL_GetWindowFromID(evt.tfinger.windowID), &width, &height);
			return Contains((int)(evt.tfinger.x * width), (int)(evt.tfinger.y * height) - menuHeight);
		}
		}

		return false;
	}

	bool LinuxWebBrowser::GetCursorAt(int x, int y, SDL_SystemCursor& outCursor) const
	{
		if (!IsNativeVisible() || !Contains(x, y))
		{
			return false;
		}

		outCursor = fCursor;
		return true;
	}

	//
	// Keyboard
	//

	void LinuxWebBrowser::OnGainedFocus()
	{
		Send(MakeCommand(WebCommand::kSetFocus).Add(true));
	}

	void LinuxWebBrowser::OnLostFocus()
	{
		fIsComposing = false;
		SendMenuResult(-1);
		Send(MakeCommand(WebCommand::kSetFocus).Add(false));
	}

	void LinuxWebBrowser::SendKey(WebKeyEvent type, const SDL_Keysym& key, bool isRepeated)
	{
		uint32_t modifiers = GetModifiers(key.mod, 0);
		modifiers |= isRepeated ? WebModifiers::kRepeat : 0;
		modifiers |= LinuxKeyCodes::IsKeyPad(key.scancode) ? WebModifiers::kKeyPad : 0;

		Send(MakeCommand(WebCommand::kKey).Add((uint32_t)type).Add(LinuxKeyCodes::GetWindowsCode(key))
			.Add(LinuxKeyCodes::GetX11Code(key.scancode)).Add(modifiers).Add(type == WebKeyEvent::kCharacter ? (int)'\r' : 0));
	}

	void LinuxWebBrowser::EnterText(const char* text)
	{
		const u32string characters = LinuxTextEditor::Decode(text);

		// Pages get key events for single characters. Only the input method path takes longer text, and emoji of two UTF-16 units.
		if (fIsComposing || characters.size() != 1 || characters[0] > 0xFFFF)
		{
			fIsComposing = false;
			Send(MakeCommand(WebCommand::kEnterText).Add(text));
			return;
		}

		const int character = (int)characters[0];
		const uint32_t modifiers = GetModifiers(SDL_GetModState(), 0) & WebModifiers::kShift;
		Send(MakeCommand(WebCommand::kKey).Add((uint32_t)WebKeyEvent::kCharacter).Add(character).Add(0).Add(modifiers).Add(character));
	}

	bool LinuxWebBrowser::ProcessKeyboardEvent(const SDL_Event& evt)
	{
		switch (evt.type)
		{
		case SDL_KEYDOWN:
			fIsShortcut = (evt.key.keysym.mod & (KMOD_CTRL | KMOD_LALT)) != 0;
			SendKey(WebKeyEvent::kDown, evt.key.keysym, evt.key.repeat != 0);

			// SDL has no text for this key.
			if (evt.key.keysym.sym == SDLK_RETURN || evt.key.keysym.sym == SDLK_KP_ENTER)
			{
				SendKey(WebKeyEvent::kCharacter, evt.key.keysym, evt.key.repeat != 0);
			}
			break;

		case SDL_KEYUP:
			fIsShortcut = false;
			SendKey(WebKeyEvent::kUp, evt.key.keysym, false);
			break;

		case SDL_TEXTINPUT:
			// SDL sends "-" for Ctrl and minus.
			if (!fIsShortcut)
			{
				EnterText(evt.text.text);
			}
			break;

		case SDL_TEXTEDITING:
			if (fIsComposing || evt.edit.text[0] != 0)
			{
				fIsComposing = evt.edit.text[0] != 0;
				Send(MakeCommand(WebCommand::kSetComposition).Add(evt.edit.text));
			}
			break;
		}

		return true;
	}

	//
	// Dialogs and menus of the page
	//

	void LinuxWebBrowser::AddDialog(DlgMessage* dialog)
	{
		fDialogs.erase(remove_if(fDialogs.begin(), fDialogs.end(), [](const smart_ptr<DlgMessage>& entry) { return entry->IsClosed(); }), fDialogs.end());
		fDialogs.push_back(dialog);
		app->ShowMessage(dialog);
	}

	void LinuxWebBrowser::CloseDialogs()
	{
		for (const smart_ptr<DlgMessage>& dialog : fDialogs)
		{
			dialog->Cancel();
		}

		fDialogs.clear();
	}

	void LinuxWebBrowser::ShowDialog(WebMessage& message)
	{
		const int id = message.ReadInt();
		const WebDialog type = (WebDialog)message.ReadInt();
		const string text = message.ReadString();
		const string defaultInput = message.ReadString();
		const bool hasFocus = app->GetNativeFocus() == this;

		string title = "Message from webpage";
		vector<string> buttons = { "OK", "Cancel" };

		if (type == WebDialog::kAlert)
		{
			buttons = { "OK" };
		}
		else if (type == WebDialog::kLeavePage)
		{
			title = "Are you sure you want to leave this page?";
			buttons = { "Leave this page", "Stay on this page" };
		}

		DlgMessage* dialog = new DlgMessage(title, text, buttons);

		if (type == WebDialog::kPrompt)
		{
			dialog->AddInput(defaultInput);
		}

		// The dialog is canceled before this object is deleted.
		dialog->SetListener([this, id, dialog, hasFocus](int buttonIndex, bool isChecked)
		{
			Send(MakeCommand(WebCommand::kDialogResult).Add(id).Add(buttonIndex == 0).Add(dialog->GetInput()));

			if (hasFocus)
			{
				app->SetNativeFocus(this);
			}
		});

		AddDialog(dialog);
	}

	void LinuxWebBrowser::ShowFileDialog(WebMessage& message)
	{
		const int id = message.ReadInt();
		const bool isMultiple = message.ReadBool();
		const bool isFolder = message.ReadBool();

		vector<string> extensions;
		splitString(extensions, message.ReadString(), ";");

		DlgChooseFiles* dialog = new DlgChooseFiles("Choose File to Upload", isMultiple, isFolder, extensions);

		dialog->SetListener([this, id, dialog](int buttonIndex, bool isChecked)
		{
			WebMessage result = MakeCommand(WebCommand::kFilesResult);
			result.Add(id).Add((int)dialog->GetPaths().size());

			for (const string& path : dialog->GetPaths())
			{
				result.Add(path);
			}

			Send(result);
			app->SetNativeFocus(this);
		});

		AddDialog(dialog);
	}

	void LinuxWebBrowser::ShowPageMenu(WebMessage& message)
	{
		SendMenuResult(-1);
		fMenuId = message.ReadInt();
		fMenuEntries.clear();

		for (int i = message.ReadInt(); i > 0 && message.IsValid(); i--)
		{
			MenuEntry entry;
			entry.command = message.ReadInt();
			entry.label = message.ReadString();
			entry.isEnabled = message.ReadBool();
			fMenuEntries.push_back(entry);
		}

		if (app->GetNativeFocus() == this)
		{
			app->OpenNativeMenu();
		}
		else
		{
			SendMenuResult(-1);
		}
	}

	void LinuxWebBrowser::SendMenuResult(int command)
	{
		if (fMenuId)
		{
			Send(MakeCommand(WebCommand::kMenuResult).Add(fMenuId).Add(command));
			fMenuId = 0;
		}
	}

	void LinuxWebBrowser::DrawMenu()
	{
		for (const MenuEntry& entry : fMenuEntries)
		{
			if (entry.label.empty())
			{
				ImGui::Separator();
			}
			else if (ImGui::MenuItem(entry.label.c_str(), NULL, false, entry.isEnabled))
			{
				SendMenuResult(entry.command);
			}
		}
	}

	void LinuxWebBrowser::OnFrame()
	{
		if (!app->IsNativeMenuOpen())
		{
			SendMenuResult(-1);
		}
	}
}; // namespace Rtt
