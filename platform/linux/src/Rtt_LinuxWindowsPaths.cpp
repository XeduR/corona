//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Solar2D game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@Solar2D.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"

#include "Rtt_LinuxWindowsPaths.h"

#include <map>
#include <set>
#include <system_error>

#include <locale.h>
#include <string.h>
#include <wctype.h>

namespace fs = std::filesystem;

namespace Rtt
{
	namespace
	{
		// The C locale, which the engine runs in, knows only the upper case of ASCII letters.
		wint_t ToUpper(uint32_t codePoint)
		{
			static const locale_t unicodeLocale = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);

			const wint_t upper = unicodeLocale ? towupper_l(codePoint, unicodeLocale) : towupper(codePoint);

			// Windows keeps the dotless i and the long s apart from I and S
			return (upper < 0x80 && codePoint >= 0x80) ? codePoint : upper;
		}

		// Bytes that are not UTF-8 become lone surrogates, which no valid name contains.
		uint32_t NextCodePoint(const std::string &text, size_t &position)
		{
			const uint8_t lead = (uint8_t)text[position++];
			const int trailCount = (lead >= 0xF0) ? 3 : (lead >= 0xE0) ? 2 : (lead >= 0xC2) ? 1 : 0;
			if (trailCount == 0 || position + trailCount > text.size())
			{
				return (lead < 0x80) ? lead : 0xDC00 + lead;
			}

			uint32_t codePoint = lead & (0x3F >> trailCount);
			for (int index = 0; index < trailCount; index++)
			{
				const uint8_t trail = (uint8_t)text[position + index];
				if ((trail & 0xC0) != 0x80)
				{
					return (lead < 0x80) ? lead : 0xDC00 + lead;
				}
				codePoint = (codePoint << 6) | (trail & 0x3F);
			}

			position += trailCount;
			return codePoint;
		}

		bool MatchesSingleSpec(const std::u16string &text, size_t textStart, const std::u16string &spec, size_t specStart, size_t specEnd)
		{
			size_t textPosition = textStart;
			size_t specPosition = specStart;
			size_t starPosition = std::u16string::npos;
			size_t starTextPosition = 0;

			while (textPosition < text.size())
			{
				if (specPosition < specEnd && spec[specPosition] == u'*')
				{
					starPosition = specPosition++;
					starTextPosition = textPosition;
				}
				else if (specPosition < specEnd && (spec[specPosition] == u'?' || spec[specPosition] == text[textPosition]))
				{
					specPosition++;
					textPosition++;
				}
				else if (starPosition != std::u16string::npos)
				{
					specPosition = starPosition + 1;
					textPosition = ++starTextPosition;
				}
				else
				{
					return false;
				}
			}

			while (specPosition < specEnd && spec[specPosition] == u'*')
			{
				specPosition++;
			}
			return specPosition == specEnd;
		}

		bool IsRealDirectory(const fs::path &path)
		{
			return fs::is_directory(fs::symlink_status(path));
		}

		// The folder is the one in both roots that the entries are moved between, and can differ in case between the two.
		void MergeDirectory(const fs::path &sourceRoot, const fs::path &sourceFolder, const fs::path &destinationRoot, const fs::path &destinationFolder)
		{
			std::map<std::u16string, fs::path> existingNames;
			for (const fs::directory_entry &entry : fs::directory_iterator(destinationRoot / destinationFolder))
			{
				const fs::path name = entry.path().filename();
				existingNames[GetWindowsFileKey(name.string())] = name;
			}

			// Which of two files replaces the other must not depend on the order of the file system
			std::set<fs::path> sourceNames;
			for (const fs::directory_entry &entry : fs::directory_iterator(sourceRoot / sourceFolder))
			{
				sourceNames.insert(entry.path().filename());
			}

			for (const fs::path &name : sourceNames)
			{
				const fs::path sourcePath = sourceRoot / sourceFolder / name;
				const bool isDirectory = IsRealDirectory(sourcePath);
				fs::path &existingName = existingNames[GetWindowsFileKey(name.string())];

				if (!existingName.empty())
				{
					const fs::path existingPath = destinationRoot / destinationFolder / existingName;
					if (isDirectory && IsRealDirectory(existingPath))
					{
						MergeDirectory(sourceRoot, sourceFolder / name, destinationRoot, destinationFolder / existingName);
						continue;
					}

					if (sourceFolder / name != destinationFolder / existingName)
					{
						Rtt_LogException("WARNING: '%s' replaces '%s', because file names on Windows ignore case.\n",
							(sourceFolder / name).c_str(), (destinationFolder / existingName).c_str());
					}
					fs::remove_all(existingPath);
				}

				existingName = name;
				const fs::path destinationPath = destinationRoot / destinationFolder / name;
				if (isDirectory)
				{
					// The names in this folder can differ only in case as well
					fs::create_directory(destinationPath, sourcePath);
					MergeDirectory(sourceRoot, sourceFolder / name, destinationRoot, destinationFolder / name);
				}
				else
				{
					fs::rename(sourcePath, destinationPath);
				}
			}
		}
	}

	std::u16string GetWindowsFileKey(const std::string &name)
	{
		std::u16string key;

		for (size_t position = 0; position < name.size();)
		{
			const uint32_t codePoint = NextCodePoint(name, position);
			if (codePoint < 0x10000)
			{
				key.push_back((char16_t)ToUpper(codePoint));
				continue;
			}

			// Windows has no upper case for characters outside the Basic Multilingual Plane
			key.push_back((char16_t)(0xD800 + ((codePoint - 0x10000) >> 10)));
			key.push_back((char16_t)(0xDC00 + ((codePoint - 0x10000) & 0x3FF)));
		}

		return key;
	}

	bool MatchesWindowsPathSpec(const std::string &filePath, const std::string &spec)
	{
		if (spec == "*.*")
		{
			return true;
		}

		const std::u16string text = GetWindowsFileKey(filePath);
		const std::u16string specs = GetWindowsFileKey(spec);

		for (size_t start = 0; start < specs.size();)
		{
			while (start < specs.size() && specs[start] == u' ')
			{
				start++;
			}

			size_t end = specs.find(u';', start);
			if (end == std::u16string::npos)
			{
				end = specs.size();
			}

			if (MatchesSingleSpec(text, 0, specs, start, end))
			{
				return true;
			}
			start = end + 1;
		}

		return false;
	}

	bool IsValidWindowsFileName(const std::string &name)
	{
		if (name.empty() || name.back() == '.' || name.back() == ' ')
		{
			return false;
		}

		for (char character : name)
		{
			if ((unsigned char)character < ' ' || strchr("/\\\"*?|<>:", character))
			{
				return false;
			}
		}

		// The names of devices are reserved with every extension
		std::string deviceName = name.substr(0, name.find('.'));
		deviceName.erase(deviceName.find_last_not_of(' ') + 1);

		const size_t kNumberedNameLength = 4;
		if (deviceName.size() == kNumberedNameLength && deviceName.back() >= '1' && deviceName.back() <= '9')
		{
			deviceName.pop_back();
			return strcasecmp(deviceName.c_str(), "COM") != 0 && strcasecmp(deviceName.c_str(), "LPT") != 0;
		}

		for (const char *reservedName : { "CON", "PRN", "AUX", "NUL" })
		{
			if (strcasecmp(deviceName.c_str(), reservedName) == 0)
			{
				return false;
			}
		}
		return true;
	}

	fs::path FindWindowsFile(const fs::path &directory, const std::string &name)
	{
		std::error_code errorCode;
		if (fs::exists(directory / name, errorCode))
		{
			return directory / name;
		}

		const std::u16string key = GetWindowsFileKey(name);
		for (const fs::directory_entry &entry : fs::directory_iterator(directory, errorCode))
		{
			if (GetWindowsFileKey(entry.path().filename().string()) == key)
			{
				return entry.path();
			}
		}
		return fs::path();
	}

	bool MergeWindowsDirectory(const fs::path &source, const fs::path &destination, std::string &error)
	{
		try
		{
			fs::create_directories(destination);
			MergeDirectory(source, fs::path(), destination, fs::path());
		}
		catch (const fs::filesystem_error &exception)
		{
			error = exception.what();
			return false;
		}

		return true;
	}
}
