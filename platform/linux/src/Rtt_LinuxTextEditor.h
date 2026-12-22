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
#include <vector>

namespace Rtt
{
	class LinuxTextFont;

	/// The text of a native text field or box with its caret, selection, undo step and line breaks.
	/// It follows the Windows edit control, which counts in UTF-16 units and keeps line breaks as "\r\n".
	class LinuxTextEditor
	{
	public:
		enum class Alignment
		{
			kLeft,
			kCenter,
			kRight
		};

		enum class Movement
		{
			kPreviousCharacter,
			kNextCharacter,
			kPreviousWord,
			kNextWord,
			kLineStart,
			kLineEnd,
			kTextStart,
			kTextEnd,
			kPreviousLine,
			kNextLine,
			kPreviousPage,
			kNextPage
		};

		struct Line
		{
			size_t begin;

			// After the last character, without the line break
			size_t end;
			int width;
		};

		LinuxTextEditor(bool isSingleLine);

		void SetText(const char* text);
		std::string GetText() const { return Encode(0, fText.size()); }
		const std::u32string& GetCharacters() const { return fText; }

		/// Differs from an earlier value when the text was changed in between.
		unsigned GetRevision() const { return fRevision; }
		int GetLength() const { return ToUnits(fText.size()); }
		int GetLengthOf(const std::string& text) const;

		void SetSelection(int start, int end);
		void GetSelection(int& outStart, int& outEnd) const;

		/// For other programs, with line breaks as "\n"
		std::string GetSelectedText() const { return Encode(fText.substr(GetSelectionBegin(), GetSelectionEnd() - GetSelectionBegin())); }

		bool HasSelection() const { return fAnchor != fCaret; }
		size_t GetSelectionBegin() const { return fAnchor < fCaret ? fAnchor : fCaret; }
		size_t GetSelectionEnd() const { return fAnchor < fCaret ? fCaret : fAnchor; }
		void SelectAll();
		void SelectWord();

		/// Replaces the selection.
		void Insert(const std::string& text);

		/// Deletes the selection, or everything between the caret and the place the movement leads to.
		void Delete(Movement movement);

		/// Takes the last change back, or brings it back when it was taken back already.
		void Undo();
		bool CanUndo() const { return !fUndo.removed.empty() || fUndo.insertedCount > 0; }

		void MoveCaret(Movement movement, bool isSelecting);
		void MoveCaretTo(int x, int y, bool isSelecting);

		/// The font has to exist until the next call. A nonzero mask is shown instead of every character.
		void SetLayout(LinuxTextFont* font, int width, int linesPerPage, Alignment alignment, char32_t mask);
		const std::vector<Line>& GetLines() const { return fLines; }
		size_t GetCaretLine() const;
		int GetCaretX() const;

		/// The left edge of a line, which depends on the alignment
		int GetLineX(const Line& line) const;

		/// The width of a character that starts at the given distance from the line's left edge
		int GetCharacterWidth(char32_t code, int x) const;
		char32_t GetShownCharacter(size_t index) const { return fMask ? fMask : fText[index]; }

		static std::u32string Decode(const char* text);
		static std::string Encode(const std::u32string& characters);

	private:
		struct UndoStep
		{
			size_t position;
			std::u32string removed;
			size_t insertedCount;
		};

		std::string Encode(size_t begin, size_t end) const;
		int GetUnits(char32_t code) const;
		int ToUnits(size_t index) const;
		size_t ToIndex(int units) const;

		void Replace(size_t begin, size_t end, const std::u32string& text);
		size_t GetMovedIndex(size_t index, Movement movement, bool& outIsAfterWrap) const;
		size_t GetIndexAt(size_t line, int x, bool& outIsAfterWrap) const;
		int GetLineOf(size_t index, bool isAfterWrap) const;
		int GetXOf(size_t index, size_t line) const;
		void SetCaret(size_t index, bool isSelecting, bool isAfterWrap = false);
		void UpdateLines();

		bool fIsSingleLine;
		std::u32string fText;
		unsigned fRevision;
		size_t fAnchor;
		size_t fCaret;

		// A place where a line wraps is the end of one line and the start of the next. This picks the first.
		bool fIsCaretAfterWrap;

		// Moving up and down keeps to this column, which is -1 after any other change.
		int fCaretColumn;
		UndoStep fUndo;

		LinuxTextFont* fFont;
		int fWidth;
		int fLinesPerPage;
		Alignment fAlignment;
		char32_t fMask;
		std::vector<Line> fLines;
	};
}; // namespace Rtt
