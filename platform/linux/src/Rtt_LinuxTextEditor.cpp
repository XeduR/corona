//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Core/Rtt_Build.h"
#include "Rtt_LinuxTextEditor.h"
#include "Rtt_LinuxTextFont.h"
#include <algorithm>

using namespace std;

namespace Rtt
{
	// The limit of a Windows edit control for text the user enters, in UTF-16 units
	static const int kMaxEnteredLength = 32767;

	static const char32_t kReplacementCharacter = 0xFFFD;
	static const int kCharactersPerTab = 8;

	// Characters that belong to the one before them, so the caret does not stop between the two.
	static bool IsExtending(char32_t code)
	{
		return (code >= 0x0300 && code <= 0x036F)
			|| (code >= 0x20D0 && code <= 0x20FF)
			|| (code >= 0xFE00 && code <= 0xFE0F)
			|| (code >= 0x1F3FB && code <= 0x1F3FF)
			|| code == 0x200D;
	}

	// Chinese, Japanese and Korean text wraps between any two characters.
	static bool CanWrapAround(char32_t code)
	{
		return (code >= 0x2E80 && code <= 0xD7FF) || (code >= 0xF900 && code <= 0xFAFF) || (code >= 0xFF00 && code <= 0xFFEF) || (code >= 0x20000 && code <= 0x3FFFF);
	}

	static bool IsSpace(char32_t code)
	{
		return code == ' ' || code == '\t' || code == '\n' || code == '\r';
	}

	LinuxTextEditor::LinuxTextEditor(bool isSingleLine)
		: fIsSingleLine(isSingleLine)
		, fRevision(0)
		, fAnchor(0)
		, fCaret(0)
		, fIsCaretAfterWrap(false)
		, fCaretColumn(-1)
		, fUndo({ 0, U"", 0 })
		, fFont(NULL)
		, fWidth(0)
		, fLinesPerPage(1)
		, fAlignment(Alignment::kLeft)
		, fMask(0)
	{
		UpdateLines();
	}

	u32string LinuxTextEditor::Decode(const char* text)
	{
		u32string characters;
		const unsigned char* bytes = (const unsigned char*)text;

		while (*bytes)
		{
			char32_t code = *bytes++;

			if (code < 0x80)
			{
				characters += code;
				continue;
			}

			int count = code >= 0xF0 && code < 0xF5 ? 3 : code >= 0xE0 && code < 0xF0 ? 2 : code >= 0xC2 && code < 0xE0 ? 1 : 0;
			static const char32_t kSmallest[] = { 0, 0x80, 0x800, 0x10000 };
			bool isValid = count > 0;
			char32_t smallest = kSmallest[count];

			code &= 0x3F >> count;

			for (; isValid && count > 0; count--)
			{
				isValid = (*bytes & 0xC0) == 0x80;

				if (isValid)
				{
					code = (code << 6) | (*bytes++ & 0x3F);
				}
			}

			isValid = isValid && code >= smallest && code <= 0x10FFFF && !(code >= 0xD800 && code <= 0xDFFF);
			characters += isValid ? code : kReplacementCharacter;
		}

		return characters;
	}

	static void AppendEncoded(string& text, char32_t code)
	{
		if (code < 0x80)
		{
			text += (char)code;
		}
		else if (code < 0x800)
		{
			text += (char)(0xC0 | (code >> 6));
			text += (char)(0x80 | (code & 0x3F));
		}
		else if (code < 0x10000)
		{
			text += (char)(0xE0 | (code >> 12));
			text += (char)(0x80 | ((code >> 6) & 0x3F));
			text += (char)(0x80 | (code & 0x3F));
		}
		else
		{
			text += (char)(0xF0 | (code >> 18));
			text += (char)(0x80 | ((code >> 12) & 0x3F));
			text += (char)(0x80 | ((code >> 6) & 0x3F));
			text += (char)(0x80 | (code & 0x3F));
		}
	}

	string LinuxTextEditor::Encode(const u32string& characters)
	{
		string text;
		text.reserve(characters.size());

		for (char32_t code : characters)
		{
			AppendEncoded(text, code);
		}

		return text;
	}

	// A line break is one character here, and "\r\n" for the project.
	static u32string JoinLineBreaks(const u32string& text)
	{
		u32string joined;
		joined.reserve(text.size());

		for (size_t i = 0; i < text.size(); i++)
		{
			if (text[i] != '\r' || i + 1 == text.size() || text[i + 1] != '\n')
			{
				joined += text[i];
			}
		}

		return joined;
	}

	string LinuxTextEditor::Encode(size_t begin, size_t end) const
	{
		string text;
		text.reserve(end - begin);

		for (size_t i = begin; i < end; i++)
		{
			if (fText[i] == '\n' && !fIsSingleLine)
			{
				text += '\r';
			}

			AppendEncoded(text, fText[i]);
		}

		return text;
	}

	int LinuxTextEditor::GetLengthOf(const string& text) const
	{
		int length = 0;

		for (char32_t code : Decode(text.c_str()))
		{
			length += code > 0xFFFF ? 2 : 1;
		}

		return length;
	}

	int LinuxTextEditor::GetUnits(char32_t code) const
	{
		return code > 0xFFFF || (code == '\n' && !fIsSingleLine) ? 2 : 1;
	}

	int LinuxTextEditor::ToUnits(size_t index) const
	{
		int units = 0;

		for (size_t i = 0; i < index; i++)
		{
			units += GetUnits(fText[i]);
		}

		return units;
	}

	size_t LinuxTextEditor::ToIndex(int units) const
	{
		size_t index = 0;

		while (index < fText.size() && units >= GetUnits(fText[index]))
		{
			units -= GetUnits(fText[index]);
			index++;
		}

		return index;
	}

	void LinuxTextEditor::SetText(const char* text)
	{
		int previousLength = GetLength();
		int start, end;
		GetSelection(start, end);

		u32string characters = Decode(text);
		fText = fIsSingleLine ? characters : JoinLineBreaks(characters);
		fRevision++;
		fUndo = { 0, U"", 0 };
		UpdateLines();

		// The Windows text box keeps the caret at the start of an empty text, and at the end if it was there.
		if (previousLength == 0)
		{
			SetCaret(0, false);
		}
		else if (end >= previousLength)
		{
			SetCaret(fText.size(), false);
		}
		else
		{
			SetCaret(ToIndex(end), false);
		}
	}

	void LinuxTextEditor::SetSelection(int start, int end)
	{
		SetCaret(ToIndex(start), false);
		SetCaret(ToIndex(end), true);
	}

	void LinuxTextEditor::GetSelection(int& outStart, int& outEnd) const
	{
		outStart = ToUnits(GetSelectionBegin());
		outEnd = ToUnits(GetSelectionEnd());
	}

	void LinuxTextEditor::SelectAll()
	{
		SetCaret(0, false);
		SetCaret(fText.size(), true);
	}

	void LinuxTextEditor::SelectWord()
	{
		// Every character of a masked text looks the same, so the whole text is one word.
		if (fMask)
		{
			SelectAll();
			return;
		}

		size_t begin = fCaret;
		size_t end = fCaret;

		while (begin > 0 && !IsSpace(fText[begin - 1]))
		{
			begin--;
		}

		while (end < fText.size() && !IsSpace(fText[end]))
		{
			end++;
		}

		// The spaces after a word belong to it.
		while (end < fText.size() && fText[end] == ' ')
		{
			end++;
		}

		SetCaret(begin, false);
		SetCaret(end, true);
	}

	void LinuxTextEditor::Replace(size_t begin, size_t end, const u32string& text)
	{
		if (end > begin)
		{
			u32string removed = fText.substr(begin, end - begin);
			bool isDeleting = fUndo.insertedCount == 0 && !fUndo.removed.empty();

			// Deleting one character after another is one step.
			if (isDeleting && begin == fUndo.position)
			{
				fUndo.removed += removed;
			}
			else if (isDeleting && end == fUndo.position)
			{
				fUndo.removed.insert(0, removed);
				fUndo.position = begin;
			}
			else
			{
				fUndo = { begin, removed, 0 };
			}
		}

		if (!text.empty())
		{
			if (!CanUndo() || begin != fUndo.position + fUndo.insertedCount)
			{
				fUndo = { begin, U"", 0 };
			}

			fUndo.insertedCount += text.size();
		}

		fText.replace(begin, end - begin, text);
		fRevision++;
		UpdateLines();
		SetCaret(begin + text.size(), false);
	}

	void LinuxTextEditor::Insert(const string& text)
	{
		u32string characters = Decode(text.c_str());

		if (fIsSingleLine)
		{
			characters = characters.substr(0, characters.find_first_of(U"\r\n"));
		}
		else
		{
			characters = JoinLineBreaks(characters);
		}

		size_t begin = GetSelectionBegin();
		size_t end = GetSelectionEnd();
		int available = kMaxEnteredLength - (GetLength() - (ToUnits(end) - ToUnits(begin)));
		size_t count = 0;

		while (count < characters.size() && available >= GetUnits(characters[count]))
		{
			available -= GetUnits(characters[count]);
			count++;
		}

		if (count > 0)
		{
			Replace(begin, end, characters.substr(0, count));
		}
	}

	void LinuxTextEditor::Delete(Movement movement)
	{
		size_t begin = GetSelectionBegin();
		size_t end = GetSelectionEnd();

		if (begin == end)
		{
			bool isAfterWrap;
			size_t target = GetMovedIndex(fCaret, movement, isAfterWrap);
			begin = min(fCaret, target);
			end = max(fCaret, target);
		}

		if (begin != end)
		{
			Replace(begin, end, U"");
		}
	}

	void LinuxTextEditor::Undo()
	{
		if (!CanUndo())
		{
			return;
		}

		UndoStep step = fUndo;
		fUndo = { step.position, fText.substr(step.position, step.insertedCount), step.removed.size() };
		fText.replace(step.position, step.insertedCount, step.removed);
		fRevision++;
		UpdateLines();
		SetCaret(step.position, false);
		SetCaret(step.position + step.removed.size(), true);
	}

	void LinuxTextEditor::SetCaret(size_t index, bool isSelecting, bool isAfterWrap)
	{
		fCaret = min(index, fText.size());
		fIsCaretAfterWrap = isAfterWrap;
		fCaretColumn = -1;

		if (!isSelecting)
		{
			fAnchor = fCaret;
		}
	}

	void LinuxTextEditor::MoveCaret(Movement movement, bool isSelecting)
	{
		bool isVertical = !fIsSingleLine && movement >= Movement::kPreviousLine;
		int column = fCaretColumn >= 0 ? fCaretColumn : GetCaretX();
		bool isAfterWrap = false;

		SetCaret(GetMovedIndex(fCaret, movement, isAfterWrap), isSelecting, isAfterWrap);

		if (isVertical)
		{
			fCaretColumn = column;
		}
	}

	size_t LinuxTextEditor::GetMovedIndex(size_t index, Movement movement, bool& outIsAfterWrap) const
	{
		outIsAfterWrap = false;

		// The up and down keys move through a single line like the left and right keys.
		if (fIsSingleLine && movement == Movement::kPreviousLine)
		{
			movement = Movement::kPreviousCharacter;
		}
		else if (fIsSingleLine && movement == Movement::kNextLine)
		{
			movement = Movement::kNextCharacter;
		}

		if (fMask && movement == Movement::kPreviousWord)
		{
			movement = Movement::kTextStart;
		}
		else if (fMask && movement == Movement::kNextWord)
		{
			movement = Movement::kTextEnd;
		}

		int line = GetLineOf(index, index == fCaret && fIsCaretAfterWrap);

		switch (movement)
		{
		case Movement::kPreviousCharacter:
			while (index > 0 && IsExtending(fText[--index]))
			{
			}
			return index;

		case Movement::kNextCharacter:
			index = min(index + 1, fText.size());

			while (index < fText.size() && IsExtending(fText[index]))
			{
				index++;
			}
			return index;

		case Movement::kPreviousWord:
			while (index > 0 && IsSpace(fText[index - 1]))
			{
				index--;
			}

			while (index > 0 && !IsSpace(fText[index - 1]))
			{
				index--;
			}
			return index;

		case Movement::kNextWord:
			while (index < fText.size() && !IsSpace(fText[index]))
			{
				index++;
			}

			while (index < fText.size() && IsSpace(fText[index]))
			{
				index++;
			}
			return index;

		case Movement::kLineStart:
			return fLines[line].begin;

		case Movement::kLineEnd:
			outIsAfterWrap = line + 1 < (int)fLines.size() && fLines[line].end == fLines[line + 1].begin;
			return fLines[line].end;

		case Movement::kTextStart:
			return 0;

		case Movement::kTextEnd:
			return fText.size();

		case Movement::kPreviousLine:
			line -= 1;
			break;

		case Movement::kNextLine:
			line += 1;
			break;

		case Movement::kPreviousPage:
			line -= fLinesPerPage;
			break;

		case Movement::kNextPage:
			line += fLinesPerPage;
			break;
		}

		if (fIsSingleLine)
		{
			return index;
		}

		line = max(0, min(line, (int)fLines.size() - 1));
		return GetIndexAt(line, fCaretColumn >= 0 ? fCaretColumn : GetCaretX(), outIsAfterWrap);
	}

	void LinuxTextEditor::MoveCaretTo(int x, int y, bool isSelecting)
	{
		int lineHeight = fFont ? fFont->GetLineHeight() : 1;
		int line = y < 0 ? 0 : min(y / lineHeight, (int)fLines.size() - 1);
		bool isAfterWrap;
		size_t index = GetIndexAt(line, x, isAfterWrap);

		SetCaret(index, isSelecting, isAfterWrap);
	}

	size_t LinuxTextEditor::GetIndexAt(size_t lineIndex, int x, bool& outIsAfterWrap) const
	{
		const Line& line = fLines[lineIndex];
		int position = 0;
		x -= GetLineX(line);

		for (size_t i = line.begin; i < line.end; i++)
		{
			int width = GetCharacterWidth(GetShownCharacter(i), position);

			if (x < position + width / 2 && !IsExtending(fText[i]))
			{
				outIsAfterWrap = false;
				return i;
			}

			position += width;
		}

		outIsAfterWrap = lineIndex + 1 < fLines.size() && line.end == fLines[lineIndex + 1].begin;
		return line.end;
	}

	int LinuxTextEditor::GetLineOf(size_t index, bool isAfterWrap) const
	{
		int first = 0;
		int last = (int)fLines.size() - 1;

		// The last line that begins at or before the index
		while (first < last)
		{
			int middle = (first + last + 1) / 2;

			if (fLines[middle].begin <= index)
			{
				first = middle;
			}
			else
			{
				last = middle - 1;
			}
		}

		if (isAfterWrap && first > 0 && fLines[first].begin == index)
		{
			first--;
		}

		return first;
	}

	size_t LinuxTextEditor::GetCaretLine() const
	{
		return GetLineOf(fCaret, fIsCaretAfterWrap);
	}

	int LinuxTextEditor::GetXOf(size_t index, size_t lineIndex) const
	{
		const Line& line = fLines[lineIndex];
		int position = 0;

		for (size_t i = line.begin; i < index && i < line.end; i++)
		{
			position += GetCharacterWidth(GetShownCharacter(i), position);
		}

		return GetLineX(line) + position;
	}

	int LinuxTextEditor::GetCaretX() const
	{
		return GetXOf(fCaret, GetCaretLine());
	}

	int LinuxTextEditor::GetLineX(const Line& line) const
	{
		int space = max(fWidth - line.width, 0);
		return fAlignment == Alignment::kLeft ? 0 : fAlignment == Alignment::kCenter ? space / 2 : space;
	}

	int LinuxTextEditor::GetCharacterWidth(char32_t code, int x) const
	{
		if (!fFont)
		{
			return 0;
		}

		if (code == '\t')
		{
			int tabWidth = kCharactersPerTab * fFont->GetAverageCharacterWidth();
			return tabWidth - x % tabWidth;
		}

		return fFont->GetAdvance(code);
	}

	void LinuxTextEditor::SetLayout(LinuxTextFont* font, int width, int linesPerPage, Alignment alignment, char32_t mask)
	{
		fLinesPerPage = max(linesPerPage, 1);
		fAlignment = alignment;

		if (font != fFont || width != fWidth || mask != fMask)
		{
			fFont = font;
			fWidth = width;
			fMask = mask;
			fCaretColumn = -1;
			UpdateLines();
		}
	}

	void LinuxTextEditor::UpdateLines()
	{
		fLines.clear();

		Line line = { 0, 0, 0 };

		// Where the line can wrap, and its width up to there
		size_t wrapIndex = 0;
		int wrapWidth = 0;

		for (size_t i = 0; i < fText.size(); i++)
		{
			char32_t code = fText[i];

			if (code == '\n' && !fIsSingleLine)
			{
				line.end = i;
				fLines.push_back(line);
				line = { i + 1, i + 1, 0 };
				wrapIndex = i + 1;
				continue;
			}

			int width = GetCharacterWidth(GetShownCharacter(i), line.width);

			if (!fIsSingleLine && i > line.begin && (CanWrapAround(code) || CanWrapAround(fText[i - 1])) && !IsExtending(code))
			{
				wrapIndex = i;
				wrapWidth = line.width;
			}

			// Spaces at the end of a line may stand outside.
			if (!fIsSingleLine && fFont && code != ' ' && i > line.begin && line.width + width > fWidth)
			{
				bool hasWrapPlace = wrapIndex > line.begin;
				size_t next = hasWrapPlace ? wrapIndex : i;
				int nextWidth = hasWrapPlace ? line.width - wrapWidth : 0;

				line.end = next;
				line.width = hasWrapPlace ? wrapWidth : line.width;
				fLines.push_back(line);
				line = { next, next, nextWidth };
			}

			line.width += width;

			if (code == ' ' || code == '\t')
			{
				wrapIndex = i + 1;
				wrapWidth = line.width;
			}
		}

		line.end = fText.size();
		fLines.push_back(line);
	}
}; // namespace Rtt
