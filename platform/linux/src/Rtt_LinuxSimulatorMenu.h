//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#pragma once

#include "Rtt_LinuxDialog.h"
#include <SDL.h>
#include <string>
#include <utility>
#include <vector>

namespace Rtt
{
	struct SolarSimulator;

	/// The menu bar of the Simulator and its keyboard shortcuts
	struct DlgMenu : public ref_counted
	{
		DlgMenu(SolarSimulator* simulator);

		void Draw();

		/// The height of the menu in a window with this width. It wraps into two rows in a narrow one.
		static int GetHeight(int windowWidth);

		/// Runs the command of a shortcut, opens the menu of Alt and a letter, or keeps a key for the open menu. Returns false for any other key.
		bool ProcessKey(const SDL_KeyboardEvent& event, bool isMenuVisible);

		/// Whether a menu is open and has the keyboard
		bool IsOpen() const { return fOpenMenuCount > 0 || fPressedLetter != 0; }

		/// Closes the open menus before the menu bar is hidden.
		void Close();

	private:

		struct Entry;

		/// Draws the menus of a row and returns the entry after them. Raises the count to that of the open menus.
		const Entry* DrawMenus(const Entry* entry, int menuCount, int& openMenuCount);
		bool DrawMenu(const Entry& entry, int level);
		void DrawEntry(const Entry& entry, int level);
		void DrawRecentProjects(int level);
		
		/// Marks the letter of an entry whose text was drawn there.
		void DrawUnderline(ImDrawList& drawList, const char* label, const ImVec2& textPosition, bool isEnabled = true) const;

		/// Whether the key that was pressed is the letter of an entry in the innermost open menu
		bool IsChosenByLetter(char letter, int level) const { return letter != 0 && letter == fPressedLetter && level == fOpenMenuCount; }
		const Entry* GetEntries() const;

		/// The letters of the menus in the menu bar, from left to right
		std::string GetMenuLetters() const;
		void Run(const Entry& entry, bool isShiftDown);
		bool IsEnabled(const Entry& entry) const;

		static const Entry kProjectMenu[];
		static const Entry kHomeMenu[];
		static const Entry kHiddenShortcuts[];

		SolarSimulator* fSimulator;
		std::vector<std::pair<std::string, std::string>> fRecentProjects;

		/// How many menus were open in the last frame, each inside the one before
		int fOpenMenuCount;

		/// The letter or digit that the next frame gives to the menus, or 0
		char fPressedLetter;

		/// The letter of the menu in the menu bar that was open last
		char fOpenMenuLetter;

		/// 1 or -1 after the right or the left arrow key, until this frame of ImGui. They go to the next menu when they leave the open one.
		int fMenuStep;
		int fMenuStepEnd;

		/// Whether the menu was opened with the keyboard, which shows the letters of the entries
		bool fIsOpenedByKey;
	};
}
