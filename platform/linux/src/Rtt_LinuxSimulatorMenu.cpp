//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Rtt_LinuxSimulatorMenu.h"
#include "Rtt_LinuxSimulator.h"
#include "Rtt_LinuxUtils.h"
#include "imgui/imgui_internal.h"
#include <algorithm>
#include <climits>
#include <cstring>

using namespace std;

namespace Rtt
{
	struct DlgMenu::Entry
	{
		enum Type
		{
			kMenu,
			kMenuEnd,
			kItem,
			kSeparator,
			kRecentProjects,
			kEnd,
		};

		Type type;

		/// "&" stands before the letter that chooses the entry.
		const char* label;
		const char* shortcutText;
		int event;
		SDL_Keycode key;
		int modifiers;

		/// NULL for a command that is always enabled
		bool (SolarSimulator::*isEnabled)() const;
	};

	const DlgMenu::Entry DlgMenu::kProjectMenu[] =
	{
		{ Entry::kMenu, "&File" },
		{ Entry::kItem, "&New Project...", "Ctrl+N", sdl::OnNewProject, SDLK_n, KMOD_CTRL },
		{ Entry::kItem, "&Open Project...", "Ctrl+O", sdl::OnOpenProject, SDLK_o, KMOD_CTRL },
		{ Entry::kSeparator },
		{ Entry::kMenu, "&Build" },
		{ Entry::kItem, "&Android...", "Ctrl+B", sdl::OnBuildAndroid, SDLK_b, KMOD_CTRL, &SolarSimulator::IsProjectOpen },
		{ Entry::kItem, "&HTML5...", "Ctrl+Alt+B", sdl::OnBuildHTML5, SDLK_b, KMOD_CTRL | KMOD_ALT, &SolarSimulator::IsProjectOpen },
		{ Entry::kItem, "&Windows...", "Ctrl+Shift+B", sdl::OnBuildWindows, SDLK_b, KMOD_CTRL | KMOD_SHIFT, &SolarSimulator::IsProjectOpen },
		{ Entry::kItem, "&Linux...", "Ctrl+Shift+Alt+B", sdl::OnBuildLinux, SDLK_b, KMOD_CTRL | KMOD_SHIFT | KMOD_ALT, &SolarSimulator::IsProjectOpen },
		{ Entry::kMenuEnd },
		{ Entry::kItem, "Open in &Editor", "Ctrl+Shift+O", sdl::OnOpenInEditor, SDLK_o, KMOD_CTRL | KMOD_SHIFT, &SolarSimulator::IsProjectOpen },
		{ Entry::kItem, "Show Project &Files", NULL, sdl::OnShowProjectFiles, 0, 0, &SolarSimulator::IsProjectOpen },
		{ Entry::kItem, "Show Project &Sandbox", NULL, sdl::OnShowProjectSandbox, 0, 0, &SolarSimulator::IsProjectOpen },
		{ Entry::kSeparator },
		{ Entry::kItem, "Clear Project Sandbox", NULL, sdl::OnClearProjectSandbox, 0, 0, &SolarSimulator::IsProjectOpen },
		{ Entry::kSeparator },
		{ Entry::kItem, "&Relaunch", "Ctrl+R", sdl::OnRelaunchLastProject, SDLK_r, KMOD_CTRL, &SolarSimulator::CanRelaunch },
		{ Entry::kItem, "&Close Project", "Ctrl+W", sdl::OnCloseProject, SDLK_w, KMOD_CTRL, &SolarSimulator::IsProjectOpen },
		{ Entry::kSeparator },
		{ Entry::kRecentProjects },
		{ Entry::kSeparator },
		{ Entry::kItem, "&Preferences...", NULL, sdl::OnOpenPreferences },
		{ Entry::kSeparator },
		{ Entry::kItem, "Corona Live Server", NULL, sdl::OnOpenLiveServer },
		{ Entry::kSeparator },
		{ Entry::kItem, "E&xit", "Ctrl+Q", SDL_QUIT, SDLK_q, KMOD_CTRL },
		{ Entry::kMenuEnd },

		{ Entry::kMenu, "H&ardware" },
		{ Entry::kItem, "Rotate &Left", "Ctrl+Left Arrow", sdl::OnRotateLeft, SDLK_LEFT, KMOD_CTRL },
		{ Entry::kItem, "Rotate &Right", "Ctrl+Right Arrow", sdl::OnRotateRight, SDLK_RIGHT, KMOD_CTRL },
		{ Entry::kItem, "Shake", "Ctrl+Up Arrow", sdl::OnShake, SDLK_UP, KMOD_CTRL, &SolarSimulator::IsProjectRunning },
		{ Entry::kItem, "Unfold", "Ctrl+Shift+F", sdl::OnFold, SDLK_f, KMOD_CTRL | KMOD_SHIFT, &SolarSimulator::CanFold },
		{ Entry::kSeparator },
		{ Entry::kItem, "&Back", "Alt+Left", sdl::OnNavigateBack, SDLK_LEFT, KMOD_ALT, &SolarSimulator::CanNavigateBack },
		{ Entry::kSeparator },
		{ Entry::kItem, "Suspend", "Ctrl+Down Arrow", sdl::OnSuspendResume, SDLK_DOWN, KMOD_CTRL, &SolarSimulator::IsProjectOpen },
		{ Entry::kMenuEnd },

		{ Entry::kMenu, "&View" },
		{ Entry::kItem, "Zoom &In", "Ctrl +", sdl::OnZoomIn, SDLK_PLUS, KMOD_CTRL, &SolarSimulator::CanZoomIn },
		{ Entry::kItem, "Zoom &Out", "Ctrl -", sdl::OnZoomOut, SDLK_MINUS, KMOD_CTRL, &SolarSimulator::CanZoomOut },
		{ Entry::kSeparator },
		{ Entry::kItem, "View &As...", NULL, sdl::OnViewAs },
		{ Entry::kSeparator },
		{ Entry::kItem, "&Welcome Screen", NULL, sdl::OnShowWelcomeScreen },
		{ Entry::kItem, "&Console", NULL, sdl::OnSetFocusConsole },
		{ Entry::kMenuEnd },

		{ Entry::kMenu, "&Help" },
		{ Entry::kItem, "Online &Documentation...", NULL, sdl::OnOpenDocumentation },
		{ Entry::kItem, "&Sample Projects...", NULL, sdl::OnOpenSampleProjects },
		{ Entry::kSeparator },
		{ Entry::kItem, "&About Simulator...", NULL, sdl::OnAbout },
		{ Entry::kMenuEnd },
		{ Entry::kEnd },
	};

	const DlgMenu::Entry DlgMenu::kHomeMenu[] =
	{
		{ Entry::kMenu, "&File" },
		{ Entry::kItem, "&New Project...", "Ctrl+N", sdl::OnNewProject, SDLK_n, KMOD_CTRL },
		{ Entry::kItem, "&Open Project...", "Ctrl+O", sdl::OnOpenProject, SDLK_o, KMOD_CTRL },
		{ Entry::kSeparator },
		{ Entry::kItem, "&Relaunch Last Project", "Ctrl+R", sdl::OnRelaunchLastProject, SDLK_r, KMOD_CTRL, &SolarSimulator::CanRelaunch },
		{ Entry::kSeparator },
		{ Entry::kRecentProjects },
		{ Entry::kSeparator },
		{ Entry::kItem, "&Preferences...", NULL, sdl::OnOpenPreferences },
		{ Entry::kSeparator },
		{ Entry::kItem, "Corona Live Server", NULL, sdl::OnOpenLiveServer },
		{ Entry::kSeparator },
		{ Entry::kItem, "E&xit", "Ctrl+Q", SDL_QUIT, SDLK_q, KMOD_CTRL },
		{ Entry::kMenuEnd },

		{ Entry::kMenu, "&Help" },
		{ Entry::kItem, "Online &Documentation...", NULL, sdl::OnOpenDocumentation },
		{ Entry::kItem, "&Sample Projects...", NULL, sdl::OnOpenSampleProjects },
		{ Entry::kSeparator },
		{ Entry::kItem, "&About Simulator...", NULL, sdl::OnAbout },
		{ Entry::kMenuEnd },
		{ Entry::kEnd },
	};

	// Further keys of the commands in the project menu. The plus sign is a shifted key on some keyboards.
	const DlgMenu::Entry DlgMenu::kHiddenShortcuts[] =
	{
		{ Entry::kItem, NULL, NULL, sdl::OnSuspendResume, SDLK_DOWN, KMOD_CTRL | KMOD_SHIFT, &SolarSimulator::IsProjectOpen },
		{ Entry::kItem, NULL, NULL, sdl::OnZoomIn, SDLK_EQUALS, KMOD_CTRL, &SolarSimulator::CanZoomIn },
		{ Entry::kItem, NULL, NULL, sdl::OnZoomIn, SDLK_EQUALS, KMOD_CTRL | KMOD_SHIFT, &SolarSimulator::CanZoomIn },
		{ Entry::kItem, NULL, NULL, sdl::OnZoomIn, SDLK_KP_PLUS, KMOD_CTRL, &SolarSimulator::CanZoomIn },
		{ Entry::kItem, NULL, NULL, sdl::OnZoomOut, SDLK_KP_MINUS, KMOD_CTRL, &SolarSimulator::CanZoomOut },
		{ Entry::kEnd },
	};

	// Shortens a folder in the middle, as the Windows menu does.
	static string GetShortFolder(const string& folder)
	{
		// The menu still fits a window that is 320 pixels wide.
		const size_t kMaxLength = 25;

		const string kGap = "/...";

		if (folder.size() <= kMaxLength)
		{
			return folder;
		}

		size_t start = folder.rfind('/');

		while (start > 0)
		{
			size_t previous = folder.rfind('/', start - 1);

			if (previous == string::npos || kGap.size() + folder.size() - previous > kMaxLength)
			{
				break;
			}

			start = previous;
		}

		return kGap + folder.substr(start);
	}

	// A letter is found by its place on the keyboard when the layout has other letters there.
	static SDL_Keycode GetShortcutKey(const SDL_Keysym& keysym)
	{
		const bool isLetter = keysym.scancode >= SDL_SCANCODE_A && keysym.scancode <= SDL_SCANCODE_Z;
		const bool isOtherAlphabet = keysym.sym > 0x7f && !(keysym.sym & SDLK_SCANCODE_MASK);

		return isLetter && isOtherAlphabet ? SDLK_a + (keysym.scancode - SDL_SCANCODE_A) : keysym.sym;
	}

	static int GetModifiers(int state)
	{
		int modifiers = 0;

		for (int modifier : { KMOD_CTRL, KMOD_SHIFT, KMOD_ALT, KMOD_GUI })
		{
			modifiers |= state & modifier ? modifier : 0;
		}

		return modifiers;
	}

	static string GetText(const char* label)
	{
		string text = label;
		text.erase(remove(text.begin(), text.end(), '&'), text.end());
		return text;
	}

	static char GetLetter(const char* label)
	{
		const char* mark = strchr(label, '&');
		return mark ? (char)tolower(mark[1]) : 0;
	}

	DlgMenu::DlgMenu(SolarSimulator* simulator)
		: fSimulator(simulator)
		, fOpenMenuCount(0)
		, fPressedLetter(0)
		, fOpenMenuLetter(0)
		, fMenuStep(0)
		, fMenuStepEnd(0)
		, fIsOpenedByKey(false)
	{
	}

	static const int kRowHeight = 19;

	// The narrowest window that shows all menus of a project next to each other
	static const int kRowWidth = 208;

	static const int kMenusPerRow = 2;

	int DlgMenu::GetHeight(int windowWidth)
	{
		return windowWidth < kRowWidth ? 2 * kRowHeight : kRowHeight;
	}

	static bool IsWrapped()
	{
		return DlgMenu::GetHeight((int)ImGui::GetIO().DisplaySize.x) > kRowHeight;
	}

	const DlgMenu::Entry* DlgMenu::GetEntries() const
	{
		return fSimulator->IsHomeScreenOpen() ? kHomeMenu : kProjectMenu;
	}

	string DlgMenu::GetMenuLetters() const
	{
		string letters;
		int depth = 0;

		for (const Entry* entry = GetEntries(); entry->type != Entry::kEnd; ++entry)
		{
			if (entry->type == Entry::kMenu && depth++ == 0)
			{
				letters += GetLetter(entry->label);
			}

			depth -= entry->type == Entry::kMenuEnd;
		}

		return letters;
	}

	void DlgMenu::Close()
	{
		// ImGui keeps a menu that is not drawn any more as an open one, which takes the mouse from the project.
		ImGui::ClosePopupsExceptModals();
		fOpenMenuCount = 0;
		fPressedLetter = 0;
	}

	void DlgMenu::Draw()
	{
		const bool isWrapped = IsWrapped();
		const Entry* entry = GetEntries();
		int openMenuCount = 0;

		if (ImGui::BeginMainMenuBar())
		{
			entry = DrawMenus(entry, isWrapped ? kMenusPerRow : INT_MAX, openMenuCount);
			ImGui::EndMainMenuBar();
		}

		if (isWrapped)
		{
			// It goes below the main menu bar, which is the first one at this side of the window.
			if (ImGui::BeginViewportSideBar("##SecondMenuRow", ImGui::GetMainViewport(), ImGuiDir_Up, ImGui::GetFrameHeight(), ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar))
			{
				if (ImGui::BeginMenuBar())
				{
					DrawMenus(entry, INT_MAX, openMenuCount);
					ImGui::EndMenuBar();
				}
			}

			ImGui::End();
		}

		fPressedLetter = 0;

		if (openMenuCount != 1 || ImGui::GetFrameCount() > fMenuStepEnd)
		{
			if (openMenuCount == 0 && fMenuStep != 0 && ImGui::GetFrameCount() <= fMenuStepEnd)
			{
				const string letters = GetMenuLetters();
				fPressedLetter = letters[(letters.find(fOpenMenuLetter) + fMenuStep + letters.size()) % letters.size()];
			}

			fMenuStep = 0;
		}

		fOpenMenuCount = openMenuCount;
		fIsOpenedByKey &= IsOpen();
	}

	const DlgMenu::Entry* DlgMenu::DrawMenus(const Entry* entry, int menuCount, int& openMenuCount)
	{
		// The entries of a closed menu are skipped with those of the menus in it.
		int depth = 0;
		int closedDepth = 0;

		for (; entry->type != Entry::kEnd && menuCount > 0; ++entry)
		{
			if (entry->type == Entry::kMenu)
			{
				++depth;

				if (closedDepth == 0)
				{
					if (DrawMenu(*entry, depth - 1))
					{
						openMenuCount = Max(openMenuCount, depth);
					}
					else
					{
						closedDepth = depth;
					}
				}
			}
			else if (entry->type == Entry::kMenuEnd)
			{
				if (closedDepth == 0)
				{
					ImGui::EndMenu();
				}
				else if (closedDepth == depth)
				{
					closedDepth = 0;
				}

				if (--depth == 0)
				{
					--menuCount;
				}
			}
			else if (closedDepth == 0)
			{
				DrawEntry(*entry, depth);
			}
		}

		return entry;
	}

	bool DlgMenu::DrawMenu(const Entry& entry, int level)
	{
		const string text = GetText(entry.label);

		if (IsChosenByLetter(GetLetter(entry.label), level))
		{
			fIsOpenedByKey = true;
			ImGui::OpenPopup(text.c_str());

			// The first item of the menu is highlighted, and the pointer that rests on another menu does not open that one.
			ImGuiContext& context = *ImGui::GetCurrentContext();
			context.NavDisableHighlight = false;
			context.NavDisableMouseHover = true;
		}

		ImVec2 position = ImGui::GetCursorScreenPos();

		if (level == 0)
		{
			// The menu bar leaves half of the space between two menus on each side.
			position.x += floorf(ImGui::GetStyle().ItemSpacing.x / 2);
			position.y += ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
		}

		// An open menu is a window with a list of its own.
		ImDrawList& drawList = *ImGui::GetWindowDrawList();
		const bool isOpen = ImGui::BeginMenu(text.c_str());
		DrawUnderline(drawList, entry.label, position);

		if (isOpen && level == 0)
		{
			fOpenMenuLetter = GetLetter(entry.label);
		}

		return isOpen;
	}

	void DlgMenu::DrawUnderline(ImDrawList& drawList, const char* label, const ImVec2& textPosition, bool isEnabled) const
	{
		const char* mark = strchr(label, '&');

		if (!mark || !(fIsOpenedByKey || ImGui::GetIO().KeyAlt))
		{
			return;
		}

		const float start = textPosition.x + ImGui::CalcTextSize(label, mark).x;
		const float end = start + ImGui::CalcTextSize(mark + 1, mark + 2).x;
		const float bottom = textPosition.y + ImGui::GetFontSize() - 1;
		const ImU32 color = ImGui::GetColorU32(isEnabled ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		drawList.AddLine(ImVec2(start, bottom), ImVec2(end - 1, bottom), color);
	}

	void DlgMenu::DrawEntry(const Entry& entry, int level)
	{
		if (entry.type == Entry::kSeparator)
		{
			ImGui::Separator();
		}
		else if (entry.type == Entry::kRecentProjects)
		{
			DrawRecentProjects(level);
		}
		else
		{
			const char* label = entry.event == sdl::OnSuspendResume && fSimulator->IsSuspended() ? "Resume"
				: entry.event == sdl::OnFold && fSimulator->IsUnfolded() ? "Fold"
				: entry.label;

			// A narrow window has no room for the shortcuts.
			const char* shortcutText = IsWrapped() ? NULL : entry.shortcutText;
			const bool isEnabled = IsEnabled(entry);
			const ImVec2 position = ImGui::GetCursorScreenPos();
			bool isChosen = ImGui::MenuItem(GetText(label).c_str(), shortcutText, false, isEnabled);
			DrawUnderline(*ImGui::GetWindowDrawList(), label, position, isEnabled);

			if (isEnabled && IsChosenByLetter(GetLetter(label), level))
			{
				ImGui::CloseCurrentPopup();
				isChosen = true;
			}

			if (isChosen)
			{
				Run(entry, ImGui::GetIO().KeyShift);
			}
		}
	}

	void DlgMenu::DrawRecentProjects(int level)
	{
		if (ImGui::IsWindowAppearing())
		{
			ReadRecentDocs(fRecentProjects);
		}

		if (fRecentProjects.empty())
		{
			ImGui::MenuItem("Recent File", NULL, false, false);
		}

		for (int i = 0; i < fRecentProjects.size(); ++i)
		{
			const string& path = fRecentProjects[i].second;
			const string number = to_string(i + 1);
			const string label = number + " " + GetShortFolder(path.substr(0, path.rfind('/')));

			// ImGui hides what follows "##" in the label of an item, but not in a text.
			const ImVec2 position = ImGui::GetCursorPos();
			ImGui::PushID(i);
			bool isChosen = ImGui::MenuItem("##Project");
			ImGui::PopID();

			if (number.size() == 1 && IsChosenByLetter(number[0], level))
			{
				ImGui::CloseCurrentPopup();
				isChosen = true;
			}

			ImGui::SetCursorPos(position);
			DrawUnderline(*ImGui::GetWindowDrawList(), number.size() == 1 ? ("&" + number).c_str() : number.c_str(), ImGui::GetCursorScreenPos());
			ImGui::TextUnformatted(label.c_str());

			if (isChosen)
			{
				SDL_Event event = {};
				event.type = sdl::OnOpenProject;
				event.user.data1 = strdup(path.c_str());
				SDL_PushEvent(&event);
			}
		}
	}

	bool DlgMenu::IsEnabled(const Entry& entry) const
	{
		return entry.isEnabled == NULL || (fSimulator->*entry.isEnabled)();
	}

	void DlgMenu::Run(const Entry& entry, bool isShiftDown)
	{
		SDL_Event event = {};
		event.type = entry.event;
		event.user.code = isShiftDown;
		SDL_PushEvent(&event);
	}

	bool DlgMenu::ProcessKey(const SDL_KeyboardEvent& event, bool isMenuVisible)
	{
		const SDL_Keycode key = GetShortcutKey(event.keysym);
		const int modifiers = GetModifiers(event.keysym.mod);
		const bool isHomeScreen = fSimulator->IsHomeScreenOpen();

		// The right Alt key writes letters on many keyboards.
		const bool isMenuKey = modifiers == KMOD_ALT && !(event.keysym.mod & KMOD_RALT);
		const bool isLetter = (key >= SDLK_a && key <= SDLK_z) || (key >= SDLK_0 && key <= SDLK_9);

		if (IsOpen())
		{
			fPressedLetter = isLetter && (modifiers == 0 || isMenuKey) ? (char)key : 0;

			if (fOpenMenuCount == 1 && (key == SDLK_LEFT || key == SDLK_RIGHT))
			{
				fMenuStep = key == SDLK_RIGHT ? 1 : -1;
				fMenuStepEnd = ImGui::GetFrameCount() + 5;
			}

			// ImGui runs the highlighted item only with the space bar.
			if (key == SDLK_RETURN || key == SDLK_KP_ENTER)
			{
				ImGui::GetIO().AddKeyEvent(ImGuiKey_Space, true);
				ImGui::GetIO().AddKeyEvent(ImGuiKey_Space, false);
			}

			return true;
		}

		for (const Entry* entries : { isHomeScreen ? kHomeMenu : kProjectMenu, isHomeScreen ? NULL : kHiddenShortcuts })
		{
			for (const Entry* entry = entries; entry && entry->type != Entry::kEnd; ++entry)
			{
				if (entry->key != 0 && entry->key == key && entry->modifiers == modifiers && IsEnabled(*entry))
				{
					Run(*entry, modifiers & KMOD_SHIFT);
					return true;
				}
			}
		}

		if (isMenuVisible && isMenuKey && isLetter && GetMenuLetters().find((char)key) != string::npos)
		{
			fPressedLetter = (char)key;
			return true;
		}

		return false;
	}
}
