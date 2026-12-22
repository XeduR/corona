//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Core/Rtt_Build.h"
#include "Core/Rtt_Geometry.h"
#include "CoronaLua.h"
#include "Rtt_PlatformDisplayObject.h"
#include "Rtt_LinuxContainer.h"
#include "SDL.h"

#pragma region Forward Declarations

namespace Rtt
{
	class Display;
	class Renderer;
};

extern "C"
{
	struct lua_State;
}

#pragma endregion

namespace Rtt
{
	class LinuxDisplayObject : public PlatformDisplayObject
	{
	public:
		LinuxDisplayObject(const Rect &bounds);
		virtual ~LinuxDisplayObject();

		virtual bool CanCull() const;
		virtual void Draw(Renderer& renderer) const override {}
		virtual void Draw() {}		// for ImGui renderer
		virtual void GetSelfBounds(Rect &rect) const;
		virtual void SetSelfBounds(Real width, Real height) override;
		virtual int ValueForKey(lua_State *L, const char key[]) const;
		virtual bool SetValueForKey(lua_State *L, const char key[], int valueIndex);
		virtual bool Initialize() override { return true; };
		virtual void Prepare(const Display &display) override;
		virtual bool ProcessEvent(const SDL_Event& evt) { return false; }

		/// Handles a key or text event while the object has the keyboard focus.
		virtual bool ProcessKeyboardEvent(const SDL_Event& evt) { return false; }

		/// The project's "isVisible". Like on Windows, a hidden group does not hide its native objects.
		bool IsNativeVisible() const { return fIsNativeVisible; }

		/// Whether the tab key stops at the object.
		virtual bool IsTabStop() const { return false; }

		virtual void OnGainedFocus() {}
		virtual void OnLostFocus() {}

		/// Returns false if the point of the window is outside of the object.
		virtual bool GetCursorAt(int x, int y, SDL_SystemCursor& outCursor) const { return false; }

		/// Whether the object gets the mouse events before the objects above it, while it has the keyboard focus
		virtual bool IsMouseCaptured() const { return false; }

		/// Adds the entries of the menu that SolarApp::OpenNativeMenu() shows. Listeners cannot be called from here.
		virtual void DrawMenu() {}

		/// Called once per frame, outside of drawing, while the object has the keyboard focus.
		virtual void OnFrame() {}

		/// Called when the size of the simulated device in the window has changed by the factor.
		virtual void OnViewScaled(float factor);

	protected:

		/// The bounds in the window, below the menu, in whole pixels like those of a Windows control
		Rect fNativeBounds;

		void UpdateNativeBounds();

		/// Converts bounds on the project's screen, in pixels of the window, to native bounds.
		static Rect ToNativeBounds(const Rect& screenBounds);

	private:
		Rect fSelfBounds;
		bool fIsNativeVisible;
	};
}; // namespace Rtt
