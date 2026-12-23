//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Core/Rtt_Build.h"
#include "Rtt_LinuxTextBoxObject.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxFont.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_Event.h"
#include "Rtt_Lua.h"
#include "Rtt_LuaContext.h"
#include "Rtt_LuaLibNative.h"
#include "Rtt_LuaProxy.h"
#include "Rtt_LuaProxyVTable.h"
#include "Display/Rtt_Display.h"
#include "Display/Rtt_LuaLibDisplay.h"
#include "imgui/imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <langinfo.h>
#include <locale.h>
#include <string.h>

using namespace std;

namespace Rtt
{
	// The frame of a Windows edit control: a border of one pixel and a sunken edge of two
	static const int kFrameSize = 3;

	// The space between the frame and the text, in addition to half a character on the left and right
	static const int kTextInset = 1;
	static const int kScrollBarWidth = 17;
	static const int kMinThumbHeight = 8;
	static const int kLinesPerWheelStep = 3;
	static const int kDragDistance = 4;

	// Times in milliseconds
	static const Uint32 kCaretBlinkTime = 530;
	static const Uint32 kFirstRepeatDelay = 300;
	static const Uint32 kRepeatDelay = 50;

	static const float kPixelsPerPoint = 96.0f / 72.0f;
	static const char32_t kSecureCharacter = 0x25CF;

	// The colours of the light theme of Windows 10
	static const ImU32 kBackgroundColor = IM_COL32(255, 255, 255, 255);
	static const ImU32 kReadOnlyBackgroundColor = IM_COL32(240, 240, 240, 255);
	static const ImU32 kTextColor = IM_COL32(0, 0, 0, 255);
	static const ImU32 kPlaceholderColor = IM_COL32(109, 109, 109, 255);
	static const ImU32 kBorderColor = IM_COL32(122, 122, 122, 255);
	static const ImU32 kFocusColor = IM_COL32(0, 120, 215, 255);
	static const ImU32 kSelectedTextColor = IM_COL32(255, 255, 255, 255);
	static const ImU32 kScrollBarColor = IM_COL32(240, 240, 240, 255);
	static const ImU32 kThumbColor = IM_COL32(205, 205, 205, 255);
	static const ImU32 kPressedThumbColor = IM_COL32(96, 96, 96, 255);
	static const ImU32 kArrowColor = IM_COL32(96, 96, 96, 255);
	static const ImU32 kDisabledArrowColor = IM_COL32(191, 191, 191, 255);

	static const char* GetAlignmentName(LinuxTextEditor::Alignment alignment)
	{
		switch (alignment)
		{
		case LinuxTextEditor::Alignment::kCenter:
			return "center";
		case LinuxTextEditor::Alignment::kRight:
			return "right";
		default:
			return "left";
		}
	}

	static bool GetAlignmentFrom(const char* name, LinuxTextEditor::Alignment& outAlignment)
	{
		for (LinuxTextEditor::Alignment alignment : { LinuxTextEditor::Alignment::kLeft, LinuxTextEditor::Alignment::kCenter, LinuxTextEditor::Alignment::kRight })
		{
			if (strcmp(name, GetAlignmentName(alignment)) == 0)
			{
				outAlignment = alignment;
				return true;
			}
		}

		return false;
	}

	// The program itself runs in the "C" locale, so numbers in Lua keep their decimal point.
	static char32_t GetDecimalSeparator()
	{
		static char32_t separator = 0;

		if (!separator)
		{
			separator = '.';

			if (locale_t locale = newlocale(LC_NUMERIC_MASK | LC_CTYPE_MASK, "", (locale_t)0))
			{
				u32string name = LinuxTextEditor::Decode(nl_langinfo_l(RADIXCHAR, locale));
				freelocale(locale);

				if (!name.empty())
				{
					separator = name[0];
				}
			}
		}

		return separator;
	}

	LinuxTextBoxObject::LinuxTextBoxObject(const Rect& bounds, bool isSingleLine)
		: Super(bounds)
		, fIsSingleLine(isSingleLine)
		, fIsReadOnly(!isSingleLine)
		, fIsSecure(false)
		, fIsNumeric(false)
		, fIsDecimal(false)
		, fIsWithoutEmoji(false)
		, fIsFontSizeScaled(true)
		, fAlignment(LinuxTextEditor::Alignment::kLeft)
		, fHasBackground(true)
		, fHasTextColor(false)
		, fTextColor(kTextColor)
		, fIsPlaceholderNil(true)
		, fEditor(isSingleLine)
		, fReportedRevision(fEditor.GetRevision())
		, fIsShortcut(false)
		, fMenuCommand(MenuCommand::kNone)
		, fScrollX(0)
		, fFirstLine(0)
		, fCaretTime(0)
		, fMouseMode(MouseMode::kNone)
		, fPressedButtons(0)
		, fMouseX(0)
		, fMouseY(0)
		, fIsWordSelected(false)
		, fPressX(0)
		, fPressY(0)
		, fThumbGrabOffset(0)
		, fRepeatTime(0)
	{
		SetFont("", false, LinuxPlatform::kDesktopFontSize * GetPlatform().GetSimulatorZoomScale());
	}

	LinuxTextBoxObject::~LinuxTextBoxObject()
	{
	}

	bool LinuxTextBoxObject::Initialize()
	{
		UpdateNativeBounds();
		return Super::Initialize();
	}

	const LuaProxyVTable& LinuxTextBoxObject::ProxyVTable() const
	{
		return PlatformDisplayObject::GetTextFieldObjectProxyVTable();
	}

	LinuxPlatform& LinuxTextBoxObject::GetPlatform() const
	{
		return *app->GetPlatform();
	}

	bool LinuxTextBoxObject::HasFocus() const
	{
		return app->GetNativeFocus() == this;
	}

	//
	// Properties
	//

	int LinuxTextBoxObject::ValueForKey(lua_State* L, const char key[]) const
	{
		Rtt_ASSERT(key);

		int result = 1;
		if (strcmp("text", key) == 0)
		{
			lua_pushstring(L, fEditor.GetText().c_str());
		}
		else if (strcmp("size", key) == 0)
		{
			lua_pushnumber(L, GetFontSizeFromPixels(fFont->GetPixelSize()));
		}
		else if (strcmp("font", key) == 0)
		{
			Rtt_Allocator* allocator = LuaContext::GetRuntime(L)->GetAllocator();
			float size = GetFontSizeFromPixels(fFont->GetPixelSize());
			result = LuaLibNative::PushFont(L, Rtt_NEW(allocator, LinuxFont(*allocator, fFont->GetName().c_str(), size, fFont->IsBold())));
		}
		else if (strcmp("isFontSizeScaled", key) == 0)
		{
			lua_pushboolean(L, fIsFontSizeScaled);
		}
		else if (strcmp("resizeFontToFitHeight", key) == 0 && fIsSingleLine)
		{
			lua_pushcfunction(L, ResizeFontToFitHeight);
		}
		else if (strcmp("resizeHeightToFitFont", key) == 0 && fIsSingleLine)
		{
			lua_pushcfunction(L, ResizeHeightToFitFont);
		}
		else if (strcmp("setReturnKey", key) == 0)
		{
			lua_pushcfunction(L, SetReturnKey);
		}
		else if (strcmp("setTextColor", key) == 0)
		{
			lua_pushcfunction(L, SetTextColor);
		}
		else if (strcmp("setSelection", key) == 0)
		{
			lua_pushcfunction(L, SetSelection);
		}
		else if (strcmp("getSelection", key) == 0)
		{
			lua_pushcfunction(L, GetSelection);
		}
		else if (strcmp("align", key) == 0)
		{
			lua_pushstring(L, GetAlignmentName(fAlignment));
		}
		else if (strcmp("isSecure", key) == 0 && fIsSingleLine)
		{
			lua_pushboolean(L, fIsSecure);
		}
		else if (strcmp("inputType", key) == 0 && fIsSingleLine)
		{
			lua_pushstring(L, fIsNumeric ? "number" : "default");
		}
		else if (strcmp("isEditable", key) == 0 && !fIsSingleLine)
		{
			lua_pushboolean(L, !fIsReadOnly);
		}
		else if (strcmp("hasBackground", key) == 0)
		{
			lua_pushboolean(L, fHasBackground);
		}
		else if (strcmp("margin", key) == 0)
		{
			lua_pushnumber(L, (kFrameSize + kTextInset) * GetContentScale());
		}
		else if (strcmp("placeholder", key) == 0)
		{
			if (fIsPlaceholderNil)
			{
				lua_pushnil(L);
			}
			else
			{
				lua_pushstring(L, fPlaceholder.c_str());
			}
		}
		else if (strcmp("autocorrectionType", key) == 0 || strcmp("spellCheckingType", key) == 0 || strcmp("clearButtonMode", key) == 0)
		{
			CoronaLuaWarning(L, "Native %s on Linux do not support the \"%s\" property.", fIsSingleLine ? "TextFields" : "TextBoxes", key);
			lua_pushnil(L);
		}
		else
		{
			result = Super::ValueForKey(L, key);
		}

		return result;
	}

	bool LinuxTextBoxObject::SetValueForKey(lua_State* L, const char key[], int valueIndex)
	{
		Rtt_ASSERT(key);

		const char* typeName = fIsSingleLine ? "TextField" : "TextBox";
		int valueType = lua_type(L, valueIndex);
		bool isValid = true;
		bool result = true;

		if (strcmp("text", key) == 0)
		{
			isValid = valueType == LUA_TSTRING;

			if (isValid)
			{
				fEditor.SetText(lua_tostring(L, valueIndex));
				SetReportedText();
				ScrollToCaret();
			}
		}
		else if (strcmp("size", key) == 0)
		{
			isValid = valueType == LUA_TNUMBER || valueType == LUA_TNIL;

			if (isValid)
			{
				SetFont(fFont->GetName(), fFont->IsBold(), GetPixelsFromFontSize((float)lua_tonumber(L, valueIndex)));
			}
		}
		else if (strcmp("font", key) == 0)
		{
			if (const LinuxFont* font = (const LinuxFont*)LuaLibNative::ToFont(L, valueIndex))
			{
				SetFont(font->Name(), font->IsBold(), GetPixelsFromFontSize(font->Size()));
			}
		}
		else if (strcmp("isFontSizeScaled", key) == 0)
		{
			isValid = valueType == LUA_TBOOLEAN;

			if (isValid)
			{
				fIsFontSizeScaled = lua_toboolean(L, valueIndex);
			}
		}
		else if (strcmp("isSecure", key) == 0)
		{
			isValid = valueType == LUA_TBOOLEAN || !fIsSingleLine;

			if (isValid && fIsSingleLine)
			{
				fIsSecure = lua_toboolean(L, valueIndex);
			}
		}
		else if (strcmp("align", key) == 0)
		{
			isValid = valueType == LUA_TSTRING;

			if (isValid && !GetAlignmentFrom(lua_tostring(L, valueIndex), fAlignment))
			{
				CoronaLuaError(L, "Native %s.%s was assigned unknown key \"%s\".", typeName, key, lua_tostring(L, valueIndex));
			}
		}
		else if (strcmp("inputType", key) == 0)
		{
			isValid = valueType == LUA_TSTRING || !fIsSingleLine;

			if (isValid && fIsSingleLine)
			{
				SetInputType(L, lua_tostring(L, valueIndex));
			}
		}
		else if (strcmp("isEditable", key) == 0)
		{
			isValid = valueType == LUA_TBOOLEAN || fIsSingleLine;

			if (isValid && !fIsSingleLine)
			{
				fIsReadOnly = !lua_toboolean(L, valueIndex);
			}
		}
		else if (strcmp("placeholder", key) == 0)
		{
			isValid = valueType == LUA_TSTRING || valueType == LUA_TNIL;

			if (isValid)
			{
				fIsPlaceholderNil = valueType == LUA_TNIL;
				fPlaceholder = fIsPlaceholderNil ? "" : lua_tostring(L, valueIndex);
			}
		}
		else if (strcmp("hasBackground", key) == 0)
		{
			// Like on macOS, any value is taken as true or false, and only the text field warns about other types.
			if (valueType != LUA_TBOOLEAN && fIsSingleLine)
			{
				CoronaLuaWarning(L, "Invalid value type was assigned to the native %s.%s property.", typeName, key);
			}

			fHasBackground = lua_toboolean(L, valueIndex);
		}
		else if (strcmp("autocorrectionType", key) == 0 || strcmp("spellCheckingType", key) == 0 || strcmp("clearButtonMode", key) == 0)
		{
			CoronaLuaWarning(L, "Native %s on Linux do not support the \"%s\" property.", fIsSingleLine ? "TextFields" : "TextBoxes", key);
		}
		else
		{
			result = Super::SetValueForKey(L, key, valueIndex);
		}

		if (!isValid)
		{
			CoronaLuaError(L, "Invalid value type was assigned to the native %s.%s property.", typeName, key);
		}

		return result;
	}

	void LinuxTextBoxObject::SetInputType(lua_State* L, const char* inputType)
	{
		// Like on Windows, "decimal" and "no-emoji" stay on when another type is set.
		if (strcmp("default", inputType) == 0)
		{
			fIsNumeric = false;
		}
		else if (strcmp("number", inputType) == 0)
		{
			fIsNumeric = true;
		}
		else if (strcmp("decimal", inputType) == 0)
		{
			fIsDecimal = true;
		}
		else if (strcmp("no-emoji", inputType) == 0)
		{
			fIsWithoutEmoji = true;
		}
		else
		{
			CoronaLuaWarning(L, "Native TextField.inputType key \"%s\" is not supported on Linux.", inputType);
		}
	}

	LinuxTextBoxObject* LinuxTextBoxObject::ToTextBox(lua_State* L)
	{
		PlatformDisplayObject* object = (PlatformDisplayObject*)LuaProxy::GetProxyableObject(L, 1);

		if (!object || &object->ProxyVTable() != &PlatformDisplayObject::GetTextFieldObjectProxyVTable())
		{
			return NULL;
		}

		return static_cast<LinuxTextBoxObject*>(object);
	}

	int LinuxTextBoxObject::SetTextColor(lua_State* L)
	{
		if (LinuxTextBoxObject* object = ToTextBox(L))
		{
			ColorUnion color;
			color.pixel = LuaLibDisplay::toColor(L, 2, object->IsByteColorRange());
			object->fHasTextColor = true;
			object->fTextColor = IM_COL32(color.rgba.r, color.rgba.g, color.rgba.b, color.rgba.a);
		}

		return 0;
	}

	int LinuxTextBoxObject::SetReturnKey(lua_State* L)
	{
		return 0;
	}

	int LinuxTextBoxObject::SetSelection(lua_State* L)
	{
		LinuxTextBoxObject* object = ToTextBox(L);

		if (object && lua_type(L, 2) == LUA_TNUMBER && lua_type(L, 3) == LUA_TNUMBER)
		{
			object->fEditor.SetSelection(Max((int)lua_tointeger(L, 2), 0), Max((int)lua_tointeger(L, 3), 0));
			object->fCaretTime = SDL_GetTicks();
		}

		return 0;
	}

	int LinuxTextBoxObject::GetSelection(lua_State* L)
	{
		LinuxTextBoxObject* object = ToTextBox(L);

		if (!object)
		{
			return 0;
		}

		int start, end;
		object->fEditor.GetSelection(start, end);
		lua_pushnumber(L, start);
		lua_pushnumber(L, end);
		return 2;
	}

	int LinuxTextBoxObject::ResizeFontToFitHeight(lua_State* L)
	{
		if (LinuxTextBoxObject* object = ToTextBox(L))
		{
			const LinuxTextFont& font = *object->fFont;
			int height = Max(object->GetClientArea().Height() - 2 * kTextInset, 0);
			object->SetFont(font.GetName(), font.IsBold(), font.GetPixelSizeForLineHeight(height));
		}

		return 0;
	}

	int LinuxTextBoxObject::ResizeHeightToFitFont(lua_State* L)
	{
		if (LinuxTextBoxObject* object = ToTextBox(L))
		{
			Rect bounds;
			object->GetSelfBounds(bounds);

			float height = object->fFont->GetLineHeight() + 2 * (kFrameSize + kTextInset);
			object->SetSelfBounds(Rtt_REAL_NEG_1, bounds.Height() * height / object->GetArea().Height());
		}

		return 0;
	}

	//
	// Font
	//

	float LinuxTextBoxObject::GetContentScale() const
	{
		return Rtt_RealToFloat(app->GetRuntime()->GetDisplay().GetSxUpright());
	}

	float LinuxTextBoxObject::GetPixelsFromFontSize(float size) const
	{
		if (size < 1)
		{
			return GetPlatform().GetStandardFontSize() * GetPlatform().GetSimulatorZoomScale();
		}

		return (fIsFontSizeScaled ? size / GetContentScale() : size * kPixelsPerPoint) * GetPlatform().GetSimulatorZoomScale();
	}

	float LinuxTextBoxObject::GetFontSizeFromPixels(float pixels) const
	{
		return (fIsFontSizeScaled ? pixels * GetContentScale() : pixels / kPixelsPerPoint) / GetPlatform().GetSimulatorZoomScale();
	}

	void LinuxTextBoxObject::SetFont(const string& name, bool isBold, float pixelSize)
	{
		if (!fFont || fFont->GetName() != name || fFont->IsBold() != isBold || fFont->GetPixelSize() != pixelSize)
		{
			// The editor compares fonts by their address, so the old one is deleted after it has seen the new one.
			unique_ptr<LinuxTextFont> previous = move(fFont);
			fFont.reset(new LinuxTextFont(name, isBold, pixelSize));
			UpdateLayout();
			ScrollToCaret();
		}
	}

	void LinuxTextBoxObject::OnViewScaled(float factor)
	{
		Super::OnViewScaled(factor);
		SetFont(fFont->GetName(), fFont->IsBold(), fFont->GetPixelSize() * factor);
	}

	//
	// Events
	//

	void LinuxTextBoxObject::OnGainedFocus()
	{
		fCaretTime = SDL_GetTicks();

		if (!fIsReadOnly)
		{
			DispatchEventWithTarget(UserInputEvent(UserInputEvent::kBegan));
		}

		if (fIsSingleLine)
		{
			fEditor.SelectAll();
		}
	}

	void LinuxTextBoxObject::OnLostFocus()
	{
		fComposition.clear();
		fIsShortcut = false;
		fMouseMode = MouseMode::kNone;
		fMenuCommand = MenuCommand::kNone;

		if (!fIsReadOnly)
		{
			DispatchEventWithTarget(UserInputEvent(UserInputEvent::kEnded));
		}
	}

	void LinuxTextBoxObject::SetReportedText()
	{
		fReportedText = fEditor.GetText();
		fReportedRevision = fEditor.GetRevision();
	}

	void LinuxTextBoxObject::OnTextChanged()
	{
		ScrollToCaret();

		if (fReportedRevision == fEditor.GetRevision())
		{
			return;
		}

		string previousText = fReportedText;
		SetReportedText();

		// A copy, because the listener can set another text
		string text = fReportedText;

		if (text == previousText)
		{
			return;
		}

		// Windows reports every change as if the whole text was replaced. It counts UTF-16 units, but cuts the new
		// characters after as many bytes of UTF-8.
		string newCharacters = text.substr(0, fEditor.GetLengthOf(text));
		DispatchEventWithTarget(UserInputEvent(0, fEditor.GetLengthOf(previousText), newCharacters.c_str(), previousText.c_str(), text.c_str()));
	}

	bool LinuxTextBoxObject::IsAccepted(char32_t code) const
	{
		bool isDigit = code >= '0' && code <= '9';

		if (fIsNumeric && !isDigit)
		{
			return false;
		}

		if (fIsDecimal)
		{
			char32_t separator = GetDecimalSeparator();
			return isDigit || (code == separator && fEditor.GetCharacters().find(separator) == u32string::npos);
		}

		// The characters Windows needs two units for, where the emoji are
		return !fIsWithoutEmoji || code <= 0xFFFF;
	}

	void LinuxTextBoxObject::OnTextInput(const char* text)
	{
		fComposition.clear();

		// Every character is an event of its own, also when an input method enters several at once.
		for (char32_t code : LinuxTextEditor::Decode(text))
		{
			if (fIsReadOnly || !HasFocus())
			{
				return;
			}

			if (IsAccepted(code))
			{
				fEditor.Insert(LinuxTextEditor::Encode(u32string(1, code)));
				OnTextChanged();
			}
		}
	}

	void LinuxTextBoxObject::Copy() const
	{
		if (!fIsSecure && fEditor.HasSelection())
		{
			SDL_SetClipboardText(fEditor.GetSelectedText().c_str());
		}
	}

	void LinuxTextBoxObject::Paste()
	{
		char* text = SDL_GetClipboardText();

		if (text)
		{
			fEditor.Insert(text);
			SDL_free(text);
		}
	}

	static SDL_Keycode GetEditingKey(const SDL_Keysym& key)
	{
		// The number pad moves the caret while Num Lock is off.
		if (!(key.mod & KMOD_NUM))
		{
			switch (key.sym)
			{
			case SDLK_KP_0: return SDLK_INSERT;
			case SDLK_KP_1: return SDLK_END;
			case SDLK_KP_2: return SDLK_DOWN;
			case SDLK_KP_3: return SDLK_PAGEDOWN;
			case SDLK_KP_4: return SDLK_LEFT;
			case SDLK_KP_6: return SDLK_RIGHT;
			case SDLK_KP_7: return SDLK_HOME;
			case SDLK_KP_8: return SDLK_UP;
			case SDLK_KP_9: return SDLK_PAGEUP;
			case SDLK_KP_PERIOD: return SDLK_DELETE;
			}
		}

		// The shortcuts keep their place on keyboards without Latin letters.
		if (key.sym > 0x7F && key.scancode >= SDL_SCANCODE_A && key.scancode <= SDL_SCANCODE_Z)
		{
			return SDLK_a + (key.scancode - SDL_SCANCODE_A);
		}

		return key.sym;
	}

	// AltGr, which types characters, can arrive as Ctrl and Alt.
	static bool IsCtrlDown(const SDL_Keysym& key)
	{
		return (key.mod & KMOD_CTRL) && !(key.mod & KMOD_ALT);
	}

	static bool IsMenuKeyDown(const SDL_Keysym& key)
	{
		return (key.mod & (KMOD_LALT | KMOD_GUI)) && !(key.mod & KMOD_CTRL);
	}

	void LinuxTextBoxObject::OnKeyDown(const SDL_Keysym& key)
	{
		typedef LinuxTextEditor::Movement Movement;

		bool isShift = key.mod & KMOD_SHIFT;
		bool isCtrl = IsCtrlDown(key);
		SDL_Keycode code = GetEditingKey(key);

		if (IsMenuKeyDown(key))
		{
			return;
		}

		UpdateLayout();
		fCaretTime = SDL_GetTicks();

		switch (code)
		{
		case SDLK_LEFT:
			fEditor.MoveCaret(isCtrl ? Movement::kPreviousWord : Movement::kPreviousCharacter, isShift);
			break;

		case SDLK_RIGHT:
			fEditor.MoveCaret(isCtrl ? Movement::kNextWord : Movement::kNextCharacter, isShift);
			break;

		case SDLK_UP:
			fEditor.MoveCaret(Movement::kPreviousLine, isShift);
			break;

		case SDLK_DOWN:
			fEditor.MoveCaret(Movement::kNextLine, isShift);
			break;

		case SDLK_PAGEUP:
			fEditor.MoveCaret(Movement::kPreviousPage, isShift);
			break;

		case SDLK_PAGEDOWN:
			fEditor.MoveCaret(Movement::kNextPage, isShift);
			break;

		case SDLK_HOME:
			fEditor.MoveCaret(isCtrl ? Movement::kTextStart : Movement::kLineStart, isShift);
			break;

		case SDLK_END:
			fEditor.MoveCaret(isCtrl ? Movement::kTextEnd : Movement::kLineEnd, isShift);
			break;

		case SDLK_TAB:
			app->MoveNativeFocus(isShift);
			return;

		case SDLK_RETURN:
		case SDLK_KP_ENTER:
			if (fIsSingleLine)
			{
				DispatchEventWithTarget(UserInputEvent(UserInputEvent::kSubmitted));
				return;
			}

			if (!fIsReadOnly)
			{
				fEditor.Insert("\n");
			}
			break;

		case SDLK_BACKSPACE:
			if (!fIsReadOnly)
			{
				fEditor.Delete(isCtrl ? Movement::kPreviousWord : Movement::kPreviousCharacter);
			}
			break;

		case SDLK_DELETE:
			if (isShift)
			{
				Copy();
			}

			if (!fIsReadOnly && (!isShift || (fEditor.HasSelection() && !fIsSecure)))
			{
				fEditor.Delete(isCtrl ? Movement::kLineEnd : Movement::kNextCharacter);
			}
			break;

		case SDLK_INSERT:
			if (isCtrl)
			{
				Copy();
			}
			else if (isShift && !fIsReadOnly)
			{
				Paste();
			}
			break;

		case SDLK_a:
			if (isCtrl)
			{
				fEditor.SelectAll();
			}
			return;

		case SDLK_c:
			if (isCtrl)
			{
				Copy();
			}
			return;

		case SDLK_x:
			if (!isCtrl || !fEditor.HasSelection() || fIsSecure)
			{
				return;
			}

			Copy();

			if (!fIsReadOnly)
			{
				fEditor.Delete(Movement::kNextCharacter);
			}
			break;

		case SDLK_v:
			if (!isCtrl || fIsReadOnly)
			{
				return;
			}

			Paste();
			break;

		case SDLK_z:
			if (!isCtrl || fIsReadOnly)
			{
				return;
			}

			fEditor.Undo();
			break;

		default:
			return;
		}

		OnTextChanged();
	}

	void LinuxTextBoxObject::DrawMenu()
	{
		bool hasSelection = fEditor.HasSelection();
		int start, end;
		fEditor.GetSelection(start, end);

		bool isEnterPressed = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);

		// The first entry is focused from the start, but shows it only after an arrow key.
		bool isEntryAccepted = isEnterPressed && !GImGui->NavDisableHighlight;

		auto addItem = [this, isEntryAccepted](const char* label, MenuCommand command, bool isEnabled)
		{
			bool isChosen = ImGui::MenuItem(label, NULL, false, isEnabled);

			// ImGui itself chooses an entry only with the space key.
			if (isEnabled && isEntryAccepted && ImGui::IsItemFocused())
			{
				ImGui::CloseCurrentPopup();
				isChosen = true;
			}

			if (isChosen)
			{
				fMenuCommand = command;
			}
		};

		addItem("Undo", MenuCommand::kUndo, !fIsReadOnly && fEditor.CanUndo());
		ImGui::Separator();
		addItem("Cut", MenuCommand::kCut, !fIsReadOnly && hasSelection && !fIsSecure);
		addItem("Copy", MenuCommand::kCopy, hasSelection && !fIsSecure);
		addItem("Paste", MenuCommand::kPaste, !fIsReadOnly && SDL_HasClipboardText());
		addItem("Delete", MenuCommand::kDelete, !fIsReadOnly && hasSelection);
		ImGui::Separator();
		addItem("Select All", MenuCommand::kSelectAll, start > 0 || end < fEditor.GetLength());
	}

	void LinuxTextBoxObject::OnFrame()
	{
		MenuCommand command = fMenuCommand;
		fMenuCommand = MenuCommand::kNone;

		if (command == MenuCommand::kNone)
		{
			return;
		}

		UpdateLayout();
		fCaretTime = SDL_GetTicks();

		switch (command)
		{
		case MenuCommand::kUndo:
			fEditor.Undo();
			break;

		case MenuCommand::kCut:
			Copy();
			fEditor.Delete(LinuxTextEditor::Movement::kNextCharacter);
			break;

		case MenuCommand::kCopy:
			Copy();
			return;

		case MenuCommand::kPaste:
			Paste();
			break;

		case MenuCommand::kDelete:
			fEditor.Delete(LinuxTextEditor::Movement::kNextCharacter);
			break;

		default:
			fEditor.SelectAll();
			return;
		}

		OnTextChanged();
	}

	bool LinuxTextBoxObject::ProcessKeyboardEvent(const SDL_Event& evt)
	{
		switch (evt.type)
		{
		case SDL_KEYDOWN:
			fIsShortcut = IsCtrlDown(evt.key.keysym) || IsMenuKeyDown(evt.key.keysym);
			OnKeyDown(evt.key.keysym);
			break;

		case SDL_KEYUP:
			fIsShortcut = false;
			break;

		case SDL_TEXTINPUT:
			// SDL sends "-" for Ctrl and minus.
			if (fIsShortcut)
			{
				break;
			}

			UpdateLayout();
			fCaretTime = SDL_GetTicks();
			OnTextInput(evt.text.text);
			break;

		case SDL_TEXTEDITING:
			fComposition = fIsReadOnly ? U"" : LinuxTextEditor::Decode(evt.edit.text);
			break;
		}

		return true;
	}

	bool LinuxTextBoxObject::GetCursorAt(int x, int y, SDL_SystemCursor& outCursor) const
	{
		if (!IsNativeVisible() || !GetArea().Contains(x, y))
		{
			return false;
		}

		outCursor = GetClientArea().Contains(x, y) ? SDL_SYSTEM_CURSOR_IBEAM : SDL_SYSTEM_CURSOR_ARROW;
		return true;
	}

	bool LinuxTextBoxObject::ProcessEvent(const SDL_Event& evt)
	{
		if (!IsNativeVisible() || app->IsSuspended())
		{
			fPressedButtons = 0;
			fMouseMode = MouseMode::kNone;
			return false;
		}

		switch (evt.type)
		{
		case SDL_MOUSEBUTTONDOWN:
			fMouseX = evt.button.x;
			fMouseY = evt.button.y - app->GetMenuHeight();

			if (!fPressedButtons && !GetArea().Contains(fMouseX, fMouseY))
			{
				return false;
			}

			fPressedButtons |= SDL_BUTTON(evt.button.button);
			OnMouseDown(evt.button);
			return true;

		case SDL_MOUSEBUTTONUP:
			if (!(fPressedButtons & SDL_BUTTON(evt.button.button)))
			{
				return false;
			}

			fPressedButtons &= ~SDL_BUTTON(evt.button.button);

			if (evt.button.button == SDL_BUTTON_LEFT)
			{
				fMouseMode = MouseMode::kNone;
			}
			else if (evt.button.button == SDL_BUTTON_RIGHT && HasFocus() && GetClientArea().Contains(evt.button.x, evt.button.y - app->GetMenuHeight()))
			{
				app->OpenNativeMenu();
			}
			return true;

		case SDL_MOUSEMOTION:
			fMouseX = evt.motion.x;
			fMouseY = evt.motion.y - app->GetMenuHeight();

			if (evt.motion.state == 0)
			{
				// The button was released over an alert or a dialog.
				fPressedButtons = 0;
				fMouseMode = MouseMode::kNone;
			}

			if (fPressedButtons)
			{
				OnMouseDrag();
				return true;
			}

			// A touch that began outside goes on over the box.
			return evt.motion.state == 0 && GetArea().Contains(fMouseX, fMouseY);

		case SDL_MOUSEWHEEL:
		{
			int x, y;
			SDL_GetMouseState(&x, &y);

			if (!GetArea().Contains(x, y - app->GetMenuHeight()))
			{
				return false;
			}

			UpdateLayout();
			ScrollTo(fFirstLine - evt.wheel.y * kLinesPerWheelStep);
			return true;
		}

		case SDL_FINGERDOWN:
		{
			// SDL also sends a touch as a mouse press, which is the one that is handled.
			int width, height;
			SDL_GetWindowSize(SDL_GetWindowFromID(evt.tfinger.windowID), &width, &height);
			return GetArea().Contains((int)(evt.tfinger.x * width), (int)(evt.tfinger.y * height) - app->GetMenuHeight());
		}
		}

		return false;
	}

	void LinuxTextBoxObject::OnMouseDown(const SDL_MouseButtonEvent& button)
	{
		if (button.button != SDL_BUTTON_LEFT && button.button != SDL_BUTTON_RIGHT)
		{
			return;
		}

		UpdateLayout();

		if (button.button == SDL_BUTTON_LEFT && !fIsSingleLine && GetScrollBar().area.Contains(fMouseX, fMouseY))
		{
			PressScrollBar();
			return;
		}

		bool hadFocus = HasFocus();
		app->SetNativeFocus(this);

		if (!HasFocus() || button.button != SDL_BUTTON_LEFT)
		{
			return;
		}

		UpdateLayout();
		fMouseMode = MouseMode::kSelecting;
		fRepeatTime = SDL_GetTicks() + kRepeatDelay;
		MoveCaretToMouse(hadFocus && (SDL_GetModState() & KMOD_SHIFT));

		fIsWordSelected = button.clicks == 2;

		if (fIsWordSelected)
		{
			fPressX = fMouseX;
			fPressY = fMouseY;
			fEditor.SelectWord();
		}
	}

	void LinuxTextBoxObject::OnMouseDrag()
	{
		UpdateLayout();

		if (fMouseMode == MouseMode::kSelecting)
		{
			// A hand that shakes during a double click does not mean to change the selected word.
			if (fIsWordSelected && abs(fMouseX - fPressX) < kDragDistance && abs(fMouseY - fPressY) < kDragDistance)
			{
				return;
			}

			fIsWordSelected = false;
			MoveCaretToMouse(true);
		}
		else if (fMouseMode == MouseMode::kDraggingThumb)
		{
			ScrollBar bar = GetScrollBar();
			int range = bar.area.Height() - 2 * bar.arrowHeight - bar.thumbHeight;
			int hiddenLineCount = (int)fEditor.GetLines().size() - GetVisibleLineCount();

			if (range > 0)
			{
				float position = fMouseY - fThumbGrabOffset - bar.area.top - bar.arrowHeight;
				ScrollTo((int)lroundf(position * hiddenLineCount / range));
			}
		}
	}

	void LinuxTextBoxObject::PressScrollBar()
	{
		ScrollBar bar = GetScrollBar();

		if (bar.thumbHeight == 0)
		{
			return;
		}

		if (fMouseMode == MouseMode::kNone)
		{
			if (fMouseY >= bar.thumbTop && fMouseY < bar.thumbTop + bar.thumbHeight)
			{
				fMouseMode = MouseMode::kDraggingThumb;
				fThumbGrabOffset = fMouseY - bar.thumbTop;
				return;
			}

			fMouseMode = MouseMode::kScrolling;
			fRepeatTime = SDL_GetTicks() + kFirstRepeatDelay;
		}

		if (fMouseY < bar.area.top + bar.arrowHeight)
		{
			ScrollTo(fFirstLine - 1);
		}
		else if (fMouseY >= bar.area.bottom - bar.arrowHeight)
		{
			ScrollTo(fFirstLine + 1);
		}
		else if (fMouseY < bar.thumbTop)
		{
			ScrollTo(fFirstLine - GetVisibleLineCount());
		}
		else if (fMouseY >= bar.thumbTop + bar.thumbHeight)
		{
			ScrollTo(fFirstLine + GetVisibleLineCount());
		}
	}

	void LinuxTextBoxObject::MoveCaretToMouse(bool isSelecting)
	{
		Area area = GetTextArea();
		int y = fMouseY - area.top;

		// Rounds down for a mouse above the text, where one more line comes into view.
		int line = fFirstLine + (int)floorf((float)y / fFont->GetLineHeight());

		if (y >= area.Height())
		{
			line = min(line, fFirstLine + GetVisibleLineCount());
		}

		fEditor.MoveCaretTo(fMouseX - area.left + fScrollX, fIsSingleLine ? 0 : max(line, max(fFirstLine - 1, 0)) * fFont->GetLineHeight(), isSelecting);
		fCaretTime = SDL_GetTicks();
		ScrollToCaret();
	}

	//
	// Layout
	//

	LinuxTextBoxObject::Area LinuxTextBoxObject::GetArea() const
	{
		return { (int)fNativeBounds.xMin, (int)fNativeBounds.yMin, (int)fNativeBounds.xMax, (int)fNativeBounds.yMax };
	}

	LinuxTextBoxObject::Area LinuxTextBoxObject::GetClientArea() const
	{
		Area area = GetArea();
		area.left += kFrameSize;
		area.top += kFrameSize;
		area.right -= kFrameSize;
		area.bottom -= kFrameSize;

		if (!fIsSingleLine && area.Width() > kScrollBarWidth)
		{
			area.right -= kScrollBarWidth;
		}

		return area;
	}

	LinuxTextBoxObject::Area LinuxTextBoxObject::GetTextArea() const
	{
		Area area = GetClientArea();
		int inset = kTextInset + fFont->GetAverageCharacterWidth() / 2;
		area.left += inset;
		area.top += kTextInset;
		area.right -= inset;
		return area;
	}

	LinuxTextBoxObject::ScrollBar LinuxTextBoxObject::GetScrollBar() const
	{
		Area client = GetClientArea();
		ScrollBar bar = {};
		bar.area = { client.right, client.top, GetArea().right - kFrameSize, client.bottom };
		bar.arrowHeight = min(kScrollBarWidth, bar.area.Height() / 2);

		int lineCount = (int)fEditor.GetLines().size();
		int visibleLineCount = GetVisibleLineCount();
		int trackHeight = bar.area.Height() - 2 * bar.arrowHeight;

		if (lineCount > visibleLineCount && trackHeight > kMinThumbHeight)
		{
			bar.thumbHeight = max(trackHeight * visibleLineCount / lineCount, kMinThumbHeight);
			bar.thumbTop = bar.area.top + bar.arrowHeight + (trackHeight - bar.thumbHeight) * fFirstLine / (lineCount - visibleLineCount);
		}

		return bar;
	}

	int LinuxTextBoxObject::GetVisibleLineCount() const
	{
		return max(GetTextArea().Height() / fFont->GetLineHeight(), 1);
	}

	void LinuxTextBoxObject::UpdateLayout()
	{
		fEditor.SetLayout(fFont.get(), GetTextArea().Width(), GetVisibleLineCount(), fAlignment, fIsSecure ? kSecureCharacter : 0);
		ScrollTo(fFirstLine);
	}

	void LinuxTextBoxObject::ScrollTo(int line)
	{
		int lastFirstLine = (int)fEditor.GetLines().size() - GetVisibleLineCount();
		fFirstLine = fIsSingleLine ? 0 : max(0, min(line, lastFirstLine));
	}

	void LinuxTextBoxObject::ScrollToCaret()
	{
		UpdateLayout();

		if (!fIsSingleLine)
		{
			int line = (int)fEditor.GetCaretLine();
			ScrollTo(line < fFirstLine ? line : max(fFirstLine, line - GetVisibleLineCount() + 1));
			return;
		}

		// A column for the caret after the last character
		int width = GetTextArea().Width() - 1;
		int caretX = fEditor.GetCaretX();

		if (caretX < fScrollX)
		{
			// Shows some of the text before the caret.
			fScrollX = caretX - width / 4;
		}
		else if (caretX > fScrollX + width)
		{
			fScrollX = caretX - width;
		}

		fScrollX = max(0, min(fScrollX, fEditor.GetLines()[0].width - width));
	}

	//
	// Drawing
	//

	static ImVec2 ToWindow(int x, int y)
	{
		return ImVec2((float)x, (float)(y + app->GetMenuHeight()));
	}

	int LinuxTextBoxObject::AddGlyphs(vector<DrawnGlyph>& glyphs, const u32string& text, int x, int baseline, ImU32 color)
	{
		for (char32_t code : text)
		{
			fFont->PrepareGlyph(code);
			glyphs.push_back({ code, x, baseline, color });
			x += fEditor.GetCharacterWidth(code, 0);
		}

		return x;
	}

	void LinuxTextBoxObject::DrawPlaceholder(vector<DrawnGlyph>& glyphs)
	{
		Area area = fIsSingleLine ? GetTextArea() : GetClientArea();
		u32string text = LinuxTextEditor::Decode(fPlaceholder.c_str());
		int baseline = area.top + fFont->GetAscent();

		for (size_t begin = 0; begin <= text.size() && baseline - fFont->GetAscent() < area.bottom; )
		{
			size_t end = fIsSingleLine ? text.size() : min(text.find(U'\n', begin), text.size());
			u32string line = text.substr(begin, end - begin);
			int width = 0;

			for (char32_t code : line)
			{
				width += fEditor.GetCharacterWidth(code, 0);
			}

			int space = area.Width() - width;
			int x = area.left + (fAlignment == LinuxTextEditor::Alignment::kLeft ? 0 : fAlignment == LinuxTextEditor::Alignment::kCenter ? space / 2 : space);

			AddGlyphs(glyphs, line, x, baseline, kPlaceholderColor);
			baseline += fFont->GetLineHeight();
			begin = end + 1;
		}
	}

	void LinuxTextBoxObject::DrawLines(ImDrawList& drawList, vector<DrawnGlyph>& glyphs)
	{
		Area area = GetTextArea();
		Area client = GetClientArea();
		int lineHeight = fFont->GetLineHeight();
		int top = area.top;
		size_t selectionBegin = HasFocus() ? fEditor.GetSelectionBegin() : 0;
		size_t selectionEnd = HasFocus() ? fEditor.GetSelectionEnd() : 0;
		const vector<LinuxTextEditor::Line>& lines = fEditor.GetLines();

		for (size_t i = fFirstLine; i < lines.size() && top < client.bottom; i++)
		{
			int position = 0;
			int lineX = area.left + fEditor.GetLineX(lines[i]) - fScrollX;

			for (size_t index = lines[i].begin; index < lines[i].end && lineX + position < client.right; index++)
			{
				char32_t code = fEditor.GetShownCharacter(index);
				int width = fEditor.GetCharacterWidth(code, position);
				int x = lineX + position;
				position += width;

				if (x + width < client.left - width)
				{
					continue;
				}

				bool isSelected = index >= selectionBegin && index < selectionEnd;

				if (isSelected)
				{
					drawList.AddRectFilled(ToWindow(x, top), ToWindow(x + width, top + lineHeight), kFocusColor);
				}

				fFont->PrepareGlyph(code);
				glyphs.push_back({ code, x, top + fFont->GetAscent(), isSelected ? kSelectedTextColor : fTextColor });
			}

			top += lineHeight;
		}
	}

	void LinuxTextBoxObject::DrawCaret(ImDrawList& drawList, vector<DrawnGlyph>& glyphs)
	{
		Area area = GetTextArea();
		int lineHeight = fFont->GetLineHeight();
		int x = area.left + fEditor.GetCaretX() - fScrollX;
		int top = area.top + ((int)fEditor.GetCaretLine() - fFirstLine) * lineHeight;

		// Input methods open their list of candidates there.
		ImVec2 position = ToWindow(x, top);
		SDL_Rect inputRect = { (int)position.x, (int)position.y, 1, lineHeight };
		SDL_SetTextInputRect(&inputRect);

		if (!fComposition.empty())
		{
			int begin = x;
			u32string shown = fIsSecure ? u32string(fComposition.size(), kSecureCharacter) : fComposition;
			x = AddGlyphs(glyphs, shown, x, top + fFont->GetAscent(), fTextColor);

			if (fHasBackground)
			{
				drawList.AddRectFilled(ToWindow(begin, top), ToWindow(x, top + lineHeight), kBackgroundColor);
			}

			drawList.AddRectFilled(ToWindow(begin, top + lineHeight - 1), ToWindow(x, top + lineHeight), fTextColor);
		}

		if ((SDL_GetTicks() - fCaretTime) / kCaretBlinkTime % 2 == 0)
		{
			// On the art of a game, only the colour of the text is sure to be visible.
			drawList.AddRectFilled(ToWindow(x, top), ToWindow(x + 1, top + lineHeight), fHasBackground ? kTextColor : fTextColor | IM_COL32_A_MASK);
		}
	}

	void LinuxTextBoxObject::DrawScrollBar(ImDrawList& drawList) const
	{
		ScrollBar bar = GetScrollBar();

		// Without a background, the bar is hidden while all lines fit, like on macOS.
		if (bar.area.Width() == 0 || (!fHasBackground && bar.thumbHeight == 0))
		{
			return;
		}

		drawList.AddRectFilled(ToWindow(bar.area.left, bar.area.top), ToWindow(bar.area.right, bar.area.bottom), kScrollBarColor);

		ImU32 arrowColor = bar.thumbHeight > 0 ? kArrowColor : kDisabledArrowColor;
		int center = (bar.area.left + bar.area.right) / 2;
		int upper = bar.area.top + bar.arrowHeight / 2;
		int lower = bar.area.bottom - bar.arrowHeight / 2;

		drawList.AddTriangleFilled(ToWindow(center, upper - 2), ToWindow(center + 4, upper + 2), ToWindow(center - 4, upper + 2), arrowColor);
		drawList.AddTriangleFilled(ToWindow(center, lower + 2), ToWindow(center - 4, lower - 2), ToWindow(center + 4, lower - 2), arrowColor);

		if (bar.thumbHeight > 0)
		{
			ImU32 color = fMouseMode == MouseMode::kDraggingThumb ? kPressedThumbColor : kThumbColor;
			drawList.AddRectFilled(ToWindow(bar.area.left, bar.thumbTop), ToWindow(bar.area.right, bar.thumbTop + bar.thumbHeight), color);
		}
	}

	void LinuxTextBoxObject::Draw()
	{
		if (!IsNativeVisible())
		{
			return;
		}

		UpdateLayout();

		if (app->IsActivityIndicatorVisible())
		{
			fMouseMode = MouseMode::kNone;
		}

		if (fMouseMode != MouseMode::kNone && SDL_TICKS_PASSED(SDL_GetTicks(), fRepeatTime))
		{
			fRepeatTime = SDL_GetTicks() + kRepeatDelay;

			if (fMouseMode == MouseMode::kScrolling)
			{
				PressScrollBar();
			}
			else if (fMouseMode == MouseMode::kSelecting && !fIsWordSelected && !GetTextArea().Contains(fMouseX, fMouseY))
			{
				MoveCaretToMouse(true);
			}
		}

		// Menus and other windows of ImGui stay in front of this list.
		ImDrawList& drawList = *ImGui::GetBackgroundDrawList();
		Area area = GetArea();
		Area client = GetClientArea();
		bool hasFocus = HasFocus();

		if (fHasBackground)
		{
			drawList.AddRectFilled(ToWindow(area.left, area.top), ToWindow(area.right, area.bottom), hasFocus ? kFocusColor : kBorderColor);
			drawList.AddRectFilled(ToWindow(area.left + 1, area.top + 1), ToWindow(area.right - 1, area.bottom - 1), fIsReadOnly && !fHasTextColor ? kReadOnlyBackgroundColor : kBackgroundColor);
		}

		vector<DrawnGlyph> glyphs;
		fFont->BeginFrame();

		// The placeholder of a text box has no space around it.
		bool hasPlaceholder = fEditor.GetCharacters().empty() && !hasFocus;
		Area textArea = hasPlaceholder && !fIsSingleLine ? client : GetTextArea();
		drawList.PushClipRect(ToWindow(textArea.left - 1, client.top), ToWindow(textArea.right + 1, client.bottom), true);

		if (hasPlaceholder)
		{
			DrawPlaceholder(glyphs);
		}

		DrawLines(drawList, glyphs);

		if (hasFocus)
		{
			DrawCaret(drawList, glyphs);
		}

		fFont->UpdateTexture();

		for (const DrawnGlyph& glyph : glyphs)
		{
			fFont->DrawGlyph(drawList, glyph.code, (float)glyph.x, (float)(glyph.baseline + app->GetMenuHeight()), glyph.color);
		}

		drawList.PopClipRect();

		if (!fIsSingleLine)
		{
			DrawScrollBar(drawList);
		}
	}
}; // namespace Rtt
