//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxCharsetTranscoder.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iconv.h>

namespace
{
	struct Charset
	{
		const char* iconvName;
		const char* names;	// lower case, each one between two spaces
	};

	const Charset kCharsets[] =
	{
		{ "UTF-8", " utf-8 " },
		{ "UTF-16", " utf-16 " },
		{ "UTF-7", " utf-7 " },
		{ "CP1252", " ansi_x3.4-1968 ansi_x3.4-1986 ascii cp367 cp819 csascii ibm367 ibm819 iso-8859-1 iso-ir-100 iso-ir-6 iso646-us iso8859-1 iso_646.irv:1991 iso_8859-1 iso_8859-1:1987 latin1 us us-ascii windows-1252 " },
		{ "CP1250", " windows-1250 x-cp1250 " },
		{ "CP1251", " windows-1251 x-cp1251 " },
		{ "CP1253", " windows-1253 " },
		{ "CP1254", " windows-1254 " },
		{ "CP1255", " csisolatinhebrew hebrew iso-8859-8 iso-ir-138 iso_8859-8 iso_8859-8:1988 windows-1255 " },
		{ "CP1256", " windows-1256 " },
		{ "CP1257", " windows-1257 " },
		{ "CP1258", " windows-1258 " },
		{ "CP874", " iso-8859-11 tis-620 windows-874 " },
		{ "ISO-8859-2", " csisolatin2 iso-8859-2 iso-ir-101 iso8859-2 iso_8859-2 iso_8859-2:1987 l2 latin2 " },
		{ "ISO-8859-3", " iso-8859-3 " },
		{ "ISO-8859-4", " iso-8859-4 " },
		{ "ISO-8859-5", " iso-8859-5 " },
		{ "ISO-8859-6", " iso-8859-6 " },
		{ "ISO-8859-7", " iso-8859-7 " },
		{ "ISO-8859-9", " iso-8859-9 " },
		{ "ISO-8859-13", " iso-8859-13 " },
		{ "ISO-8859-15", " iso-8859-15 " },
		{ "IBM852", " ibm852 " },
		{ "IBM866", " ibm866 " },
		{ "KOI8-R", " cskoi8r koi8-r " },
		{ "BIG5", " big5 csbig5 x-x-big5 " },
		{ "CP936", " chinese csgb2312 csiso58gb231280 gb2312 gb_2312-80 gbk hz-gb-2312 iso-ir-58 " },
		{ "CP949", " cseuckr csksc56011987 euc-kr iso-ir-149 korean ks-c-5601 ks-c-5601-1987 ks_c_5601 ks_c_5601-1987 ks_c_5601-1989 ksc-5601 ksc5601 ksc_5601 " },
		{ "ISO-2022-KR", " csiso2022kr iso-2022-kr " },
		{ "CP932", " csshiftjis ms_kanji shift-jis shift_jis x-sjis " },
		{ "EUC-JP", " cseucpkdfmtjapanese x-euc x-euc-jp " },
		{ "ISO-2022-JP", " csiso2022jp iso-2022-jp " },
	};

	const char* FindIconvName(const std::string& charset)
	{
		std::string name = " " + charset + " ";
		std::transform(name.begin(), name.end(), name.begin(), ::tolower);

		for (const Charset& candidate : kCharsets)
		{
			if (strstr(candidate.names, name.c_str()))
			{
				return candidate.iconvName;
			}
		}

		return NULL;
	}

	size_t GetUTF8SequenceLength(const char* text, size_t length)
	{
		size_t result = 1;
		while (result < length && ((unsigned char)text[result] & 0xC0) == 0x80)
		{
			result++;
		}
		return result;
	}

	// Stands in for bytes that the character set does not define.
	std::string GetReplacement(const char* sourceName, unsigned char byte)
	{
		if (strncmp(sourceName, "CP125", 5) == 0 && byte >= 0x80 && byte < 0xA0)
		{
			// Windows maps the unused codes of its code pages to the control characters with the same number.
			return std::string("\xC2") + (char)byte;
		}

		return "\xEF\xBF\xBD";
	}

	bool Transcode(std::string& text, const char* sourceName, const char* targetName)
	{
		iconv_t converter = iconv_open(targetName, sourceName);
		if (converter == (iconv_t)-1)
		{
			return false;
		}

		const bool isDecoding = strcmp(targetName, "UTF-8") == 0;
		std::string result;
		char* input = &text[0];
		size_t inputLeft = text.size();
		bool isDone = false;

		while (!isDone)
		{
			char buffer[4096];
			char* output = buffer;
			size_t outputLeft = sizeof(buffer);

			// The call without input writes the bytes that end a stateful encoding.
			const bool isFlush = inputLeft == 0;
			const size_t status = isFlush ? iconv(converter, NULL, NULL, &output, &outputLeft) : iconv(converter, &input, &inputLeft, &output, &outputLeft);
			const int error = status == (size_t)-1 ? errno : 0;
			result.append(buffer, output - buffer);

			if (error == EILSEQ || error == EINVAL)
			{
				size_t skipped = isDecoding ? 1 : GetUTF8SequenceLength(input, inputLeft);
				result += isDecoding ? GetReplacement(sourceName, (unsigned char)*input) : "?";
				input += skipped;
				inputLeft -= skipped;
			}
			else if (error == 0)
			{
				isDone = isFlush;
			}
		}

		iconv_close(converter);
		text.swap(result);

		return true;
	}
}

namespace Rtt
{
	bool LinuxCharsetTranscoder::IsSupported(const std::string& charset)
	{
		return FindIconvName(charset) != NULL;
	}

	bool LinuxCharsetTranscoder::IsUTF8(const std::string& charset)
	{
		const char* iconvName = FindIconvName(charset);
		return iconvName && strcmp(iconvName, "UTF-8") == 0;
	}

	bool LinuxCharsetTranscoder::FromUTF8(std::string& text, const std::string& charset)
	{
		const char* iconvName = FindIconvName(charset);
		return iconvName && Transcode(text, "UTF-8", iconvName);
	}

	bool LinuxCharsetTranscoder::ToUTF8(std::string& text, const std::string& charset)
	{
		const char* iconvName = FindIconvName(charset);
		return iconvName && Transcode(text, iconvName, "UTF-8");
	}
}
