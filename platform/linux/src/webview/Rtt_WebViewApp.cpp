//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_WebViewApp.h"
#include "Rtt_WebViewPage.h"
#include "include/base/cef_callback.h"
#include "include/cef_cookie.h"
#include "include/cef_request_context.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include <chrono>
#include <stdlib.h>
#include <sys/statvfs.h>
#include <thread>
#include <unistd.h>

using namespace std;

namespace Rtt
{
	// Chromium keeps the pictures of its processes here, and containers often have only 64 MB of it.
	static const uint64_t kMinSharedMemorySize = 512 * 1024 * 1024;

	static const chrono::seconds kMaxQuitTime(3);

	// Services of Chrome that contact Google, and parts of the browser that an app has no window for
	static const char kDisabledFeatures[] =
		"AimEnabled,"
		"AimServerRequestOnStartupEnabled,"
		"AutofillServerCommunication,"
		"BackForwardCache,"
		"CertificateTransparencyComponentUpdater,"
		"DialMediaRouteProvider,"
		"GlobalMediaControls,"
		"HardwareMediaKeyHandling,"
		"InterestFeedContentSuggestions,"
		"MediaRouter,"
		"NetworkTimeServiceQuerying,"
		"OptimizationHints,"
		"OptimizationGuideManifestBroker,"
		"OptimizationGuideModelDownloading,"
		"Prerender2,"
		"SegmentationPlatform,"
		"Translate";

	static bool IsSharedMemorySmall()
	{
		struct statvfs info;
		return statvfs("/dev/shm", &info) != 0 || (uint64_t)info.f_blocks * info.f_frsize < kMinSharedMemorySize;
	}

	WebViewApp::WebViewApp(WebChannel& channel, bool hasSandbox)
		: fChannel(channel)
		, fHasSandbox(hasSandbox)
		, fIsSuspended(false)
		, fIsQuitting(false)
		, fNumBrowsers(0)
	{
	}

	WebViewApp::~WebViewApp()
	{
	}

	void WebViewApp::OnBeforeCommandLineProcessing(const CefString& processType, CefRefPtr<CefCommandLine> commandLine)
	{
		if (!processType.empty())
		{
			return;
		}

		// CEF disables features of its own here, and the last value counts.
		const string features = commandLine->GetSwitchValue("disable-features").ToString();
		commandLine->AppendSwitchWithValue("disable-features", features.empty() ? kDisabledFeatures : features + "," + kDisabledFeatures);

		commandLine->AppendSwitch("disable-background-networking");
		commandLine->AppendSwitch("disable-breakpad");
		commandLine->AppendSwitch("disable-client-side-phishing-detection");
		commandLine->AppendSwitch("disable-component-update");
		commandLine->AppendSwitch("disable-default-apps");
		commandLine->AppendSwitch("disable-domain-reliability");
		commandLine->AppendSwitch("disable-extensions");
		commandLine->AppendSwitch("disable-sync");
		commandLine->AppendSwitch("no-first-run");
		commandLine->AppendSwitch("no-pings");

		// Chrome requests some components even with updates switched off, so this gives it no server to ask.
		commandLine->AppendSwitchWithValue("component-updater", "url-source=http://127.0.0.1:9/");

		// The keyring of the desktop would ask the user for a password.
		commandLine->AppendSwitchWithValue("password-store", "basic");

		// Like Internet Explorer, whose pages play sound without a click
		commandLine->AppendSwitchWithValue("autoplay-policy", "no-user-gesture-required");

		// The pictures end up in the memory of the app, so the graphics card would only add a copy back.
		commandLine->AppendSwitch("disable-gpu-compositing");

		// WebGL on machines without a usable graphics driver
		commandLine->AppendSwitch("enable-unsafe-swiftshader");

		// Only the clipboard needs a display. An X11 server also has it for a program without a window of its own.
		const char* platform = getenv("DISPLAY") ? "x11" : (getenv("WAYLAND_DISPLAY") ? "wayland" : "headless");
		commandLine->AppendSwitchWithValue("ozone-platform", platform);

		if (IsSharedMemorySmall())
		{
			commandLine->AppendSwitch("disable-dev-shm-usage");
		}
	}

	void WebViewApp::SetPreferences()
	{
		struct Preference
		{
			const char* name;
			CefRefPtr<CefValue> value;
		};

		auto makeBool = [](bool value)
		{
			CefRefPtr<CefValue> result = CefValue::Create();
			result->SetBool(value);
			return result;
		};

		auto makeInt = [](int value)
		{
			CefRefPtr<CefValue> result = CefValue::Create();
			result->SetInt(value);
			return result;
		};

		auto makeString = [](const char* value)
		{
			CefRefPtr<CefValue> result = CefValue::Create();
			result->SetString(value);
			return result;
		};

		// Chrome downloads the dictionaries of this list even with the spell checker switched off.
		CefRefPtr<CefValue> noDictionaries = CefValue::Create();
		noDictionaries->SetList(CefListValue::Create());

		// Connections to the hosts of links that nobody has clicked
		static const int kNeverPredictNetworkActions = 2;

		const Preference preferences[] = {
			{ "net.network_prediction_options", makeInt(kNeverPredictNetworkActions) },
			{ "browser.enable_spellchecking", makeBool(false) },
			{ "spellcheck.dictionaries", noDictionaries },
			{ "safebrowsing.enabled", makeBool(false) },
			{ "search.suggest_enabled", makeBool(false) },
			{ "translate.enabled", makeBool(false) },
			{ "alternate_error_pages.enabled", makeBool(false) },
			{ "credentials_enable_service", makeBool(false) },
			{ "profile.password_manager_leak_detection", makeBool(false) },
			{ "autofill.profile_enabled", makeBool(false) },
			{ "autofill.credit_card_enabled", makeBool(false) },
			{ "signin.allowed", makeBool(false) },
			{ "dns_over_https.mode", makeString("off") },
		};

		CefRefPtr<CefPreferenceManager> managers[] = { CefRequestContext::GetGlobalContext(), CefPreferenceManager::GetGlobalPreferenceManager() };

		for (const Preference& preference : preferences)
		{
			bool isSet = false;
			CefString error;

			for (const CefRefPtr<CefPreferenceManager>& manager : managers)
			{
				if (manager->HasPreference(preference.name))
				{
					isSet = manager->SetPreference(preference.name, preference.value, error);
					break;
				}
			}

			if (!isSet)
			{
				Log(string("WARNING: The web view cannot set its preference ") + preference.name + ". " + error.ToString());
			}
		}
	}

	void WebViewApp::OnContextInitialized()
	{
		CEF_REQUIRE_UI_THREAD();
		SetPreferences();

		if (!fHasSandbox)
		{
			Log("WARNING: This system does not allow Chromium's sandbox, so web views run without it.");
		}

		thread([this] { ReadMessages(); }).detach();
	}

	void WebViewApp::ReadMessages()
	{
		WebMessage message;

		while (fChannel.Receive(message))
		{
			CefPostTask(TID_UI, base::BindOnce(&WebViewApp::HandleMessage, this, message));
		}

		CefPostTask(TID_UI, base::BindOnce(&WebViewApp::Quit, this));

		// A page that hangs does not keep the program alive without its app.
		this_thread::sleep_for(kMaxQuitTime);
		_exit(EXIT_FAILURE);
	}

	void WebViewApp::HandleMessage(WebMessage message)
	{
		CEF_REQUIRE_UI_THREAD();
		const WebCommand command = message.GetCommand();

		if (fIsQuitting)
		{
			return;
		}

		if (command == WebCommand::kSuspend)
		{
			fIsSuspended = message.ReadBool();

			for (const auto& entry : fPages)
			{
				entry.second->SetSuspended(fIsSuspended);
			}
			return;
		}

		if (command == WebCommand::kPing)
		{
			Send(WebMessage(WebEvent::kPong));
			return;
		}

		const int id = message.ReadInt();

		if (command == WebCommand::kDeleteCookies)
		{
			CefCookieManager::GetGlobalManager(nullptr)->DeleteCookies("", "", nullptr);
			return;
		}

		if (command == WebCommand::kOpen)
		{
			CefRefPtr<WebViewPage> page = new WebViewPage(*this, id);
			fPages[id] = page;

			page->Open(message, fIsSuspended);
			return;
		}

		auto it = fPages.find(id);

		if (it == fPages.end())
		{
			return;
		}

		CefRefPtr<WebViewPage> page = it->second;

		if (command == WebCommand::kClose)
		{
			fPages.erase(it);
			page->Close();
		}
		else
		{
			page->HandleMessage(message);
		}
	}

	void WebViewApp::OnBrowserClosed()
	{
		CEF_REQUIRE_UI_THREAD();
		fNumBrowsers--;

		if (fIsQuitting && fNumBrowsers == 0)
		{
			CefQuitMessageLoop();
		}
	}

	void WebViewApp::Quit()
	{
		CEF_REQUIRE_UI_THREAD();
		fIsQuitting = true;

		for (const auto& entry : fPages)
		{
			entry.second->Close();
		}

		fPages.clear();

		if (fNumBrowsers == 0)
		{
			CefQuitMessageLoop();
		}
	}

	void WebViewApp::Log(const string& text)
	{
		Send(WebMessage(WebEvent::kLog).Add(text));
	}
}; // namespace Rtt
