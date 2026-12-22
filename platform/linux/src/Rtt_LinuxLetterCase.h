//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <filesystem>
#include <map>
#include <string>

namespace Rtt
{
	/// Finds the file that a project written on Windows or macOS means when only the case of some letters in its path is wrong.
	class LinuxLetterCase
	{
	public:
		/// Returns the path of the existing file, or an empty string when there is none.
		std::string FindFile(const std::string& path);

	private:
		struct Folder
		{
			std::filesystem::file_time_type changeTime;

			/// The names in the folder by their lower-case form
			std::map<std::string, std::string> names;
		};

		/// Reads a folder again only after it has changed, because a project can look for missing files all the time.
		const Folder& GetFolder(const std::filesystem::path& path);

		std::map<std::string, Folder> fFolders;
	};
}
