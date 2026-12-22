//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Solar2D game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@Solar2D.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace Rtt
{
	// Sets the icon and version information of a Windows EXE file. All strings are UTF-8.
	// A function that returns false changes nothing and leaves the reason in GetError().
	class LinuxExeResources
	{
	public:
		LinuxExeResources();
		~LinuxExeResources();

		LinuxExeResources(const LinuxExeResources &) = delete;
		LinuxExeResources &operator=(const LinuxExeResources &) = delete;

		bool Load(const char *exeFilePath);

		bool SetIcon(const char *icoFilePath);
		bool SetVersionString(const char *name, const char *value);
		bool SetProductVersion(uint16_t major, uint16_t minor, uint16_t build, uint16_t special);
		bool SetFileVersion(uint16_t major, uint16_t minor, uint16_t build, uint16_t special);

		// Sets the product and file versions, both as strings and as the numbers parsed from up to four dotted parts.
		bool SetVersion(const char *version);

		// Replaces the loaded file. Load() has to be called again before further changes.
		bool Commit();

		const char *GetError() const;

		// Set by a successful Commit() that had to remove the file's digital signature, otherwise empty.
		const char *GetWarning() const;

	private:
		struct State;

		template <typename Function>
		bool Run(Function function);

		std::unique_ptr<State> fState;
		std::string fError;
		std::string fWarning;
	};
}
