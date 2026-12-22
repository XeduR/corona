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

#include <filesystem>
#include <string>
#include <vector>

namespace Rtt
{
	class Win32AppPackagerParams;

	// Builds Windows apps on Linux with the steps of the class in platform/windows, and returns the same result codes.
	class Win32AppPackager : public PlatformAppPackager
	{
		Rtt_CLASS_NO_COPIES(Win32AppPackager)

	public:
		Win32AppPackager(const MPlatformServices &services);
		virtual ~Win32AppPackager();

		// The build works in a new folder inside the given one and removes only that folder.
		virtual int Build(AppPackagerParams *params, const char *tempDirectoryPath) override;

	protected:
		virtual void OnReadingBuildSettings(lua_State *L, int index) override;

	private:
		typedef std::filesystem::path Path;

		int BuildInDirectory(Win32AppPackagerParams &params, const Path &workDirectory);
		bool RemoveOldBuild(Win32AppPackagerParams &params, const Path &destination, const Path &workDirectory);
		int AssembleApp(Win32AppPackagerParams &params, const Path &workDirectory, const Path &objDirectory, const Path &binDirectory);
		bool ExtractPlugins(Win32AppPackagerParams &params, const Path &pluginsDirectory);
		int AddPlugins(Win32AppPackagerParams &params, const Path &pluginsDirectory, const Path &objDirectory, const Path &binDirectory);
		bool ExtractTemplate(Win32AppPackagerParams &params, const Path &templateDirectory);
		bool UpdateExeResources(Win32AppPackagerParams &params, const Path &exeFile, const std::string &exeFileName);
		bool CopyAssets(Win32AppPackagerParams &params, const Path &assetsDirectory);

		std::vector<std::string> fExcludeFilePatterns;
	};
}
