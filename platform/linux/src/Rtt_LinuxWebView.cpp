//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxWebView.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_Event.h"
#include "Rtt_Lua.h"
#include "Rtt_LuaContext.h"
#include "Rtt_LuaLibSystem.h"
#include "Rtt_LuaProxy.h"
#include "Rtt_LuaProxyVTable.h"
#include "CoronaLua.h"
#include <string.h>

using namespace std;

namespace Rtt
{
	LinuxWebView::LinuxWebView(LinuxWebProcess& process, const Rect& bounds)
		: Super(process, bounds)
	{
	}

	const LuaProxyVTable& LinuxWebView::ProxyVTable() const
	{
		return PlatformDisplayObject::GetWebViewObjectProxyVTable();
	}

	int LinuxWebView::ValueForKey(lua_State* L, const char key[]) const
	{
		Rtt_ASSERT(key);

		int result = 1;

		if (strcmp("request", key) == 0)
		{
			lua_pushcfunction(L, OnRequest);
		}
		else if (strcmp("stop", key) == 0)
		{
			lua_pushcfunction(L, OnStop);
		}
		else if (strcmp("back", key) == 0)
		{
			lua_pushcfunction(L, OnBack);
		}
		else if (strcmp("forward", key) == 0)
		{
			lua_pushcfunction(L, OnForward);
		}
		else if (strcmp("reload", key) == 0)
		{
			lua_pushcfunction(L, OnReload);
		}
		else if (strcmp("resize", key) == 0)
		{
			lua_pushcfunction(L, OnResize);
		}
		else if (strcmp("deleteCookies", key) == 0)
		{
			lua_pushcfunction(L, OnDeleteCookies);
		}
		else if (strcmp("bounces", key) == 0)
		{
			CoronaLuaWarning(L, "Native WebViews on Linux do not support the \"%s\" property.", key);
			result = 0;
		}
		else if (strcmp("canGoBack", key) == 0)
		{
			lua_pushboolean(L, CanNavigateBack());
		}
		else if (strcmp("canGoForward", key) == 0)
		{
			lua_pushboolean(L, CanNavigateForward());
		}
		else if (strcmp("load", key) == 0)
		{
			lua_pushcfunction(L, OnLoad);
		}
		else
		{
			result = Super::ValueForKey(L, key);
		}

		return result;
	}

	bool LinuxWebView::SetValueForKey(lua_State* L, const char key[], int valueIndex)
	{
		Rtt_ASSERT(key);

		if (strcmp("bounces", key) == 0)
		{
			CoronaLuaWarning(L, "Native WebViews on Linux do not support the \"%s\" property.", key);
			return true;
		}

		return Super::SetValueForKey(L, key, valueIndex);
	}

	void LinuxWebView::OnNavigating(const string& url)
	{
		DispatchEventWithTarget(UrlRequestEvent(url.c_str(), UrlRequestEvent::kOther));
	}

	void LinuxWebView::OnNavigated(const string& url)
	{
		// The listener may remove this object, and the text of the event with it.
		const string address = url;
		DispatchEventWithTarget(UrlRequestEvent(address.c_str(), UrlRequestEvent::kLoaded));
	}

	void LinuxWebView::OnNavigationFailed(const string& url, const string& message, int code)
	{
		DispatchEventWithTarget(UrlRequestEvent(url.c_str(), message.c_str(), code));
	}

	LinuxWebView* LinuxWebView::ToWebView(lua_State* L)
	{
		LinuxWebView* view = (LinuxWebView*)LuaProxy::GetProxyableObject(L, 1);
		return view && &view->ProxyVTable() == &PlatformDisplayObject::GetWebViewObjectProxyVTable() ? view : NULL;
	}

	int LinuxWebView::OnLoad(lua_State* L)
	{
		CoronaLuaWarning(L, "The native WebView:load() function is not supported on Linux.");
		return 0;
	}

	int LinuxWebView::OnRequest(lua_State* L)
	{
		LinuxWebView* view = ToWebView(L);

		if (!view)
		{
			return 0;
		}

		if (lua_type(L, 2) != LUA_TSTRING)
		{
			luaL_error(L, "Function WebView.request() was given an invalid URL argument. Was expecting a string.");
		}

		string url = lua_tostring(L, 2);

		// The optional base directory is a folder of the project, or the first part of the URL.
		if (lua_type(L, 3) == LUA_TSTRING)
		{
			string baseURL = lua_tostring(L, 3);

			if (!baseURL.empty())
			{
				if (baseURL.back() != '/')
				{
					baseURL += '/';
				}

				url = baseURL + url;
			}
		}
		else if (lua_islightuserdata(L, 3))
		{
			const MPlatform::Directory baseDirectory = (MPlatform::Directory)EnumForUserdata(LuaLibSystem::Directories(), lua_touserdata(L, 3), MPlatform::kNumDirs, MPlatform::kUnknownDir);

			if (baseDirectory != MPlatform::kUnknownDir)
			{
				url = app->GetPlatform()->GetPagePath(url.c_str(), baseDirectory);
			}
		}

		view->NavigateTo(url);
		return 0;
	}

	int LinuxWebView::OnStop(lua_State* L)
	{
		if (LinuxWebView* view = ToWebView(L))
		{
			view->StopLoading();
		}
		return 0;
	}

	int LinuxWebView::OnBack(lua_State* L)
	{
		if (LinuxWebView* view = ToWebView(L))
		{
			view->NavigateBack();
		}
		return 0;
	}

	int LinuxWebView::OnForward(lua_State* L)
	{
		if (LinuxWebView* view = ToWebView(L))
		{
			view->NavigateForward();
		}
		return 0;
	}

	int LinuxWebView::OnReload(lua_State* L)
	{
		if (LinuxWebView* view = ToWebView(L))
		{
			view->Reload();
		}
		return 0;
	}

	int LinuxWebView::OnResize(lua_State* L)
	{
		CoronaLuaWarning(L, "The native WebView:resize() function is not supported on Linux.");
		return 0;
	}

	int LinuxWebView::OnDeleteCookies(lua_State* L)
	{
		if (LinuxWebView* view = ToWebView(L))
		{
			view->DeleteCookies();
		}
		return 0;
	}
}; // namespace Rtt
