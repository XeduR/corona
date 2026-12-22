//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxConsoleApp.h"
#include "Rtt_LinuxConsoleLayout.h"
#include "Rtt_LinuxConsoleLog.h"
#include "Rtt_LinuxToolWindow.h"
#include "imgui/imgui.h"
#include "imgui/imfilebrowser.h"
#include <SDL.h>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace Rtt
{
	class ConsoleWindow : public LinuxToolWindow
	{
	public:
		// Shows its input, or the output of apps that it runs.
		explicit ConsoleWindow(bool isReadingInput);

		bool Open();

		// Runs the app, or asks for one when the path is empty and there is no input.
		void Run(const std::string& appPath, const std::vector<std::string>& arguments);

	private:
		void ReadInput(int quitEvent);
		void AddOutput(const char* data, size_t size);
		void AddLine(const std::string& text);
		void NotifyOfOutput();

		void OpenAppDialog();
		void StartApp();
		void OnAppExit(const std::string& message);
		void OpenSaveDialog();

		// Opens the dialog in the first of the folders that exists.
		void OpenFileDialog(ImGui::FileBrowser& dialog, const char* title, const std::vector<std::string>& folders);
		void LoadSettings();
		void SaveSettings();
		std::map<std::string, std::string> ReadSettings() const;
		void SetTheme(int theme);

		bool ProcessEvent(const SDL_Event& event);
		void ProcessKeys();
		void Draw();
		void DrawToolbar();
		void DrawToolsMenu();
		void DrawLog(float height);
		void DrawRows(float top, float lineHeight, float scroll, float viewHeight);
		void DrawAlertList(float height);
		void DrawStatus();
		void DrawDialogs();
		void DrawCloseQuestion();
		void DrawAbout();
		float GetAlertListHeight() const;

		// Lays out the log and returns the scroll position to draw it at.
		float ScrollLog(float lineHeight, const ImVec2& view);
		void UpdateSelection(float lineHeight, float scroll);
		void ShowAlert(uint64_t line);
		void OpenOnDesktop(const std::string& url);

		void Find(bool isForward);
		void Copy();
		void SelectAll();
		void SaveLog(const std::string& path);
		bool HasLines();
		bool HasSelection() const { return !(fSelectionAnchor == fSelectionCursor); }
		ConsolePosition SelectionStart() const { return fSelectionAnchor < fSelectionCursor ? fSelectionAnchor : fSelectionCursor; }
		ConsolePosition SelectionEnd() const { return fSelectionAnchor < fSelectionCursor ? fSelectionCursor : fSelectionAnchor; }
		void SelectWord();
		void ClearSelection();

		ImGui::FileBrowser fSaveDialog;
		ImGui::FileBrowser fOpenDialog;

		// The output of the Simulator, for a window that does not run apps itself.
		const bool fIsReadingInput;
		int fInput;

		// Shared with the thread that reads the output.
		std::mutex fMutex;
		ConsoleLog fLog;
		std::atomic<bool> fHasNewOutput;
		std::atomic<bool> fHasAppExited;

		ConsoleApp fApp;
		std::string fAppPath;
		std::vector<std::string> fAppArguments;

		ConsolePosition fSelectionAnchor;
		ConsolePosition fSelectionCursor;
		bool fIsSelecting;

		char fFindText[256];
		bool fIsCaseSensitive;
		bool fIsLoopingSearch;
		bool fIsFindFocusWanted;
		std::string fStatus;

		// The view.
		ConsoleLayout fLayout;
		ImVec2 fViewSize;
		float fTimeWidth;
		bool fIsAtEnd;
		bool fIsFoundTextWanted;
		int fPagesToScroll;
		bool fIsHomeWanted;
		bool fIsEndWanted;

		// The address under the pointer, and the one the button was pressed on.
		std::string fHoveredLink;
		std::string fPressedLink;
		std::string fLinkToOpen;

		uint64_t fSelectedAlert;

		bool fIsToolsMenuWanted;
		bool fIsAboutWanted;
		bool fIsClearDialogWanted;
		bool fIsCloseQuestionWanted;
		bool fIsQuitWanted;
		std::string fPathToOverwrite;

		// Settings.
		int fTheme;
		int fX;
		int fY;
		int fWidth;
		int fHeight;
		bool fHasPosition;
		bool fIsMaximized;
		std::string fSaveFolder;
		std::string fOpenFolder;
		bool fIsAlertListShown;
		float fAlertListHeight;
	};
}
