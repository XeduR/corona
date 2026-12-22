//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxAppWindow.h"
#include "Rtt_LinuxContext.h"
#include "Rtt_DeviceOrientation.h"
#include <algorithm>

// Xlib defines macros such as None and Status, which the engine's headers use as names.
#include <SDL_syswm.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

using namespace std;

namespace
{
	// Milliseconds without a change after which the window manager is done
	const Uint32 kSettleTime = 500;

	// _MOTIF_WM_HINTS tells the window manager which functions, and so which buttons, a window has.
	const unsigned long kHintsHaveFunctions = 1 << 0;
	const unsigned long kFunctionResize = 1 << 1;
	const unsigned long kFunctionMove = 1 << 2;
	const unsigned long kFunctionMinimize = 1 << 3;
	const unsigned long kFunctionMaximize = 1 << 4;
	const unsigned long kFunctionClose = 1 << 5;

	void SetFunctions(SDL_Window* window, unsigned long functions)
	{
		SDL_SysWMinfo info;
		SDL_VERSION(&info.version);

		// Wayland has no protocol for this.
		if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_X11)
		{
			return;
		}

		// Flags, functions, decorations, input mode and status
		unsigned long hints[5] = { kHintsHaveFunctions, functions, 0, 0, 0 };
		Atom property = XInternAtom(info.info.x11.display, "_MOTIF_WM_HINTS", False);
		XChangeProperty(info.info.x11.display, info.info.x11.window, property, property, 32, PropModeReplace, (unsigned char*)hints, 5);
		XFlush(info.info.x11.display);
	}

	bool IsOnAnyDisplay(const SDL_Rect& bounds)
	{
		for (int i = 0; i < SDL_GetNumVideoDisplays(); i++)
		{
			SDL_Rect display;

			if (SDL_GetDisplayUsableBounds(i, &display) == 0 && SDL_HasIntersection(&bounds, &display))
			{
				return true;
			}
		}

		return false;
	}

	// Like on Windows, a window is not larger than all displays together. A much larger one ends the app with an X error.
	void LimitToDisplays(int* width, int* height)
	{
		SDL_Rect desktop = { 0, 0, 0, 0 };

		for (int i = 0; i < SDL_GetNumVideoDisplays(); i++)
		{
			SDL_Rect display;

			if (SDL_GetDisplayBounds(i, &display) == 0)
			{
				SDL_UnionRect(&desktop, &display, &desktop);
			}
		}

		if (!SDL_RectEmpty(&desktop))
		{
			*width = min(*width, desktop.w);
			*height = min(*height, desktop.h);
		}
	}
}

namespace Rtt
{
	void RemoveTitleBarButtons(SDL_Window* window)
	{
		SetFunctions(window, kFunctionMove);
	}

	LinuxAppWindow::LinuxAppWindow(SDL_Window* window, const ProjectSettings& settings)
		: fWindow(window)
		, fSettings(settings)
		, fNormalBounds()
		, fLastBounds()
		, fLastMode(&NativeWindowMode::kNormal)
		, fLastChangeTime(0)
		, fIsSettled(false)
		, fIsNormalBoundsPending(false)
	{
	}

	void LinuxAppWindow::Show(const Config& lastState)
	{
		ShowTitle();

		bool hasLastPosition;
		bool hasLastSize;
		SDL_Rect bounds = GetInitialBounds(lastState, &hasLastPosition, &hasLastSize);

		SDL_SetWindowSize(fWindow, bounds.w, bounds.h);
		SDL_SetWindowPosition(fWindow, bounds.x, bounds.y);
		AllowFunctionsFor(NativeWindowMode::kNormal);
		SDL_ShowWindow(fWindow);

		// The size of the borders is known from here on.
		if (!hasLastSize)
		{
			ScaleToFitDisplay(&bounds);
			LimitToDisplays(&bounds.w, &bounds.h);
			SDL_SetWindowSize(fWindow, bounds.w, bounds.h);
		}

		SDL_SetWindowPosition(fWindow, bounds.x, bounds.y);

		if (fSettings.GetMinWindowViewWidth() > 0 && fSettings.GetMinWindowViewHeight() > 0)
		{
			int minWidth = fSettings.GetMinWindowViewWidth();
			int minHeight = fSettings.GetMinWindowViewHeight();
			LimitToDisplays(&minWidth, &minHeight);
			SDL_SetWindowMinimumSize(fWindow, minWidth, minHeight);
		}

		SDL_PumpEvents();
		SDL_GetWindowPosition(fWindow, &fNormalBounds.x, &fNormalBounds.y);
		SDL_GetWindowSize(fWindow, &fNormalBounds.w, &fNormalBounds.h);

		// A minimized window would look like an app that did not start.
		const NativeWindowMode* mode = NativeWindowMode::FromStringId(lastState["mode"].c_str());

		if (mode && (*mode == NativeWindowMode::kMinimized || (*mode == NativeWindowMode::kMaximized && !fSettings.IsWindowMaximizeButtonEnabled())))
		{
			mode = NULL;
		}

		if (!mode)
		{
			mode = fSettings.GetDefaultWindowMode();
		}

		if (mode)
		{
			SetMode(*mode);
		}
	}

	void LinuxAppWindow::ShowTitle()
	{
		UserLocale locale = GetUserLocale();
		const char* title = fSettings.GetWindowTitleTextForLocale(locale.GetLanguageTag().c_str(), locale.country.c_str());

		if (title)
		{
			SDL_SetWindowTitle(fWindow, title);
		}
	}

	SDL_Rect LinuxAppWindow::GetInitialBounds(const Config& lastState, bool* hasLastPosition, bool* hasLastSize) const
	{
		SDL_Rect bounds = { 0, 0, 0, 0 };

		if (fSettings.IsWindowResizable())
		{
			bounds.w = lastState["w"].to_int();
			bounds.h = lastState["h"].to_int();
		}

		*hasLastSize = bounds.w > 0 && bounds.h > 0;

		if (bounds.w <= 0 || bounds.h <= 0)
		{
			bounds.w = fSettings.GetDefaultWindowViewWidth();
			bounds.h = fSettings.GetDefaultWindowViewHeight();
		}

		if (bounds.w <= 0 || bounds.h <= 0)
		{
			bounds.w = fSettings.GetMinWindowViewWidth();
			bounds.h = fSettings.GetMinWindowViewHeight();
		}

		if (bounds.w <= 0 || bounds.h <= 0)
		{
			bounds.w = fSettings.GetContentWidth();
			bounds.h = fSettings.GetContentHeight();

			if (DeviceOrientation::IsSideways(fSettings.GetDefaultOrientation()))
			{
				swap(bounds.w, bounds.h);
			}
		}

		if (bounds.w <= 0 || bounds.h <= 0)
		{
			bounds.w = 320;
			bounds.h = 480;

			if (fSettings.HasBuildSettings() && fSettings.IsLandscapeSupported())
			{
				swap(bounds.w, bounds.h);
			}
		}

		bounds.w = max(bounds.w, fSettings.GetMinWindowViewWidth());
		bounds.h = max(bounds.h, fSettings.GetMinWindowViewHeight());
		LimitToDisplays(&bounds.w, &bounds.h);

		bounds.x = lastState["x"].to_int();
		bounds.y = lastState["y"].to_int();
		*hasLastPosition = lastState.HasItem("x") && lastState.HasItem("y") && IsOnAnyDisplay(bounds);

		if (!*hasLastPosition)
		{
			bounds.x = SDL_WINDOWPOS_CENTERED;
			bounds.y = SDL_WINDOWPOS_CENTERED;
		}

		return bounds;
	}

	void LinuxAppWindow::ScaleToFitDisplay(SDL_Rect* bounds) const
	{
		SDL_Rect display;

		if (SDL_GetDisplayUsableBounds(max(SDL_GetWindowDisplayIndex(fWindow), 0), &display) != 0)
		{
			return;
		}

		int top = 0;
		int left = 0;
		int bottom = 0;
		int right = 0;
		SDL_GetWindowBordersSize(fWindow, &top, &left, &bottom, &right);

		for (int i = fSettings.GetImageSuffixScaleCount() - 1; i >= 0; i--)
		{
			double scale = fSettings.GetImageSuffixScaleByIndex(i);

			if (bounds->w * scale <= display.w - left - right && bounds->h * scale <= display.h - top - bottom)
			{
				bounds->w = max((int)(bounds->w * scale), fSettings.GetMinWindowViewWidth());
				bounds->h = max((int)(bounds->h * scale), fSettings.GetMinWindowViewHeight());
				return;
			}
		}
	}

	void LinuxAppWindow::AllowFunctionsFor(const NativeWindowMode& mode)
	{
		bool isMaximized = mode == NativeWindowMode::kMaximized;

		// Window managers do not maximize a window with a fixed size.
		SDL_bool isResizable = fSettings.IsWindowResizable() || isMaximized ? SDL_TRUE : SDL_FALSE;

		if (((SDL_GetWindowFlags(fWindow) & SDL_WINDOW_RESIZABLE) != 0) != isResizable)
		{
			SDL_SetWindowResizable(fWindow, isResizable);
		}

		unsigned long functions = kFunctionMove;

		if (isResizable)
		{
			functions |= kFunctionResize;
		}

		if (fSettings.IsWindowMinimizeButtonEnabled() || mode == NativeWindowMode::kMinimized)
		{
			functions |= kFunctionMinimize;
		}

		if (fSettings.IsWindowMaximizeButtonEnabled() || isMaximized)
		{
			functions |= kFunctionMaximize;
		}

		if (fSettings.IsWindowCloseButtonEnabled())
		{
			functions |= kFunctionClose;
		}

		SetFunctions(fWindow, functions);
	}

	const NativeWindowMode& LinuxAppWindow::GetMode() const
	{
		Uint32 flags = SDL_GetWindowFlags(fWindow);

		if (flags & SDL_WINDOW_MINIMIZED)
		{
			return NativeWindowMode::kMinimized;
		}

		if (flags & SDL_WINDOW_FULLSCREEN)
		{
			return NativeWindowMode::kFullscreen;
		}

		return flags & SDL_WINDOW_MAXIMIZED ? NativeWindowMode::kMaximized : NativeWindowMode::kNormal;
	}

	void LinuxAppWindow::SetMode(const NativeWindowMode& mode)
	{
		if (GetMode() == mode)
		{
			return;
		}

		fIsSettled = false;
		fLastChangeTime = SDL_GetTicks();

		if (mode == NativeWindowMode::kMinimized)
		{
			AllowFunctionsFor(mode);
			SDL_MinimizeWindow(fWindow);
			return;
		}

		if (GetMode() == NativeWindowMode::kMinimized)
		{
			SDL_RestoreWindow(fWindow);
		}

		if (mode == NativeWindowMode::kFullscreen)
		{
			SDL_SetWindowFullscreen(fWindow, SDL_WINDOW_FULLSCREEN_DESKTOP);
			return;
		}

		if (GetMode() == NativeWindowMode::kFullscreen)
		{
			SDL_SetWindowFullscreen(fWindow, 0);
		}

		AllowFunctionsFor(mode);

		if (mode == NativeWindowMode::kMaximized)
		{
			SDL_MaximizeWindow(fWindow);
		}
		else if (GetMode() == NativeWindowMode::kMaximized)
		{
			SDL_RestoreWindow(fWindow);
		}

		// Some window managers keep the size of the other mode.
		fIsNormalBoundsPending = mode == NativeWindowMode::kNormal;
	}

	void LinuxAppWindow::GetNormalSize(int* width, int* height) const
	{
		if (GetMode() == NativeWindowMode::kNormal && !fIsNormalBoundsPending)
		{
			SDL_GetWindowSize(fWindow, width, height);
			return;
		}

		*width = fNormalBounds.w;
		*height = fNormalBounds.h;
	}

	void LinuxAppWindow::SetNormalSize(int width, int height)
	{
		fNormalBounds.w = max(width, 1);
		fNormalBounds.h = max(height, 1);
		LimitToDisplays(&fNormalBounds.w, &fNormalBounds.h);
		fIsNormalBoundsPending = GetMode() != NativeWindowMode::kNormal;

		if (!fIsNormalBoundsPending)
		{
			SDL_SetWindowSize(fWindow, fNormalBounds.w, fNormalBounds.h);
		}
	}

	void LinuxAppWindow::Update()
	{
		const NativeWindowMode& mode = GetMode();
		SDL_Rect bounds;
		SDL_GetWindowPosition(fWindow, &bounds.x, &bounds.y);
		SDL_GetWindowSize(fWindow, &bounds.w, &bounds.h);

		if (mode != *fLastMode || !SDL_RectEquals(&bounds, &fLastBounds))
		{
			fLastMode = &mode;
			fLastBounds = bounds;
			fLastChangeTime = SDL_GetTicks();
			fIsSettled = false;
			return;
		}

		if (fIsSettled || SDL_GetTicks() - fLastChangeTime < kSettleTime)
		{
			return;
		}

		fIsSettled = true;
		AllowFunctionsFor(mode);

		if (mode != NativeWindowMode::kNormal)
		{
			return;
		}

		if (fIsNormalBoundsPending)
		{
			fIsNormalBoundsPending = false;

			if (fNormalBounds.w != bounds.w || fNormalBounds.h != bounds.h)
			{
				SDL_SetWindowSize(fWindow, fNormalBounds.w, fNormalBounds.h);
				SDL_SetWindowPosition(fWindow, fNormalBounds.x, fNormalBounds.y);
			}
		}
		else
		{
			fNormalBounds = bounds;
		}
	}

	void LinuxAppWindow::Save(Config& state)
	{
		const NativeWindowMode& mode = GetMode();

		if (mode == NativeWindowMode::kNormal)
		{
			SDL_GetWindowPosition(fWindow, &fNormalBounds.x, &fNormalBounds.y);
			GetNormalSize(&fNormalBounds.w, &fNormalBounds.h);
		}

		state["x"] = fNormalBounds.x;
		state["y"] = fNormalBounds.y;
		state["w"] = fNormalBounds.w;
		state["h"] = fNormalBounds.h;
		state["mode"] = string(mode.GetStringId());
	}
}; // namespace Rtt
