//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_WebViewPage.h"
#include "Rtt_WebViewApp.h"
#include "include/base/cef_callback.h"
#include "include/cef_parser.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include <SDL_mouse.h>
#include <algorithm>
#include <string.h>

using namespace std;

namespace Rtt
{
	static_assert((int)WebModifiers::kShift == EVENTFLAG_SHIFT_DOWN && (int)WebModifiers::kCtrl == EVENTFLAG_CONTROL_DOWN && (int)WebModifiers::kAlt == EVENTFLAG_ALT_DOWN, "The modifiers have to be those of CEF.");
	static_assert((int)WebModifiers::kLeftButton == EVENTFLAG_LEFT_MOUSE_BUTTON && (int)WebModifiers::kRightButton == EVENTFLAG_RIGHT_MOUSE_BUTTON, "The modifiers have to be those of CEF.");
	static_assert((int)WebModifiers::kAltGr == EVENTFLAG_ALTGR_DOWN && (int)WebModifiers::kRepeat == EVENTFLAG_IS_REPEAT, "The modifiers have to be those of CEF.");

	static const int kFrameRate = 60;
	static const cef_color_t kWhite = 0xFFFFFFFF;
	static const char kScriptPrefix[] = "javascript:";

	struct ErrorText
	{
		int code;
		const char* message;
	};

	// The messages of Windows for these codes
	static const ErrorText kErrorTexts[] = {
		{ WebError::kInvalidURL, "The URL is invalid." },
		{ WebError::kNoSession, "No Internet session has been established." },
		{ WebError::kCannotConnect, "Unable to connect to the target server." },
		{ WebError::kResourceNotFound, "The system cannot locate the resource specified." },
		{ WebError::kObjectNotFound, "The system cannot locate the object specified." },
		{ WebError::kDataNotAvailable, "No data is available for the requested resource." },
		{ WebError::kDownloadFailure, "The download of the specified resource has failed." },
		{ WebError::kConnectionTimeout, "The operation was timed out." },
		{ WebError::kUnknownProtocol, "The specified protocol is unknown." },
		{ WebError::kSecurityProblem, "A security problem occurred." },
		{ WebError::kRedirectFailed, "A redirection problem occurred." },
		{ WebError::kInvalidCertificate, "Security certificate required to access this resource is invalid." },
	};

	static int GetWindowsError(cef_errorcode_t error)
	{
		switch (error)
		{
		case ERR_INVALID_URL:
		case ERR_FILE_PATH_TOO_LONG:
			return WebError::kInvalidURL;

		case ERR_INTERNET_DISCONNECTED:
			return WebError::kNoSession;

		case ERR_NAME_NOT_RESOLVED:
		case ERR_NAME_RESOLUTION_FAILED:
		case ERR_CONNECTION_REFUSED:
		case ERR_CONNECTION_FAILED:
		case ERR_ADDRESS_INVALID:
		case ERR_ADDRESS_UNREACHABLE:
		case ERR_PROXY_CONNECTION_FAILED:
		case ERR_UNSAFE_PORT:
			return WebError::kResourceNotFound;

		case ERR_FILE_NOT_FOUND:
			return WebError::kObjectNotFound;

		case ERR_EMPTY_RESPONSE:
			return WebError::kDataNotAvailable;

		case ERR_TIMED_OUT:
		case ERR_CONNECTION_TIMED_OUT:
			return WebError::kConnectionTimeout;

		case ERR_DISALLOWED_URL_SCHEME:
		case ERR_UNKNOWN_URL_SCHEME:
			return WebError::kUnknownProtocol;

		case ERR_TOO_MANY_REDIRECTS:
		case ERR_INVALID_REDIRECT:
		case ERR_UNSAFE_REDIRECT:
			return WebError::kRedirectFailed;

		case ERR_ACCESS_DENIED:
		case ERR_BLOCKED_BY_CLIENT:
		case ERR_BLOCKED_BY_CSP:
		case ERR_BLOCKED_BY_RESPONSE:
		case ERR_SSL_PROTOCOL_ERROR:
		case ERR_SSL_VERSION_OR_CIPHER_MISMATCH:
			return WebError::kSecurityProblem;

		default:
			return error <= ERR_CERT_COMMON_NAME_INVALID && error > ERR_CERT_END ? WebError::kInvalidCertificate : WebError::kDownloadFailure;
		}
	}

	static string GetErrorMessage(int code)
	{
		for (const ErrorText& text : kErrorTexts)
		{
			if (text.code == code)
			{
				return text.message;
			}
		}

		return "Received unknown web view error code: " + to_string(code);
	}

	static string GetScheme(const string& url)
	{
		string scheme = url.substr(0, url.find(':'));
		transform(scheme.begin(), scheme.end(), scheme.begin(), [](unsigned char c) { return tolower(c); });
		return scheme;
	}

	static bool IsWebScheme(const string& scheme)
	{
		for (const char* known : { "http", "https", "file", "data", "blob", "about", "javascript" })
		{
			if (scheme == known)
			{
				return true;
			}
		}

		return false;
	}

	static string WithoutFragment(const string& url)
	{
		return url.substr(0, url.find('#'));
	}

	static SDL_SystemCursor GetSystemCursor(cef_cursor_type_t type)
	{
		switch (type)
		{
		case CT_IBEAM:
		case CT_VERTICALTEXT:
			return SDL_SYSTEM_CURSOR_IBEAM;

		case CT_WAIT:
			return SDL_SYSTEM_CURSOR_WAIT;

		case CT_PROGRESS:
			return SDL_SYSTEM_CURSOR_WAITARROW;

		case CT_CROSS:
		case CT_CELL:
			return SDL_SYSTEM_CURSOR_CROSSHAIR;

		case CT_HAND:
		case CT_GRAB:
		case CT_GRABBING:
			return SDL_SYSTEM_CURSOR_HAND;

		case CT_NORTHWESTRESIZE:
		case CT_SOUTHEASTRESIZE:
		case CT_NORTHWESTSOUTHEASTRESIZE:
			return SDL_SYSTEM_CURSOR_SIZENWSE;

		case CT_NORTHEASTRESIZE:
		case CT_SOUTHWESTRESIZE:
		case CT_NORTHEASTSOUTHWESTRESIZE:
			return SDL_SYSTEM_CURSOR_SIZENESW;

		case CT_EASTRESIZE:
		case CT_WESTRESIZE:
		case CT_EASTWESTRESIZE:
		case CT_COLUMNRESIZE:
			return SDL_SYSTEM_CURSOR_SIZEWE;

		case CT_NORTHRESIZE:
		case CT_SOUTHRESIZE:
		case CT_NORTHSOUTHRESIZE:
		case CT_ROWRESIZE:
			return SDL_SYSTEM_CURSOR_SIZENS;

		case CT_MOVE:
		case CT_MIDDLEPANNING:
			return SDL_SYSTEM_CURSOR_SIZEALL;

		case CT_NODROP:
		case CT_NOTALLOWED:
			return SDL_SYSTEM_CURSOR_NO;

		default:
			return SDL_SYSTEM_CURSOR_ARROW;
		}
	}

	WebViewPage::WebViewPage(WebViewApp& app, int id)
		: fApp(app)
		, fId(id)
		, fIsClosed(false)
		, fIsVisible(true)
		, fIsSuspended(false)
		, fHasFocus(false)
		, fIsNavigating(false)
		, fLastDialogId(0)
	{
	}

	void WebViewPage::Open(WebMessage& message, bool isSuspended)
	{
		const string url = message.ReadString();
		ReadBounds(message);
		fIsVisible = message.ReadBool();
		fIsSuspended = isSuspended;
		OpenBrowser(url);
	}

	void WebViewPage::OpenBrowser(const string& url)
	{
		CefWindowInfo windowInfo;
		windowInfo.SetAsWindowless(kNullWindowHandle);
		windowInfo.runtime_style = CEF_RUNTIME_STYLE_ALLOY;

		CefBrowserSettings settings;
		settings.windowless_frame_rate = kFrameRate;
		settings.background_color = kWhite;

		// The URL of the first page becomes the first entry of the history, so a blank page before it would be one to go back to.
		fBrowser = CefBrowserHost::CreateBrowserSync(windowInfo, this, url, settings, nullptr, nullptr);

		if (!fBrowser)
		{
			SendFailure(url, WebError::kInvalidURL, GetErrorMessage(WebError::kInvalidURL));
			return;
		}

		fApp.OnBrowserOpened();
		UpdateVisibility();

		if (fIsSuspended)
		{
			SetFrozen(true);
		}

		if (fHasFocus)
		{
			fBrowser->GetHost()->SetFocus(true);
		}
	}

	void WebViewPage::CancelDialogs()
	{
		// An answer may lead back into this object.
		map<int, CefRefPtr<CefJSDialogCallback>> dialogs;
		map<int, CefRefPtr<CefFileDialogCallback>> fileDialogs;
		map<int, CefRefPtr<CefRunContextMenuCallback>> menus;
		dialogs.swap(fDialogs);
		fileDialogs.swap(fFileDialogs);
		menus.swap(fMenus);

		for (const auto& entry : dialogs)
		{
			entry.second->Continue(false, "");
		}

		for (const auto& entry : fileDialogs)
		{
			entry.second->Cancel();
		}

		for (const auto& entry : menus)
		{
			entry.second->Cancel();
		}
	}

	void WebViewPage::Close()
	{
		if (!fIsClosed)
		{
			fIsClosed = true;

			// CEF damages its memory when a page closes before its dialogs have an answer.
			CancelDialogs();

			if (fBrowser)
			{
				fBrowser->GetHost()->CloseBrowser(true);
			}
		}
	}

	void WebViewPage::Send(const WebMessage& message, int file)
	{
		if (!fIsClosed)
		{
			fApp.Send(message, file);
		}
	}

	void WebViewPage::SendHistory()
	{
		Send(MakeEvent(WebEvent::kHistory).Add(fBrowser->CanGoBack()).Add(fBrowser->CanGoForward()));
	}

	void WebViewPage::SendFailure(const string& url, int code, const string& message)
	{
		Send(MakeEvent(WebEvent::kNavigationFailed).Add(url).Add(code).Add(message));
	}

	void WebViewPage::ReadBounds(WebMessage& message)
	{
		fBounds.x = message.ReadInt();
		fBounds.y = message.ReadInt();
		fBounds.width = max(message.ReadInt(), 1);
		fBounds.height = max(message.ReadInt(), 1);
		fWindowSize.width = max(message.ReadInt(), 1);
		fWindowSize.height = max(message.ReadInt(), 1);
	}

	void WebViewPage::HandleMessage(WebMessage& message)
	{
		if (!fBrowser)
		{
			// The page has closed its window. The next one opens with the state that the app has set until then.
			switch (message.GetCommand())
			{
			case WebCommand::kNavigate:
				OpenBrowser(message.ReadString());
				break;

			case WebCommand::kSetBounds:
				ReadBounds(message);
				break;

			case WebCommand::kSetVisible:
				fIsVisible = message.ReadBool();
				break;

			case WebCommand::kSetFocus:
				fHasFocus = message.ReadBool();
				break;

			default:
				break;
			}
			return;
		}

		CefRefPtr<CefBrowserHost> host = fBrowser->GetHost();

		switch (message.GetCommand())
		{
		case WebCommand::kNavigate:
			Navigate(message.ReadString());
			break;

		case WebCommand::kStop:
			fRequestedURL.clear();
			fBrowser->StopLoad();
			break;

		case WebCommand::kReload:
			fBrowser->Reload();
			break;

		case WebCommand::kGoBack:
			fBrowser->GoBack();
			break;

		case WebCommand::kGoForward:
			fBrowser->GoForward();
			break;

		case WebCommand::kSetBounds:
			ReadBounds(message);
			host->NotifyScreenInfoChanged();
			host->WasResized();
			break;

		case WebCommand::kSetVisible:
			fIsVisible = message.ReadBool();
			UpdateVisibility();
			break;

		case WebCommand::kSetFocus:
			fHasFocus = message.ReadBool();
			host->SetFocus(fHasFocus);
			break;

		case WebCommand::kMouseMove:
		case WebCommand::kMouseButton:
		case WebCommand::kMouseWheel:
			HandleMouse(message);
			break;

		case WebCommand::kKey:
			HandleKey(message);
			break;

		case WebCommand::kEnterText:
			host->ImeCommitText(message.ReadString(), CefRange::InvalidRange(), 0);
			break;

		case WebCommand::kSetComposition:
		{
			const CefString text = message.ReadString();

			if (text.empty())
			{
				host->ImeCancelComposition();
				break;
			}

			const uint32_t length = (uint32_t)text.length();
			CefCompositionUnderline underline;
			underline.range = CefRange(0, length);
			underline.color = 0xFF000000;
			host->ImeSetComposition(text, { underline }, CefRange::InvalidRange(), CefRange(length, length));
			break;
		}

		case WebCommand::kCloseDropDown:
			// A drop-down list closes when its page loses the focus.
			host->SetFocus(false);
			host->SetFocus(true);
			break;

		case WebCommand::kPictureRead:
		{
			const int picture = message.ReadInt();

			if (picture >= 0 && picture < (int)WebPicture::kCount)
			{
				fPictures[picture].OnRead();
				SendPicture((WebPicture)picture);
			}
			break;
		}

		case WebCommand::kDialogResult:
		{
			auto it = fDialogs.find(message.ReadInt());

			if (it != fDialogs.end())
			{
				CefRefPtr<CefJSDialogCallback> callback = it->second;
				fDialogs.erase(it);
				const bool isConfirmed = message.ReadBool();
				callback->Continue(isConfirmed, message.ReadString());
			}
			break;
		}

		case WebCommand::kFilesResult:
		{
			auto it = fFileDialogs.find(message.ReadInt());

			if (it != fFileDialogs.end())
			{
				CefRefPtr<CefFileDialogCallback> callback = it->second;
				fFileDialogs.erase(it);
				vector<CefString> paths;

				for (int i = message.ReadInt(); i > 0 && message.IsValid(); i--)
				{
					paths.push_back(message.ReadString());
				}

				if (paths.empty())
				{
					callback->Cancel();
				}
				else
				{
					callback->Continue(paths);
				}
			}
			break;
		}

		case WebCommand::kMenuResult:
		{
			auto it = fMenus.find(message.ReadInt());

			if (it != fMenus.end())
			{
				CefRefPtr<CefRunContextMenuCallback> callback = it->second;
				fMenus.erase(it);
				const int command = message.ReadInt();

				if (command < 0)
				{
					callback->Cancel();
				}
				else
				{
					callback->Continue(command, EVENTFLAG_NONE);
				}
			}
			break;
		}

		default:
			break;
		}
	}

	void WebViewPage::Navigate(const string& url)
	{
		if (strncasecmp(url.c_str(), kScriptPrefix, sizeof(kScriptPrefix) - 1) == 0)
		{
			const auto rules = (cef_uri_unescape_rule_t)(UU_SPACES | UU_PATH_SEPARATORS | UU_URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS);
			const CefString script = CefURIDecode(url.substr(sizeof(kScriptPrefix) - 1), true, rules);
			fBrowser->GetMainFrame()->ExecuteJavaScript(script, fURL, 0);
			return;
		}

		fRequestedURL = url;
		fBrowser->GetMainFrame()->LoadURL(url);
	}

	void WebViewPage::UpdateVisibility()
	{
		fBrowser->GetHost()->WasHidden(!fIsVisible || fIsSuspended);
	}

	void WebViewPage::SetSuspended(bool isSuspended)
	{
		if (isSuspended == fIsSuspended)
		{
			return;
		}

		fIsSuspended = isSuspended;

		if (!fBrowser)
		{
			return;
		}

		if (isSuspended)
		{
			UpdateVisibility();
			SetFrozen(true);
		}
		else
		{
			SetFrozen(false);
			UpdateVisibility();
		}
	}

	void WebViewPage::SetFrozen(bool isFrozen)
	{
		// A hidden page still plays sound and runs its timers. A frozen one does neither.
		CefRefPtr<CefDictionaryValue> parameters = CefDictionaryValue::Create();
		parameters->SetString("state", isFrozen ? "frozen" : "active");
		fBrowser->GetHost()->ExecuteDevToolsMethod(0, "Page.setWebLifecycleState", parameters);
	}

	void WebViewPage::HandleMouse(WebMessage& message)
	{
		CefRefPtr<CefBrowserHost> host = fBrowser->GetHost();
		CefMouseEvent event;
		event.x = message.ReadInt();
		event.y = message.ReadInt();
		event.modifiers = message.ReadInt();

		if (message.GetCommand() == WebCommand::kMouseMove)
		{
			host->SendMouseMoveEvent(event, message.ReadBool());
		}
		else if (message.GetCommand() == WebCommand::kMouseWheel)
		{
			const int deltaX = message.ReadInt();
			const int deltaY = message.ReadInt();
			host->SendMouseWheelEvent(event, deltaX, deltaY);
		}
		else
		{
			const WebMouseButton button = (WebMouseButton)message.ReadInt();
			const bool isReleased = message.ReadBool();
			const int numClicks = message.ReadInt();
			const CefBrowserHost::MouseButtonType type = button == WebMouseButton::kLeft ? MBT_LEFT : (button == WebMouseButton::kMiddle ? MBT_MIDDLE : MBT_RIGHT);
			host->SendMouseClickEvent(event, type, isReleased, numClicks);
		}
	}

	void WebViewPage::HandleKey(WebMessage& message)
	{
		CefKeyEvent event;
		const WebKeyEvent type = (WebKeyEvent)message.ReadInt();
		event.type = type == WebKeyEvent::kDown ? KEYEVENT_RAWKEYDOWN : (type == WebKeyEvent::kUp ? KEYEVENT_KEYUP : KEYEVENT_CHAR);
		event.windows_key_code = message.ReadInt();
		event.native_key_code = message.ReadInt();
		event.modifiers = message.ReadInt();
		event.character = (char16_t)message.ReadInt();
		event.unmodified_character = event.character;
		fBrowser->GetHost()->SendKeyEvent(event);
	}

	//
	// CefContextMenuHandler
	//

	void WebViewPage::OnBeforeContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model)
	{
		// These need a window of their own.
		model->Remove(MENU_ID_PRINT);
		model->Remove(MENU_ID_VIEW_SOURCE);

		while (model->GetCount() > 0 && model->GetTypeAt(model->GetCount() - 1) == MENUITEMTYPE_SEPARATOR)
		{
			model->RemoveAt(model->GetCount() - 1);
		}
	}

	bool WebViewPage::RunContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model, CefRefPtr<CefRunContextMenuCallback> callback)
	{
		if (model->GetCount() == 0)
		{
			callback->Cancel();
			return true;
		}

		const int id = ++fLastDialogId;
		fMenus[id] = callback;

		WebMessage message = MakeEvent(WebEvent::kMenu);
		message.Add(id).Add((int)model->GetCount());

		for (size_t i = 0; i < model->GetCount(); i++)
		{
			string label = model->GetTypeAt(i) == MENUITEMTYPE_SEPARATOR ? "" : model->GetLabelAt(i).ToString();
			label.erase(remove(label.begin(), label.end(), '&'), label.end());
			message.Add(model->GetCommandIdAt(i)).Add(label).Add(model->IsEnabledAt(i));
		}

		Send(message);
		return true;
	}

	//
	// CefDialogHandler
	//

	bool WebViewPage::OnFileDialog(CefRefPtr<CefBrowser> browser, FileDialogMode mode, const CefString& title, const CefString& defaultPath, const vector<CefString>& filters, const vector<CefString>& extensions, const vector<CefString>& descriptions, CefRefPtr<CefFileDialogCallback> callback)
	{
		if (mode == FILE_DIALOG_SAVE)
		{
			callback->Cancel();
			return true;
		}

		const int id = ++fLastDialogId;
		fFileDialogs[id] = callback;

		// Each entry holds the extensions of one filter, such as ".png;.jpg".
		string allExtensions;

		for (const CefString& entry : extensions)
		{
			if (!entry.empty())
			{
				allExtensions += (allExtensions.empty() ? "" : ";") + entry.ToString();
			}
		}

		Send(MakeEvent(WebEvent::kFileDialog).Add(id).Add(mode == FILE_DIALOG_OPEN_MULTIPLE).Add(mode == FILE_DIALOG_OPEN_FOLDER).Add(allExtensions));
		return true;
	}

	//
	// CefDisplayHandler
	//

	void WebViewPage::OnAddressChange(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& url)
	{
		const string address = url;

		// A link to another place of the same page loads nothing, but Internet Explorer reports it like a page.
		if (frame->IsMain() && !fIsNavigating && address != fURL && WithoutFragment(address) == WithoutFragment(fURL))
		{
			fURL = address;
			Send(MakeEvent(WebEvent::kNavigating).Add(fURL));
			SendHistory();
			Send(MakeEvent(WebEvent::kNavigated).Add(fURL));
		}
	}

	bool WebViewPage::OnCursorChange(CefRefPtr<CefBrowser> browser, CefCursorHandle cursor, cef_cursor_type_t type, const CefCursorInfo& customCursor)
	{
		Send(MakeEvent(WebEvent::kCursor).Add((int)GetSystemCursor(type)));
		return true;
	}

	//
	// CefDownloadHandler
	//

	bool WebViewPage::CanDownload(CefRefPtr<CefBrowser> browser, const CefString& url, const CefString& method)
	{
		fRequestedURL.clear();
		fApp.Log("WARNING: Web views do not download files. '" + url.ToString() + "' was ignored.");
		return false;
	}

	//
	// CefFocusHandler
	//

	void WebViewPage::OnTakeFocus(CefRefPtr<CefBrowser> browser, bool isForwards)
	{
		Send(MakeEvent(WebEvent::kFocusLeft).Add(isForwards));
	}

	bool WebViewPage::OnSetFocus(CefRefPtr<CefBrowser> browser, FocusSource source)
	{
		// A page that loads does not take the keyboard away from the app.
		return source == FOCUS_SOURCE_NAVIGATION;
	}

	//
	// CefJSDialogHandler
	//

	void WebViewPage::ShowDialog(WebDialog type, const string& message, const string& defaultText, CefRefPtr<CefJSDialogCallback> callback)
	{
		const int id = ++fLastDialogId;
		fDialogs[id] = callback;
		Send(MakeEvent(WebEvent::kDialog).Add(id).Add((uint32_t)type).Add(message).Add(defaultText));
	}

	bool WebViewPage::OnJSDialog(CefRefPtr<CefBrowser> browser, const CefString& origin, JSDialogType type, const CefString& message, const CefString& defaultText, CefRefPtr<CefJSDialogCallback> callback, bool& isSuppressed)
	{
		const WebDialog dialog = type == JSDIALOGTYPE_ALERT ? WebDialog::kAlert : (type == JSDIALOGTYPE_CONFIRM ? WebDialog::kConfirm : WebDialog::kPrompt);
		ShowDialog(dialog, message, defaultText, callback);
		return true;
	}

	bool WebViewPage::OnBeforeUnloadDialog(CefRefPtr<CefBrowser> browser, const CefString& message, bool isReload, CefRefPtr<CefJSDialogCallback> callback)
	{
		ShowDialog(WebDialog::kLeavePage, message, "", callback);
		return true;
	}

	void WebViewPage::OnResetDialogState(CefRefPtr<CefBrowser> browser)
	{
		if (!fDialogs.empty())
		{
			fDialogs.clear();
			Send(MakeEvent(WebEvent::kDialogsClosed));
		}
	}

	//
	// CefLifeSpanHandler
	//

	bool WebViewPage::OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int popupId, const CefString& url, const CefString& frameName, cef_window_open_disposition_t disposition, bool isUserGesture, const CefPopupFeatures& features, CefWindowInfo& windowInfo, CefRefPtr<CefClient>& client, CefBrowserSettings& settings, CefRefPtr<CefDictionaryValue>& extraInfo, bool* hasNoJavaScriptAccess)
	{
		fApp.Log("WARNING: Web views do not open new windows. '" + url.ToString() + "' was ignored.");
		return true;
	}

	void WebViewPage::OnBeforeClose(CefRefPtr<CefBrowser> browser)
	{
		fBrowser = nullptr;
		fApp.OnBrowserClosed();

		if (fIsClosed)
		{
			return;
		}

		// The page has called window.close().
		CancelDialogs();
		fIsNavigating = false;
		Send(MakeEvent(WebEvent::kHistory).Add(false).Add(false));
		Send(MakeEvent(WebEvent::kClosed));

		// The page that the app asked for was lost with the window.
		if (!fRequestedURL.empty())
		{
			string url;
			url.swap(fRequestedURL);
			OpenBrowser(url);
		}
	}

	//
	// CefLoadHandler
	//

	void WebViewPage::OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool isLoading, bool canGoBack, bool canGoForward)
	{
		Send(MakeEvent(WebEvent::kHistory).Add(canGoBack).Add(canGoForward));

		if (!isLoading)
		{
			fIsNavigating = false;
		}
	}

	void WebViewPage::OnLoadStart(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, TransitionType transition)
	{
		if (!frame->IsMain())
		{
			return;
		}

		fURL = frame->GetURL();
		fRequestedURL.clear();

		// Internet Explorer sends no events for a page that is only loaded again.
		if (fIsNavigating && fBrowser)
		{
			fIsNavigating = false;
			SendHistory();
			Send(MakeEvent(WebEvent::kNavigated).Add(fURL));
		}
	}

	void WebViewPage::OnLoadError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode error, const CefString& errorText, const CefString& url)
	{
		// Another page was requested, or this one was stopped or is a download.
		if (error == ERR_ABORTED)
		{
			return;
		}

		if (frame->IsMain())
		{
			fIsNavigating = false;
			fRequestedURL.clear();
		}

		// Like on Windows, the pages inside of a page report their errors as well.
		const int code = GetWindowsError(error);
		SendFailure(url, code, GetErrorMessage(code));
	}

	//
	// CefPermissionHandler
	//

	bool WebViewPage::OnRequestMediaAccessPermission(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& origin, uint32_t permissions, CefRefPtr<CefMediaAccessCallback> callback)
	{
		callback->Cancel();
		return true;
	}

	bool WebViewPage::OnShowPermissionPrompt(CefRefPtr<CefBrowser> browser, uint64_t promptId, const CefString& origin, uint32_t permissions, CefRefPtr<CefPermissionPromptCallback> callback)
	{
		callback->Continue(CEF_PERMISSION_RESULT_DENY);
		return true;
	}

	//
	// CefRenderHandler
	//

	bool WebViewPage::GetRootScreenRect(CefRefPtr<CefBrowser> browser, CefRect& rect)
	{
		rect = CefRect(0, 0, fWindowSize.width, fWindowSize.height);
		return true;
	}

	void WebViewPage::GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect)
	{
		rect = fBounds;
	}

	bool WebViewPage::GetScreenPoint(CefRefPtr<CefBrowser> browser, int viewX, int viewY, int& screenX, int& screenY)
	{
		screenX = fBounds.x + viewX;
		screenY = fBounds.y + viewY;
		return true;
	}

	bool WebViewPage::GetScreenInfo(CefRefPtr<CefBrowser> browser, CefScreenInfo& info)
	{
		// The window is the screen of the page, so that drop-down lists stay within it.
		const CefRect window(0, 0, fWindowSize.width, fWindowSize.height);
		info.device_scale_factor = 1;
		info.depth = 24;
		info.depth_per_component = 8;
		info.is_monochrome = false;
		info.rect = window;
		info.available_rect = window;
		return true;
	}

	void WebViewPage::OnPopupShow(CefRefPtr<CefBrowser> browser, bool isOpen)
	{
		if (!isOpen)
		{
			Send(MakeEvent(WebEvent::kDropDown).Add(false).Add(0).Add(0).Add(0).Add(0));
		}
	}

	void WebViewPage::OnPopupSize(CefRefPtr<CefBrowser> browser, const CefRect& rect)
	{
		Send(MakeEvent(WebEvent::kDropDown).Add(true).Add(rect.x).Add(rect.y).Add(rect.width).Add(rect.height));
	}

	void WebViewPage::OnPaint(CefRefPtr<CefBrowser> browser, PaintElementType type, const RectList& changedParts, const void* pixels, int width, int height)
	{
		const WebPicture picture = type == PET_POPUP ? WebPicture::kDropDown : WebPicture::kPage;

		for (const CefRect& part : changedParts)
		{
			fPictures[(int)picture].Update(pixels, width, height, { part.x, part.y, part.x + part.width, part.y + part.height });
		}

		SendPicture(picture);
	}

	void WebViewPage::SendPicture(WebPicture picture)
	{
		WebViewPicture& source = fPictures[(int)picture];
		WebViewPicture::Area part;
		int file;

		if (source.Publish(part, file))
		{
			Send(MakeEvent(WebEvent::kPicture).Add((uint32_t)picture).Add(source.GetWidth()).Add(source.GetHeight())
				.Add(part.left).Add(part.top).Add(part.right - part.left).Add(part.bottom - part.top).Add(file >= 0), file);
		}
	}

	//
	// CefRequestHandler
	//

	bool WebViewPage::OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool isUserGesture, bool isRedirect)
	{
		const string url = request->GetURL();
		const bool isKnown = IsWebScheme(GetScheme(url));

		// Like in Internet Explorer, a redirection is part of the same request, and loading a page again is none.
		const bool isReload = (request->GetTransitionType() & TT_SOURCE_MASK) == TT_RELOAD;

		if (frame->IsMain() && !isRedirect && !isReload)
		{
			fIsNavigating = isKnown;
			Send(MakeEvent(WebEvent::kNavigating).Add(url));
		}

		if (!isKnown)
		{
			// Projects use links such as "corona:close" as messages, so the page stays as it is.
			SendFailure(url, WebError::kUnknownProtocol, GetErrorMessage(WebError::kUnknownProtocol));
		}

		return !isKnown;
	}

	bool WebViewPage::OnOpenURLFromTab(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& url, cef_window_open_disposition_t disposition, bool isUserGesture)
	{
		fApp.Log("WARNING: Web views do not open new windows. '" + url.ToString() + "' was ignored.");
		return true;
	}

	CefRefPtr<CefResourceRequestHandler> WebViewPage::GetResourceRequestHandler(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool isNavigation, bool isDownload, const CefString& initiator, bool& isDefaultHandlingDisabled)
	{
		return isNavigation ? this : nullptr;
	}

	bool WebViewPage::OnRenderProcessUnresponsive(CefRefPtr<CefBrowser> browser, CefRefPtr<CefUnresponsiveProcessCallback> callback)
	{
		// The end of the process tells the app that the page does not work.
		callback->Terminate();
		return true;
	}

	void WebViewPage::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status, int errorCode, const CefString& errorText)
	{
		fIsNavigating = false;
		SendFailure(fURL, WebError::kDownloadFailure, "The page has ended unexpectedly.");
	}

	//
	// CefResourceRequestHandler
	//

	bool WebViewPage::OnResourceResponse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, CefRefPtr<CefResponse> response)
	{
		static const int kFirstErrorStatus = 400;

		// This runs in another thread, before the page of the server is shown.
		if (response->GetStatus() >= kFirstErrorStatus)
		{
			CefPostTask(TID_UI, base::BindOnce(&WebViewPage::OnErrorStatus, this, request->GetURL().ToString(), response->GetStatus()));
		}

		return false;
	}

	void WebViewPage::OnErrorStatus(const string& url, int status)
	{
		SendFailure(url, status, "Received HTTP Status Code: " + to_string(status));
	}
}; // namespace Rtt
