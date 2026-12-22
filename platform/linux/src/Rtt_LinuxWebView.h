//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxWebBrowser.h"

namespace Rtt
{
	class LinuxWebView : public LinuxWebBrowser
	{
	public:
		typedef LinuxWebView Self;
		typedef LinuxWebBrowser Super;

		LinuxWebView(LinuxWebProcess& process, const Rect& bounds);

		virtual const LuaProxyVTable& ProxyVTable() const override;
		virtual int ValueForKey(lua_State* L, const char key[]) const override;
		virtual bool SetValueForKey(lua_State* L, const char key[], int valueIndex) override;

	protected:
		virtual void OnNavigating(const std::string& url) override;
		virtual void OnNavigated(const std::string& url) override;
		virtual void OnNavigationFailed(const std::string& url, const std::string& message, int code) override;

	private:
		static LinuxWebView* ToWebView(lua_State* L);
		static int OnLoad(lua_State* L);
		static int OnRequest(lua_State* L);
		static int OnStop(lua_State* L);
		static int OnBack(lua_State* L);
		static int OnForward(lua_State* L);
		static int OnReload(lua_State* L);
		static int OnResize(lua_State* L);
		static int OnDeleteCookies(lua_State* L);
	};
}; // namespace Rtt
