//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Rtt_LinuxSampleProjects.h"
#include "Rtt_LinuxApp.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace std;

namespace Rtt
{
	static const char kAllProjects[] = "- All Projects -";
	static const int kIconSize = 32;
	static const int kColumnCount = 3;

	// The icons that the Windows Simulator gives to the sample projects. The others have that of the Simulator.
	static const map<string, string> kIcons =
	{
		{ "ActivityIndicator", "ActivityIndicator" },
		{ "Alert", "Alert" },
		{ "AsynchHTTP", "Internet" },
		{ "AsynchImageDownload", "Internet" },
		{ "AudioPlayer", "Audio" },
		{ "Bridge", "Bridge" },
		{ "Bullet", "Can" },
		{ "ButtonEvents", "ButtonEvents" },
		{ "Camera", "Camera" },
		{ "Chains", "Chains" },
		{ "CollisionDetection", "Crate" },
		{ "CollisionFilter", "Balloon" },
		{ "Compass", "Compass" },
		{ "ComposeEmailSMS", "Mail" },
		{ "DragMe", "Multitouch" },
		{ "DragMeMultitouch", "Multitouch" },
		{ "DragPlatforms", "Platform" },
		{ "EggBreaker", "EggBreaker" },
		{ "EventSound", "Audio" },
		{ "Facebook", "Facebook" },
		{ "Fishies", "Fishies" },
		{ "Fishies-iPad", "Fishies" },
		{ "Flashlight", "Spotlight" },
		{ "FrameAnimation1", "Fruit" },
		{ "FrameAnimation2", "AnimationTime" },
		{ "GPS", "GPS" },
		{ "HelloPhysics", "Crate" },
		{ "HelloWorld", "Globe" },
		{ "HelloWorldLocalized", "Globe" },
		{ "inneractive", "Inneractive" },
		{ "JungleScene", "JungleScene" },
		{ "ManyCrates", "Crate" },
		{ "Movieclip", "MovieClip" },
		{ "MultiPuck", "Multipuck" },
		{ "MultitouchButton", "ButtonEvents" },
		{ "MultitouchFingers", "Multitouch" },
		{ "NativeDisplayObjects", "NativeInput" },
		{ "NativeKeyboard2", "NativeInput" },
		{ "OFlandscape", "OpenFeint" },
		{ "OFportrait", "OpenFeint" },
		{ "PolyLines", "PolyLines" },
		{ "Reachability", "Internet" },
		{ "ScreenCaptureToFile", "Camera" },
		{ "Scrumptious", "Facebook" },
		{ "ShapeTumbler", "Crate" },
		{ "SimpleAudioRecorder", "Microphone" },
		{ "SimpleImageDownload", "Internet" },
		{ "SimpleMixer", "Audio" },
		{ "SimplePool", "SimplePool" },
		{ "SimplePoolPlus", "SimplePool" },
		{ "SimpleTuner", "Microphone" },
		{ "StreamingVideo", "MovieClip" },
		{ "StreamingVideoPort", "MovieClip" },
		{ "TimeAnimation", "AnimationTime" },
		{ "Twitter", "Twitter" },
		{ "X-ray", "Spotlight" },
	};

	// Reads the first picture of a Windows icon file, which has 32 x 32 pixels of blue, green, red and alpha, from the bottom row to the top one.
	static vector<U8> ReadIcon(const string& path)
	{
		const size_t kImageOffsetPosition = 18;
		const size_t kImageHeaderSize = 40;
		const size_t kRowSize = 4 * kIconSize;

		ifstream file(path, ios::binary);
		const vector<char> data((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());

		if (data.size() < kImageOffsetPosition + 4)
		{
			return vector<U8>();
		}

		U32 offset;
		memcpy(&offset, &data[kImageOffsetPosition], sizeof(offset));

		if (offset + kImageHeaderSize + kRowSize * kIconSize > data.size())
		{
			return vector<U8>();
		}

		vector<U8> pixels(kRowSize * kIconSize);

		for (int row = 0; row < kIconSize; ++row)
		{
			const char* source = &data[offset + kImageHeaderSize + (kIconSize - 1 - row) * kRowSize];
			copy(source, source + kRowSize, pixels.begin() + row * kRowSize);
		}

		return pixels;
	}

	static GLuint LoadIcon(const string& path)
	{
		const vector<U8> pixels = ReadIcon(path);

		if (pixels.empty())
		{
			Rtt_LogException("WARNING: Failed to load the icon %s\n", path.c_str());
			return 0;
		}

		GLuint texture = 0;
		glGenTextures(1, &texture);
		glBindTexture(GL_TEXTURE_2D, texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kIconSize, kIconSize, 0, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());
		return texture;
	}

	DlgSampleProjects::DlgSampleProjects(const string& samplesFolder)
		: Window("Select Sample Project", 640, 420)
		, fCategories(FindProjects(samplesFolder))
	{
		// The textures belong to the window, which deletes them with its OpenGL context.
		begin();
		LoadIcons();
		end();
	}

	void DlgSampleProjects::LoadIcons()
	{
		const string resourceFolder = string(GetStartupPath(NULL)) + "/Resources";
		map<string, GLuint> textures;

		int width;
		int height;
		LoadTextureFromFile((resourceFolder + "/solar2d.png").c_str(), &textures[""], &width, &height);

		for (auto& category : fCategories)
		{
			for (Project& project : category.second)
			{
				const auto icon = kIcons.find(project.name);
				const string name = icon == kIcons.end() ? "" : icon->second;

				if (textures.find(name) == textures.end())
				{
					textures[name] = LoadIcon(resourceFolder + "/SampleIcons/example" + name + ".ico");
				}

				project.icon = textures[name];
			}
		}
	}

	bool DlgSampleProjects::DrawProject(const Project& project, float width) const
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const ImVec2 position = ImGui::GetCursorScreenPos();
		ImGui::PushID(project.folder.c_str());
		const bool isChosen = ImGui::Selectable("##Project", fSelectedFolder == project.folder, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(width, (float)kIconSize));
		ImGui::PopID();

		ImDrawList& drawList = *ImGui::GetWindowDrawList();

		if (project.icon != 0)
		{
			drawList.AddImage((ImTextureID)(intptr_t)project.icon, position, ImVec2(position.x + kIconSize, position.y + kIconSize));
		}

		const ImVec2 textPosition(position.x + kIconSize + style.ItemSpacing.x, position.y + (kIconSize - ImGui::GetTextLineHeight()) / 2);
		drawList.AddText(textPosition, ImGui::GetColorU32(ImGuiCol_Text), project.name.c_str());
		return isChosen;
	}

	bool DlgSampleProjects::HasProjects(const string& samplesFolder)
	{
		return !FindProjects(samplesFolder).empty();
	}

	DlgSampleProjects::Categories DlgSampleProjects::FindProjects(const string& samplesFolder)
	{
		Categories categories;
		error_code errorCode;

		for (const auto& category : filesystem::directory_iterator(samplesFolder, errorCode))
		{
			for (const auto& project : filesystem::directory_iterator(category.path(), errorCode))
			{
				if (filesystem::exists(project.path() / "main.lua", errorCode))
				{
					categories[category.path().filename().string()].push_back({ project.path().filename().string(), project.path().string(), 0 });
				}
			}
		}

		for (auto& category : categories)
		{
			sort(category.second.begin(), category.second.end(), [](const Project& a, const Project& b) { return a.name < b.name; });
		}

		return categories;
	}

	void DlgSampleProjects::Draw()
	{
		begin();
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

		if (ImGui::Begin("##DlgSampleProjects", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove))
		{
			const float kFilterWidth = 200;
			const float kFooterHeight = 2 * ImGui::GetFrameHeightWithSpacing();

			ImGui::SetCursorPosX(ImGui::GetWindowWidth() - kFilterWidth - 70);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Show :");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(kFilterWidth);

			if (ImGui::BeginCombo("##Filter", fCategory.empty() ? kAllProjects : fCategory.c_str()))
			{
				if (ImGui::Selectable(kAllProjects, fCategory.empty()))
				{
					fCategory.clear();
				}

				for (const auto& category : fCategories)
				{
					if (ImGui::Selectable(category.first.c_str(), fCategory == category.first))
					{
						fCategory = category.first;
						fSelectedFolder.clear();
					}
				}

				ImGui::EndCombo();
			}

			ImGui::BeginChild("##Projects", ImVec2(0, -kFooterHeight), true);

			for (const auto& category : fCategories)
			{
				if (!fCategory.empty() && fCategory != category.first)
				{
					continue;
				}

				ImGui::TextDisabled("%s", category.first.c_str());

				const float spacing = ImGui::GetStyle().ItemSpacing.x;
				const float width = (ImGui::GetContentRegionAvail().x + spacing) / kColumnCount - spacing;

				for (size_t i = 0; i < category.second.size(); ++i)
				{
					const Project& project = category.second[i];

					if (i % kColumnCount > 0)
					{
						ImGui::SameLine();
					}

					if (DrawProject(project, width))
					{
						fSelectedFolder = project.folder;

						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
						{
							OpenSelectedProject();
						}
					}
				}

				ImGui::Dummy(ImVec2(0, 8));
			}

			ImGui::EndChild();
			ImGui::Dummy(ImVec2(0, 2));
			ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 2 * BUTTON_WIDTH - 20);

			if (ImGui::Button("OK", ImVec2(BUTTON_WIDTH, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
			{
				OpenSelectedProject();
			}

			ImGui::SameLine();

			if (ImGui::Button("Cancel", ImVec2(BUTTON_WIDTH, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			{
				PushEvent(sdl::onCloseDialog);
			}
		}

		ImGui::End();
		end();
	}

	void DlgSampleProjects::OpenSelectedProject()
	{
		if (fSelectedFolder.empty())
		{
			app->ShowMessage(new DlgMessage("Warning", "Please select a sample project from the list."));
			return;
		}

		SDL_Event event = {};
		event.type = sdl::OnFileBrowserSelected;
		event.user.data1 = strdup(fSelectedFolder.c_str());
		SDL_PushEvent(&event);
	}
}
