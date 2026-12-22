//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxProjectSettings.h"
#include "Rtt_LinuxUtils.h"
#include "shared/Rtt_NativeWindowMode.h"
#include <SDL.h>

namespace Rtt
{
	struct Config;

	/// Removes the buttons for closing, minimizing and maximizing a window, where the window manager supports it.
	void RemoveTitleBarButtons(SDL_Window* window);

	/// The main window of a built app, set up by the "window" table of build.settings.
	/// The Simulator keeps its window out of the project's reach and has no such object.
	class LinuxAppWindow
	{
	public:
		LinuxAppWindow(SDL_Window* window, const ProjectSettings& settings);

		/// Shows the window as the settings say, or as it was when the app was closed.
		void Show(const Config& lastState);

		/// Stores the state for the next launch.
		void Save(Config& state);

		/// Follows what the user does with the window. Called in every frame.
		void Update();

		const NativeWindowMode& GetMode() const;
		void SetMode(const NativeWindowMode& mode);

		/// The size the window has in normal mode, whatever the mode is now
		void GetNormalSize(int* width, int* height) const;
		void SetNormalSize(int width, int height);

	private:
		void ShowTitle();
		SDL_Rect GetInitialBounds(const Config& lastState, bool* hasLastPosition, bool* hasLastSize) const;
		void ScaleToFitDisplay(SDL_Rect* bounds) const;

		/// Allows what the settings allow, and what the given mode needs on top of it.
		void AllowFunctionsFor(const NativeWindowMode& mode);

		SDL_Window* fWindow;
		const ProjectSettings& fSettings;

		// The window manager reports a new mode after the size it causes, so only a settled state is trusted.
		SDL_Rect fNormalBounds;
		SDL_Rect fLastBounds;
		const NativeWindowMode* fLastMode;
		Uint32 fLastChangeTime;
		bool fIsSettled;
		bool fIsNormalBoundsPending;
	};
}; // namespace Rtt
