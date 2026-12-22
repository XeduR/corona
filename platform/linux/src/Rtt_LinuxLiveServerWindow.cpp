//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxLiveServerWindow.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_Version.h"
#include "imgui/imgui_impl_sdl.h"
#include <algorithm>
#include <filesystem>

using namespace std;

namespace Rtt
{
	static const char kTitle[] = "Corona Live Server";
	static const char kAboutTitle[] = "About Corona Live Server";
	static const char kDocumentationURL[] = "https://docs.coronalabs.com/guide/distribution/liveBuild/";
	static const char kHTML5Prefix[] = "html5:";

	static const SDL_Rect kBounds = { SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 520, 420 };
	static const SDL_Point kMinimumSize = { 360, 260 };
	static const float kButtonWidth = 100;

	static const Uint32 kFrameMilliseconds = 16;
	static const int kIdleMilliseconds = 100;

	static const int kBrowserFlags = ImGuiFileBrowserFlags_SelectDirectory | ImGuiFileBrowserFlags_CloseOnEsc;

	static string GetStateText(const LinuxLiveServer::Project& project)
	{
		if (!project.error.empty())
		{
			return project.error;
		}

		string text = "Port " + to_string(project.port);

		if (project.changeTime != 0)
		{
			char clock[16];
			strftime(clock, sizeof(clock), "%H:%M:%S", localtime(&project.changeTime));
			text += ", last change at " + string(clock);
		}

		if (project.watcher.IsIncomplete())
		{
			text += ". Changes in some folders are not noticed, because the system watches no more folders.";
		}
		return text;
	}

	static string GetNetworkText(const LinuxServiceAnnouncer& announcer)
	{
		if (announcer.IsAnnounced())
		{
			return "Devices on the network find this server.";
		}

		const string error = announcer.GetError();
		return error.empty() ? "" : "Devices on the network cannot find this server (" + error + "). Set the \"ip\" and \"port\" entries in the .CoronaLiveBuild file of the project, and build the app again.";
	}

	LiveServerWindow::LiveServerWindow()
		: fIsAboutWanted(false)
		, fIsQuitWanted(false)
		, fProjectBrowser(kBrowserFlags)
		, fHTML5Browser(kBrowserFlags)
	{
	}

	bool LiveServerWindow::Open()
	{
		if (SDL_Init(SDL_INIT_VIDEO) != 0)
		{
			fprintf(stderr, "ERROR: %s cannot open a window. %s\n", kTitle, SDL_GetError());
			return false;
		}

		if (!CreateToolWindow(kTitle, kBounds, kMinimumSize, 0, true))
		{
			return false;
		}

		fProjectBrowser.SetTitle("Browse For Folder");
		fHTML5Browser.SetTitle("Set HTML5 Directory");

		for (ImGui::FileBrowser* browser : { &fProjectBrowser, &fHTML5Browser })
		{
			browser->SetPwd(GetHomePath());
		}
		return true;
	}

	void LiveServerWindow::HandleLaunch(const LinuxSingleInstance::Launch& launch)
	{
		BringToFront();

		for (const string& argument : launch.arguments)
		{
			const bool isHTML5 = argument.compare(0, strlen(kHTML5Prefix), kHTML5Prefix) == 0;
			const filesystem::path path = isHTML5 ? argument.substr(strlen(kHTML5Prefix)) : argument;

			// An absolute path replaces the working directory.
			const string fullPath = (filesystem::path(launch.workingDirectory) / path).string();

			if (isHTML5)
			{
				OpenHTML5Folder(fullPath);
			}
			else
			{
				AddProject(fullPath);
			}
		}
	}

	void LiveServerWindow::AddProject(const string& path)
	{
		ShowMessage(fServer.Add(path));
	}

	void LiveServerWindow::OpenHTML5Folder(const string& path)
	{
		const string error = fServer.SetHTML5Folder(path);

		if (!error.empty())
		{
			ShowMessage(error);
			return;
		}

		const string address = fServer.GetHTML5Address();
		OpenOnDesktop(address, "Unable to open default browser at " + address);
	}

	void LiveServerWindow::OpenOnDesktop(const string& url, const string& error)
	{
		if (!OpenURL(url))
		{
			ShowMessage(error);
		}
	}

	void LiveServerWindow::ShowMessage(const string& message)
	{
		if (!message.empty())
		{
			fMessages.push_back(message);
			fprintf(stderr, "%s: %s\n", kTitle, message.c_str());
		}
	}

	void LiveServerWindow::Run(LinuxSingleInstance& instance)
	{
		int framesToDraw = kFramesPerChange;
		Uint32 lastFrameTime = 0;
		string networkText;

		while (!fIsQuitWanted)
		{
			SDL_Event event;
			int hasEvent = framesToDraw > 0 ? SDL_PollEvent(&event) : SDL_WaitEventTimeout(&event, kIdleMilliseconds);

			while (hasEvent)
			{
				fIsQuitWanted = !ProcessEvent(event) || fIsQuitWanted;
				framesToDraw = kFramesPerChange;

				// Dear ImGui drops the release of a key that it has not seen pressed in a frame yet.
				if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)
				{
					break;
				}

				hasEvent = SDL_PollEvent(&event);
			}

			LinuxSingleInstance::Launch launch;

			while (instance.Receive(launch))
			{
				HandleLaunch(launch);
				framesToDraw = kFramesPerChange;
			}

			if (fServer.Update())
			{
				framesToDraw = kFramesPerChange;
			}

			const string newNetworkText = GetNetworkText(fServer.GetAnnouncer());

			if (networkText != newNetworkText)
			{
				networkText = newNetworkText;
				fprintf(stderr, "%s: %s\n", kTitle, networkText.c_str());
			}

			if (ImGui::IsAnyMouseDown())
			{
				framesToDraw = max(framesToDraw, 1);
			}

			if (framesToDraw > 0 && !fIsQuitWanted)
			{
				const Uint32 elapsed = SDL_GetTicks() - lastFrameTime;

				if (elapsed < kFrameMilliseconds)
				{
					SDL_Delay(kFrameMilliseconds - elapsed);
				}

				lastFrameTime = SDL_GetTicks();
				Draw();
				framesToDraw--;
			}
		}
	}

	bool LiveServerWindow::ProcessEvent(const SDL_Event& event)
	{
		ImGui_ImplSDL2_ProcessEvent(&event);

		if (event.type == SDL_DROPFILE)
		{
			if (LinuxLiveServer::IsConfigured(event.drop.file))
			{
				AddProject(event.drop.file);
			}
			SDL_free(event.drop.file);
		}

		return event.type != SDL_QUIT;
	}

	void LiveServerWindow::Draw()
	{
		BeginFrame(ImGuiWindowFlags_MenuBar);
		DrawMenu();
		DrawProjects();
		DrawButtons();
		DrawStatus();
		DrawDialogs();
		EndFrame();
	}

	void LiveServerWindow::DrawMenu()
	{
		if (!ImGui::BeginMenuBar())
		{
			return;
		}

		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Set HTML5 Directory..."))
			{
				fHTML5Browser.Open();
			}

			if (ImGui::MenuItem("Open HTML5 URL", NULL, false, !fServer.GetHTML5Folder().empty()))
			{
				OpenHTML5Folder(fServer.GetHTML5Folder());
			}

			ImGui::Separator();

			if (ImGui::MenuItem("Exit Corona Live Server"))
			{
				fIsQuitWanted = true;
			}
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Help"))
		{
			if (ImGui::MenuItem("Online Documentation"))
			{
				OpenOnDesktop(kDocumentationURL, string("Unable to open default browser at ") + kDocumentationURL);
			}

			if (ImGui::MenuItem("About Corona Live Server..."))
			{
				fIsAboutWanted = true;
			}
			ImGui::EndMenu();
		}

		ImGui::EndMenuBar();
	}

	void LiveServerWindow::DrawProjects()
	{
		// The status below the list has up to four lines.
		const float footerHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing() * 4;
		ImGui::BeginChild("##projects", ImVec2(0, -footerHeight), true, ImGuiWindowFlags_HorizontalScrollbar);

		if (fServer.GetProjects().empty())
		{
			ImGui::PushTextWrapPos(0);
			ImGui::TextDisabled("Add a project that was built with \"Create Live Build\".");
			ImGui::PopTextWrapPos();
		}

		const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
		string pathToOpen;

		for (const LinuxLiveServer::Project& project : fServer.GetProjects())
		{
			const string state = GetStateText(project);
			const float textWidth = max(ImGui::CalcTextSize(project.path.c_str()).x, ImGui::CalcTextSize(state.c_str()).x);
			const float width = max(textWidth, ImGui::GetContentRegionAvail().x);
			const ImVec2 position = ImGui::GetCursorPos();
			ImGui::PushID(project.path.c_str());

			if (ImGui::Selectable("##project", project.path == fSelectedPath, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(width, lineHeight * 2)))
			{
				fSelectedPath = project.path;

				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					pathToOpen = project.path;
				}
			}

			ImGui::PopID();
			const ImVec2 end = ImGui::GetCursorPos();
			ImGui::SetCursorPos(position);
			ImGui::TextUnformatted(project.path.c_str());
			const ImVec4 errorColor(1, 0.45f, 0.45f, 1);
			ImGui::PushStyleColor(ImGuiCol_Text, project.error.empty() ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : errorColor);
			ImGui::TextUnformatted(state.c_str());
			ImGui::PopStyleColor();
			ImGui::SetCursorPos(end);
		}

		ImGui::EndChild();

		if (!pathToOpen.empty())
		{
			OpenOnDesktop(pathToOpen, "Your desktop has no program that opens " + pathToOpen);
		}
	}

	void LiveServerWindow::DrawButtons()
	{
		const ImVec2 size(ImGui::GetFrameHeight() * 1.5f, 0);

		if (ImGui::Button("+", size))
		{
			fProjectBrowser.Open();
		}

		ImGui::SameLine();
		ImGui::BeginDisabled(fSelectedPath.empty());

		if (ImGui::Button("-", size))
		{
			ShowMessage(fServer.Remove(fSelectedPath));
			fSelectedPath.clear();
		}

		ImGui::EndDisabled();
	}

	void LiveServerWindow::DrawStatus()
	{
		ImGui::PushTextWrapPos(0);
		const string networkText = GetNetworkText(fServer.GetAnnouncer());

		if (!networkText.empty())
		{
			ImGui::TextUnformatted(networkText.c_str());
		}

		if (!fServer.GetHTML5Folder().empty())
		{
			ImGui::Text("%s shows %s", fServer.GetHTML5Address().c_str(), fServer.GetHTML5Folder().c_str());
		}

		ImGui::PopTextWrapPos();
	}

	void LiveServerWindow::DrawDialogs()
	{
		for (ImGui::FileBrowser* browser : { &fProjectBrowser, &fHTML5Browser })
		{
			const ImVec2& size = ImGui::GetMainViewport()->Size;
			browser->SetWindowSize((int)size.x, (int)size.y);
			browser->Display();
		}

		if (fProjectBrowser.HasSelected())
		{
			AddProject(fProjectBrowser.GetSelected().string());
			fProjectBrowser.ClearSelected();
		}

		if (fHTML5Browser.HasSelected())
		{
			OpenHTML5Folder(fHTML5Browser.GetSelected().string());
			fHTML5Browser.ClearSelected();
		}

		if (!fMessages.empty())
		{
			DrawMessage();
		}
		else
		{
			DrawAbout();
		}
	}

	static bool DrawOKButton()
	{
		ImGui::Dummy(ImVec2(0, 10));
		ImGui::SetCursorPosX((ImGui::GetWindowSize().x - kButtonWidth) / 2);
		bool isPressed = ImGui::Button("OK", ImVec2(kButtonWidth, 0));

		for (ImGuiKey key : { ImGuiKey_Escape, ImGuiKey_Enter, ImGuiKey_KeypadEnter })
		{
			isPressed = isPressed || (!ImGui::IsWindowAppearing() && ImGui::IsKeyPressed(key, false));
		}

		if (isPressed)
		{
			ImGui::CloseCurrentPopup();
		}
		return isPressed;
	}

	void LiveServerWindow::DrawMessage()
	{
		ImGui::OpenPopup(kTitle);
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		if (ImGui::BeginPopupModal(kTitle, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::PushTextWrapPos(ImGui::GetMainViewport()->Size.x * 0.8f);
			ImGui::TextUnformatted(fMessages.front().c_str());
			ImGui::PopTextWrapPos();

			if (DrawOKButton())
			{
				fMessages.pop_front();
			}
			ImGui::EndPopup();
		}
	}

	void LiveServerWindow::DrawAbout()
	{
		if (fIsAboutWanted)
		{
			ImGui::OpenPopup(kAboutTitle);
			fIsAboutWanted = false;
		}

		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		if (ImGui::BeginPopupModal(kAboutTitle, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			for (const char* line : { kTitle, Rtt_STRING_BUILD, Rtt_STRING_COPYRIGHT })
			{
				ImGui::TextUnformatted(line);
			}

			DrawOKButton();
			ImGui::EndPopup();
		}
	}
}
