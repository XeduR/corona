//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxDisplayObject.h"
#include "Rtt_Lua.h"
#include "Rtt_Runtime.h"
#include "Rtt_RenderingStream.h"
#include "Rtt_LinuxContext.h"
#include "Rtt_LinuxDialog.h"
#include "Rtt_LinuxApp.h"

using namespace std;

namespace Rtt
{
	LinuxDisplayObject::LinuxDisplayObject(const Rect& bounds)
		: PlatformDisplayObject()
		, fSelfBounds(bounds)
		, fIsNativeVisible(true)
	{
		// Convert the given x/y coordinates from a top-left reference point to a center reference point.
		Translate(bounds.xMin + Rtt_RealDiv2(bounds.Width()), bounds.yMin + Rtt_RealDiv2(bounds.Height()));
		fSelfBounds.MoveCenterToOrigin();

		app->AddDisplayObject(this);
	}

	LinuxDisplayObject::~LinuxDisplayObject()
	{
		app->RemoveDisplayObject(this);
	}

	bool LinuxDisplayObject::CanCull() const
	{
		// Disable culling for all native UI objects.
		// Note: This is needed so that the Build() function will get called when a native object
		// is being moved partially or completely offscreen.
		return false;
	}

	void LinuxDisplayObject::GetSelfBounds(Rect& rect) const
	{
		rect = fSelfBounds;
	}

	void LinuxDisplayObject::SetSelfBounds(Real width, Real height)
	{
		if (width > Rtt_REAL_0)
		{
			fSelfBounds.Initialize(Rtt_RealDiv2(width), Rtt_RealDiv2(GetGeometricProperty(kHeight)));
		}

		if (height > Rtt_REAL_0)
		{
			fSelfBounds.Initialize(Rtt_RealDiv2(GetGeometricProperty(kWidth)), Rtt_RealDiv2(height));
		}

		Invalidate(kGeometryFlag | kStageBoundsFlag | kTransformFlag);
	}

	void LinuxDisplayObject::UpdateNativeBounds()
	{
		Rect bounds;
		GetScreenBounds(bounds);
		fNativeBounds = ToNativeBounds(bounds);
	}

	Rect LinuxDisplayObject::ToNativeBounds(const Rect& screenBounds)
	{
		const SDL_Rect screen = app->GetContext()->GetScreenArea();

		Rect bounds;
		bounds.xMin = Rtt_RealToInt(screenBounds.xMin);
		bounds.yMin = Rtt_RealToInt(screenBounds.yMin);
		bounds.xMax = Max(Rtt_RealToInt(screenBounds.xMax), Rtt_RealToInt(screenBounds.xMin) + 1);
		bounds.yMax = Max(Rtt_RealToInt(screenBounds.yMax), Rtt_RealToInt(screenBounds.yMin) + 1);
		bounds.Translate(Rtt_IntToReal(screen.x), Rtt_IntToReal(screen.y));
		return bounds;
	}

	void LinuxDisplayObject::OnViewScaled(float factor)
	{
		Invalidate(kGeometryFlag | kStageBoundsFlag | kTransformFlag);
	}

	int LinuxDisplayObject::ValueForKey(lua_State* L, const char key[]) const
	{
		Rtt_ASSERT(key);

		int result = 1;
		if (strcmp("isVisible", key) == 0)
		{
			lua_pushboolean(L, fIsNativeVisible);
		}
		else if (strcmp("alpha", key) == 0)
		{
			lua_pushnumber(L, 1);
		}
		else if (strcmp("hasBackground", key) == 0)
		{
			lua_pushboolean(L, true);
		}
		else
		{
			result = 0;
		}
		return result;
	}

	bool LinuxDisplayObject::SetValueForKey(lua_State* L, const char key[], int valueIndex)
	{
		Rtt_ASSERT(key);

		bool result = true;
		if (strcmp("isVisible", key) == 0)
		{
			if (lua_isboolean(L, valueIndex))
			{
				fIsNativeVisible = lua_toboolean(L, valueIndex);

				if (!fIsNativeVisible && app->GetNativeFocus() == this)
				{
					app->SetNativeFocus(NULL);
				}
			}
		}
		else if (strcmp("alpha", key) == 0 || strcmp("hasBackground", key) == 0)
		{
			CoronaLuaWarning(L, "Native UI objects on Linux do not support the \"%s\" property.", key);
		}
		else
		{
			result = false;
		}
		return result;
	}

	void LinuxDisplayObject::Prepare(const Display& display)
	{
		Super::Prepare(display);

		if (ShouldPrepare())
		{
			// The scale changes with the size of the window.
			Preinitialize(display);
			UpdateNativeBounds();
		}
	}

} // namespace Rtt
