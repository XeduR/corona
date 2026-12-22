//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef _Rtt_LinuxWebPopup_H__
#define _Rtt_LinuxWebPopup_H__

#include "Corona/CoronaLua.h"
#include "Rtt_PlatformWebPopup.h"
#include "Rtt_MPlatform.h"
#include <string>

namespace Rtt
{
	class LinuxWebProcess;

	class LinuxWebPopup : public PlatformWebPopup
	{
		Rtt_CLASS_NO_COPIES(LinuxWebPopup)

	public:
		typedef PlatformWebPopup Super;

		LinuxWebPopup(LinuxWebProcess& process);
		virtual ~LinuxWebPopup();

		virtual void Show(const MPlatform& platform, const char* url) override;
		virtual bool Close() override;
		virtual void Reset() override;
		virtual void SetPostParams(const MKeyValueIterable& params) override;
		virtual int ValueForKey(lua_State* L, const char key[]) const override;
		virtual bool SetValueForKey(lua_State* L, const char key[], int valueIndex) override;

	private:
		class Page;

		/// The bounds on the project's screen, in pixels of the window
		Rect GetPixelBounds();
		void OnNavigating(const std::string& url);
		void OnNavigationFailed(const std::string& url, const std::string& message, int code);

		LinuxWebProcess& fProcess;
		Page* fPage;

		/// The project's folder of the page. Set to "kUnknownDir" unless "baseUrl" is one.
		MPlatform::Directory fBaseDirectory;

		/// The first part of the URL, or an empty string
		std::string fBaseURL;

		/// While the listener runs, its resource is in use and the popup cannot be closed.
		bool fIsInListener;
		bool fIsCloseRequested;
	};
}; // namespace Rtt

#endif
