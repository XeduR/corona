//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxWebPopup.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_LinuxWebBrowser.h"
#include "Rtt_LinuxWebProcess.h"
#include "CoronaLua.h"
#include "Rtt_LuaAux.h"
#include "Rtt_LuaLibSystem.h"
#include "Rtt_MKeyValueIterable.h"
#include "Rtt_Runtime.h"

using namespace std;

namespace Rtt
{
	/// The page of the popup, which is not a part of the project's scene
	class LinuxWebPopup::Page : public LinuxWebBrowser
	{
	public:
		Page(LinuxWebPopup& popup, LinuxWebProcess& process, const Rect& bounds)
			: LinuxWebBrowser(process, bounds)
			, fPopup(&popup)
		{
			UpdatePageBounds();
		}

		/// Hides the page and keeps its events from the popup until it is deleted.
		void Detach()
		{
			fPopup = NULL;
			app->RemoveDisplayObject(this);
		}

	protected:
		virtual void OnNavigating(const string& url) override
		{
			if (fPopup)
			{
				fPopup->OnNavigating(url);
			}
		}

		virtual void OnNavigated(const string& url) override
		{
		}

		virtual void OnNavigationFailed(const string& url, const string& message, int code) override
		{
			if (fPopup)
			{
				fPopup->OnNavigationFailed(url, message, code);
			}
		}

		virtual void UpdatePageBounds() override
		{
			if (fPopup)
			{
				fNativeBounds = ToNativeBounds(fPopup->GetPixelBounds());
			}
		}

	private:
		LinuxWebPopup* fPopup;
	};

	LinuxWebPopup::LinuxWebPopup(LinuxWebProcess& process)
		: fProcess(process)
		, fPage(NULL)
		, fBaseDirectory(MPlatform::kUnknownDir)
		, fIsInListener(false)
		, fIsCloseRequested(false)
	{
	}

	LinuxWebPopup::~LinuxWebPopup()
	{
		Close();
	}

	Rect LinuxWebPopup::GetPixelBounds()
	{
		const Display& display = app->GetRuntime()->GetDisplay();
		Rect bounds;

		// The scale changes with the size of the window.
		Preinitialize(display);
		GetScreenBounds(display, bounds);
		return bounds;
	}

	void LinuxWebPopup::Show(const MPlatform& platform, const char* url)
	{
		if (!fPage)
		{
			fPage = new Page(*this, fProcess, GetStageBounds());
		}

		fIsCloseRequested = false;
		string address = url;

		if (fBaseDirectory != MPlatform::kUnknownDir)
		{
			address = app->GetPlatform()->GetPagePath(url, fBaseDirectory);
		}
		else if (!fBaseURL.empty())
		{
			address = fBaseURL + (fBaseURL.back() == '/' ? "" : "/") + url;
		}

		fPage->NavigateTo(address);
	}

	bool LinuxWebPopup::Close()
	{
		if (!fPage)
		{
			return false;
		}

		if (fIsInListener)
		{
			const bool isOpen = !fIsCloseRequested;
			fIsCloseRequested = true;
			return isOpen;
		}

		SetCallback(NULL);

		if (app->GetNativeFocus() == fPage)
		{
			app->SetNativeFocus(NULL);
		}

		// An event of the page may have led here.
		fPage->Detach();
		fProcess.DeleteLater(fPage);
		fPage = NULL;
		fIsCloseRequested = false;
		return true;
	}

	void LinuxWebPopup::OnNavigating(const string& url)
	{
		fIsInListener = true;
		const bool isKeptOpen = ShouldLoadUrl(url.c_str());
		fIsInListener = false;

		if (!isKeptOpen || fIsCloseRequested)
		{
			Close();
		}
	}

	void LinuxWebPopup::OnNavigationFailed(const string& url, const string& message, int code)
	{
		fIsInListener = true;
		const bool isKeptOpen = DidFailLoadUrl(url.c_str(), message.c_str(), code);
		fIsInListener = false;

		if (!isKeptOpen || fIsCloseRequested)
		{
			Close();
		}
	}

	void LinuxWebPopup::Reset()
	{
	}

	void LinuxWebPopup::SetPostParams(const MKeyValueIterable& params)
	{
	}

	int LinuxWebPopup::ValueForKey(lua_State* L, const char key[]) const
	{
		if (!L || Rtt_StringIsEmpty(key))
		{
			return 0;
		}

		int result = 1;

		if (Rtt_StringCompare("baseUrl", key) == 0)
		{
			if (fBaseDirectory != MPlatform::kUnknownDir)
			{
				LuaLibSystem::PushDirectory(L, fBaseDirectory);
			}
			else if (!fBaseURL.empty())
			{
				lua_pushstring(L, fBaseURL.c_str());
			}
			else
			{
				lua_pushnil(L);
			}
		}
		else if (Rtt_StringCompare("hasBackground", key) == 0)
		{
			lua_pushboolean(L, 1);
		}
		else if (Rtt_StringCompare("autoCancel", key) == 0)
		{
			lua_pushboolean(L, 0);
		}
		else
		{
			result = 0;
		}

		return result;
	}

	bool LinuxWebPopup::SetValueForKey(lua_State* L, const char key[], int valueIndex)
	{
		if (!L || Rtt_StringIsEmpty(key) || !valueIndex)
		{
			return false;
		}

		bool result = true;

		if (Rtt_StringCompare("baseUrl", key) == 0)
		{
			if (lua_isstring(L, valueIndex))
			{
				fBaseURL = lua_tostring(L, valueIndex);
				fBaseDirectory = MPlatform::kUnknownDir;
			}
			else if (lua_islightuserdata(L, valueIndex))
			{
				fBaseDirectory = (MPlatform::Directory)EnumForUserdata(LuaLibSystem::Directories(), lua_touserdata(L, valueIndex), MPlatform::kNumDirs, MPlatform::kUnknownDir);
				fBaseURL.clear();
			}
		}
		else if (Rtt_StringCompare("hasBackground", key) == 0 || Rtt_StringCompare("autoCancel", key) == 0)
		{
			CoronaLuaWarning(L, "Native WebPopups on Linux do not support the \"%s\" option.", key);
		}
		else
		{
			result = false;
		}

		return result;
	}
}; // namespace Rtt
