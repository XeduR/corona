//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "include/cef_app.h"
#include "../Rtt_LinuxWebChannel.h"
#include <map>
#include <string>

namespace Rtt
{
	class WebViewPage;

	/// The browser program: carries out what the app asks for on the message loop of CEF
	class WebViewApp : public CefApp, public CefBrowserProcessHandler
	{
	public:
		WebViewApp(WebChannel& channel, bool hasSandbox);
		~WebViewApp() override;

		CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }
		void OnBeforeCommandLineProcessing(const CefString& processType, CefRefPtr<CefCommandLine> commandLine) override;
		void OnContextInitialized() override;

		void Send(const WebMessage& message, int file = -1) { fChannel.Send(message, file); }

		/// Writes a line to the log of the app.
		void Log(const std::string& text);

		void OnBrowserOpened() { fNumBrowsers++; }
		void OnBrowserClosed();

	private:
		void SetPreferences();

		/// Reads the messages of the app in a thread of its own until the app is gone.
		void ReadMessages();
		void HandleMessage(WebMessage message);
		void Quit();

		WebChannel& fChannel;
		bool fHasSandbox;
		bool fIsSuspended;
		bool fIsQuitting;
		int fNumBrowsers;
		std::map<int, CefRefPtr<WebViewPage>> fPages;

		IMPLEMENT_REFCOUNTING(WebViewApp);
		DISALLOW_COPY_AND_ASSIGN(WebViewApp);
	};
}; // namespace Rtt
