//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxConsoleLayout.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include <algorithm>

namespace Rtt
{
	// Calls onRow with the offset of every row after the first. A row ends after a space, or anywhere in a word that is too long for it.
	template <typename Function>
	static void WrapLine(const ConsoleLine& line, float width, Function onRow)
	{
		const ImFont* font = ImGui::GetFont();
		const float scale = ImGui::GetFontSize() / font->FontSize;
		const std::string& text = line.text;
		const char* begin = text.c_str();
		size_t start = 0;

		if (line.isPlain)
		{
			const size_t numColumns = std::max((int)(width / (font->GetCharAdvance('0') * scale)), 1);

			while (text.length() - start > numColumns)
			{
				size_t next = start + numColumns;

				// The space itself can stick out.
				for (size_t i = next; i > start; i--)
				{
					if (text[i] == ' ')
					{
						next = i + 1;
						break;
					}
				}

				if (next >= text.length())
				{
					break;
				}

				onRow(next);
				start = next;
			}

			return;
		}

		size_t offset = 0;
		size_t wordStart = 0;
		float x = 0;

		while (offset < text.length())
		{
			unsigned int character = 0;
			const int length = std::max(ImTextCharFromUtf8(&character, begin + offset, begin + text.length()), 1);
			const float advance = font->GetCharAdvance((ImWchar)character) * scale;

			if (x + advance > width && offset > start && character != ' ')
			{
				start = wordStart > start ? wordStart : offset;
				onRow(start);
				offset = start;
				x = 0;
				continue;
			}

			x += advance;
			offset += length;

			if (character == ' ' || character == '\t')
			{
				wordStart = offset;
			}
		}
	}

	void ConsoleLayout::Update(const ConsoleLog& log, float width)
	{
		if (width != fWidth)
		{
			fWidth = width;
			fRowEnds.clear();
			fNumRemovedRows = 0;
		}

		while (!fRowEnds.empty() && fFirstLine < log.FirstLine())
		{
			fNumRemovedRows = fRowEnds.front();
			fRowEnds.pop_front();
			fFirstLine++;
		}

		fFirstLine = log.FirstLine();

		// The last line can have grown.
		if (!fRowEnds.empty())
		{
			fRowEnds.pop_back();
		}

		for (uint64_t line = fFirstLine + fRowEnds.size(); line < log.EndLine(); line++)
		{
			uint64_t rowEnd = (fRowEnds.empty() ? fNumRemovedRows : fRowEnds.back()) + 1;
			WrapLine(log.GetLine(line), width, [&rowEnd](size_t) { rowEnd++; });
			fRowEnds.push_back(rowEnd);
		}
	}

	uint64_t ConsoleLayout::GetLineAt(uint64_t row) const
	{
		return fFirstLine + (std::upper_bound(fRowEnds.begin(), fRowEnds.end(), row + fNumRemovedRows) - fRowEnds.begin());
	}

	uint64_t ConsoleLayout::GetFirstRow(uint64_t line) const
	{
		return line > fFirstLine ? fRowEnds[line - fFirstLine - 1] - fNumRemovedRows : 0;
	}

	uint64_t ConsoleLayout::GetRow(const ConsoleLog& log, const ConsolePosition& position) const
	{
		const std::vector<size_t> starts = GetRowStarts(log.GetLine(position.line));
		return GetFirstRow(position.line) + (std::upper_bound(starts.begin(), starts.end(), position.offset) - starts.begin()) - 1;
	}

	ConsolePosition ConsoleLayout::GetRowStart(const ConsoleLog& log, uint64_t row) const
	{
		ConsolePosition result;
		result.line = GetLineAt(row);

		// The line can have lost the return character at its end since it was measured.
		const std::vector<size_t> starts = GetRowStarts(log.GetLine(result.line));
		result.offset = starts[std::min((size_t)(row - GetFirstRow(result.line)), starts.size() - 1)];
		return result;
	}

	std::vector<size_t> ConsoleLayout::GetRowStarts(const ConsoleLine& line) const
	{
		std::vector<size_t> result = { 0 };
		WrapLine(line, fWidth, [&result](size_t start) { result.push_back(start); });
		return result;
	}
}
