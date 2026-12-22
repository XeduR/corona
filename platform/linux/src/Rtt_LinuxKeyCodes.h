//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <SDL.h>

namespace Rtt
{
	/// The codes that other systems have for the keys of SDL
	namespace LinuxKeyCodes
	{
		/// Returns the virtual key code of Windows, or 0. Letters follow the keyboard layout, other keys their place on a US keyboard.
		int GetWindowsCode(const SDL_Keysym& key);

		/// Returns the key code of an X11 server with a PC keyboard, or 0.
		int GetX11Code(SDL_Scancode key);

		bool IsKeyPad(SDL_Scancode key);
	}
}; // namespace Rtt
