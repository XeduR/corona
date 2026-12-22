//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxLiveServer.h"
#include "Rtt_LinuxSingleInstance.h"
#include "Rtt_LinuxToolWindow.h"
#include "imgui/imfilebrowser.h"
#include <deque>
#include <string>

namespace Rtt
{
	class LiveServerWindow : public LinuxToolWindow
	{
	public:
		LiveServerWindow();

		bool Open();

		/// Does what the arguments of a launch ask for: a project to serve, or "html5:" and a folder to open in the browser.
		void HandleLaunch(const LinuxSingleInstance::Launch& launch);

		/// Runs until the user closes the window. Later launches come from the given instance.
		void Run(LinuxSingleInstance& instance);

	private:
		bool ProcessEvent(const SDL_Event& event);
		void AddProject(const std::string& path);
		void OpenHTML5Folder(const std::string& path);
		void OpenOnDesktop(const std::string& url, const std::string& error);
		void ShowMessage(const std::string& message);

		void Draw();
		void DrawMenu();
		void DrawProjects();
		void DrawButtons();
		void DrawStatus();
		void DrawDialogs();
		void DrawMessage();
		void DrawAbout();

		LinuxLiveServer fServer;
		std::string fSelectedPath;
		std::deque<std::string> fMessages;
		bool fIsAboutWanted;
		bool fIsQuitWanted;

		ImGui::FileBrowser fProjectBrowser;
		ImGui::FileBrowser fHTML5Browser;
	};
}
