#ifndef Rtt_Linux_Key_Listener
#define Rtt_Linux_Key_Listener

#include <SDL.h>

namespace Rtt
{
	/// The modifier keys of an SDL_Keymod
	struct ModifierKeys
	{
		// Windows counts Caps Lock as a shift key that is held.
		explicit ModifierKeys(int state)
			: isShiftDown((state & (KMOD_SHIFT | KMOD_CAPS)) != 0)
			, isAltDown((state & KMOD_ALT) != 0)
			, isCtrlDown((state & KMOD_CTRL) != 0)
			, isCommandDown((state & KMOD_GUI) != 0)
		{
		}

		bool isShiftDown;
		bool isAltDown;
		bool isCtrlDown;
		bool isCommandDown;
	};

	const char* GetKeyName(const SDL_Keysym& key);
};

#endif // Rtt_Linux_Key_Listener
