//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxConsoleLog.h"
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <wctype.h>
#include <algorithm>
#include <fstream>

namespace Rtt
{
	static const size_t kMaxLines = 200000;
	static const size_t kMaxBytes = 32 * 1024 * 1024;
	static const size_t kMaxLineLength = 1024 * 1024;
	static const size_t kMaxAlertLength = 1024;

	// The colors and the font of the Windows console. The lines of a paragraph start behind the time.
	static const char kRtfHeader[] =
		"{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl{\\f0\\fmodern\\fcharset0 Courier New;}}\n"
		"{\\colortbl ;\\red255\\green255\\blue255;\\red192\\green0\\blue0;\\red0\\green0\\blue0;\\red255\\green255\\blue0;}\n"
		"\\uc1\\pard\\fi-1680\\li1680\\f0\\fs20\n";
	static const char kRtfErrorColors[] = "\\cf1\\highlight2 ";
	static const char kRtfWarningColors[] = "\\cf3\\highlight4 ";

	static bool StartsWith(const std::string& text, const char* prefix)
	{
		return strncasecmp(text.c_str(), prefix, strlen(prefix)) == 0;
	}

	static bool EndsWith(const std::string& text, const char* ending)
	{
		const size_t length = strlen(ending);
		return text.length() >= length && text.compare(text.length() - length, length, ending) == 0;
	}

	// Returns the character at the offset and moves on to the next one. A byte that is not valid UTF-8 counts as U+FFFD.
	static uint32_t ReadCharacter(const std::string& text, size_t& offset)
	{
		static const uint32_t kInvalid = 0xFFFD;
		static const uint32_t kSmallest[] = { 0, 0x80, 0x800, 0x10000 };

		const unsigned char lead = text[offset++];

		if (lead < 0x80)
		{
			return lead;
		}

		const size_t numFollowing = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : 1;

		if (lead < 0xC2 || lead > 0xF4 || offset + numFollowing > text.length())
		{
			return kInvalid;
		}

		uint32_t character = lead & (0x3F >> numFollowing);

		for (size_t i = 0; i < numFollowing; i++)
		{
			const unsigned char following = text[offset + i];

			if ((following & 0xC0) != 0x80)
			{
				return kInvalid;
			}

			character = character << 6 | (following & 0x3F);
		}

		if (character < kSmallest[numFollowing] || character > 0x10FFFF || (character >= 0xD800 && character < 0xE000))
		{
			return kInvalid;
		}

		offset += numFollowing;
		return character;
	}

	static void AppendRtfUnit(std::string& result, uint32_t unit)
	{
		// The number is signed, and a program that does not know it shows the question mark.
		result += "\\u" + std::to_string((int16_t)unit) + "?";
	}

	static std::string ToRtf(const std::string& text)
	{
		std::string result;

		for (size_t offset = 0; offset < text.length();)
		{
			const uint32_t character = ReadCharacter(text, offset);

			if (character == '\\' || character == '{' || character == '}')
			{
				result += '\\';
				result += (char)character;
			}
			else if (character == '\t')
			{
				result += "\\tab ";
			}
			else if (character >= ' ' && character < 0x7F)
			{
				result += (char)character;
			}
			else if (character < 0x10000)
			{
				AppendRtfUnit(result, character);
			}
			else
			{
				AppendRtfUnit(result, 0xD800 + ((character - 0x10000) >> 10));
				AppendRtfUnit(result, 0xDC00 + ((character - 0x10000) & 0x3FF));
			}
		}

		return result;
	}

	static bool IsPrintableAscii(const char* data, size_t size)
	{
		return std::all_of(data, data + size, [](unsigned char character) { return character >= ' ' && character < 0x7F; });
	}

	// Lower case of the same length in bytes, so that offsets hold for the original text too.
	static std::string ToLower(const std::string& text)
	{
		// The "C" locale of the process knows the case of ASCII letters only.
		static const locale_t kLocale = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);

		std::string result(text);

		for (size_t i = 0; i < result.length(); i++)
		{
			const unsigned char lead = result[i];

			if (lead < 0x80)
			{
				result[i] = tolower(lead);
			}
			else if (kLocale && lead >= 0xC2 && lead < 0xE0 && i + 1 < result.length())
			{
				const wint_t lower = towlower_l((lead & 0x1F) << 6 | (result[i + 1] & 0x3F), kLocale);

				if (lower >= 0x80 && lower < 0x800)
				{
					result[i] = (char)(0xC0 | lower >> 6);
					result[i + 1] = (char)(0x80 | (lower & 0x3F));
				}

				i++;
			}
		}

		return result;
	}

	void ConsoleLog::Append(const char* data, size_t size, int64_t milliseconds)
	{
		const char* end = data + size;

		while (data < end)
		{
			const char* lineEnd = (const char*)memchr(data, '\n', end - data);
			AddText(data, (lineEnd ? lineEnd : end) - data, milliseconds);

			if (!lineEnd)
			{
				break;
			}

			std::string& text = fLines.back().text;

			if (!text.empty() && text.back() == '\r')
			{
				text.pop_back();
				fNumBytes--;
				fLines.back().isPlain = IsPrintableAscii(text.data(), text.length());
			}

			fIsLineOpen = false;
			data = lineEnd + 1;
		}

		while (fLines.size() > kMaxLines || (fNumBytes > kMaxBytes && fLines.size() > 1))
		{
			const ConsoleLine& line = fLines.front();
			fNumBytes -= line.text.length();

			if (line.isStartOfMessage)
			{
				fAlerts.pop_front();
				(line.type == ConsoleLine::kError ? fNumErrors : fNumWarnings)--;
			}

			fLines.pop_front();
			fFirstLine++;
		}
	}

	void ConsoleLog::AppendLine(const std::string& text, int64_t milliseconds)
	{
		fIsLineOpen = false;
		Append((text + "\n").c_str(), text.length() + 1, milliseconds);
	}

	void ConsoleLog::AddText(const char* data, size_t size, int64_t milliseconds)
	{
		do
		{
			if (!fIsLineOpen || fLines.back().text.length() >= kMaxLineLength)
			{
				fLines.emplace_back();
				fLines.back().milliseconds = milliseconds;
				fIsLineOpen = true;
			}

			std::string& text = fLines.back().text;
			const size_t length = std::min(size, kMaxLineLength - text.length());
			text.append(data, length);
			fLines.back().isPlain = fLines.back().isPlain && IsPrintableAscii(data, length);
			fNumBytes += length;
			data += length;
			size -= length;

			Classify();
		} while (size > 0);
	}

	void ConsoleLog::Classify()
	{
		ConsoleLine& line = fLines.back();

		if (line.isStartOfMessage)
		{
			return;
		}

		if (StartsWith(line.text, "ERROR:") || StartsWith(line.text, "WARNING:"))
		{
			const bool isError = StartsWith(line.text, "ERROR:");
			line.isStartOfMessage = true;
			line.type = isError ? ConsoleLine::kError : ConsoleLine::kWarning;
			(isError ? fNumErrors : fNumWarnings)++;
			fAlerts.push_back(EndLine() - 1);
			return;
		}

		line.type = ConsoleLine::kNormal;

		if (fLines.size() < 2)
		{
			return;
		}

		// A Lua error has its text on the line after "ERROR: Runtime error", followed by the stack trace.
		const ConsoleLine& previous = fLines[fLines.size() - 2];
		const bool isErrorText = previous.isStartOfMessage && previous.type == ConsoleLine::kError && EndsWith(previous.text, " error");
		const bool isStackTrace = StartsWith(line.text, "\t") || line.text == "stack traceback:";

		if (isErrorText || isStackTrace)
		{
			line.type = previous.type;
		}
	}

	void ConsoleLog::Clear()
	{
		fFirstLine = EndLine();
		fLines.clear();
		fAlerts.clear();
		fNumBytes = 0;
		fIsLineOpen = false;
		fNumErrors = 0;
		fNumWarnings = 0;
	}

	ConsolePosition ConsoleLog::Clamp(const ConsolePosition& position) const
	{
		ConsolePosition result = position;

		if (position.line < fFirstLine)
		{
			result.line = fFirstLine;
			result.offset = 0;
		}

		return result;
	}

	ConsolePosition ConsoleLog::GetEndOfMessage(uint64_t line) const
	{
		const ConsoleLine::Type type = GetLine(line).type;

		while (line + 1 < EndLine() && GetLine(line + 1).type == type && !GetLine(line + 1).isStartOfMessage)
		{
			line++;
		}

		ConsolePosition result;
		result.line = line;
		result.offset = GetLine(line).text.length();
		return result;
	}

	std::string ConsoleLog::GetAlertText(uint64_t line) const
	{
		std::string result;
		const uint64_t lastLine = GetEndOfMessage(line).line;

		for (uint64_t i = line; i <= lastLine && result.length() < kMaxAlertLength; i++)
		{
			if (i > line)
			{
				result += "[\\n]";
			}

			for (const char character : GetLine(i).text.substr(0, kMaxAlertLength))
			{
				if (character == '\t')
				{
					result += "[\\t]";
				}
				else
				{
					result += character;
				}
			}
		}

		return result;
	}

	bool ConsoleLog::Find(const std::string& text, bool isCaseSensitive, bool isForward, bool isLooping, ConsolePosition& selectionStart, ConsolePosition& selectionEnd) const
	{
		if (text.empty() || fLines.empty())
		{
			return false;
		}

		const std::string pattern = isCaseSensitive ? text : ToLower(text);
		const ConsolePosition from = Clamp(isForward ? selectionEnd : selectionStart);
		const size_t numLines = fLines.size();
		const size_t startIndex = std::min((size_t)(from.line - fFirstLine), numLines - 1);

		// When it loops, the first line comes up again at the end, for the part on the other side of the selection.
		const size_t lastStep = isLooping ? numLines : isForward ? numLines - 1 - startIndex : startIndex;

		for (size_t i = 0; i <= lastStep; i++)
		{
			const size_t index = (isForward ? startIndex + i : startIndex + numLines - i % numLines) % numLines;
			const std::string line = isCaseSensitive ? fLines[index].text : ToLower(fLines[index].text);
			size_t offset = std::string::npos;

			if (isForward)
			{
				offset = line.find(pattern, i == 0 ? from.offset : 0);
			}
			else if (i > 0 || from.offset > 0)
			{
				offset = line.rfind(pattern, i == 0 ? from.offset - 1 : std::string::npos);
			}

			if (offset != std::string::npos)
			{
				selectionStart.line = fFirstLine + index;
				selectionStart.offset = offset;
				selectionEnd.line = selectionStart.line;
				selectionEnd.offset = offset + pattern.length();
				return true;
			}
		}

		return false;
	}

	std::string ConsoleLog::GetText(const ConsolePosition& start, const ConsolePosition& end) const
	{
		std::string result;
		const ConsolePosition first = Clamp(start);

		for (uint64_t i = first.line; i <= end.line && i < EndLine(); i++)
		{
			const std::string& text = GetLine(i).text;
			const size_t from = i == first.line ? std::min(first.offset, text.length()) : 0;
			const size_t to = i == end.line ? std::min(end.offset, text.length()) : text.length();

			if (i > first.line)
			{
				result += '\n';
			}

			if (to > from)
			{
				result.append(text, from, to - from);
			}
		}

		return result;
	}

	bool ConsoleLog::Save(const std::string& path, std::string& error) const
	{
		static const std::string kRtfEnding = ".rtf";
		const bool isRtf = path.length() > kRtfEnding.length() && ToLower(path.substr(path.length() - kRtfEnding.length())) == kRtfEnding;

		errno = 0;
		std::ofstream file(path, std::ios::binary | std::ios::trunc);

		if (isRtf)
		{
			file << kRtfHeader;
		}

		for (const ConsoleLine& line : fLines)
		{
			const std::string text = FormatTime(line.milliseconds) + "  ";

			if (!isRtf)
			{
				file << text << line.text << '\n';
			}
			else if (line.type == ConsoleLine::kNormal)
			{
				file << text << ToRtf(line.text) << "\\par\n";
			}
			else
			{
				file << '{' << (line.type == ConsoleLine::kError ? kRtfErrorColors : kRtfWarningColors) << text << ToRtf(line.text) << "}\\par\n";
			}
		}

		if (isRtf)
		{
			file << "}\n";
		}

		file.close();

		if (!file)
		{
			error = strerror(errno);
			return false;
		}

		return true;
	}

	std::vector<std::pair<size_t, size_t>> ConsoleLog::FindLinks(const std::string& text)
	{
		static const char* const kSchemes[] = { "http://", "https://", "ftp://", "file://", "mailto:" };
		static const std::string kClosing = ")]}";
		static const std::string kOpening = "([{";

		std::vector<std::pair<size_t, size_t>> result;
		size_t from = 0;

		for (size_t colon = text.find(':'); colon != std::string::npos; colon = text.find(':', std::max(colon + 1, from)))
		{
			for (const char* scheme : kSchemes)
			{
				const size_t length = strlen(scheme);
				const size_t nameLength = strchr(scheme, ':') - scheme;

				if (colon < from + nameLength || strncasecmp(text.c_str() + colon - nameLength, scheme, length) != 0)
				{
					continue;
				}

				const size_t start = colon - nameLength;

				if (start > 0 && isalnum((unsigned char)text[start - 1]))
				{
					continue;
				}

				const size_t textStart = start + length;
				size_t end = textStart;

				while (end < text.length() && (unsigned char)text[end] > ' ' && text[end] != 0x7F && !strchr("\"<>`", text[end]))
				{
					end++;
				}

				// What ends the sentence around an address is not part of it.
				while (end > textStart)
				{
					const size_t bracket = kClosing.find(text[end - 1]);
					const bool isUnopened = bracket != std::string::npos && std::count(text.begin() + start, text.begin() + end, kOpening[bracket]) < std::count(text.begin() + start, text.begin() + end, kClosing[bracket]);

					if (!isUnopened && !strchr(".,;:!?'*", text[end - 1]))
					{
						break;
					}

					end--;
				}

				if (end > textStart)
				{
					result.emplace_back(start, end);
					from = end;
				}

				break;
			}
		}

		return result;
	}

	std::string ConsoleLog::FormatTime(int64_t milliseconds)
	{
		const time_t seconds = milliseconds / 1000;
		tm local = {};
		localtime_r(&seconds, &local);

		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d.%03d", local.tm_hour, local.tm_min, local.tm_sec, (int)(milliseconds % 1000));

		return buffer;
	}
}
