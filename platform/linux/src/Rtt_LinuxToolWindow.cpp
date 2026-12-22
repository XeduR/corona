//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxToolWindow.h"
#include "Rtt_LinuxOpenGL.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/imgui_impl_sdl.h"
#include "default.ttf.h"
#include <SDL_opengl.h>

namespace Rtt
{
	LinuxToolWindow::LinuxToolWindow()
		: fWindow(NULL)
		, fGLContext(NULL)
	{
	}

	LinuxToolWindow::~LinuxToolWindow()
	{
		if (fGLContext)
		{
			ImGui_ImplOpenGL3_Shutdown();
			ImGui_ImplSDL2_Shutdown();
			ImGui::DestroyContext();
			SDL_GL_DeleteContext(fGLContext);
		}

		if (fWindow)
		{
			SDL_DestroyWindow(fWindow);
		}

		SDL_Quit();
	}

	bool LinuxToolWindow::CreateToolWindow(const char* title, const SDL_Rect& bounds, const SDL_Point& minimumSize, Uint32 flags, bool isErrorDialogWanted)
	{
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

		fWindow = SDL_CreateWindow(title, bounds.x, bounds.y, bounds.w, bounds.h, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | flags);
		LinuxOpenGL openGL;

		if (fWindow)
		{
			fGLContext = openGL.CreateContext(fWindow);
		}

		if (!fGLContext)
		{
			openGL.ReportError(false, isErrorDialogWanted);
			return false;
		}

		SDL_ShowWindow(fWindow);

		// Set before the window is shown, the minimum size moves it by the size of its title bar.
		SDL_SetWindowMinimumSize(fWindow, minimumSize.x, minimumSize.y);

		IMGUI_CHECKVERSION();
		ImGui::CreateContext();

		ImGuiIO& io = ImGui::GetIO();
		io.IniFilename = NULL;

		// The default font has Latin-1 only, so the engine's font fills in the letters of other languages.
		static const ImWchar kOtherLetters[] = { 0x0100, 0x017F, 0x0218, 0x021B, 0x0384, 0x0513, 0x1E00, 0x1EF9, 0x2010, 0x2122, 0 };
		ImFontConfig font;
		font.MergeMode = true;
		font.FontDataOwnedByAtlas = false;
		io.Fonts->AddFontDefault();
		io.Fonts->AddFontFromMemoryTTF((void*)default_ttf, sizeof(default_ttf), 14, &font, kOtherLetters);

		ImGui_ImplSDL2_InitForOpenGL(fWindow, fGLContext);
		ImGui_ImplOpenGL3_Init("#version 120");

		return true;
	}

	void LinuxToolWindow::BringToFront()
	{
		SDL_ShowWindow(fWindow);

		if (SDL_GetWindowFlags(fWindow) & SDL_WINDOW_MINIMIZED)
		{
			SDL_RestoreWindow(fWindow);
		}

		SDL_RaiseWindow(fWindow);
	}

	void LinuxToolWindow::BeginFrame(ImGuiWindowFlags flags)
	{
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->Pos);
		ImGui::SetNextWindowSize(viewport->Size);

		flags |= ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
		ImGui::Begin("##ToolWindow", NULL, flags);
		ImGui::PopStyleVar(2);
	}

	void LinuxToolWindow::EndFrame()
	{
		ImGui::End();
		ImGui::Render();

		const ImVec4& background = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
		const ImVec2& size = ImGui::GetMainViewport()->Size;
		glViewport(0, 0, (int)size.x, (int)size.y);
		glClearColor(background.x, background.y, background.z, 1);
		glClear(GL_COLOR_BUFFER_BIT);
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
		SDL_GL_SwapWindow(fWindow);
	}
}
