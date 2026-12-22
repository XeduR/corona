//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_WebViewPicture.h"
#include "include/cef_client.h"
#include "../Rtt_LinuxWebChannel.h"
#include <map>
#include <string>
#include <vector>

namespace Rtt
{
	class WebViewApp;

	/// One web view: a browser of CEF that draws into shared memory
	class WebViewPage : public CefClient,
		public CefContextMenuHandler,
		public CefDialogHandler,
		public CefDisplayHandler,
		public CefDownloadHandler,
		public CefFocusHandler,
		public CefJSDialogHandler,
		public CefLifeSpanHandler,
		public CefLoadHandler,
		public CefPermissionHandler,
		public CefRenderHandler,
		public CefRequestHandler,
		public CefResourceRequestHandler
	{
	public:
		WebViewPage(WebViewApp& app, int id);

		/// Makes the browser from the rest of a WebCommand::kOpen message.
		void Open(WebMessage& message, bool isSuspended);
		void Close();
		void HandleMessage(WebMessage& message);
		void SetSuspended(bool isSuspended);

		CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override { return this; }
		CefRefPtr<CefDialogHandler> GetDialogHandler() override { return this; }
		CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
		CefRefPtr<CefDownloadHandler> GetDownloadHandler() override { return this; }
		CefRefPtr<CefFocusHandler> GetFocusHandler() override { return this; }
		CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return this; }
		CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
		CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
		CefRefPtr<CefPermissionHandler> GetPermissionHandler() override { return this; }
		CefRefPtr<CefRenderHandler> GetRenderHandler() override { return this; }
		CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }

		// CefContextMenuHandler
		void OnBeforeContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model) override;
		bool RunContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model, CefRefPtr<CefRunContextMenuCallback> callback) override;

		// CefDialogHandler
		bool OnFileDialog(CefRefPtr<CefBrowser> browser, FileDialogMode mode, const CefString& title, const CefString& defaultPath, const std::vector<CefString>& filters, const std::vector<CefString>& extensions, const std::vector<CefString>& descriptions, CefRefPtr<CefFileDialogCallback> callback) override;

		// CefDisplayHandler
		void OnAddressChange(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& url) override;
		bool OnConsoleMessage(CefRefPtr<CefBrowser> browser, cef_log_severity_t level, const CefString& message, const CefString& source, int line) override { return true; }
		bool OnCursorChange(CefRefPtr<CefBrowser> browser, CefCursorHandle cursor, cef_cursor_type_t type, const CefCursorInfo& customCursor) override;

		// CefDownloadHandler
		bool CanDownload(CefRefPtr<CefBrowser> browser, const CefString& url, const CefString& method) override;

		// CefFocusHandler
		void OnTakeFocus(CefRefPtr<CefBrowser> browser, bool isForwards) override;
		bool OnSetFocus(CefRefPtr<CefBrowser> browser, FocusSource source) override;

		// CefJSDialogHandler
		bool OnJSDialog(CefRefPtr<CefBrowser> browser, const CefString& origin, JSDialogType type, const CefString& message, const CefString& defaultText, CefRefPtr<CefJSDialogCallback> callback, bool& isSuppressed) override;
		bool OnBeforeUnloadDialog(CefRefPtr<CefBrowser> browser, const CefString& message, bool isReload, CefRefPtr<CefJSDialogCallback> callback) override;
		void OnResetDialogState(CefRefPtr<CefBrowser> browser) override;

		// CefLifeSpanHandler
		bool OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int popupId, const CefString& url, const CefString& frameName, cef_window_open_disposition_t disposition, bool isUserGesture, const CefPopupFeatures& features, CefWindowInfo& windowInfo, CefRefPtr<CefClient>& client, CefBrowserSettings& settings, CefRefPtr<CefDictionaryValue>& extraInfo, bool* hasNoJavaScriptAccess) override;
		void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;

		// CefLoadHandler
		void OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool isLoading, bool canGoBack, bool canGoForward) override;
		void OnLoadStart(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, TransitionType transition) override;
		void OnLoadError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode error, const CefString& errorText, const CefString& url) override;

		// CefPermissionHandler
		bool OnRequestMediaAccessPermission(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& origin, uint32_t permissions, CefRefPtr<CefMediaAccessCallback> callback) override;
		bool OnShowPermissionPrompt(CefRefPtr<CefBrowser> browser, uint64_t promptId, const CefString& origin, uint32_t permissions, CefRefPtr<CefPermissionPromptCallback> callback) override;

		// CefRenderHandler
		bool GetRootScreenRect(CefRefPtr<CefBrowser> browser, CefRect& rect) override;
		void GetViewRect(CefRefPtr<CefBrowser> browser, CefRect& rect) override;
		bool GetScreenPoint(CefRefPtr<CefBrowser> browser, int viewX, int viewY, int& screenX, int& screenY) override;
		bool GetScreenInfo(CefRefPtr<CefBrowser> browser, CefScreenInfo& info) override;
		void OnPopupShow(CefRefPtr<CefBrowser> browser, bool isOpen) override;
		void OnPopupSize(CefRefPtr<CefBrowser> browser, const CefRect& rect) override;
		void OnPaint(CefRefPtr<CefBrowser> browser, PaintElementType type, const RectList& changedParts, const void* pixels, int width, int height) override;

		// CefRequestHandler
		bool OnBeforeBrowse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool isUserGesture, bool isRedirect) override;
		bool OnOpenURLFromTab(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& url, cef_window_open_disposition_t disposition, bool isUserGesture) override;
		CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool isNavigation, bool isDownload, const CefString& initiator, bool& isDefaultHandlingDisabled) override;
		bool OnRenderProcessUnresponsive(CefRefPtr<CefBrowser> browser, CefRefPtr<CefUnresponsiveProcessCallback> callback) override;
		void OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status, int errorCode, const CefString& errorText) override;

		// CefResourceRequestHandler
		bool OnResourceResponse(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, CefRefPtr<CefResponse> response) override;

	private:
		WebMessage MakeEvent(WebEvent type) const { return WebMessage(type).Add(fId); }
		void Send(const WebMessage& message, int file = -1);
		void SendPicture(WebPicture picture);
		void SendHistory();
		void SendFailure(const std::string& url, int code, const std::string& message);
		void OnErrorStatus(const std::string& url, int status);

		void OpenBrowser(const std::string& url);

		/// Answers everything the page waits for as if the user had canceled it.
		void CancelDialogs();

		void ReadBounds(WebMessage& message);
		void Navigate(const std::string& url);
		void UpdateVisibility();
		void SetFrozen(bool isFrozen);
		void HandleMouse(WebMessage& message);
		void HandleKey(WebMessage& message);
		void ShowDialog(WebDialog type, const std::string& message, const std::string& defaultText, CefRefPtr<CefJSDialogCallback> callback);

		WebViewApp& fApp;
		const int fId;
		CefRefPtr<CefBrowser> fBrowser;
		bool fIsClosed;

		CefRect fBounds;
		CefSize fWindowSize;
		bool fIsVisible;
		bool fIsSuspended;
		bool fHasFocus;

		WebViewPicture fPictures[(int)WebPicture::kCount];

		std::string fURL;

		/// The URL the app has asked for, until its page begins
		std::string fRequestedURL;

		/// From the "navigating" event of a page to its "navigated" event
		bool fIsNavigating;

		int fLastDialogId;
		std::map<int, CefRefPtr<CefJSDialogCallback>> fDialogs;
		std::map<int, CefRefPtr<CefFileDialogCallback>> fFileDialogs;
		std::map<int, CefRefPtr<CefRunContextMenuCallback>> fMenus;

		IMPLEMENT_REFCOUNTING(WebViewPage);
		DISALLOW_COPY_AND_ASSIGN(WebViewPage);
	};
}; // namespace Rtt
