//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxDialog.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxAppWindow.h"
#include "Rtt_LinuxSimulatedDevice.h"
#include "Rtt_LinuxSimulatorView.h"
#include "Rtt_Version.h"
#include "Rtt_FileSystem.h"
#include "Rtt_LuaContext.h"
#include "Rtt_LuaLibNative.h"
#include "Rtt_BitmapUtils.h"
#include <dirent.h>
#include <unistd.h>
#include <pwd.h>
#include <set>

using namespace std;

extern "C"
{
	int luaopen_lfs(lua_State* L);
}

namespace Rtt
{

	void PushEvent(int evt)
	{
		SDL_Event e = {};
		e.type = evt;
		SDL_PushEvent(&e);
	}

	// Simple helper function to load an image into a OpenGL texture with common settings
	bool LoadTextureFromFile(const char* filename, GLuint* out_texture, int* w, int* h)
	{
		// Load from file
		FILE* f = fopen(filename, "rb");
		if (f)
		{
			unsigned char* img = bitmapUtil::loadPNG(f, *w, *h);
			fclose(f);

			if (img)
			{
				// Create a OpenGL texture identifier
				GLuint image_texture;
				glGenTextures(1, &image_texture);
				glBindTexture(GL_TEXTURE_2D, image_texture);

				// Setup filtering parameters for display
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); // This is required on WebGL for non power-of-two textures
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); // Same

				// The engine leaves the alignment of its last upload.
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, *w, *h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);

				*out_texture = image_texture;

				free(img);
				return true;
			}
		}
		return false;
	}

	void DrawActivity(const ImVec2& center)
	{
		ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));

		ImGui::Begin("##DrawActivity", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
		ImGuiWindow* window = ImGui::GetCurrentWindow();

		const char* label = "##spinner";
		const float indicator_radius = 14;
		const ImVec4 main_color(0, 0, 1, 1);
		const ImVec4 backdrop_color(0, 0, 1, 0.7f);
		const int circle_count = 8;
		const float speed = 8;

		ImGuiContext& g = *GImGui;
		const ImGuiID id = window->GetID(label);

		const ImVec2 pos = window->DC.CursorPos;
		const float circle_radius = indicator_radius / 10.0f;
		const ImRect bb(pos, ImVec2(pos.x + indicator_radius * 2.0f, pos.y + indicator_radius * 2.0f));
		ImGui::ItemSize(bb, 0);
		if (ImGui::ItemAdd(bb, id))
		{
			const float t = g.Time;
			const auto degree_offset = 2.0f * IM_PI / circle_count;
			for (int i = 0; i < circle_count; ++i)
			{
				const auto x = indicator_radius * std::sin(degree_offset * i);
				const auto y = indicator_radius * std::cos(degree_offset * i);
				const auto growth = std::max(0.0f, std::sin(t * speed - i * degree_offset));
				ImVec4 color;
				color.x = main_color.x * growth + backdrop_color.x * (1.0f - growth);
				color.y = main_color.y * growth + backdrop_color.y * (1.0f - growth);
				color.z = main_color.z * growth + backdrop_color.z * (1.0f - growth);
				color.w = 1.0f;
				window->DrawList->AddCircleFilled(ImVec2(pos.x + indicator_radius + x, pos.y + indicator_radius - y), circle_radius + growth * circle_radius, ImGui::GetColorU32(color));
			}
		}
		ImGui::End();
	}

	//
	// Dlg base class
	//

	Window::Window(const string& title, int w, int h, Uint32 flags)
	{
		// save state
		window = SDL_GL_GetCurrentWindow();
		glcontext = SDL_GL_GetCurrentContext();
		imctx = ImGui::GetCurrentContext();

		flags |= SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI;
		fWindow = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, flags);
		fGLcontext = SDL_GL_CreateContext(fWindow);

		// A click on the window behind would otherwise hide the dialog.
		if (window && (SDL_GetWindowFlags(window) & SDL_WINDOW_SHOWN))
		{
			SDL_SetWindowModalFor(fWindow, window);
		}

		fImCtx = ImGui::CreateContext();
		ImGui::SetCurrentContext(fImCtx);

		ImGuiIO& io = ImGui::GetIO(); (void)io;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;       // Enable Keyboard Controls
		io.IniFilename = NULL;		// the working folder is the project's

		SetStyle();
		fFont.Init();

		// Setup Platform/Renderer backends
		ImGui_ImplSDL2_InitForOpenGL(fWindow, fGLcontext);
		const char* glsl_version = "#version 120";
		ImGui_ImplOpenGL3_Init(glsl_version);

		// restore state
		SDL_GL_MakeCurrent(window, glcontext);
		ImGui::SetCurrentContext(imctx);
	}

	Window::~Window()
	{
		// save state
		window = SDL_GL_GetCurrentWindow();
		glcontext = SDL_GL_GetCurrentContext();
		imctx = ImGui::GetCurrentContext();

		SDL_GL_MakeCurrent(fWindow, fGLcontext);
		ImGui::SetCurrentContext(fImCtx);
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplSDL2_Shutdown();
		ImGui::DestroyContext(fImCtx);

		// restore state
		SDL_GL_MakeCurrent(window, glcontext);
		ImGui::SetCurrentContext(imctx);

		SDL_GL_DeleteContext(fGLcontext);
		SDL_DestroyWindow(fWindow);
	}

	// Setup Dear ImGui style
	void Window::SetStyle()
	{
		Config& cfg = app->GetConfig();
		if (cfg["ColorScheme"].to_string() == "Light")
			PushEvent(sdl::OnStyleColorsLight);
		else if (cfg["ColorScheme"].to_string() == "Dark")
			PushEvent(sdl::OnStyleColorsDark);
		else
			PushEvent(sdl::OnStyleColorsClassic);
	}

	void Window::GetWindowSize(int* w, int* h)
	{
		SDL_GetWindowSize(fWindow, w, h);
	}

	void Window::MoveToCenter()
	{
		// center this window when appearing
		ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	}

	void Window::FocusHere()
	{
		// Auto-focus on window apparition
		ImGui::SetItemDefaultFocus();
		//ImGui::SetKeyboardFocusHere(-1); // Auto focus previous widget
	}

	void Window::begin()
	{
		// save state
		window = SDL_GL_GetCurrentWindow();
		glcontext = SDL_GL_GetCurrentContext();
		imctx = ImGui::GetCurrentContext();

		SDL_GL_MakeCurrent(fWindow, fGLcontext);
		ImGui::SetCurrentContext(fImCtx);

		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		MoveToCenter();

		// set background color
		const ImGuiStyle& style = ImGui::GetStyle();
		const ImVec4& bg = style.Colors[ImGuiCol_WindowBg];
		glClearColor(bg.x, bg.y, bg.z, bg.w);
		glClear(GL_COLOR_BUFFER_BIT);
	}

	void Window::end()
	{
		ImGui::EndFrame();

		ImGui::Render();

		// The next frame shows the text with the letters that this one lacks.
		if (!fFont.AddMissingLetters())
		{
			ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
			SDL_GL_SwapWindow(fWindow);
		}

		// restore state
		SDL_GL_MakeCurrent(window, glcontext);
		ImGui::SetCurrentContext(imctx);
	}

	void Window::ProcessEvent(const SDL_Event& evt)
	{
		imctx = ImGui::GetCurrentContext();
		ImGui::SetCurrentContext(fImCtx);

		if (evt.type == SDL_WINDOWEVENT && evt.window.event == SDL_WINDOWEVENT_CLOSE && evt.window.windowID == SDL_GetWindowID(fWindow))
		{
			if (CanClose())
			{
				PushEvent(sdl::onCloseDialog);
			}
			goto done;
		}

		// filter events
		switch (evt.type)
		{
		case SDL_MOUSEMOTION:
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
		case 	SDL_MOUSEWHEEL:
		case SDL_KEYDOWN:
		case SDL_KEYUP:
		case SDL_TEXTINPUT:
		case SDL_WINDOWEVENT:
			if (evt.window.windowID != SDL_GetWindowID(fWindow))
			{
				goto done;
			}
			break;
		case sdl::OnStyleColorsLight:
			ImGui::StyleColorsLight();
			goto done;
		case sdl::OnStyleColorsClassic:
			ImGui::StyleColorsClassic();
			goto done;
		case sdl::OnStyleColorsDark:
			ImGui::StyleColorsDark();
			goto done;
		default:
			break;
		}

		ImGui_ImplSDL2_ProcessEvent(&evt);

	done:
		ImGui::SetCurrentContext(imctx);
	}

	//
	// About dialog
	//

	DlgAbout::DlgAbout(const std::string& title, int w, int h)
		: Window(title, w, h)
		, tex_id(0)
		, width(0)
		, height(0)
	{
		begin();
		string iconPath = GetStartupPath(NULL);
		iconPath.append("/Resources/solar2d.png");
		LoadTextureFromFile(iconPath.c_str(), &tex_id, &width, &height);
		end();
	}

	DlgAbout::~DlgAbout()
	{
		if (tex_id > 0)
		{
			glDeleteTextures(1, &tex_id);
		}
	}

	void DlgAbout::Draw()
	{
		begin();
		if (ImGui::Begin("##DlgAbout", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		{
			const ImVec2& window_size = ImGui::GetWindowSize();

			if (tex_id > 0)
			{
				ImVec2 uv_min = ImVec2(0.0f, 0.0f);                 // Top-left
				ImVec2 uv_max = ImVec2(1.0f, 1.0f);                 // Lower-right
				ImVec4 tint_col = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);   // No tint
				ImVec4 border_col = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
				ImGui::SetCursorPosX((window_size.x - width) * 0.5f);
				ImGui::Image((void*)(intptr_t)tex_id, ImVec2(width / 2, height / 2), uv_min, uv_max, tint_col, border_col);
			}

			string s = "Solar2D Simulator";
			ImGui::SetCursorPosX((window_size.x - ImGui::CalcTextSize(s.c_str()).x) * 0.5f);
			ImGui::TextUnformatted(s.c_str());

			s = Rtt_STRING_BUILD " (" Rtt_STRING_BUILD_DATE ")";
			ImGui::SetCursorPosX((window_size.x - ImGui::CalcTextSize(s.c_str()).x) * 0.5f);
			ImGui::TextUnformatted(s.c_str());

			s = Rtt_STRING_COPYRIGHT;
			ImGui::SetCursorPosX((window_size.x - ImGui::CalcTextSize(s.c_str()).x) * 0.5f);
			ImGui::TextUnformatted(s.c_str());

			s = "https://solar2d.com";
			ImGui::SetCursorPosX((window_size.x - ImGui::CalcTextSize(s.c_str()).x) * 0.5f);
			if (ImGui::Button(s.c_str()))
			{
				OpenURL(s);
			}

			s = "OK";
			ImGui::Dummy(ImVec2(20, 20));
			ImGui::SetCursorPosX((window_size.x - BUTTON_WIDTH) * 0.5f);
			bool isOkPressed = ImGui::Button(s.c_str(), ImVec2(BUTTON_WIDTH, 0));
			FocusHere();

			//  (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
			if (isOkPressed || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter))
			{
				PushEvent(sdl::onCloseDialog);
			}

			ImGui::End();
		}
		end();
	}

	//
	// File dialog
	//

	DlgOpen::DlgOpen(const std::string& title, int w, int h, const string& startFolder)
		: Window(title, w, h)
		, fileDialog(ImGuiFileBrowserFlags_EnterNewFilename | ImGuiFileBrowserFlags_CloseOnEsc | ImGuiFileBrowserFlags_NoTitleBar)
	{
		fileDialog.SetWindowSize(w, h);
		fileDialog.SetTitle("##DlgOpen");
		fileDialog.SetTypeFilters({ ".lua" });
		fileDialog.SetPwd(startFolder.empty() ? GetHomePath() : startFolder);
		fileDialog.Open();
	}

	DlgOpen::~DlgOpen()
	{
	}

	void DlgOpen::Draw()
	{
		begin();
		if (ImGui::Begin("##DlgOpen", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		{
			fileDialog.Display();
			if (fileDialog.HasSelected())
			{
				SDL_Event e = {};
				e.type = sdl::OnFileBrowserSelected;
				e.user.data1 = strdup(fileDialog.GetSelected().string().c_str());
				SDL_PushEvent(&e);

				fileDialog.ClearSelected();
			}

			if (!fileDialog.IsOpened())
			{
				PushEvent(sdl::onCloseDialog);
			}
			ImGui::End();
		}
		end();
	}

	//
	// DlgNewProject
	//

	DlgNewProject::DlgNewProject(const std::string& title, int w, int h)
		: Window(title, w, h)
		, fileDialog(ImGuiFileBrowserFlags_SelectDirectory | ImGuiFileBrowserFlags_CreateNewDir | ImGuiFileBrowserFlags_CloseOnEsc)
		, fRootFolder(string(GetHomePath()) + "/Documents/Solar2D Projects")
		, fFocusedInput(fApplicationNameInput)
		, fTemplateIndex(0)
		, fOrientationIndex(0)
	{
		*fApplicationNameInput = 0;
		SelectScreenSize(0);

		fileDialog.SetTitle("Select the root folder that your Solar2D project folder will be created under.");
		fileDialog.SetWindowSize(w, h);
	}

	void DlgNewProject::SelectScreenSize(int index)
	{
		fSizeIndex = index;

		if (index == 0)
		{
			strcpy(fWidthInput, "320");
			strcpy(fHeightInput, "480");
		}
		else if (index == 1)
		{
			strcpy(fWidthInput, "768");
			strcpy(fHeightInput, "1024");
		}
	}

	static string Trim(const string& text)
	{
		const char* kSpaces = " \t";
		const size_t first = text.find_first_not_of(kSpaces);
		return first == string::npos ? "" : text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
	}

	void DlgNewProject::TakeFocus(const char* input)
	{
		if (fFocusedInput == input)
		{
			ImGui::SetKeyboardFocusHere();
			fFocusedInput = NULL;
		}
	}

	string DlgNewProject::GetProjectPath() const
	{
		const string name = Trim(fApplicationNameInput);
		return name.empty() ? fRootFolder : (filesystem::path(fRootFolder) / name).string();
	}

	// Lets only digits into an input field.
	static int FilterDigits(ImGuiInputTextCallbackData* data)
	{
		return data->EventChar >= '0' && data->EventChar <= '9' ? 0 : 1;
	}

	void DlgNewProject::Draw()
	{
		begin();
		if (ImGui::Begin("##DlgNewProject", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		{
			// The Escape key that closes the folder dialog is not for this one.
			const bool isBrowsing = fileDialog.IsOpened();
			fileDialog.Display();
			if (fileDialog.HasSelected())
			{
				fRootFolder = fileDialog.GetSelected().string();
				fileDialog.ClearSelected();
			}

			string s;
			const ImVec2& window_size = ImGui::GetWindowSize();

			ImGui::Dummy(ImVec2(10, 10));

			ImGui::PushItemWidth(400);		// input field width

			s = "Application Name :";
			float label_width = ImGui::CalcTextSize(s.c_str()).x;
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(s.c_str());
			ImGui::SameLine();
			ImGui::SetCursorPosX(label_width + 20);

			TakeFocus(fApplicationNameInput);
			ImGui::InputText("##ApplicationName", fApplicationNameInput, sizeof(fApplicationNameInput));

			s = "Project Folder :";
			ImGui::AlignTextToFramePadding();
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + label_width - ImGui::CalcTextSize(s.c_str()).x);
			ImGui::TextUnformatted(s.c_str());
			ImGui::SameLine();
			ImGui::SetCursorPosX(label_width + 20);

			string projectPath = GetProjectPath();
			ImGui::InputText("##ProjectFolder", &projectPath[0], projectPath.size() + 1, ImGuiInputTextFlags_ReadOnly);
			ImGui::SameLine();
			if (ImGui::Button("Browse..."))
			{
				fileDialog.SetPwd(fRootFolder);
				fileDialog.Open();
			}
			ImGui::PopItemWidth();

			// templates
			ImGui::Dummy(ImVec2(10, 10));
			float yGroup1 = ImGui::GetCursorPosY();
			ImGui::TextUnformatted("Project Template");
			ImGui::RadioButton("Blank", &fTemplateIndex, 0);
			ImGui::TextUnformatted("   Creates a project folder with an empty \"main.lua\" file.");
			ImGui::RadioButton("Tab Bar Application", &fTemplateIndex, 1);
			ImGui::TextUnformatted("   Multiscreen application using a Tab Bar for navigation.");
			ImGui::RadioButton("Physics Based Game", &fTemplateIndex, 2);
			ImGui::TextUnformatted("   Application using the physics and composer APIs.");

			// The eBook template is made for the screen of a tablet.
			if (ImGui::RadioButton("eBook", &fTemplateIndex, 3))
			{
				SelectScreenSize(1);
			}

			ImGui::TextUnformatted("   Multi-page interface using the composer API.");

			const float templatesEnd = ImGui::GetCursorPosY();
			float x = 450;
			ImGui::SetCursorPosY(yGroup1);

			// project template combo
			ImGui::SetCursorPosX(x);
			ImGui::TextUnformatted("Upright Screen Size");
			const char* sizes[] = { "Phone Preset", "Tablet Preset", "Custom" };
			int sizeIndex = fSizeIndex;
			ImGui::SetCursorPosX(x);
			ImGui::SetNextItemWidth(200);
			if (ImGui::Combo("##UprightScreenSize", &sizeIndex, sizes, IM_ARRAYSIZE(sizes)))
			{
				SelectScreenSize(sizeIndex);
			}

			ImGui::BeginDisabled(fSizeIndex < 2);		// disable if not custom
			ImGui::PushItemWidth(60);		// input field width

			const ImGuiInputTextFlags digitsOnly = ImGuiInputTextFlags_CallbackCharFilter;
			const float xInput = x + ImGui::CalcTextSize("Height :").x + 10;

			ImGui::SetCursorPosX(x);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Width :");
			ImGui::SameLine();
			ImGui::SetCursorPosX(xInput);
			TakeFocus(fWidthInput);
			ImGui::InputText("##templateWidth", fWidthInput, sizeof(fWidthInput), digitsOnly, FilterDigits);

			ImGui::SetCursorPosX(x);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Height :");
			ImGui::SameLine();
			ImGui::SetCursorPosX(xInput);
			TakeFocus(fHeightInput);
			ImGui::InputText("##templateHeight", fHeightInput, sizeof(fHeightInput), digitsOnly, FilterDigits);

			ImGui::PopItemWidth();
			ImGui::EndDisabled();

			// default orientation
			ImGui::Dummy(ImVec2(20, 10));
			ImGui::SetCursorPosX(x);
			ImGui::TextUnformatted("Default Orientation");
			ImGui::SetCursorPosX(x);
			ImGui::RadioButton("Upright", &fOrientationIndex, 0);	ImGui::SameLine();
			ImGui::RadioButton("Sideways", &fOrientationIndex, 1);

			// ok + cancel
			s = "OK";
			ImGui::SetCursorPosY(Max(templatesEnd, ImGui::GetCursorPosY()) + 20);
			ImGui::SetCursorPosX((window_size.x - 2 * BUTTON_WIDTH) * 0.5f);
			if (ImGui::Button(s.c_str(), ImVec2(BUTTON_WIDTH, 0)) || (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
			{
				CreateProject();
			}

			s = "Cancel";
			ImGui::SameLine();
			if (ImGui::Button(s.c_str(), ImVec2(BUTTON_WIDTH, 0)) || (!isBrowsing && ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)))
			{
				PushEvent(sdl::onCloseDialog);
			}

			ImGui::End();
		}
		end();
	}

	void DlgNewProject::CreateProject()
	{
		const string name = Trim(fApplicationNameInput);
		const string projectPath = GetProjectPath();
		const int width = atoi(fWidthInput);
		const int height = atoi(fHeightInput);
		string warning;
		fFocusedInput = fApplicationNameInput;

		if (name.empty())
		{
			warning = "You must provide an application name.";
		}
		else if (name.find_first_of("<>:\"/\\|?*") != string::npos)
		{
			warning = "The application name is invalid. It cannot include the following characters:\n     < > : \" / \\ | ? *";
		}
		else if (name == "." || name == "..")
		{
			warning = "The application name is invalid. It cannot be \"" + name + "\".";
		}
		else if (width < 1)
		{
			warning = "You must provide a valid screen width value.";
			fFocusedInput = fWidthInput;
		}
		else if (height < 1)
		{
			warning = "You must provide a valid screen height value.";
			fFocusedInput = fHeightInput;
		}
		else if (Rtt_FileExists((projectPath + "/main.lua").c_str()))
		{
			warning = "The project path that you have selected already contains a Solar2D project. Please choose another location.";
		}

		if (!warning.empty())
		{
			app->ShowMessage(new DlgMessage("Warning", warning));
			return;
		}

		const vector<string> files = FindFilesToReplace(projectPath);

		if (files.empty())
		{
			CreateProjectFiles(projectPath);
			return;
		}

		string question = "The project folder already contains files that the new project would replace:\n";

		for (const string& file : files)
		{
			question += "\n" + file;
		}

		smart_ptr<DlgNewProject> dialog = this;

		auto listener = [dialog, projectPath](int buttonIndex, bool)
		{
			if (buttonIndex == 0)
			{
				dialog->CreateProjectFiles(projectPath);
			}
		};

		app->ShowMessage(new DlgMessage("Replace Files", question + "\n\nDo you want to replace them?", { "Yes", "No" }, listener));
	}

	void DlgNewProject::CreateProjectFiles(const string& projectPath)
	{
		error_code error;
		string warning;
		filesystem::create_directories(projectPath, error);

		if (!filesystem::is_directory(projectPath, error))
		{
			warning = "The \"Project Folder\" directory could not be created. This can happen for the following reasons:\n1) The provided path contains invalid characters.\n2) You do not have permission to create a folder at that location.";
		}
		else if (!CopyTemplate(projectPath))
		{
			warning = "Failed to create project files.";
		}

		if (!warning.empty())
		{
			app->ShowMessage(new DlgMessage("Warning", warning));
			return;
		}

		LinuxSimulatorServices().ShowProjectFiles(projectPath.c_str());
		PushEvent(sdl::OnOpenInEditor);
		PushEvent(sdl::onCloseDialog);
	}

	static const char* kTemplateNames[] = { "blank", "app", "game", "ebook" };

	static string GetHomeScreenFolder()
	{
		return string(GetStartupPath(NULL)) + "/Resources/homescreen";
	}

	string DlgNewProject::GetTemplateFolder() const
	{
		return GetHomeScreenFolder() + "/templates/" + kTemplateNames[fTemplateIndex];
	}

	vector<string> DlgNewProject::FindFilesToReplace(const string& projectPath) const
	{
		// newproject.lua writes these for every template.
		set<string> files = { "build.settings", "config.lua" };
		const filesystem::path folder = GetTemplateFolder();
		error_code error;

		for (filesystem::recursive_directory_iterator item(folder, error), end; item != end && !error; item.increment(error))
		{
			error_code itemError;

			if (!item->is_directory(itemError))
			{
				files.insert(item->path().lexically_relative(folder).string());
			}
		}

		if (error)
		{
			Rtt_LogException("ERROR: Failed to list the files of %s: %s\n", folder.c_str(), error.message().c_str());
		}

		vector<string> existingFiles;

		for (const string& file : files)
		{
			const filesystem::file_status status = filesystem::symlink_status(filesystem::path(projectPath) / file, error);

			if (filesystem::exists(status) && !filesystem::is_directory(status))
			{
				existingFiles.push_back(file);
			}
		}

		return existingFiles;
	}

	bool DlgNewProject::CopyTemplate(const string& projectPath) const
	{
		const string homeScreenFolder = GetHomeScreenFolder();
		const string script = homeScreenFolder + "/newproject.lua";

		lua_State* L = luaL_newstate();
		luaL_openlibs(L);
		Rtt::LuaContext::RegisterModuleLoader(L, "lfs", luaopen_lfs);

		int status = luaL_loadfile(L, script.c_str());

		if (status == 0)
		{
			lua_createtable(L, 0, 7);
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "isSimulator");

			lua_pushstring(L, kTemplateNames[fTemplateIndex]);
			lua_setfield(L, -2, "template");

			lua_pushinteger(L, atoi(fWidthInput));
			lua_setfield(L, -2, "width");

			lua_pushinteger(L, atoi(fHeightInput));
			lua_setfield(L, -2, "height");

			lua_pushstring(L, fOrientationIndex == 0 ? "portrait" : "landscapeRight");
			lua_setfield(L, -2, "orientation");

			lua_pushstring(L, projectPath.c_str());
			lua_setfield(L, -2, "savePath");

			lua_pushstring(L, (homeScreenFolder + "/templates").c_str());
			lua_setfield(L, -2, "templateBaseDir");

			status = Rtt::LuaContext::DoCall(L, 1, 0);
		}

		lua_close(L);

		// The script only prints the files that it cannot write.
		return status == 0 && Rtt_FileExists((projectPath + "/main.lua").c_str());
	}

	//
	//
	//

	DlgPreferences::DlgPreferences(const std::string& title, int w, int h)
		: Window(title, w, h)
		, fRelaunchIndex(1)
		, fHidesWelcome(false)
		, fShowErrors(true)
		, fOpenlastProject(false)
		, fStyleIndex(0)
		, fDebugBuildProcess(false)
	{
		Config& cfg = app->GetConfig();
		fRelaunchIndex = cfg["relaunchOnFileChange"].to_string() == "Always" ? 0 : (cfg["relaunchOnFileChange"].to_string() == "Ask" ? 2 : 1);
		fHidesWelcome = !cfg["showWelcome"].to_bool();
		fShowErrors = cfg["showRuntimeErrors"].to_bool();
		fOpenlastProject = cfg["openLastProject"].to_bool();
		fStyleIndex = cfg["ColorScheme"].to_string() == "Light" ? 0 : (cfg["ColorScheme"].to_string() == "Dark" ? 2 : 1);
		fDebugBuildProcess = cfg["debugBuildProcess"].to_int() > 0;
	}

	DlgPreferences::~DlgPreferences()
	{
	}

	void DlgPreferences::Draw()
	{
		begin();
		if (ImGui::Begin("##DlgAbout", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		{
			const ImVec2& window_size = ImGui::GetWindowSize();

			ImGui::Checkbox("Don't show the Welcome screen", &fHidesWelcome);
			ImGui::Checkbox("Show Runtime Errors", &fShowErrors);
			ImGui::Checkbox("Automatically open last project", &fOpenlastProject);
			ImGui::Checkbox("Debug Build Process", &fDebugBuildProcess);

			string s = "Relaunch Simulator when project is modified?";
			ImGui::Dummy(ImVec2(100, 10));
			ImGui::TextUnformatted(s.c_str());
			ImGui::RadioButton("Always", &fRelaunchIndex, 0);
			ImGui::RadioButton("Never", &fRelaunchIndex, 1);
			ImGui::RadioButton("Ask Every Time", &fRelaunchIndex, 2);

			s = "GUI Color Scheme";
			ImGui::Dummy(ImVec2(100, 10));
			ImGui::TextUnformatted(s.c_str());
			if (ImGui::RadioButton("Light", &fStyleIndex, 0))
			{
				PushEvent(sdl::OnStyleColorsLight);
			}
			if (ImGui::RadioButton("Classic", &fStyleIndex, 1))
			{
				PushEvent(sdl::OnStyleColorsClassic);
			}
			if (ImGui::RadioButton("Dark", &fStyleIndex, 2))
			{
				PushEvent(sdl::OnStyleColorsDark);
			}

			// ok + cancel + help
			ImGui::Dummy(ImVec2(100, 30));
			ImGui::SetCursorPosX((window_size.x - BUTTON_WIDTH * 3 - ImGui::GetStyle().ItemSpacing.x * 2) * 0.5f);
			bool IsOkPressed = ImGui::Button("OK", ImVec2(BUTTON_WIDTH, 0));
			if (IsOkPressed || (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter)))
			{
				Config& cfg = app->GetConfig();
				cfg["relaunchOnFileChange"] = fRelaunchIndex == 0 ? "Always" : (fRelaunchIndex == 2 ? "Ask" : "Never");
				cfg["showWelcome"] = !fHidesWelcome;
				cfg["showRuntimeErrors"] = fShowErrors;
				cfg["openLastProject"] = fOpenlastProject;
				cfg["debugBuildProcess"] = fDebugBuildProcess ? 100 : 0;
				cfg["ColorScheme"] = fStyleIndex == 0 ? "Light" : (fStyleIndex == 2 ? "Dark" : "Standard");
				cfg.Save();

				PushEvent(sdl::OnPreferencesChanged);
				PushEvent(sdl::onCloseDialog);
			}

			ImGui::SameLine();
			bool IsCancelPressed = ImGui::Button("Cancel", ImVec2(BUTTON_WIDTH, 0));
			if (IsCancelPressed || (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)))
			{
				// reset old values
				SetStyle();
				PushEvent(sdl::onCloseDialog);
			}

			ImGui::SameLine();
			bool isHelpPressed = ImGui::Button("Help", ImVec2(BUTTON_WIDTH, 0));
			if (isHelpPressed || (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_F1, false)))
			{
				SDL_Event event = {};
				event.type = sdl::OnOpenDocumentation;
				event.user.data1 = strdup("https://docs.coronalabs.com/daily/guide/start/installWin/index.html#corona-simulator-preferences");
				SDL_PushEvent(&event);
			}
			FocusHere();

			ImGui::End();
		}
		end();
	}

#ifdef Rtt_AUTHORING_SIMULATOR
	//
	// DlgViewAs
	//

	static void PushViewEvent(TargetDevice::Skin skin)
	{
		SDL_Event event = {};
		event.type = sdl::OnChangeView;
		event.user.code = skin;
		SDL_PushEvent(&event);
	}

	static bool IsBorderless(int skin)
	{
		return strncmp(TargetDevice::DeviceTypeForSkin(skin), "borderless-", 11) == 0;
	}

	DlgViewAs::DlgViewAs(const std::string& title, int w, int h, TargetDevice::Skin currentSkin)
		: Window(title, w, h)
		, fCurrentSkin(currentSkin)
	{
	}

	void DlgViewAs::Draw()
	{
		begin();
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

		if (ImGui::Begin("##DlgViewAs", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove))
		{
			const float buttonHeight = ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().ItemSpacing.y;

			if (ImGui::BeginChild("##Devices", ImVec2(0, -buttonHeight), true))
			{
				DrawSkins();
			}

			ImGui::EndChild();

			ImGui::SetCursorPosX((ImGui::GetWindowSize().x - BUTTON_WIDTH) * 0.5f);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().ItemSpacing.y);

			if (ImGui::Button("Close", ImVec2(BUTTON_WIDTH, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			{
				PushEvent(sdl::onCloseDialog);
			}
		}

		ImGui::End();
		end();
	}

	void DlgViewAs::DrawSkins()
	{
		const bool isCurrentBorderless = fCurrentSkin >= 0 && IsBorderless(fCurrentSkin);
		bool isInBorderless = false;
		bool isGroupOpen = true;

		// The borderless devices are the last ones.
		for (int skin = 0; skin < TargetDevice::fSkinCount; skin++)
		{
			if (!isInBorderless && IsBorderless(skin))
			{
				isInBorderless = true;
				ImGui::Separator();
				isGroupOpen = ImGui::TreeNodeEx("Borderless", ImGuiTreeNodeFlags_SpanAvailWidth | (isCurrentBorderless ? ImGuiTreeNodeFlags_DefaultOpen : 0));
			}
			else if (isGroupOpen && skin > 0 && strcmp(TargetDevice::DeviceTypeForSkin(skin), TargetDevice::DeviceTypeForSkin(skin - 1)) != 0)
			{
				ImGui::Separator();
			}

			if (isGroupOpen)
			{
				DrawSkin(skin);
			}
		}

		if (isInBorderless && isGroupOpen)
		{
			ImGui::TreePop();
		}

		ImGui::Separator();
		const bool isCurrent = fCurrentSkin == TargetDevice::kCustomSkin;

		if (ImGui::Selectable("Custom Device...", isCurrent))
		{
			PushEvent(sdl::OnCustomDevice);
		}

		MarkCurrent(isCurrent);
	}

	void DlgViewAs::DrawSkin(int skin)
	{
		const bool isCurrent = skin == fCurrentSkin;
		const string size = to_string(TargetDevice::WidthForSkin(skin)) + "x" + to_string(TargetDevice::HeightForSkin(skin));

		ImGui::PushID(skin);

		if (ImGui::Selectable("##Device", isCurrent))
		{
			PushViewEvent((TargetDevice::Skin)skin);
		}

		MarkCurrent(isCurrent);
		ImGui::PopID();

		// ImGui hides what follows "##" in the label of an item, but not in a text.
		ImGui::SameLine(0, 0);
		ImGui::TextUnformatted(TargetDevice::NameForSkin(skin));
		ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(size.c_str()).x);
		ImGui::TextUnformatted(size.c_str());
	}

	void DlgViewAs::MarkCurrent(bool isCurrent)
	{
		if (isCurrent)
		{
			if (ImGui::IsWindowAppearing())
			{
				ImGui::SetScrollHereY();
			}

			ImGui::SetItemDefaultFocus();
		}
	}

	//
	// DlgCustomDevice
	//

	struct CustomDevicePlatform
	{
		const char* name;

		/// The device type in the skin
		const char* tag;
	};

	static const CustomDevicePlatform kCustomDevicePlatforms[] =
	{
		{ "Android", "android" },
		{ "iOS", "ios" },
		{ "macOS", "macos" },
		{ "tvOS", "tvos" },
		{ "Windows", "win32" },
		{ "Windows Phone", "winphone" },
	};

	DlgCustomDevice::DlgCustomDevice(const std::string& title, int w, int h)
		: Window(title, w, h)
		, fPlatformIndex(-1)
	{
		const CustomDevice device(app->GetConfig());
		snprintf(fNameInput, sizeof(fNameInput), "%s", device.name.c_str());
		snprintf(fWidthInput, sizeof(fWidthInput), "%d", device.width);
		snprintf(fHeightInput, sizeof(fHeightInput), "%d", device.height);

		for (int i = 0; i < IM_ARRAYSIZE(kCustomDevicePlatforms); i++)
		{
			if (device.platform == kCustomDevicePlatforms[i].tag)
			{
				fPlatformIndex = i;
			}
		}
	}

	void DlgCustomDevice::Draw()
	{
		begin();
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

		if (ImGui::Begin("##DlgCustomDevice", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove))
		{
			const float kNumberWidth = 60;
			const float inputX = ImGui::CalcTextSize("Screen Height:").x + 20;

			auto drawLabel = [inputX](const char* label)
			{
				ImGui::SetCursorPosX(inputX - ImGui::GetStyle().ItemSpacing.x - ImGui::CalcTextSize(label).x);
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(label);
				ImGui::SameLine();
			};

			ImGui::Dummy(ImVec2(0, 4));

			drawLabel("Device Name:");
			ImGui::SetNextItemWidth(-1);

			if (ImGui::IsWindowAppearing())
			{
				ImGui::SetKeyboardFocusHere();
			}

			ImGui::InputText("##Name", fNameInput, sizeof(fNameInput));

			drawLabel("Screen Width:");
			ImGui::SetNextItemWidth(kNumberWidth);
			ImGui::InputText("##Width", fWidthInput, sizeof(fWidthInput), ImGuiInputTextFlags_CallbackCharFilter, FilterDigits);

			drawLabel("Screen Height:");
			ImGui::SetNextItemWidth(kNumberWidth);
			ImGui::InputText("##Height", fHeightInput, sizeof(fHeightInput), ImGuiInputTextFlags_CallbackCharFilter, FilterDigits);

			auto getName = [](void*, int index, const char** name)
			{
				*name = kCustomDevicePlatforms[index].name;
				return true;
			};

			drawLabel("Platform:");
			ImGui::SetNextItemWidth(140);
			ImGui::Combo("##Platform", &fPlatformIndex, getName, NULL, IM_ARRAYSIZE(kCustomDevicePlatforms));
			const bool isPlatformFocused = ImGui::IsItemFocused();

			ImGui::Dummy(ImVec2(0, 8));
			ImGui::SetCursorPosX(ImGui::GetWindowSize().x - 2 * BUTTON_WIDTH - ImGui::GetStyle().ItemSpacing.x - ImGui::GetStyle().WindowPadding.x);

			const bool isOkPressed = ImGui::Button("OK", ImVec2(BUTTON_WIDTH, 0));
			ImGui::SameLine();
			const bool isCancelPressed = ImGui::Button("Cancel", ImVec2(BUTTON_WIDTH, 0));

			// Enter opens the list and presses the button that has the focus.
			const bool isEnterTaken = isPlatformFocused || ImGui::IsItemFocused();
			const bool isWindowFocused = ImGui::IsWindowFocused();

			if (isCancelPressed || (isWindowFocused && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
			{
				PushEvent(sdl::onCloseDialog);
			}
			else if (isOkPressed || (isWindowFocused && !isEnterTaken && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
			{
				Save();
				PushViewEvent(TargetDevice::kCustomSkin);
			}
		}

		ImGui::End();
		end();
	}

	void DlgCustomDevice::Save()
	{
		CustomDevice device(app->GetConfig());
		device.name = fNameInput;
		device.width = atoi(fWidthInput);
		device.height = atoi(fHeightInput);

		if (fPlatformIndex >= 0)
		{
			device.platform = kCustomDevicePlatforms[fPlatformIndex].tag;
		}

		device.Save(app->GetConfig());
	}

#endif

	//
	// DlgAlert
	//

	static const int kAlertMargin = 20;
	static const int kAlertMinWidth = 400;
	static const int kAlertMinHeight = 150;

	// A wider text is hard to read, so only a button label can make the window wider.
	static const int kAlertPreferredMaxWidth = 800;

	DlgAlert::DlgAlert(SDL_Window* parent, const char* title, const char* msg, const char** buttonLabels, int numButtons, bool isButtonOrderRightToLeft, bool isCancellable, LuaResource* resource)
		: Window(title, kAlertMinWidth, kAlertMinHeight, SDL_WINDOW_HIDDEN)
		, fMsg(msg)
		, fTextHeight(0)
		, fIsEnterPressed(false)
		, fCallback(resource)
		, fIsButtonOrderRightToLeft(isButtonOrderRightToLeft)
		, fIsCancellable(isCancellable || numButtons <= 0)
		, fIsClosed(false)
		, fPressedButton(-1)
	{
		string text = fMsg;

		for (int i = 0; i < numButtons; i++)
		{
			fButtons.push_back(buttonLabels[i]);
			text += fButtons.back();
		}

		fFont.AddText(text);
		SetSizeToFit(parent);

		if (!fIsCancellable)
		{
			RemoveTitleBarButtons(GetWindow());
		}

		SDL_SetWindowModalFor(GetWindow(), parent);
		SDL_ShowWindow(GetWindow());
	}

	void DlgAlert::SetSizeToFit(SDL_Window* parent)
	{
		int display = Max(SDL_GetWindowDisplayIndex(parent), 0);
		SDL_Rect screen = { 0, 0, kAlertMinWidth, kAlertMinHeight };
		SDL_GetDisplayUsableBounds(display, &screen);

		// The title bar and the borders are not known before the window is shown.
		const int maxWidth = screen.w - 2 * kAlertMargin;
		const int maxHeight = screen.h - 4 * kAlertMargin;
		const int preferredMaxWidth = Min(maxWidth, kAlertPreferredMaxWidth);
		const ImGuiStyle style;
		int width = Min(kAlertMinWidth, maxWidth);

		for (const string& label : fButtons)
		{
			float buttonWidth = fFont.GetTextSize(label, 0).x + 4 * style.FramePadding.x;
			buttonWidth = Min(Max(buttonWidth, (float)BUTTON_WIDTH), (float)(maxWidth - 2 * kAlertMargin));
			fButtonWidths.push_back(buttonWidth);
			width = Max(width, (int)buttonWidth + 2 * kAlertMargin);
		}

		float rowWidth = 0;

		for (int i = 0; i < fButtons.size(); i++)
		{
			int index = fIsButtonOrderRightToLeft ? fButtons.size() - 1 - i : i;
			float newRowWidth = rowWidth + style.ItemSpacing.x + fButtonWidths[index];

			if (fButtonRows.empty() || newRowWidth + 2 * kAlertMargin > Max(width, preferredMaxWidth))
			{
				fButtonRows.push_back(vector<int>());
				newRowWidth = fButtonWidths[index];
			}

			fButtonRows.back().push_back(index);
			rowWidth = newRowWidth;
			width = Max(width, (int)rowWidth + 2 * kAlertMargin);
		}

		fTextHeight = fFont.GetTextSize(fMsg, width - 2 * kAlertMargin).y;

		while (fTextHeight > width / 2 && width < preferredMaxWidth)
		{
			width = Min(width + BUTTON_WIDTH, preferredMaxWidth);
			fTextHeight = fFont.GetTextSize(fMsg, width - 2 * kAlertMargin).y;
		}

		const float buttonHeight = fFont.GetTextSize("OK", 0).y + 2 * style.FramePadding.y + style.ItemSpacing.y;
		const int heightWithoutText = 3 * kAlertMargin + (int)(buttonHeight * Max((int)fButtonRows.size(), 1));

		// A longer text scrolls.
		fTextHeight = Max(Min(fTextHeight, (float)(maxHeight - heightWithoutText)), buttonHeight);
		int height = Max(heightWithoutText + (int)fTextHeight, kAlertMinHeight);

		SDL_SetWindowSize(GetWindow(), width, height);
		SDL_SetWindowPosition(GetWindow(), SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
	}

	DlgAlert::~DlgAlert()
	{
		if (fCallback)
			delete fCallback;
	}

	void DlgAlert::Draw()
	{
		begin();

		int w, h;
		GetWindowSize(&w, &h);
		ImGui::SetNextWindowSize(ImVec2(w, h));

		if (ImGui::Begin("##DlgAlert", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove))
		{
			const ImGuiStyle& style = ImGui::GetStyle();
			const bool isAppearing = ImGui::IsWindowAppearing();

			ImGui::SetCursorPos(ImVec2(kAlertMargin, kAlertMargin));

			// The scroll bar takes the place of the right margin.
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
			ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0);
			ImGui::BeginChild("##Message", ImVec2(w - kAlertMargin, fTextHeight), false, ImGuiWindowFlags_NoNavFocus);
			ImGui::PushTextWrapPos(w - 2 * kAlertMargin);
			ImGui::TextUnformatted(fMsg.c_str(), fMsg.c_str() + fMsg.size());
			ImGui::PopTextWrapPos();
			ImGui::EndChild();
			ImGui::PopStyleVar(2);

			ImGui::SetCursorPosY(2 * kAlertMargin + fTextHeight);
			int focusedButton = 0;

			for (const vector<int>& row : fButtonRows)
			{
				float rowWidth = -style.ItemSpacing.x;

				for (int index : row)
				{
					rowWidth += fButtonWidths[index] + style.ItemSpacing.x;
				}

				ImGui::SetCursorPosX((w - rowWidth) * 0.5f);

				for (int index : row)
				{
					ImGui::PushID(index);

					if (ImGui::Button(fButtons[index].c_str(), ImVec2(fButtonWidths[index], 0)))
					{
						Close(index);
					}

					if (index == 0)
					{
						ImGui::SetItemDefaultFocus();
					}

					if (ImGui::IsItemFocused())
					{
						focusedButton = index;
					}

					ImGui::PopID();
					ImGui::SameLine();
				}

				ImGui::NewLine();
			}

			// An alert without labels still needs a way to close it.
			if (fButtons.empty())
			{
				ImGui::SetCursorPosX((w - BUTTON_WIDTH) * 0.5f);

				if (ImGui::Button("OK", ImVec2(BUTTON_WIDTH, 0)))
				{
					Close(-1);
				}
			}

			if (isAppearing)
			{
				// Shows from the start which button the Enter key presses.
				ImGui::GetCurrentContext()->NavDisableHighlight = false;
			}

			if (fIsEnterPressed)
			{
				Close(focusedButton);
			}

			if (fIsCancellable && ImGui::IsKeyPressed(ImGuiKey_Escape))
			{
				Close(-1);
			}
		}

		ImGui::End();
		end();
	}

	void DlgAlert::ProcessEvent(const SDL_Event& evt)
	{
		if (evt.type == SDL_WINDOWEVENT && evt.window.event == SDL_WINDOWEVENT_CLOSE)
		{
			if (fIsCancellable && evt.window.windowID == SDL_GetWindowID(GetWindow()))
			{
				Close(-1);
			}

			return;
		}

		if (evt.type == SDL_KEYDOWN && evt.key.windowID == SDL_GetWindowID(GetWindow()) && evt.key.repeat == 0)
		{
			fIsEnterPressed |= evt.key.keysym.sym == SDLK_RETURN || evt.key.keysym.sym == SDLK_KP_ENTER;
		}

		Window::ProcessEvent(evt);
	}

	void DlgAlert::Close(int buttonIndex)
	{
		if (!fIsClosed)
		{
			fIsClosed = true;
			fPressedButton = buttonIndex >= 0 && buttonIndex < fButtons.size() ? buttonIndex : -1;
			SDL_HideWindow(GetWindow());
		}
	}

	void DlgAlert::DispatchResult()
	{
		if (fCallback)
		{
			LuaResource* callback = fCallback;
			fCallback = NULL;

			LuaLibNative::AlertComplete(*callback, fPressedButton, fPressedButton < 0);
			delete callback;
		}
	}

	//
	// DlgMessage
	//

	static const int kMessageWidth = 480;
	static const int kMaxInputLength = 2048;

	DlgMessage::DlgMessage(const string& title, const string& message, const vector<string>& buttons, Listener listener, const string& checkboxLabel)
		: Window(title, kMessageWidth, 160, SDL_WINDOW_HIDDEN)
		, fMessage(message)
		, fButtons(buttons)
		, fListener(listener)
		, fCheckboxLabel(checkboxLabel)
		, fIsChecked(false)
		, fIsClosed(false)
		, fPressedButton(-1)
		, fFrameCount(0)
	{
	}

	void DlgMessage::Draw()
	{
		const float kMargin = 20;
		const float kTextWidth = kMessageWidth - 2 * kMargin;
		const float kMaxTextHeight = 400;

		int height = 0;
		begin();
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kMargin, kMargin));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

		if (ImGui::Begin("##DlgMessage", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove))
		{
			const float textHeight = ImGui::CalcTextSize(fMessage.c_str(), NULL, false, kTextWidth).y;

			// A long stack trace scrolls.
			ImGui::BeginChild("##Message", ImVec2(kTextWidth + ImGui::GetStyle().ScrollbarSize, Min(textHeight, kMaxTextHeight)));
			ImGui::PushTextWrapPos(kTextWidth);
			ImGui::TextUnformatted(fMessage.c_str());
			ImGui::PopTextWrapPos();
			ImGui::EndChild();

			ImGui::Dummy(ImVec2(0, kMargin / 2));

			if (!fInput.empty())
			{
				ImGui::SetNextItemWidth(kTextWidth);

				if (ImGui::IsWindowAppearing())
				{
					ImGui::SetKeyboardFocusHere();
				}

				ImGui::InputText("##Input", fInput.data(), fInput.size());
				ImGui::Dummy(ImVec2(0, kMargin / 2));
			}

			if (!fCheckboxLabel.empty())
			{
				ImGui::Checkbox(fCheckboxLabel.c_str(), &fIsChecked);
				ImGui::Dummy(ImVec2(0, kMargin / 2));
			}

			int focusedButton = -1;
			float buttonsWidth = ImGui::GetStyle().ItemSpacing.x * (fButtons.size() - 1);

			for (const string& label : fButtons)
			{
				buttonsWidth += Max(ImGui::CalcTextSize(label.c_str()).x + kMargin, (float)BUTTON_WIDTH);
			}

			ImGui::SetCursorPosX((ImGui::GetWindowSize().x - buttonsWidth) * 0.5f);

			for (int i = 0; i < fButtons.size(); i++)
			{
				if (i > 0)
				{
					ImGui::SameLine();
				}

				if (ImGui::Button(fButtons[i].c_str(), ImVec2(Max(ImGui::CalcTextSize(fButtons[i].c_str()).x + kMargin, (float)BUTTON_WIDTH), 0)))
				{
					Close(i);
				}

				if (i == 0 && fInput.empty())
				{
					FocusHere();
				}

				if (ImGui::IsItemFocused())
				{
					focusedButton = i;
				}
			}

			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			{
				Close(-1);
			}
			else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
			{
				Close(Max(focusedButton, 0));
			}

			height = ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + kMargin;

			// The focus on the button scrolls the window while it is still too small.
			ImGui::SetScrollY(0);
		}

		ImGui::End();
		ImGui::PopStyleVar(2);
		end();

		// The size of the text is known after the first frame.
		if (++fFrameCount == 2)
		{
			SDL_SetWindowSize(GetWindow(), kMessageWidth, height);
			SDL_SetWindowPosition(GetWindow(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			SDL_ShowWindow(GetWindow());
			SDL_RaiseWindow(GetWindow());
		}
	}

	void DlgMessage::ProcessEvent(const SDL_Event& evt)
	{
		if (evt.type == SDL_WINDOWEVENT && evt.window.event == SDL_WINDOWEVENT_CLOSE)
		{
			if (evt.window.windowID == SDL_GetWindowID(GetWindow()))
			{
				Close(-1);
			}

			return;
		}

		Window::ProcessEvent(evt);
	}

	void DlgMessage::Close(int buttonIndex)
	{
		if (!fIsClosed)
		{
			fIsClosed = true;
			fPressedButton = buttonIndex;
			SDL_HideWindow(GetWindow());
		}
	}

	void DlgMessage::Cancel()
	{
		fListener = Listener();
		Close(-1);
	}

	void DlgMessage::AddInput(const string& text)
	{
		fInput.assign(text.begin(), text.end());
		fInput.resize(text.size() + kMaxInputLength + 1);
	}

	void DlgMessage::NotifyListener()
	{
		if (fListener)
		{
			fListener(fPressedButton, fIsChecked);
		}
	}

	void DlgMessage::ShowAndWait(const string& title, const string& message, const function<bool()>& isCanceled)
	{
		smart_ptr<DlgMessage> dialog = new DlgMessage(title, message);

		while (!dialog->IsClosed() && !isCanceled())
		{
			SDL_Event event;

			while (SDL_PollEvent(&event))
			{
				if (event.type == SDL_QUIT)
				{
					return;
				}

				dialog->ProcessEvent(event);
			}

			dialog->Draw();
			SDL_Delay(15);
		}
	}

	//
	// DlgChooseFiles
	//

	static const int kFileBrowserWidth = 640;
	static const int kFileBrowserHeight = 480;

	static ImGuiFileBrowserFlags GetFileBrowserFlags(bool isMultiple, bool isFolder)
	{
		const ImGuiFileBrowserFlags flags = ImGuiFileBrowserFlags_CloseOnEsc | ImGuiFileBrowserFlags_NoTitleBar;
		return flags | (isMultiple ? ImGuiFileBrowserFlags_MultipleSelection : 0) | (isFolder ? ImGuiFileBrowserFlags_SelectDirectory : 0);
	}

	DlgChooseFiles::DlgChooseFiles(const string& title, bool isMultiple, bool isFolder, const vector<string>& extensions)
		: DlgMessage(title, "")
		, fFileBrowser(GetFileBrowserFlags(isMultiple, isFolder))
		, fIsShown(false)
	{
		SDL_SetWindowSize(GetWindow(), kFileBrowserWidth, kFileBrowserHeight);
		SDL_SetWindowPosition(GetWindow(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

		if (!extensions.empty())
		{
			// The page may be wrong about the names of the files it accepts.
			vector<string> filters = extensions;
			filters.push_back(".*");
			fFileBrowser.SetTypeFilters(filters);
		}

		fFileBrowser.SetWindowSize(kFileBrowserWidth, kFileBrowserHeight);
		fFileBrowser.SetTitle("##DlgChooseFiles");
		fFileBrowser.SetPwd(GetHomePath());
		fFileBrowser.Open();
	}

	void DlgChooseFiles::Draw()
	{
		begin();
		fFileBrowser.Display();

		if (fFileBrowser.HasSelected())
		{
			for (const filesystem::path& path : fFileBrowser.GetMultiSelected())
			{
				fPaths.push_back(path.string());
			}
		}

		const bool isDone = !fPaths.empty() || !fFileBrowser.IsOpened();
		end();

		if (!fIsShown)
		{
			fIsShown = true;
			SDL_ShowWindow(GetWindow());
			SDL_RaiseWindow(GetWindow());
		}

		if (isDone)
		{
			Close(fPaths.empty() ? -1 : 0);
		}
	}

}	// Rtt

