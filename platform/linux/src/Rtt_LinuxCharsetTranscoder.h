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
	// Converts text between UTF-8 and the character sets that network requests support on Windows.
	class LinuxCharsetTranscoder
	{
	public:
		static bool IsSupported(const std::string& charset);
		static bool IsUTF8(const std::string& charset);

		static bool FromUTF8(std::string& text, const std::string& charset);
		static bool ToUTF8(std::string& text, const std::string& charset);
	};
}
