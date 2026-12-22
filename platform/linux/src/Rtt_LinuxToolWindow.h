//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "imgui/imgui.h"
#include <SDL.h>

namespace Rtt
{
	/// The window of a program that accompanies the Simulator. Its content is one Dear ImGui window that fills it.
	class LinuxToolWindow
	{
	public:
		LinuxToolWindow();
		virtual ~LinuxToolWindow();

		LinuxToolWindow(const LinuxToolWindow&) = delete;
		LinuxToolWindow& operator=(const LinuxToolWindow&) = delete;

	protected:
		/// Dear ImGui needs a few frames until a change has reached the whole layout.
		static const int kFramesPerChange = 3;

		/// Returns false and prints why when there can be no window. A program that the user starts by itself shows it in a dialog too.
		bool CreateToolWindow(const char* title, const SDL_Rect& bounds, const SDL_Point& minimumSize, Uint32 flags, bool isErrorDialogWanted = false);

		void BeginFrame(ImGuiWindowFlags flags = 0);
		void EndFrame();
		void BringToFront();

		SDL_Window* fWindow;

	private:
		SDL_GLContext fGLContext;
	};
}
