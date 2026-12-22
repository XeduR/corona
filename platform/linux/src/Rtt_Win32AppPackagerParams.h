//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Solar2D game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@Solar2D.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_PlatformAppPackager.h"

namespace Rtt
{
	class Runtime;

	// The Linux counterpart of the class in platform/windows, for the shared packager factory.
	class Win32AppPackagerParams : public AppPackagerParams
	{
	public:
		struct CoreSettings
		{
			const char *AppName;
			const char *VersionString;
			const char *SourceDirectoryPath;
			const char *DestinationDirectoryPath;
		};

		Win32AppPackagerParams(const CoreSettings &settings)
			: AppPackagerParams(settings.AppName, settings.VersionString, "", "", settings.SourceDirectoryPath,
				settings.DestinationDirectoryPath, "", TargetDevice::kWin32Platform, "", TargetDevice::kUnknownVersion,
				0, nullptr, nullptr, nullptr, false)
		{
			SetIncludeBuildSettings(true);
		}

		// The app name is used when this is empty.
		const char *GetExeFileName() const { return fExeFileName.GetString(); }
		void SetExeFileName(const char *value) { fExeFileName.Set(value); }

		const char *GetCompanyName() const { return fCompanyName.GetString(); }
		void SetCompanyName(const char *value) { fCompanyName.Set(value); }

		const char *GetCopyrightString() const { return fCopyrightString.GetString(); }
		void SetCopyrightString(const char *value) { fCopyrightString.Set(value); }

		const char *GetAppDescription() const { return fAppDescription.GetString(); }
		void SetAppDescription(const char *value) { fAppDescription.Set(value); }

		// Only for the packager factory, which Windows shares. The plugins are downloaded without a runtime.
		void SetRuntime(Runtime *) {}

	private:
		String fExeFileName;
		String fCompanyName;
		String fCopyrightString;
		String fAppDescription;
	};
}
