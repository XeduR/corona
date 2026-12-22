//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxKeyCodes.h"

namespace Rtt
{
	struct KeyCode
	{
		SDL_Scancode key;
		int windowsCode;
		int windowsCodeWithoutNumLock;
		int x11Code;
	};

	static const KeyCode kKeyCodes[] = {
		{ SDL_SCANCODE_ESCAPE, 0x1B, 0x1B, 9 },
		{ SDL_SCANCODE_1, 0x31, 0x31, 10 },
		{ SDL_SCANCODE_2, 0x32, 0x32, 11 },
		{ SDL_SCANCODE_3, 0x33, 0x33, 12 },
		{ SDL_SCANCODE_4, 0x34, 0x34, 13 },
		{ SDL_SCANCODE_5, 0x35, 0x35, 14 },
		{ SDL_SCANCODE_6, 0x36, 0x36, 15 },
		{ SDL_SCANCODE_7, 0x37, 0x37, 16 },
		{ SDL_SCANCODE_8, 0x38, 0x38, 17 },
		{ SDL_SCANCODE_9, 0x39, 0x39, 18 },
		{ SDL_SCANCODE_0, 0x30, 0x30, 19 },
		{ SDL_SCANCODE_MINUS, 0xBD, 0xBD, 20 },
		{ SDL_SCANCODE_EQUALS, 0xBB, 0xBB, 21 },
		{ SDL_SCANCODE_BACKSPACE, 0x08, 0x08, 22 },
		{ SDL_SCANCODE_TAB, 0x09, 0x09, 23 },
		{ SDL_SCANCODE_Q, 0x51, 0x51, 24 },
		{ SDL_SCANCODE_W, 0x57, 0x57, 25 },
		{ SDL_SCANCODE_E, 0x45, 0x45, 26 },
		{ SDL_SCANCODE_R, 0x52, 0x52, 27 },
		{ SDL_SCANCODE_T, 0x54, 0x54, 28 },
		{ SDL_SCANCODE_Y, 0x59, 0x59, 29 },
		{ SDL_SCANCODE_U, 0x55, 0x55, 30 },
		{ SDL_SCANCODE_I, 0x49, 0x49, 31 },
		{ SDL_SCANCODE_O, 0x4F, 0x4F, 32 },
		{ SDL_SCANCODE_P, 0x50, 0x50, 33 },
		{ SDL_SCANCODE_LEFTBRACKET, 0xDB, 0xDB, 34 },
		{ SDL_SCANCODE_RIGHTBRACKET, 0xDD, 0xDD, 35 },
		{ SDL_SCANCODE_RETURN, 0x0D, 0x0D, 36 },
		{ SDL_SCANCODE_LCTRL, 0x11, 0x11, 37 },
		{ SDL_SCANCODE_A, 0x41, 0x41, 38 },
		{ SDL_SCANCODE_S, 0x53, 0x53, 39 },
		{ SDL_SCANCODE_D, 0x44, 0x44, 40 },
		{ SDL_SCANCODE_F, 0x46, 0x46, 41 },
		{ SDL_SCANCODE_G, 0x47, 0x47, 42 },
		{ SDL_SCANCODE_H, 0x48, 0x48, 43 },
		{ SDL_SCANCODE_J, 0x4A, 0x4A, 44 },
		{ SDL_SCANCODE_K, 0x4B, 0x4B, 45 },
		{ SDL_SCANCODE_L, 0x4C, 0x4C, 46 },
		{ SDL_SCANCODE_SEMICOLON, 0xBA, 0xBA, 47 },
		{ SDL_SCANCODE_APOSTROPHE, 0xDE, 0xDE, 48 },
		{ SDL_SCANCODE_GRAVE, 0xC0, 0xC0, 49 },
		{ SDL_SCANCODE_LSHIFT, 0x10, 0x10, 50 },
		{ SDL_SCANCODE_BACKSLASH, 0xDC, 0xDC, 51 },
		{ SDL_SCANCODE_Z, 0x5A, 0x5A, 52 },
		{ SDL_SCANCODE_X, 0x58, 0x58, 53 },
		{ SDL_SCANCODE_C, 0x43, 0x43, 54 },
		{ SDL_SCANCODE_V, 0x56, 0x56, 55 },
		{ SDL_SCANCODE_B, 0x42, 0x42, 56 },
		{ SDL_SCANCODE_N, 0x4E, 0x4E, 57 },
		{ SDL_SCANCODE_M, 0x4D, 0x4D, 58 },
		{ SDL_SCANCODE_COMMA, 0xBC, 0xBC, 59 },
		{ SDL_SCANCODE_PERIOD, 0xBE, 0xBE, 60 },
		{ SDL_SCANCODE_SLASH, 0xBF, 0xBF, 61 },
		{ SDL_SCANCODE_RSHIFT, 0x10, 0x10, 62 },
		{ SDL_SCANCODE_LALT, 0x12, 0x12, 64 },
		{ SDL_SCANCODE_SPACE, 0x20, 0x20, 65 },
		{ SDL_SCANCODE_CAPSLOCK, 0x14, 0x14, 66 },
		{ SDL_SCANCODE_F1, 0x70, 0x70, 67 },
		{ SDL_SCANCODE_F2, 0x71, 0x71, 68 },
		{ SDL_SCANCODE_F3, 0x72, 0x72, 69 },
		{ SDL_SCANCODE_F4, 0x73, 0x73, 70 },
		{ SDL_SCANCODE_F5, 0x74, 0x74, 71 },
		{ SDL_SCANCODE_F6, 0x75, 0x75, 72 },
		{ SDL_SCANCODE_F7, 0x76, 0x76, 73 },
		{ SDL_SCANCODE_F8, 0x77, 0x77, 74 },
		{ SDL_SCANCODE_F9, 0x78, 0x78, 75 },
		{ SDL_SCANCODE_F10, 0x79, 0x79, 76 },
		{ SDL_SCANCODE_F11, 0x7A, 0x7A, 95 },
		{ SDL_SCANCODE_F12, 0x7B, 0x7B, 96 },
		{ SDL_SCANCODE_NUMLOCKCLEAR, 0x90, 0x90, 77 },
		{ SDL_SCANCODE_SCROLLLOCK, 0x91, 0x91, 78 },
		{ SDL_SCANCODE_NONUSBACKSLASH, 0xE2, 0xE2, 94 },
		{ SDL_SCANCODE_RCTRL, 0x11, 0x11, 105 },
		{ SDL_SCANCODE_PRINTSCREEN, 0x2C, 0x2C, 107 },
		{ SDL_SCANCODE_RALT, 0x12, 0x12, 108 },
		{ SDL_SCANCODE_HOME, 0x24, 0x24, 110 },
		{ SDL_SCANCODE_UP, 0x26, 0x26, 111 },
		{ SDL_SCANCODE_PAGEUP, 0x21, 0x21, 112 },
		{ SDL_SCANCODE_LEFT, 0x25, 0x25, 113 },
		{ SDL_SCANCODE_RIGHT, 0x27, 0x27, 114 },
		{ SDL_SCANCODE_END, 0x23, 0x23, 115 },
		{ SDL_SCANCODE_DOWN, 0x28, 0x28, 116 },
		{ SDL_SCANCODE_PAGEDOWN, 0x22, 0x22, 117 },
		{ SDL_SCANCODE_INSERT, 0x2D, 0x2D, 118 },
		{ SDL_SCANCODE_DELETE, 0x2E, 0x2E, 119 },
		{ SDL_SCANCODE_PAUSE, 0x13, 0x13, 127 },
		{ SDL_SCANCODE_LGUI, 0x5B, 0x5B, 133 },
		{ SDL_SCANCODE_RGUI, 0x5C, 0x5C, 134 },
		{ SDL_SCANCODE_APPLICATION, 0x5D, 0x5D, 135 },
		{ SDL_SCANCODE_KP_MULTIPLY, 0x6A, 0x6A, 63 },
		{ SDL_SCANCODE_KP_MINUS, 0x6D, 0x6D, 82 },
		{ SDL_SCANCODE_KP_PLUS, 0x6B, 0x6B, 86 },
		{ SDL_SCANCODE_KP_ENTER, 0x0D, 0x0D, 104 },
		{ SDL_SCANCODE_KP_DIVIDE, 0x6F, 0x6F, 106 },
		{ SDL_SCANCODE_KP_EQUALS, 0xBB, 0xBB, 125 },

		// Without Num Lock, these are the keys printed below the digits.
		{ SDL_SCANCODE_KP_0, 0x60, 0x2D, 90 },
		{ SDL_SCANCODE_KP_1, 0x61, 0x23, 87 },
		{ SDL_SCANCODE_KP_2, 0x62, 0x28, 88 },
		{ SDL_SCANCODE_KP_3, 0x63, 0x22, 89 },
		{ SDL_SCANCODE_KP_4, 0x64, 0x25, 83 },
		{ SDL_SCANCODE_KP_5, 0x65, 0x0C, 84 },
		{ SDL_SCANCODE_KP_6, 0x66, 0x27, 85 },
		{ SDL_SCANCODE_KP_7, 0x67, 0x24, 79 },
		{ SDL_SCANCODE_KP_8, 0x68, 0x26, 80 },
		{ SDL_SCANCODE_KP_9, 0x69, 0x21, 81 },
		{ SDL_SCANCODE_KP_PERIOD, 0x6E, 0x2E, 91 },
	};

	static const KeyCode* FindKeyCode(SDL_Scancode key)
	{
		for (const KeyCode& code : kKeyCodes)
		{
			if (code.key == key)
			{
				return &code;
			}
		}

		return NULL;
	}

	int LinuxKeyCodes::GetWindowsCode(const SDL_Keysym& key)
	{
		if (key.sym >= SDLK_a && key.sym <= SDLK_z)
		{
			return 'A' + (key.sym - SDLK_a);
		}

		const KeyCode* code = FindKeyCode(key.scancode);

		if (!code)
		{
			return 0;
		}

		return (key.mod & KMOD_NUM) ? code->windowsCode : code->windowsCodeWithoutNumLock;
	}

	int LinuxKeyCodes::GetX11Code(SDL_Scancode key)
	{
		const KeyCode* code = FindKeyCode(key);
		return code ? code->x11Code : 0;
	}

	bool LinuxKeyCodes::IsKeyPad(SDL_Scancode key)
	{
		return key >= SDL_SCANCODE_KP_DIVIDE && key <= SDL_SCANCODE_KP_PERIOD;
	}
}; // namespace Rtt
