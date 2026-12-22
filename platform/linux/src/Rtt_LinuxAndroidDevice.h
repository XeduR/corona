//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <string>

namespace Rtt
{
	class LinuxAndroidDevice
	{
	public:
		// Tells whether the next build for Android downloads packages of the Android SDK.
		static bool IsSdkIncomplete();

		// Installs an app on the connected device with adb, and starts it. The message says how that went.
		// Runs on a LinuxBuildThread, which can stop it.
		static bool RunApp(const std::string& apkPath, const std::string& package, std::string& message);
	};
}
