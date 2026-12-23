//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#pragma once

#include "Rtt_LinuxDisplayObject.h"
#include "Rtt_LinuxTextEditor.h"
#include "Rtt_LinuxTextFont.h"
#include "imgui/imgui.h"
#include <memory>

namespace Rtt
{
	class LinuxPlatform;

	/// A native text field or text box. It looks and behaves like the edit control behind the Windows one.
	class LinuxTextBoxObject : public LinuxDisplayObject
	{
	public:
		typedef LinuxTextBoxObject Self;
		typedef LinuxDisplayObject Super;

		LinuxTextBoxObject(const Rect& bounds, bool isSingleLine);
		virtual ~LinuxTextBoxObject();

		virtual bool Initialize() override;
		virtual const LuaProxyVTable& ProxyVTable() const override;
		virtual int ValueForKey(lua_State* L, const char key[]) const override;
		virtual bool SetValueForKey(lua_State* L, const char key[], int valueIndex) override;

		virtual void Draw() override;
		virtual bool ProcessEvent(const SDL_Event& evt) override;
		virtual bool ProcessKeyboardEvent(const SDL_Event& evt) override;
		virtual bool IsTabStop() const override { return IsNativeVisible(); }
		virtual void OnGainedFocus() override;
		virtual void OnLostFocus() override;
		virtual bool GetCursorAt(int x, int y, SDL_SystemCursor& outCursor) const override;
		virtual void DrawMenu() override;
		virtual void OnFrame() override;
		virtual void OnViewScaled(float factor) override;

	private:
		enum class MouseMode
		{
			kNone,
			kSelecting,
			kDraggingThumb,
			kScrolling
		};

		enum class MenuCommand
		{
			kNone,
			kUndo,
			kCut,
			kCopy,
			kPaste,
			kDelete,
			kSelectAll
		};

		struct Area
		{
			int left;
			int top;
			int right;
			int bottom;

			int Width() const { return right > left ? right - left : 0; }
			int Height() const { return bottom > top ? bottom - top : 0; }
			bool Contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
		};

		struct ScrollBar
		{
			Area area;
			int arrowHeight;

			// Zero while all lines fit
			int thumbHeight;
			int thumbTop;
		};

		static LinuxTextBoxObject* ToTextBox(lua_State* L);
		static int SetTextColor(lua_State* L);
		static int SetReturnKey(lua_State* L);
		static int SetSelection(lua_State* L);
		static int GetSelection(lua_State* L);
		static int ResizeFontToFitHeight(lua_State* L);
		static int ResizeHeightToFitFont(lua_State* L);

		LinuxPlatform& GetPlatform() const;
		float GetContentScale() const;
		float GetPixelsFromFontSize(float size) const;
		float GetFontSizeFromPixels(float pixels) const;
		void SetFont(const std::string& name, bool isBold, float pixelSize);
		void SetInputType(lua_State* L, const char* inputType);

		bool HasFocus() const;
		void SetReportedText();
		void OnTextChanged();
		void OnTextInput(const char* text);
		bool IsAccepted(char32_t code) const;
		void OnKeyDown(const SDL_Keysym& key);
		void Copy() const;
		void Paste();

		Area GetArea() const;
		Area GetClientArea() const;
		Area GetTextArea() const;
		ScrollBar GetScrollBar() const;
		int GetVisibleLineCount() const;
		void UpdateLayout();
		void ScrollToCaret();
		void ScrollTo(int line);
		void MoveCaretToMouse(bool isSelecting);
		void OnMouseDown(const SDL_MouseButtonEvent& button);
		void OnMouseDrag();
		void PressScrollBar();

		struct DrawnGlyph
		{
			char32_t code;
			int x;
			int baseline;
			ImU32 color;
		};

		int AddGlyphs(std::vector<DrawnGlyph>& glyphs, const std::u32string& text, int x, int baseline, ImU32 color);
		void DrawPlaceholder(std::vector<DrawnGlyph>& glyphs);
		void DrawLines(ImDrawList& drawList, std::vector<DrawnGlyph>& glyphs);
		void DrawCaret(ImDrawList& drawList, std::vector<DrawnGlyph>& glyphs);
		void DrawScrollBar(ImDrawList& drawList) const;

		bool fIsSingleLine;
		bool fIsReadOnly;
		bool fIsSecure;
		bool fIsNumeric;
		bool fIsDecimal;
		bool fIsWithoutEmoji;
		bool fIsFontSizeScaled;
		LinuxTextEditor::Alignment fAlignment;

		bool fHasBackground;
		bool fHasTextColor;
		ImU32 fTextColor;

		bool fIsPlaceholderNil;
		std::string fPlaceholder;

		std::unique_ptr<LinuxTextFont> fFont;
		LinuxTextEditor fEditor;

		// The text the project knows about. Only a difference to it sends an event.
		std::string fReportedText;
		unsigned fReportedRevision;

		// What an input method shows before the text is entered
		std::u32string fComposition;
		bool fIsShortcut;

		// Chosen while the menu was drawn, and carried out after it
		MenuCommand fMenuCommand;

		int fScrollX;
		int fFirstLine;
		Uint32 fCaretTime;

		MouseMode fMouseMode;
		Uint32 fPressedButtons;
		int fMouseX;
		int fMouseY;

		// Until the mouse leaves the place of a double click
		bool fIsWordSelected;
		int fPressX;
		int fPressY;
		int fThumbGrabOffset;
		Uint32 fRepeatTime;
	};
}; // namespace Rtt
