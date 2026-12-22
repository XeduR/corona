//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxConsoleWindow.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_Version.h"
#include "imgui/imgui_internal.h"
#include "imgui/imgui_impl_sdl.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/time.h>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <thread>

namespace Rtt
{
	static const char kTitle[] = "Solar2D Simulator Console";
	static const char kAppTitle[] = "Solar2D Console";
	static const char kAboutTitle[] = "About Solar2D Console";
	static const char kDocumentationURL[] = "https://docs.coronalabs.com/guide";
	static const char kDefaultFileName[] = "console.rtf";
	static const char kToolsMenu[] = "##tools";
	static const char* const kThemes[] = { "Dark", "Light", "Classic" };
	static const char kClearQuestion[] = "Question##clear";
	static const char kOverwriteQuestion[] = "Question##overwrite";
	static const char kCloseQuestion[] = "Warning##close";

	static const int kDefaultWidth = 800;
	static const int kDefaultHeight = 480;
	static const int kMinWidth = 700;
	static const int kMinHeight = 400;

	// The buttons for the app need more room.
	static const int kAppDefaultWidth = 900;
	static const int kAppMinWidth = 840;

	// Output is drawn less often than input, to leave the processor to the Simulator.
	static const Uint32 kOutputFrameMilliseconds = 33;
	static const Uint32 kInputFrameMilliseconds = 16;

	static const int kIdleMilliseconds = 100;

	static const float kLineSpacing = 2;

	static const float kDefaultAlertListHeight = 110;
	static const float kMinAlertListHeight = 40;
	static const float kSplitterHeight = 4;

	static volatile sig_atomic_t sIsShowWanted = 0;
	static volatile sig_atomic_t sIsQuitWanted = 0;

	static void OnSignal(int number)
	{
		if (number == SIGUSR1)
		{
			sIsShowWanted = 1;
		}
		else
		{
			sIsQuitWanted = 1;
		}
	}

	static void HandleSignals()
	{
		struct sigaction action = {};
		action.sa_handler = OnSignal;
		action.sa_flags = SA_RESTART;

		for (int number : { SIGUSR1, SIGTERM, SIGINT, SIGHUP })
		{
			sigaction(number, &action, NULL);
		}

		// The Simulator starts this process with the signal held back.
		sigset_t mask;
		sigemptyset(&mask);
		sigaddset(&mask, SIGUSR1);
		pthread_sigmask(SIG_UNBLOCK, &mask, NULL);
	}

	static int64_t CurrentMilliseconds()
	{
		timeval now = {};
		gettimeofday(&now, NULL);

		return (int64_t)now.tv_sec * 1000 + now.tv_usec / 1000;
	}

	static std::string GetSettingsPath()
	{
		return std::string(GetHomePath()) + "/.Solar2D/console.conf";
	}

	// The window that runs apps has a place of its own.
	static std::string GetPlacementPrefix(bool isReadingInput)
	{
		return isReadingInput ? "" : "app.";
	}

	static bool IsLightTheme(int theme)
	{
		return theme == 1;
	}

	static ImU32 GetLineColor(ConsoleLine::Type type, int theme)
	{
		switch (type)
		{
		case ConsoleLine::kError:
			return IsLightTheme(theme) ? IM_COL32(190, 0, 0, 255) : IM_COL32(255, 105, 105, 255);

		case ConsoleLine::kWarning:
			return IsLightTheme(theme) ? IM_COL32(150, 90, 0, 255) : IM_COL32(255, 215, 80, 255);

		default:
			return ImGui::GetColorU32(ImGuiCol_Text);
		}
	}

	static ImU32 GetLinkColor(int theme)
	{
		return IsLightTheme(theme) ? IM_COL32(0, 70, 200, 255) : IM_COL32(110, 175, 255, 255);
	}

	static float GetTextWidth(const std::string& text, size_t start, size_t end)
	{
		if (end <= start)
		{
			return 0;
		}

		return ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0, text.c_str() + start, text.c_str() + end).x;
	}

	// The offset of the character at a distance from the one at start.
	static size_t GetOffsetAt(const std::string& text, size_t start, size_t endOffset, float x)
	{
		const ImFont* font = ImGui::GetFont();
		const float scale = ImGui::GetFontSize() / font->FontSize;
		const char* begin = text.c_str();
		const char* end = begin + endOffset;
		const char* current = begin + start;

		while (current < end)
		{
			unsigned int character = 0;
			const int length = ImTextCharFromUtf8(&character, current, end);
			const float width = font->GetCharAdvance((ImWchar)character) * scale;

			if (x < width / 2)
			{
				break;
			}

			x -= width;
			current += std::max(length, 1);
		}

		return std::min(current, end) - begin;
	}

	static bool DrawButton(const char* label, const char* tooltip, bool isEnabled = true)
	{
		ImGui::BeginDisabled(!isEnabled);
		const bool isPressed = ImGui::Button(label);
		ImGui::EndDisabled();

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", tooltip);
		}

		return isPressed;
	}

	static bool IsWordCharacter(unsigned char character)
	{
		return isalnum(character) || character == '_' || character >= 0x80;
	}

	ConsoleWindow::ConsoleWindow(bool isReadingInput)
		: fSaveDialog(ImGuiFileBrowserFlags_EnterNewFilename | ImGuiFileBrowserFlags_CloseOnEsc | ImGuiFileBrowserFlags_CreateNewDir)
		, fOpenDialog(ImGuiFileBrowserFlags_CloseOnEsc)
		, fIsReadingInput(isReadingInput)
		, fInput(-1)
		, fHasNewOutput(false)
		, fHasAppExited(false)
		, fApp([this](const char* data, size_t size) { AddOutput(data, size); }, [this](const std::string& message) { OnAppExit(message); })
		, fIsSelecting(false)
		, fFindText()
		, fIsCaseSensitive(false)
		, fIsLoopingSearch(true)
		, fIsFindFocusWanted(false)
		, fTimeWidth(0)
		, fIsAtEnd(true)
		, fIsFoundTextWanted(false)
		, fPagesToScroll(0)
		, fIsHomeWanted(false)
		, fIsEndWanted(false)
		, fSelectedAlert(UINT64_MAX)
		, fIsToolsMenuWanted(false)
		, fIsAboutWanted(false)
		, fIsClearDialogWanted(false)
		, fIsCloseQuestionWanted(false)
		, fIsQuitWanted(false)
		, fTheme(0)
		, fX(0)
		, fY(0)
		, fWidth(isReadingInput ? kDefaultWidth : kAppDefaultWidth)
		, fHeight(kDefaultHeight)
		, fHasPosition(false)
		, fIsMaximized(false)
		, fIsAlertListShown(true)
		, fAlertListHeight(kDefaultAlertListHeight)
	{
	}

	bool ConsoleWindow::Open()
	{
		HandleSignals();
		LoadSettings();

		SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

		if (SDL_Init(SDL_INIT_VIDEO) != 0)
		{
			fprintf(stderr, "ERROR: The console cannot open a window. %s\n", SDL_GetError());
			return false;
		}

		// A screen that is gone must not take the window with it.
		bool isOnScreen = false;

		for (int i = 0; i < SDL_GetNumVideoDisplays() && fHasPosition; i++)
		{
			SDL_Rect screen = {};
			const SDL_Point center = { fX + fWidth / 2, fY + fHeight / 2 };
			isOnScreen = isOnScreen || (SDL_GetDisplayUsableBounds(i, &screen) == 0 && SDL_PointInRect(&center, &screen));
		}

		const int x = isOnScreen ? fX : SDL_WINDOWPOS_CENTERED;
		const int y = isOnScreen ? fY : SDL_WINDOWPOS_CENTERED;
		const SDL_Rect bounds = { x, y, fWidth, fHeight };

		const char* title = fIsReadingInput ? kTitle : kAppTitle;
		const int minWidth = fIsReadingInput ? kMinWidth : kAppMinWidth;

		if (!CreateToolWindow(title, bounds, { minWidth, kMinHeight }, fIsMaximized ? SDL_WINDOW_MAXIMIZED : 0))
		{
			return false;
		}

		SetTheme(fTheme);

		// The output of the Simulator can be a pipe that somebody reads to its end, which a console that stays open would hold up.
		const int nullFile = open("/dev/null", O_RDWR | O_CLOEXEC);

		// A program that the console starts must not get hold of the output it reads.
		fInput = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);

		if (nullFile >= 0)
		{
			dup2(nullFile, STDIN_FILENO);
			dup2(nullFile, STDOUT_FILENO);
			dup2(nullFile, STDERR_FILENO);
			close(nullFile);
		}

		return true;
	}

	std::map<std::string, std::string> ConsoleWindow::ReadSettings() const
	{
		std::map<std::string, std::string> result;
		std::ifstream file(GetSettingsPath());

		for (std::string line; std::getline(file, line);)
		{
			const size_t separator = line.find('=');

			if (separator != std::string::npos)
			{
				result[line.substr(0, separator)] = line.substr(separator + 1);
			}
		}

		return result;
	}

	void ConsoleWindow::LoadSettings()
	{
		const std::string prefix = GetPlacementPrefix(fIsReadingInput);
		const int minWidth = fIsReadingInput ? kMinWidth : kAppMinWidth;

		for (const auto& [key, value] : ReadSettings())
		{
			const int number = atoi(value.c_str());

			if (key == prefix + "x")
			{
				fX = number;
				fHasPosition = true;
			}
			else if (key == prefix + "y")
			{
				fY = number;
			}
			else if (key == prefix + "width")
			{
				fWidth = std::clamp(number, minWidth, 16384);
			}
			else if (key == prefix + "height")
			{
				fHeight = std::clamp(number, kMinHeight, 16384);
			}
			else if (key == prefix + "maximized")
			{
				fIsMaximized = number != 0;
			}
			else if (key == "matchCase")
			{
				fIsCaseSensitive = number != 0;
			}
			else if (key == "loopSearch")
			{
				fIsLoopingSearch = number != 0;
			}
			else if (key == "showAlertList")
			{
				fIsAlertListShown = number != 0;
			}
			else if (key == "alertListHeight")
			{
				fAlertListHeight = std::max((float)number, kMinAlertListHeight);
			}
			else if (key == "saveFolder")
			{
				fSaveFolder = value;
			}
			else if (key == "openFolder")
			{
				fOpenFolder = value;
			}
			else if (key == "theme")
			{
				for (int i = 0; i < IM_ARRAYSIZE(kThemes); i++)
				{
					if (value == kThemes[i])
					{
						fTheme = i;
					}
				}
			}
		}
	}

	void ConsoleWindow::SaveSettings()
	{
		const Uint32 flags = SDL_GetWindowFlags(fWindow);
		fIsMaximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;

		// A maximized window keeps the place it had before for the next time it is not.
		if (!fIsMaximized && !(flags & SDL_WINDOW_MINIMIZED))
		{
			SDL_GetWindowPosition(fWindow, &fX, &fY);
			SDL_GetWindowSize(fWindow, &fWidth, &fHeight);
			fHasPosition = true;
		}

		const std::string path = GetSettingsPath();
		std::error_code error;
		std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);

		std::map<std::string, std::string> settings = ReadSettings();
		const std::string prefix = GetPlacementPrefix(fIsReadingInput);

		if (fHasPosition)
		{
			settings[prefix + "x"] = std::to_string(fX);
			settings[prefix + "y"] = std::to_string(fY);
		}

		settings[prefix + "width"] = std::to_string(fWidth);
		settings[prefix + "height"] = std::to_string(fHeight);
		settings[prefix + "maximized"] = std::to_string(fIsMaximized);
		settings["matchCase"] = std::to_string(fIsCaseSensitive);
		settings["loopSearch"] = std::to_string(fIsLoopingSearch);
		settings["showAlertList"] = std::to_string(fIsAlertListShown);
		settings["alertListHeight"] = std::to_string((int)fAlertListHeight);
		settings["saveFolder"] = fSaveFolder;
		settings["openFolder"] = fOpenFolder;
		settings["theme"] = kThemes[fTheme];

		std::ofstream file(path, std::ios::trunc);

		for (const auto& [key, value] : settings)
		{
			file << key << "=" << value << "\n";
		}

		file.close();

		if (!file)
		{
			fStatus = "The settings could not be saved to " + path;
		}
	}

	void ConsoleWindow::SetTheme(int theme)
	{
		fTheme = theme;

		switch (theme)
		{
		case 0:
			ImGui::StyleColorsDark();
			break;

		case 1:
			ImGui::StyleColorsLight();
			break;

		default:
			ImGui::StyleColorsClassic();
			break;
		}
	}

	void ConsoleWindow::Run(const std::string& appPath, const std::vector<std::string>& arguments)
	{
		const int quitEvent = eventfd(0, EFD_CLOEXEC);
		std::thread reader;

		if (fIsReadingInput)
		{
			reader = std::thread(&ConsoleWindow::ReadInput, this, quitEvent);
		}
		else if (appPath.empty())
		{
			OpenAppDialog();
		}
		else
		{
			fAppPath = appPath;
			fAppArguments = arguments;
			StartApp();
		}

		int framesToDraw = kFramesPerChange;
		Uint32 frameMilliseconds = kOutputFrameMilliseconds;
		Uint32 lastFrameTime = 0;
		bool isRunning = true;

		while (isRunning)
		{
			SDL_Event event;
			int hasEvent = framesToDraw > 0 ? SDL_PollEvent(&event) : SDL_WaitEventTimeout(&event, kIdleMilliseconds);

			// Only the cursor of the search text blinks while nothing happens.
			if (!hasEvent && framesToDraw == 0 && ImGui::GetIO().WantTextInput)
			{
				framesToDraw = 1;
			}

			while (hasEvent && isRunning)
			{
				isRunning = ProcessEvent(event);
				framesToDraw = kFramesPerChange;

				if (event.type != SDL_USEREVENT)
				{
					frameMilliseconds = kInputFrameMilliseconds;
				}

				// Dear ImGui drops the release of a key that it has not seen pressed in a frame yet.
				if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)
				{
					break;
				}

				hasEvent = SDL_PollEvent(&event);
			}

			// The user can finish saving the log after the Simulator has ended.
			if (sIsQuitWanted && !fSaveDialog.IsOpened() && fPathToOverwrite.empty())
			{
				// Nobody answers a question when the session or the terminal ends.
				fApp.Stop();
				isRunning = false;
			}

			if (fIsQuitWanted)
			{
				isRunning = false;
			}

			if (fHasAppExited.exchange(false))
			{
				BringToFront();
			}

			if (sIsShowWanted)
			{
				sIsShowWanted = 0;
				BringToFront();
			}

			if (fHasNewOutput.exchange(false))
			{
				framesToDraw = kFramesPerChange;
			}

			// Dear ImGui spreads fast input over several frames.
			if (ImGui::IsAnyMouseDown() || !ImGui::GetCurrentContext()->InputEventsQueue.empty())
			{
				framesToDraw = std::max(framesToDraw, 1);
			}

			if (isRunning && framesToDraw > 0)
			{
				const Uint32 elapsed = SDL_GetTicks() - lastFrameTime;

				if (elapsed < frameMilliseconds)
				{
					SDL_Delay(frameMilliseconds - elapsed);
				}

				lastFrameTime = SDL_GetTicks();
				Draw();
				framesToDraw--;

				if (framesToDraw == 0)
				{
					frameMilliseconds = kOutputFrameMilliseconds;
				}
			}
		}

		SaveSettings();

		if (reader.joinable())
		{
			eventfd_write(quitEvent, 1);
			reader.join();
		}

		close(quitEvent);
	}

	// Thread function.
	void ConsoleWindow::ReadInput(int quitEvent)
	{
		std::string buffer(65536, 0);
		pollfd waiters[2] = { { fInput, POLLIN, 0 }, { quitEvent, POLLIN, 0 } };
		bool isOpen = true;

		while (isOpen)
		{
			if (poll(waiters, 2, -1) < 0)
			{
				continue;
			}

			if (waiters[1].revents)
			{
				return;
			}

			const ssize_t size = read(fInput, &buffer[0], buffer.length());

			if (size < 0 && errno == EINTR)
			{
				continue;
			}

			if (size > 0)
			{
				AddOutput(buffer.data(), size);
			}
			else
			{
				AddLine("The stdin connection has closed.");
				isOpen = false;
			}
		}
	}

	void ConsoleWindow::AddOutput(const char* data, size_t size)
	{
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fLog.Append(data, size, CurrentMilliseconds());
		}

		NotifyOfOutput();
	}

	void ConsoleWindow::AddLine(const std::string& text)
	{
		{
			std::lock_guard<std::mutex> lock(fMutex);
			fLog.AppendLine(text, CurrentMilliseconds());
		}

		NotifyOfOutput();
	}

	void ConsoleWindow::NotifyOfOutput()
	{
		if (!fHasNewOutput.exchange(true))
		{
			SDL_Event event = {};
			event.type = SDL_USEREVENT;
			SDL_PushEvent(&event);
		}
	}

	// Called on the thread that watches the app.
	void ConsoleWindow::OnAppExit(const std::string& message)
	{
		fHasAppExited = true;
		AddLine(message);
	}

	void ConsoleWindow::OpenAppDialog()
	{
		if (fIsReadingInput || fApp.IsRunning())
		{
			return;
		}

		const std::string home = GetHomePath();
		OpenFileDialog(fOpenDialog, "Select an App to Run", { fOpenFolder, home + "/Documents/Solar2D Built Apps", home + "/Documents", home });
	}

	void ConsoleWindow::StartApp()
	{
		if (fAppPath.empty() || fApp.IsRunning())
		{
			return;
		}

		SDL_SetWindowTitle(fWindow, (std::filesystem::path(fAppPath).filename().string() + " - " + kAppTitle).c_str());

		const std::string error = fApp.Start(fAppPath, fAppArguments);

		if (!error.empty())
		{
			AddLine("ERROR: The app '" + fAppPath + "' cannot be started. " + error);
		}
	}

	bool ConsoleWindow::ProcessEvent(const SDL_Event& event)
	{
		ImGui_ImplSDL2_ProcessEvent(&event);

		if (event.type != SDL_QUIT)
		{
			return true;
		}

		if (!fApp.IsRunning())
		{
			return false;
		}

		// As on Windows, the window does not close while it waits for a file name or an answer.
		if (!fSaveDialog.IsOpened() && fPathToOverwrite.empty())
		{
			fIsCloseQuestionWanted = true;
		}

		return true;
	}

	void ConsoleWindow::ProcessKeys()
	{
		if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		{
			return;
		}

		const ImGuiIO& io = ImGui::GetIO();

		if (ImGui::IsKeyPressed(ImGuiKey_F3))
		{
			Find(!io.KeyShift);
		}

		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F))
		{
			fIsFindFocusWanted = true;
		}

		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S) && HasLines())
		{
			OpenSaveDialog();
		}

		if (io.KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_K) || ImGui::IsKeyPressed(ImGuiKey_L)))
		{
			fIsClearDialogWanted = true;
		}

		if (!fIsReadingInput)
		{
			if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O))
			{
				OpenAppDialog();
			}

			// A held key must not repeat, because the second Stop ends the app while it closes.
			if (ImGui::IsKeyPressed(ImGuiKey_F5, false) || ImGui::IsKeyPressed(ImGuiKey_F10, false))
			{
				if (io.KeyShift)
				{
					fApp.Stop();
				}
				else
				{
					StartApp();
				}
			}
		}

		if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_X))
		{
			fIsToolsMenuWanted = true;
		}

		// The rest means something else in the search text.
		if (io.WantTextInput)
		{
			return;
		}

		if (io.KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_C) || ImGui::IsKeyPressed(ImGuiKey_Insert)))
		{
			Copy();
		}

		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A))
		{
			SelectAll();
		}

		if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
		{
			fPagesToScroll = -1;
		}

		if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
		{
			fPagesToScroll = 1;
		}

		fIsHomeWanted = ImGui::IsKeyPressed(ImGuiKey_Home);
		fIsEndWanted = ImGui::IsKeyPressed(ImGuiKey_End);
	}

	void ConsoleWindow::Draw()
	{
		BeginFrame();
		DrawToolbar();
		ProcessKeys();

		const ImGuiStyle& style = ImGui::GetStyle();
		const float alertListHeight = GetAlertListHeight();
		float otherHeight = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetFrameHeightWithSpacing() + kSplitterHeight + style.ItemSpacing.y;

		if (fIsAlertListShown)
		{
			otherHeight += alertListHeight + style.ItemSpacing.y;
		}

		DrawLog(-otherHeight);
		DrawAlertList(alertListHeight);
		DrawStatus();
		DrawDialogs();

		EndFrame();

		// A desktop that needs a moment to answer must not hold up the thread that reads the output.
		if (!fLinkToOpen.empty())
		{
			OpenOnDesktop(fLinkToOpen);
			fLinkToOpen.clear();
		}
	}

	void ConsoleWindow::DrawToolbar()
	{
		if (!fIsReadingInput)
		{
			const bool isRunning = fApp.IsRunning();

			if (DrawButton("Open", "Select File (Ctrl+O)", !isRunning))
			{
				OpenAppDialog();
			}

			ImGui::SameLine();

			if (DrawButton("Start", "Start (F5)", !isRunning && !fAppPath.empty()))
			{
				StartApp();
			}

			ImGui::SameLine();

			if (DrawButton("Stop", "Stop (Shift+F5)", isRunning))
			{
				fApp.Stop();
			}

			ImGui::SameLine(0, 20);
		}

		if (DrawButton("Save", "Save As (Ctrl+S)", HasLines()))
		{
			OpenSaveDialog();
		}

		ImGui::SameLine();

		if (DrawButton("Copy", "Copy (Ctrl+C)", HasSelection()))
		{
			Copy();
		}

		ImGui::SameLine();

		if (DrawButton("Clear", "Clear All (Ctrl+K)"))
		{
			fIsClearDialogWanted = true;
		}

		ImGui::SameLine(0, 20);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Find:");
		ImGui::SameLine();

		// The search text gets what the window leaves next to the controls of a fixed size.
		static const float kOtherControlsWidth = 325;
		ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - kOtherControlsWidth, 60.0f));

		if (fIsFindFocusWanted)
		{
			ImGui::SetKeyboardFocusHere();
			fIsFindFocusWanted = false;
		}

		if (ImGui::InputText("##find", fFindText, sizeof(fFindText), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
		{
			Find(!ImGui::GetIO().KeyShift);

			// Enter goes on to the next match when it is pressed again.
			fIsFindFocusWanted = true;
		}

		ImGui::SameLine();

		if (DrawButton("Previous", "Find Previous (Shift+F3)"))
		{
			Find(false);
		}

		ImGui::SameLine();

		if (DrawButton("Next", "Find Next (F3)"))
		{
			Find(true);
		}

		ImGui::SameLine();
		ImGui::Checkbox("Match case", &fIsCaseSensitive);
		ImGui::SameLine();
		ImGui::Checkbox("Loop", &fIsLoopingSearch);

		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Looping Search");
		}

		ImGui::SameLine();
		DrawToolsMenu();
	}

	void ConsoleWindow::DrawToolsMenu()
	{
		if (DrawButton("Tools", "Tools Menu (Alt+X)") || fIsToolsMenuWanted)
		{
			ImGui::OpenPopup(kToolsMenu);
			fIsToolsMenuWanted = false;
		}

		const ImVec2 corner(ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y);
		ImGui::SetNextWindowPos(corner, ImGuiCond_Always, ImVec2(1, 0));

		if (!ImGui::BeginPopup(kToolsMenu))
		{
			return;
		}

		if (ImGui::BeginMenu("Visual Theme"))
		{
			for (int i = 0; i < IM_ARRAYSIZE(kThemes); i++)
			{
				if (ImGui::MenuItem(kThemes[i], NULL, i == fTheme))
				{
					SetTheme(i);
					SaveSettings();
				}
			}

			ImGui::EndMenu();
		}

		if (ImGui::MenuItem("Online Documentation..."))
		{
			fLinkToOpen = kDocumentationURL;
		}

		ImGui::Separator();

		if (ImGui::MenuItem("About Solar2D Console..."))
		{
			fIsAboutWanted = true;
		}

		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	float ConsoleWindow::GetAlertListHeight() const
	{
		const float mostHeight = std::max(ImGui::GetMainViewport()->Size.y / 2, kMinAlertListHeight);
		return std::clamp(fAlertListHeight, kMinAlertListHeight, mostHeight);
	}

	void ConsoleWindow::DrawLog(float height)
	{
		ImGui::PushStyleColor(ImGuiCol_ChildBg, IsLightTheme(fTheme) ? IM_COL32_WHITE : IM_COL32(24, 24, 24, 255));

		// A bar that comes and goes would wrap all lines anew each time.
		const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav;
		ImGui::BeginChild("##log", ImVec2(0, height), true, flags);

		{
			std::lock_guard<std::mutex> lock(fMutex);

			const float lineHeight = ImGui::GetTextLineHeight() + kLineSpacing;
			const ImVec2 view = ImGui::GetContentRegionAvail();
			const float scroll = ScrollLog(lineHeight, view);

			ImGui::InvisibleButton("##lines", ImVec2(view.x, std::max(fLayout.NumRows() * lineHeight, view.y)));
			UpdateSelection(lineHeight, scroll);
			DrawRows(ImGui::GetWindowPos().y + ImGui::GetStyle().WindowPadding.y, lineHeight, scroll, view.y);
		}

		ImGui::EndChild();
		ImGui::PopStyleColor();
	}

	float ConsoleWindow::ScrollLog(float lineHeight, const ImVec2& view)
	{
		float scroll = ImGui::GetScrollY();

		// A view of a new size stays at the end when it was there.
		if (view.x == fViewSize.x && view.y == fViewSize.y)
		{
			fIsAtEnd = scroll >= ImGui::GetScrollMaxY() - 1;
		}

		fViewSize = view;
		fTimeWidth = ImGui::CalcTextSize("00:00:00.000  ").x;
		const float width = view.x - fTimeWidth;

		if (!fIsAtEnd && fLayout.NumRows() > 0 && (width != fLayout.GetWidth() || fLog.FirstLine() != fLayout.FirstLine()))
		{
			// The text at the top stays there when it is wrapped anew or when lines above it are gone.
			const uint64_t topRow = std::min((uint64_t)(scroll / lineHeight), fLayout.NumRows() - 1);
			const float rest = scroll - topRow * lineHeight;
			ConsolePosition top;

			if (fLayout.GetLineAt(topRow) >= fLog.FirstLine())
			{
				top = fLayout.GetRowStart(fLog, topRow);
			}

			fLayout.Update(fLog, width);
			top = fLog.Clamp(top);
			scroll = top.line < fLog.EndLine() ? fLayout.GetRow(fLog, top) * lineHeight + rest : 0;
		}
		else
		{
			fLayout.Update(fLog, width);
		}

		if (fPagesToScroll != 0)
		{
			scroll += fPagesToScroll * (view.y - lineHeight);
			fIsAtEnd = false;
			fPagesToScroll = 0;
		}

		if (fIsHomeWanted)
		{
			scroll = 0;
			fIsAtEnd = false;
			fIsHomeWanted = false;
		}

		if (fIsEndWanted)
		{
			fIsAtEnd = true;
			fIsEndWanted = false;
		}

		if (fIsFoundTextWanted)
		{
			fIsFoundTextWanted = false;
			fIsAtEnd = false;

			const ConsolePosition start = fLog.Clamp(SelectionStart());

			if (start.line < fLog.EndLine())
			{
				const float y = fLayout.GetRow(fLog, start) * lineHeight;

				if (y < scroll || y + lineHeight > scroll + view.y)
				{
					scroll = y - view.y / 2;
				}
			}
		}

		const float end = std::max(fLayout.NumRows() * lineHeight - view.y, 0.0f);
		scroll = fIsAtEnd && !fIsSelecting ? end : std::clamp(scroll, 0.0f, end);

		if (scroll != ImGui::GetScrollY())
		{
			ImGui::SetScrollY(scroll);
		}

		return scroll;
	}

	void ConsoleWindow::UpdateSelection(float lineHeight, float scroll)
	{
		fSelectionAnchor = fLog.Clamp(fSelectionAnchor);
		fSelectionCursor = fLog.Clamp(fSelectionCursor);

		const bool isPressed = ImGui::IsItemActivated();
		fIsSelecting = ImGui::IsItemActive();

		if (!fIsSelecting || fLayout.NumRows() == 0)
		{
			return;
		}

		const ImVec2 mouse = ImGui::GetMousePos();
		const ImVec2 padding = ImGui::GetStyle().WindowPadding;
		const float top = ImGui::GetWindowPos().y;
		const float bottom = top + ImGui::GetWindowHeight();
		const uint64_t row = std::min((uint64_t)std::max((mouse.y - top - padding.y + scroll) / lineHeight, 0.0f), fLayout.NumRows() - 1);

		ConsolePosition position;
		position.line = fLayout.GetLineAt(row);

		const std::string& text = fLog.GetLine(position.line).text;
		const std::vector<size_t> starts = fLayout.GetRowStarts(fLog.GetLine(position.line));
		const size_t index = row - fLayout.GetFirstRow(position.line);
		const size_t rowEnd = index + 1 < starts.size() ? starts[index + 1] : text.length();
		position.offset = GetOffsetAt(text, starts[index], rowEnd, mouse.x - ImGui::GetWindowPos().x - padding.x - fTimeWidth);

		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			fSelectionCursor = position;
			SelectWord();
			return;
		}

		if (isPressed)
		{
			fSelectionCursor = position;

			if (!ImGui::GetIO().KeyShift)
			{
				fSelectionAnchor = position;
			}

			return;
		}

		// The selected word stays while the button of the second click is held.
		if (!ImGui::IsMouseDragging(ImGuiMouseButton_Left))
		{
			return;
		}

		fSelectionCursor = position;

		if (mouse.y < top)
		{
			ImGui::SetScrollY(std::max(scroll - lineHeight * 2, 0.0f));
		}
		else if (mouse.y > bottom)
		{
			ImGui::SetScrollY(std::min(scroll + lineHeight * 2, ImGui::GetScrollMaxY()));
		}
	}

	void ConsoleWindow::SelectWord()
	{
		const std::string& text = fLog.GetLine(fSelectionCursor.line).text;
		size_t start = fSelectionCursor.offset;
		size_t end = start;

		while (start > 0 && IsWordCharacter(text[start - 1]))
		{
			start--;
		}

		while (end < text.length() && IsWordCharacter(text[end]))
		{
			end++;
		}

		fSelectionAnchor.line = fSelectionCursor.line;
		fSelectionAnchor.offset = start;
		fSelectionCursor.offset = end;
	}

	void ConsoleWindow::ClearSelection()
	{
		fSelectionAnchor = fSelectionCursor;
	}

	void ConsoleWindow::DrawRows(float top, float lineHeight, float scroll, float viewHeight)
	{
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ConsolePosition selectionStart = SelectionStart();
		const ConsolePosition selectionEnd = SelectionEnd();
		const ImU32 timeColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		const ImU32 selectionColor = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
		const ImU32 linkColor = GetLinkColor(fTheme);
		const float left = ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x;
		const float textLeft = left + fTimeWidth;

		const bool isHovered = ImGui::IsItemHovered();
		const bool wasPressed = ImGui::IsItemActivated();
		const bool wasReleased = ImGui::IsItemDeactivated();
		const ImVec2 mouse = ImGui::GetMousePos();
		fHoveredLink.clear();

		const uint64_t endRow = std::min((uint64_t)((scroll + viewHeight) / lineHeight) + 2, fLayout.NumRows());
		uint64_t row = std::min((uint64_t)(scroll / lineHeight), endRow);

		while (row < endRow)
		{
			const uint64_t number = fLayout.GetLineAt(row);
			const uint64_t firstRow = fLayout.GetFirstRow(number);
			const ConsoleLine& line = fLog.GetLine(number);
			const std::string& text = line.text;
			const ImU32 textColor = GetLineColor(line.type, fTheme);
			const std::vector<size_t> starts = fLayout.GetRowStarts(line);
			const std::vector<std::pair<size_t, size_t>> links = ConsoleLog::FindLinks(text);
			auto link = links.begin();

			for (size_t index = row - firstRow; index < starts.size() && row < endRow; index++, row++)
			{
				const float y = ImFloor(top + (float)((double)row * lineHeight - scroll));
				const size_t rowStart = starts[index];
				const bool isLastRow = index + 1 == starts.size();
				const size_t rowEnd = isLastRow ? text.length() : starts[index + 1];

				if (index == 0)
				{
					drawList->AddText(ImVec2(left, y), timeColor, ConsoleLog::FormatTime(line.milliseconds).c_str());
				}

				if (HasSelection() && number >= selectionStart.line && number <= selectionEnd.line)
				{
					const size_t start = number == selectionStart.line ? std::max(selectionStart.offset, rowStart) : rowStart;
					const size_t end = number == selectionEnd.line ? std::min(selectionEnd.offset, rowEnd) : rowEnd;

					// Shows that the line break is part of the selection.
					const float breakWidth = isLastRow && number < selectionEnd.line ? lineHeight / 2 : 0;

					if (start < end || breakWidth > 0)
					{
						const float x = textLeft + GetTextWidth(text, rowStart, start);
						const float right = x + GetTextWidth(text, start, end) + breakWidth;
						drawList->AddRectFilled(ImVec2(x, y), ImVec2(right, y + lineHeight), selectionColor);
					}
				}

				float x = textLeft;

				for (size_t offset = rowStart; offset < rowEnd;)
				{
					while (link != links.end() && link->second <= offset)
					{
						++link;
					}

					const bool isLink = link != links.end() && link->first <= offset;
					const size_t end = std::min(rowEnd, link == links.end() ? rowEnd : isLink ? link->second : link->first);
					const float right = x + GetTextWidth(text, offset, end);
					drawList->AddText(ImVec2(x, y), isLink ? linkColor : textColor, text.c_str() + offset, text.c_str() + end);

					if (isLink)
					{
						const float underline = y + ImGui::GetTextLineHeight();
						drawList->AddLine(ImVec2(x, underline), ImVec2(right, underline), linkColor);

						if (isHovered && mouse.x >= x && mouse.x < right && mouse.y >= y && mouse.y < y + lineHeight)
						{
							fHoveredLink = text.substr(link->first, link->second - link->first);
						}
					}

					x = right;
					offset = end;
				}
			}
		}

		if (!fHoveredLink.empty())
		{
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		}

		if (wasPressed)
		{
			fPressedLink = fHoveredLink;
		}

		// An address can be selected with the mouse like any other text.
		if (wasReleased && !HasSelection() && !fHoveredLink.empty() && fHoveredLink == fPressedLink)
		{
			fLinkToOpen = fHoveredLink;
		}
	}

	void ConsoleWindow::DrawAlertList(float height)
	{
		ImGui::InvisibleButton("##splitter", ImVec2(ImGui::GetContentRegionAvail().x, kSplitterHeight));

		if (fIsAlertListShown && (ImGui::IsItemHovered() || ImGui::IsItemActive()))
		{
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
		}

		if (fIsAlertListShown && ImGui::IsItemActive())
		{
			fAlertListHeight = std::max(height - ImGui::GetIO().MouseDelta.y, kMinAlertListHeight);
		}

		ImGui::SetNextItemOpen(fIsAlertListShown, ImGuiCond_Once);
		const bool wasShown = fIsAlertListShown;
		fIsAlertListShown = ImGui::CollapsingHeader("Alert List");

		// The room for the list has been left before the header was drawn.
		if (!wasShown || !fIsAlertListShown)
		{
			return;
		}

		ImGui::PushStyleColor(ImGuiCol_ChildBg, IsLightTheme(fTheme) ? IM_COL32_WHITE : IM_COL32(32, 32, 32, 255));
		ImGui::BeginChild("##alerts", ImVec2(0, height), true, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav);

		std::lock_guard<std::mutex> lock(fMutex);
		const size_t numAlerts = fLog.NumAlerts();

		if (ImGui::IsWindowFocused() && numAlerts > 0)
		{
			size_t selected = 0;

			while (selected < numAlerts && fLog.GetAlertLine(selected) < fSelectedAlert)
			{
				selected++;
			}

			const bool isUp = ImGui::IsKeyPressed(ImGuiKey_UpArrow);

			if (isUp || ImGui::IsKeyPressed(ImGuiKey_DownArrow))
			{
				selected = isUp ? (selected > 0 ? selected - 1 : 0) : std::min(selected + 1, numAlerts - 1);
				fSelectedAlert = fLog.GetAlertLine(selected);

				const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
				const float y = selected * rowHeight;
				const float bottom = ImGui::GetScrollY() + ImGui::GetContentRegionAvail().y - rowHeight;
				ImGui::SetScrollY(std::max(y < ImGui::GetScrollY() ? y : ImGui::GetScrollY() + std::max(y - bottom, 0.0f), 0.0f));
			}

			if (ImGui::IsKeyPressed(ImGuiKey_Enter) && selected < numAlerts && fLog.GetAlertLine(selected) == fSelectedAlert)
			{
				ShowAlert(fSelectedAlert);
			}
		}

		ImGuiListClipper clipper;
		clipper.Begin((int)numAlerts, ImGui::GetTextLineHeightWithSpacing());

		while (clipper.Step())
		{
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const uint64_t line = fLog.GetAlertLine(i);
				ImGui::PushID((int)line);

				if (ImGui::Selectable("##alert", line == fSelectedAlert))
				{
					fSelectedAlert = line;
					ShowAlert(line);
				}

				ImGui::SameLine(0, 0);
				ImGui::PushStyleColor(ImGuiCol_Text, GetLineColor(fLog.GetLine(line).type, fTheme));
				ImGui::TextUnformatted(fLog.GetAlertText(line).c_str());
				ImGui::PopStyleColor();
				ImGui::PopID();
			}
		}

		ImGui::EndChild();
		ImGui::PopStyleColor();
	}

	void ConsoleWindow::ShowAlert(uint64_t line)
	{
		fSelectionAnchor.line = line;
		fSelectionAnchor.offset = 0;
		fSelectionCursor = fLog.GetEndOfMessage(line);
		fIsFoundTextWanted = true;
	}

	void ConsoleWindow::OpenOnDesktop(const std::string& url)
	{
		if (!OpenURL(url))
		{
			fStatus = "ERROR: Unable to open default browser at " + url;
		}
	}

	void ConsoleWindow::DrawStatus()
	{
		int numErrors = 0;
		int numWarnings = 0;

		{
			std::lock_guard<std::mutex> lock(fMutex);
			numErrors = fLog.NumErrors();
			numWarnings = fLog.NumWarnings();
		}

		ImGui::PushStyleColor(ImGuiCol_Text, GetLineColor(numErrors > 0 ? ConsoleLine::kError : ConsoleLine::kNormal, fTheme));
		ImGui::Text("Errors: %d", numErrors);
		ImGui::PopStyleColor();
		ImGui::SameLine(0, 20);
		ImGui::PushStyleColor(ImGuiCol_Text, GetLineColor(numWarnings > 0 ? ConsoleLine::kWarning : ConsoleLine::kNormal, fTheme));
		ImGui::Text("Warnings: %d", numWarnings);
		ImGui::PopStyleColor();
		ImGui::SameLine(0, 20);
		ImGui::TextUnformatted(fStatus.c_str());
	}

	void ConsoleWindow::DrawDialogs()
	{
		if (fIsClearDialogWanted)
		{
			ImGui::OpenPopup(kClearQuestion);
			fIsClearDialogWanted = false;
		}

		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		if (ImGui::BeginPopupModal(kClearQuestion, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::TextUnformatted("Are you sure you want to remove all logged entries?");

			if (ImGui::Button("Yes"))
			{
				std::lock_guard<std::mutex> lock(fMutex);
				fLog.Clear();
				fSelectedAlert = UINT64_MAX;
				fStatus.clear();
				ClearSelection();
				ImGui::CloseCurrentPopup();
			}

			ImGui::SameLine();

			if (ImGui::Button("No") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			{
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}

		DrawAbout();
		DrawCloseQuestion();
		fOpenDialog.Display();

		if (fOpenDialog.HasSelected())
		{
			fAppPath = fOpenDialog.GetSelected().string();
			fAppArguments.clear();
			fOpenDialog.ClearSelected();
			fOpenFolder = std::filesystem::path(fAppPath).parent_path().string();
			SaveSettings();
			StartApp();
		}

		fSaveDialog.Display();

		if (fSaveDialog.HasSelected())
		{
			std::string path = fSaveDialog.GetSelected().string();
			std::error_code error;

			if (!std::filesystem::path(path).has_extension())
			{
				path += std::filesystem::path(kDefaultFileName).extension().string();
			}

			fSaveDialog.ClearSelected();

			if (std::filesystem::exists(path, error))
			{
				fPathToOverwrite = path;
				ImGui::OpenPopup(kOverwriteQuestion);
			}
			else
			{
				SaveLog(path);
			}
		}

		ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		if (ImGui::BeginPopupModal(kOverwriteQuestion, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("%s already exists.\nDo you want to replace it?", fPathToOverwrite.c_str());

			if (ImGui::Button("Yes"))
			{
				SaveLog(fPathToOverwrite);
				fPathToOverwrite.clear();
				ImGui::CloseCurrentPopup();
			}

			ImGui::SameLine();

			if (ImGui::Button("No") || ImGui::IsKeyPressed(ImGuiKey_Escape))
			{
				fPathToOverwrite.clear();
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}
	}

	void ConsoleWindow::DrawCloseQuestion()
	{
		if (fIsCloseQuestionWanted)
		{
			ImGui::OpenPopup(kCloseQuestion);
			fIsCloseQuestionWanted = false;
		}

		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		if (!ImGui::BeginPopupModal(kCloseQuestion, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			return;
		}

		ImGui::TextUnformatted("You are about to close this window.\nDo you also want to close the application that it is currently running?");

		if (ImGui::Button("Yes"))
		{
			fApp.Stop();
			fIsQuitWanted = true;
			ImGui::CloseCurrentPopup();
		}

		ImGui::SameLine();

		if (ImGui::Button("No"))
		{
			fIsQuitWanted = true;
			ImGui::CloseCurrentPopup();
		}

		ImGui::SameLine();

		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	void ConsoleWindow::DrawAbout()
	{
		if (fIsAboutWanted)
		{
			ImGui::OpenPopup(kAboutTitle);
			fIsAboutWanted = false;
		}

		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		if (ImGui::BeginPopupModal(kAboutTitle, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			for (const char* line : { kAppTitle, Rtt_STRING_BUILD, Rtt_STRING_COPYRIGHT })
			{
				ImGui::TextUnformatted(line);
			}

			if (ImGui::Button("OK") || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter))
			{
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}
	}

	void ConsoleWindow::Find(bool isForward)
	{
		if (!fFindText[0])
		{
			fIsFindFocusWanted = true;
			return;
		}

		std::lock_guard<std::mutex> lock(fMutex);
		ConsolePosition start = SelectionStart();
		ConsolePosition end = SelectionEnd();

		if (!fLog.Find(fFindText, fIsCaseSensitive, isForward, fIsLoopingSearch, start, end))
		{
			fStatus = std::string("Cannot find \"") + fFindText + "\"";
			return;
		}

		fStatus.clear();
		fSelectionAnchor = start;
		fSelectionCursor = end;
		fIsFoundTextWanted = true;
	}

	void ConsoleWindow::Copy()
	{
		if (!HasSelection())
		{
			return;
		}

		std::lock_guard<std::mutex> lock(fMutex);

		std::string text = fLog.GetText(SelectionStart(), SelectionEnd());

		// The clipboard takes the text up to the first zero.
		std::replace(text.begin(), text.end(), '\0', ' ');

		if (SDL_SetClipboardText(text.c_str()) != 0)
		{
			fStatus = std::string("The text could not be copied. ") + SDL_GetError();
		}
	}

	void ConsoleWindow::SelectAll()
	{
		std::lock_guard<std::mutex> lock(fMutex);

		if (fLog.FirstLine() == fLog.EndLine())
		{
			return;
		}

		fSelectionAnchor.line = fLog.FirstLine();
		fSelectionAnchor.offset = 0;
		fSelectionCursor.line = fLog.EndLine() - 1;
		fSelectionCursor.offset = fLog.GetLine(fSelectionCursor.line).text.length();
	}

	bool ConsoleWindow::HasLines()
	{
		std::lock_guard<std::mutex> lock(fMutex);
		return fLog.FirstLine() < fLog.EndLine();
	}

	void ConsoleWindow::OpenSaveDialog()
	{
		const std::string home = GetHomePath();
		OpenFileDialog(fSaveDialog, "Save As", { fSaveFolder, home + "/Documents", home });
		fSaveDialog.SetInputName(kDefaultFileName);
	}

	void ConsoleWindow::OpenFileDialog(ImGui::FileBrowser& dialog, const char* title, const std::vector<std::string>& folders)
	{
		std::error_code error;

		for (const std::string& folder : folders)
		{
			if (!folder.empty() && std::filesystem::is_directory(folder, error))
			{
				dialog.SetPwd(folder);
				break;
			}
		}

		int width = 0;
		int height = 0;
		SDL_GetWindowSize(fWindow, &width, &height);

		dialog.SetTitle(title);
		dialog.SetWindowSize(std::min(700, width), std::min(450, height));
		dialog.Open();
	}

	void ConsoleWindow::SaveLog(const std::string& path)
	{
		std::string error;
		bool isSaved = false;

		{
			std::lock_guard<std::mutex> lock(fMutex);
			isSaved = fLog.Save(path, error);
		}

		if (!isSaved)
		{
			fStatus = "ERROR: The log could not be saved to " + path + ". " + error;
			return;
		}

		fStatus = "Saved to " + path;
		fSaveFolder = std::filesystem::path(path).parent_path().string();
		SaveSettings();
	}
}
