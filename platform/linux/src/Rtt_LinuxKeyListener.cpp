#include "Rtt_KeyName.h"
#include "Rtt_LinuxApp.h"

using namespace std;

namespace Rtt
{

	// The names that the Windows engine gives to the same keys
	static const map<SDL_Keycode, const char*> kKeyNames
	{
		{SDLK_a, KeyName::kA },
		{SDLK_b, KeyName::kB },
		{SDLK_c, KeyName::kC },
		{SDLK_d, KeyName::kD },
		{SDLK_e, KeyName::kE },
		{SDLK_f, KeyName::kF },
		{SDLK_g, KeyName::kG },
		{SDLK_h, KeyName::kH },
		{SDLK_i, KeyName::kI },
		{SDLK_j, KeyName::kJ },
		{SDLK_k, KeyName::kK },
		{SDLK_l, KeyName::kL },
		{SDLK_m, KeyName::kM },
		{SDLK_n, KeyName::kN },
		{SDLK_o, KeyName::kO },
		{SDLK_p, KeyName::kP },
		{SDLK_q, KeyName::kQ },
		{SDLK_r, KeyName::kR },
		{SDLK_s, KeyName::kS },
		{SDLK_t, KeyName::kT },
		{SDLK_u, KeyName::kU },
		{SDLK_v, KeyName::kV },
		{SDLK_w, KeyName::kW },
		{SDLK_x, KeyName::kX },
		{SDLK_y, KeyName::kY },
		{SDLK_z, KeyName::kZ },
		{SDLK_0, KeyName::k0 },
		{SDLK_1, KeyName::k1 },
		{SDLK_2, KeyName::k2 },
		{SDLK_3, KeyName::k3 },
		{SDLK_4, KeyName::k4 },
		{SDLK_5, KeyName::k5 },
		{SDLK_6, KeyName::k6 },
		{SDLK_7, KeyName::k7 },
		{SDLK_8, KeyName::k8 },
		{SDLK_9, KeyName::k9 },
		{SDLK_F1, KeyName::kF1 },
		{SDLK_F2, KeyName::kF2 },
		{SDLK_F3, KeyName::kF3 },
		{SDLK_F4, KeyName::kF4 },
		{SDLK_F5, KeyName::kF5 },
		{SDLK_F6, KeyName::kF6 },
		{SDLK_F7, KeyName::kF7 },
		{SDLK_F8, KeyName::kF8 },
		{SDLK_F9, KeyName::kF9 },
		{SDLK_F10, KeyName::kF10 },
		{SDLK_F11, KeyName::kF11 },
		{SDLK_F12, KeyName::kF12 },
		{SDLK_F13, KeyName::kF13 },
		{SDLK_F14, KeyName::kF14 },
		{SDLK_F15, KeyName::kF15 },
		{SDLK_F16, KeyName::kF16 },
		{SDLK_F17, KeyName::kF17 },
		{SDLK_F18, KeyName::kF18 },
		{SDLK_F19, KeyName::kF19 },
		{SDLK_F20, KeyName::kF20 },
		{SDLK_F21, KeyName::kF21 },
		{SDLK_F22, KeyName::kF22 },
		{SDLK_F23, KeyName::kF23 },
		{SDLK_F24, KeyName::kF24 },
		{SDLK_PRINTSCREEN, KeyName::kPrintScreen},
		{SDLK_SCROLLLOCK, KeyName::kScrollLock},
		{SDLK_INSERT, KeyName::kInsert},
		{SDLK_HOME, KeyName::kHome},
		{SDLK_PAGEUP, KeyName::kPageUp},
		{SDLK_DELETE, KeyName::kDeleteForward},
		{SDLK_END, KeyName::kEnd},
		{SDLK_PAGEDOWN, KeyName::kPageDown},
		{SDLK_RIGHT, KeyName::kRight},
		{SDLK_LEFT, KeyName::kLeft},
		{SDLK_DOWN, KeyName::kDown},
		{SDLK_UP, KeyName::kUp},
		{SDLK_SPACE, KeyName::kSpace},
		{SDLK_ESCAPE, KeyName::kEscape},
		{SDLK_CAPSLOCK, KeyName::kCapsLock},
		{SDLK_TAB, KeyName::kTab},
		{SDLK_PAUSE, KeyName::kMediaPause},
		{SDLK_CANCEL, KeyName::kBreak},
		{SDLK_CLEAR, KeyName::kClear},

		{SDLK_BACKQUOTE, KeyName::kBackTick},
		{SDLK_MINUS, KeyName::kMinus},
		{SDLK_EQUALS, KeyName::kPlus},
		{SDLK_PLUS, KeyName::kPlus},
		{SDLK_LEFTBRACKET, KeyName::kLeftBracket},
		{SDLK_RIGHTBRACKET, KeyName::kRightBracket},
		{SDLK_BACKSLASH, KeyName::kBackSlash},
		{SDLK_SEMICOLON, KeyName::kSemicolon},
		{SDLK_QUOTE, KeyName::kApostrophe},
		{SDLK_COMMA, KeyName::kComma},
		{SDLK_PERIOD, KeyName::kPeriod},
		{SDLK_SLASH, KeyName::kForwardSlash},

		{SDLK_LCTRL, KeyName::kLeftControl},
		{SDLK_LSHIFT, KeyName::kLeftShift},
		{SDLK_LALT, KeyName::kLeftAlt},
		{SDLK_LGUI, KeyName::kLeftCommand},
		{SDLK_RCTRL, KeyName::kRightControl},
		{SDLK_RSHIFT, KeyName::kRightShift},
		{SDLK_RALT, KeyName::kRightAlt},
		{SDLK_RGUI, KeyName::kRightCommand},

		{SDLK_NUMLOCKCLEAR, KeyName::kNumLock},
		{SDLK_KP_DIVIDE, KeyName::kNumPadDivide},
		{SDLK_KP_MULTIPLY, KeyName::kNumPadMultiply},
		{SDLK_KP_MINUS, KeyName::kNumPadSubtract},
		{SDLK_KP_PLUS, KeyName::kNumPadAdd},
		{SDLK_KP_ENTER, KeyName::kEnter},
		{SDLK_KP_1, KeyName::kNumPad1},
		{SDLK_KP_2, KeyName::kNumPad2},
		{SDLK_KP_3, KeyName::kNumPad3},
		{SDLK_KP_4, KeyName::kNumPad4},
		{SDLK_KP_5, KeyName::kNumPad5},
		{SDLK_KP_6, KeyName::kNumPad6},
		{SDLK_KP_7, KeyName::kNumPad7},
		{SDLK_KP_8, KeyName::kNumPad8},
		{SDLK_KP_9, KeyName::kNumPad9},
		{SDLK_KP_0, KeyName::kNumPad0},
		{SDLK_KP_PERIOD, KeyName::kNumPadPeriod },
		{SDLK_KP_COMMA, KeyName::kNumPadPeriod },
	
		{SDLK_RETURN, KeyName::kEnter },
		{SDLK_BACKSPACE, KeyName::kDeleteBack },

		{SDLK_AC_BACK, KeyName::kBack},
		{SDLK_AC_FORWARD, KeyName::kForward},
		{SDLK_AC_BOOKMARKS, KeyName::kBookmark},
		{SDLK_AC_SEARCH, KeyName::kSearch},
		{SDLK_MAIL, KeyName::kMail},
		{SDLK_MEDIASELECT, KeyName::kMusic},

		{SDLK_AUDIOPLAY, KeyName::kMediaPlayPause},
		{SDLK_AUDIOSTOP, KeyName::kMediaStop},
		{SDLK_AUDIONEXT, KeyName::kMediaNext},
		{SDLK_AUDIOPREV, KeyName::kMediaPrevious},
		{SDLK_VOLUMEUP, KeyName::kVolumeUp},
		{SDLK_VOLUMEDOWN, KeyName::kVolumeDown},
		{SDLK_AUDIOMUTE, KeyName::kVolumeMute},
		{SDLK_MUTE, KeyName::kVolumeMute}
	};

	/// The number pad without Num Lock
	static const map<SDL_Keycode, const char*> kNavigationKeyNames
	{
		{SDLK_KP_0, KeyName::kInsert},
		{SDLK_KP_1, KeyName::kEnd},
		{SDLK_KP_2, KeyName::kDown},
		{SDLK_KP_3, KeyName::kPageDown},
		{SDLK_KP_4, KeyName::kLeft},
		{SDLK_KP_5, KeyName::kClear},
		{SDLK_KP_6, KeyName::kRight},
		{SDLK_KP_7, KeyName::kHome},
		{SDLK_KP_8, KeyName::kUp},
		{SDLK_KP_9, KeyName::kPageUp},
		{SDLK_KP_PERIOD, KeyName::kDeleteForward},
		{SDLK_KP_COMMA, KeyName::kDeleteForward}
	};

	struct PunctuationKey
	{
		SDL_Scancode scancode;
		SDL_Keycode keycodeOnUSLayout;
		const char* nameOnNordicLayouts;
		const char* nameOnGermanLayout;
	};

	// Windows names the punctuation keys by numbers that each keyboard layout spreads over them in its own way.
	static const PunctuationKey kPunctuationKeys[] =
	{
		{ SDL_SCANCODE_GRAVE, SDLK_BACKQUOTE, KeyName::kBackSlash, KeyName::kBackSlash },
		{ SDL_SCANCODE_MINUS, SDLK_MINUS, KeyName::kPlus, KeyName::kLeftBracket },
		{ SDL_SCANCODE_EQUALS, SDLK_EQUALS, KeyName::kLeftBracket, KeyName::kRightBracket },
		{ SDL_SCANCODE_LEFTBRACKET, SDLK_LEFTBRACKET, KeyName::kRightBracket, KeyName::kSemicolon },
		{ SDL_SCANCODE_RIGHTBRACKET, SDLK_RIGHTBRACKET, KeyName::kSemicolon, KeyName::kPlus },
		{ SDL_SCANCODE_BACKSLASH, SDLK_BACKSLASH, KeyName::kForwardSlash, KeyName::kForwardSlash },
		{ SDL_SCANCODE_SEMICOLON, SDLK_SEMICOLON, KeyName::kBackTick, KeyName::kBackTick },
		{ SDL_SCANCODE_APOSTROPHE, SDLK_QUOTE, KeyName::kApostrophe, KeyName::kApostrophe },
		{ SDL_SCANCODE_COMMA, SDLK_COMMA, KeyName::kComma, KeyName::kComma },
		{ SDL_SCANCODE_PERIOD, SDLK_PERIOD, KeyName::kPeriod, KeyName::kPeriod },
		{ SDL_SCANCODE_SLASH, SDLK_SLASH, KeyName::kMinus, KeyName::kMinus }
	};

	static const char* FindName(const map<SDL_Keycode, const char*>& names, SDL_Keycode keycode)
	{
		auto it = names.find(keycode);
		return it == names.end() ? NULL : it->second;
	}

	/// Returns false for an alphabet such as Cyrillic, whose keys Windows names like the ones of the US layout
	static bool IsLatinLayout()
	{
		return SDL_GetKeyFromScancode(SDL_SCANCODE_A) < 0x80;
	}

	static const char* GetPunctuationKeyName(const PunctuationKey& key, SDL_Keycode keycode)
	{
		const SDL_Keycode besideP = SDL_GetKeyFromScancode(SDL_SCANCODE_LEFTBRACKET);
		const SDL_Keycode besideZero = SDL_GetKeyFromScancode(SDL_SCANCODE_MINUS);

		if (besideP == 0xE5)		// å
		{
			return key.nameOnNordicLayouts;
		}

		if (besideP == 0xFC && besideZero == 0xDF)		// ü and ß
		{
			return key.nameOnGermanLayout;
		}

		const char* name = IsLatinLayout() ? FindName(kKeyNames, keycode) : NULL;
		return name ? name : FindName(kKeyNames, key.keycodeOnUSLayout);
	}

	const char* GetKeyName(const SDL_Keysym& key)
	{
		// The digits have their names on the layouts that need Shift for them too.
		if (key.scancode >= SDL_SCANCODE_1 && key.scancode <= SDL_SCANCODE_0)
		{
			return FindName(kKeyNames, key.scancode == SDL_SCANCODE_0 ? SDLK_0 : SDLK_1 + (key.scancode - SDL_SCANCODE_1));
		}

		for (const PunctuationKey& punctuationKey : kPunctuationKeys)
		{
			if (punctuationKey.scancode == key.scancode)
			{
				return GetPunctuationKeyName(punctuationKey, key.sym);
			}
		}

		if (key.scancode == SDL_SCANCODE_NONUSBACKSLASH && !IsLatinLayout())
		{
			return KeyName::kUnknown;
		}

		const char* name = NULL;

		if (!(key.mod & KMOD_NUM) || (key.mod & KMOD_SHIFT))
		{
			name = FindName(kNavigationKeyNames, key.sym);
		}

		if (!name)
		{
			name = FindName(kKeyNames, key.sym);
		}

		// Another alphabet leaves the letters their Latin names.
		if (!name && key.scancode >= SDL_SCANCODE_A && key.scancode <= SDL_SCANCODE_Z)
		{
			name = FindName(kKeyNames, SDLK_a + (key.scancode - SDL_SCANCODE_A));
		}

		return name ? name : KeyName::kUnknown;
	}

}
