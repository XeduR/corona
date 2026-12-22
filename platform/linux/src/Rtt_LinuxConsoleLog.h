//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace Rtt
{
	struct ConsoleLine
	{
		enum Type
		{
			kNormal,
			kWarning,
			kError
		};

		std::string text;
		int64_t milliseconds = 0;
		Type type = kNormal;

		// A line that starts with the word, and not one that belongs to a message above it.
		bool isStartOfMessage = false;

		// Printable ASCII only, whose characters all have the same width.
		bool isPlain = true;
	};

	// Lines keep their number for good, while the oldest ones make room for new ones.
	struct ConsolePosition
	{
		uint64_t line = 0;
		size_t offset = 0;

		bool operator==(const ConsolePosition& other) const { return line == other.line && offset == other.offset; }
		bool operator<(const ConsolePosition& other) const { return line < other.line || (line == other.line && offset < other.offset); }
	};

	class ConsoleLog
	{
	public:
		void Append(const char* data, size_t size, int64_t milliseconds);

		// Adds a line of the console's own, which never continues a line of the output.
		void AppendLine(const std::string& text, int64_t milliseconds);
		void Clear();

		uint64_t FirstLine() const { return fFirstLine; }
		uint64_t EndLine() const { return fFirstLine + fLines.size(); }
		const ConsoleLine& GetLine(uint64_t line) const { return fLines[line - fFirstLine]; }

		// The lines that an error or a warning starts with.
		size_t NumAlerts() const { return fAlerts.size(); }
		uint64_t GetAlertLine(size_t index) const { return fAlerts[index]; }

		// The message that starts in a line, with the text and the stack trace that follow it, in one line.
		std::string GetAlertText(uint64_t line) const;
		ConsolePosition GetEndOfMessage(uint64_t line) const;

		int NumErrors() const { return fNumErrors; }
		int NumWarnings() const { return fNumWarnings; }

		// Moves a position in lines that are gone to the first line.
		ConsolePosition Clamp(const ConsolePosition& position) const;

		// Searches on from the selection to the end and, when it loops, then from the other end back to it.
		bool Find(const std::string& text, bool isCaseSensitive, bool isForward, bool isLooping, ConsolePosition& selectionStart, ConsolePosition& selectionEnd) const;

		std::string GetText(const ConsolePosition& start, const ConsolePosition& end) const;

		// Saves rich text with the colors of the messages when the path ends with ".rtf", and plain text otherwise.
		bool Save(const std::string& path, std::string& error) const;

		// The start and the end of each web, file and mail address in a text.
		static std::vector<std::pair<size_t, size_t>> FindLinks(const std::string& text);

		static std::string FormatTime(int64_t milliseconds);

	private:
		void AddText(const char* data, size_t size, int64_t milliseconds);
		void Classify();

		std::deque<ConsoleLine> fLines;
		std::deque<uint64_t> fAlerts;
		uint64_t fFirstLine = 0;
		size_t fNumBytes = 0;
		bool fIsLineOpen = false;
		int fNumErrors = 0;
		int fNumWarnings = 0;
	};
}
