//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxLetterCase.h"
#include <fontconfig/fontconfig.h>

using namespace std;

namespace Rtt
{
	// Fontconfig knows the letters of all languages, whatever the locale is.
	static string GetLowerCase(const string& text)
	{
		FcChar8* lowerCase = FcStrDowncase((const FcChar8*)text.c_str());
		const string result(lowerCase ? (const char*)lowerCase : "");
		FcStrFree(lowerCase);
		return result;
	}

	const LinuxLetterCase::Folder& LinuxLetterCase::GetFolder(const filesystem::path& path)
	{
		error_code error;
		const filesystem::file_time_type changeTime = filesystem::last_write_time(path, error);
		const auto found = fFolders.find(path.string());

		if (found != fFolders.end() && found->second.changeTime == changeTime)
		{
			return found->second;
		}

		Folder& folder = fFolders[path.string()];
		folder.changeTime = changeTime;
		folder.names.clear();

		// A folder that cannot be read has no names, and the lookup of the file has failed already.
		for (filesystem::directory_iterator entry(path, error); !error && entry != filesystem::directory_iterator(); entry.increment(error))
		{
			const string name = entry->path().filename().string();
			folder.names[GetLowerCase(name)] = name;
		}

		return folder;
	}

	string LinuxLetterCase::FindFile(const string& path)
	{
		filesystem::path result;
		error_code error;

		for (const filesystem::path& part : filesystem::path(path))
		{
			if (filesystem::exists(result / part, error))
			{
				result /= part;
				continue;
			}

			const Folder& folder = GetFolder(result);
			const auto name = folder.names.find(GetLowerCase(part.string()));

			if (name == folder.names.end())
			{
				return "";
			}

			result /= name->second;
		}

		// The file can exist and be unreadable.
		return result == filesystem::path(path) ? "" : result.string();
	}
}
