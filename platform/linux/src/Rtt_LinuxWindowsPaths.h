//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Solar2D game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@Solar2D.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <filesystem>
#include <string>

// File names the way Windows treats them: in UTF-16 and without regard to case. All strings are UTF-8.
namespace Rtt
{
	// Equal for two names that Windows takes for the same file.
	std::u16string GetWindowsFileKey(const std::string &name);

	// Matches like PathMatchSpecW(): '*' also matches path separators, and ';' separates alternatives.
	bool MatchesWindowsPathSpec(const std::string &filePath, const std::string &spec);

	// False for a file or folder name that cannot be created on Windows.
	bool IsValidWindowsFileName(const std::string &name);

	// Returns the path of the entry with this name in any case, or an empty path.
	std::filesystem::path FindWindowsFile(const std::filesystem::path &directory, const std::string &name);

	// Moves everything in a folder into another one. Files with the same name in any case are replaced, folders are merged.
	bool MergeWindowsDirectory(const std::filesystem::path &source, const std::filesystem::path &destination, std::string &error);
}
