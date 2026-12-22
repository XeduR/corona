#include "Rtt_LinuxMouseListener.h"
#include "Rtt_MPlatformDevice.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_LinuxKeyListener.h"
#include "Display/Rtt_Display.h"

using namespace std;

namespace Rtt
{
	// How far a press may move and still be a tap, in pixels
	static const int kMouseTapTolerance = 1;
	static const int kFingerTapTolerance = 40;

	// The longest time between the taps of a multiple tap, in milliseconds
	static const Uint32 kMultitapTime = 500;

	// Windows' default for the lines and the characters that one step of a wheel scrolls
	static const float kLinesPerWheelStep = 3;

	bool LinuxMouseListener::Point::IsWithin(int distance, const Point& other) const
	{
		return abs(x - other.x) <= distance && abs(y - other.y) <= distance;
	}

	LinuxMouseListener::LinuxMouseListener()
		: fIsMouseTouching(false)
		, fButtons(0)
		, fFingerTapCount(0)
		, fFingerTapTime(0)
		, fFingerTapPoint({ 0, 0 })
	{
	}

	void LinuxMouseListener::OnEvent(const SDL_Event& evt, SDL_Window* window, int modifierState)
	{
		const int menuHeight = app->GetMenuHeight();

		switch (evt.type)
		{
		case SDL_FINGERDOWN:
		case SDL_FINGERUP:
		case SDL_FINGERMOTION:
			OnFinger(evt.tfinger, window);
			break;

		case SDL_MOUSEBUTTONDOWN:
		{
			const Point point = { evt.button.x, evt.button.y - menuHeight };
			fButtons |= SDL_BUTTON(evt.button.button);
			SendMouse(MouseEvent::kDown, point, 0, 0, modifierState);

			// SDL makes these mouse events from a finger, whose own events make the touch.
			if (evt.button.button == SDL_BUTTON_LEFT && evt.button.which != SDL_TOUCH_MOUSEID && fTouches.count(kMouseTouchIndex) == 0)
			{
				fIsMouseTouching = true;
				BeginTouch(kMouseTouchIndex, point);
			}
			break;
		}

		case SDL_MOUSEBUTTONUP:
		{
			// The button went down elsewhere, such as in the previous project.
			if ((fButtons & SDL_BUTTON(evt.button.button)) == 0)
			{
				break;
			}

			const Point point = { evt.button.x, evt.button.y - menuHeight };
			fButtons &= ~SDL_BUTTON(evt.button.button);
			SendMouse(MouseEvent::kUp, point, 0, 0, modifierState);

			if (evt.button.button == SDL_BUTTON_LEFT && evt.button.which != SDL_TOUCH_MOUSEID && fIsMouseTouching)
			{
				Touch& touch = fTouches[kMouseTouchIndex];
				const bool isTap = point.IsWithin(kMouseTapTolerance, touch.start);
				touch.last = point;
				EndMouseTouch();

				if (isTap)
				{
					// Windows knows only single and double clicks.
					SendTap(point, evt.button.clicks % 2 == 0 ? 2 : 1);
				}
			}
			break;
		}

		case SDL_MOUSEMOTION:
		{
			const Point point = { evt.motion.x, evt.motion.y - menuHeight };
			fButtons &= evt.motion.state;
			const bool isDragging = fButtons & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK | SDL_BUTTON_MMASK);
			SendMouse(isDragging ? MouseEvent::kDrag : MouseEvent::kMove, point, 0, 0, modifierState);

			if (evt.motion.which != SDL_TOUCH_MOUSEID && fIsMouseTouching)
			{
				if (fButtons & SDL_BUTTON_LMASK)
				{
					MoveTouch(kMouseTouchIndex, point);
				}
				else
				{
					// The button was released where no window of the app has seen it.
					EndMouseTouch();
				}
			}
			break;
		}

		case SDL_MOUSEWHEEL:
		{
			Point point;
			SDL_GetMouseState(&point.x, &point.y);
			point.y -= menuHeight;

			Runtime* runtime = app->GetRuntime();
			const float pixelsPerStep = Rtt_RealToFloat(runtime->Platform().GetStandardFontSize()) * kLinesPerWheelStep;
			const float scrollX = evt.wheel.preciseX * pixelsPerStep * Rtt_RealToFloat(runtime->GetDisplay().GetSxUpright());
			const float scrollY = (0 - evt.wheel.preciseY) * pixelsPerStep * Rtt_RealToFloat(runtime->GetDisplay().GetSyUpright());
			SendMouse(MouseEvent::kScroll, point, scrollX, scrollY, modifierState);
			break;
		}
		}
	}

	void LinuxMouseListener::OnFinger(const SDL_TouchFingerEvent& event, SDL_Window* window)
	{
		int width, height;
		SDL_GetWindowSize(window, &width, &height);
		const Point point = { (int)(event.x * width), (int)(event.y * height) - app->GetMenuHeight() };

		auto finger = fFingerIndexes.find(event.fingerId);

		if (event.type == SDL_FINGERDOWN)
		{
			if (finger != fFingerIndexes.end())
			{
				return;
			}

			// The first finger on the screen is the one that an app without multitouch hears about.
			int index = fTouches.empty() ? 0 : 1;

			while (fTouches.count(index) > 0)
			{
				index++;
			}

			fFingerIndexes[event.fingerId] = index;

			if (index == 0 && !point.IsWithin(kFingerTapTolerance, fFingerTapPoint))
			{
				fFingerTapCount = 0;
			}

			BeginTouch(index, point);
			return;
		}

		if (finger == fFingerIndexes.end())
		{
			return;
		}

		const int index = finger->second;
		auto found = fTouches.find(index);

		if (found == fTouches.end())
		{
			return;
		}

		Touch& touch = found->second;

		if (!point.IsWithin(kFingerTapTolerance, touch.start))
		{
			touch.canBecomeTap = false;
		}

		if (event.type == SDL_FINGERMOTION)
		{
			MoveTouch(index, point);
			return;
		}

		const bool isTap = index == 0 && touch.canBecomeTap;
		const Point start = touch.start;
		touch.last = point;
		fFingerIndexes.erase(finger);
		EndTouch(index);

		if (isTap)
		{
			const bool isRepeated = fFingerTapCount > 0 && event.timestamp - fFingerTapTime <= kMultitapTime;
			fFingerTapCount = isRepeated ? fFingerTapCount + 1 : 1;
			fFingerTapTime = event.timestamp;
			fFingerTapPoint = start;
			SendTap(point, fFingerTapCount);
		}
		else if (index == 0)
		{
			fFingerTapCount = 0;
		}
	}

	void LinuxMouseListener::OnReleaseElsewhere(const SDL_Event& evt)
	{
		if (evt.type == SDL_FINGERUP)
		{
			auto finger = fFingerIndexes.find(evt.tfinger.fingerId);

			if (finger != fFingerIndexes.end())
			{
				const int index = finger->second;
				fFingerIndexes.erase(finger);
				EndTouch(index);
			}
		}
		else if (evt.type == SDL_MOUSEBUTTONUP)
		{
			fButtons &= ~SDL_BUTTON(evt.button.button);

			if (evt.button.button == SDL_BUTTON_LEFT && evt.button.which != SDL_TOUCH_MOUSEID)
			{
				EndMouseTouch();
			}
		}
	}

	void LinuxMouseListener::Reset()
	{
		fTouches.clear();
		fFingerIndexes.clear();
		fIsMouseTouching = false;
		fButtons = 0;
		fFingerTapCount = 0;
	}

	void LinuxMouseListener::CancelTouches()
	{
		map<int, Touch> touches;
		touches.swap(fTouches);
		fFingerIndexes.clear();
		fIsMouseTouching = false;
		fFingerTapCount = 0;

		for (const auto& touch : touches)
		{
			SendTouch(touch.first, touch.second, TouchEvent::kCancelled);
		}
	}

	void LinuxMouseListener::BeginTouch(int index, const Point& point)
	{
		if (fTouches.count(index) > 0)
		{
			return;
		}

		const Touch touch = { point, point, true };
		fTouches[index] = touch;
		SendTouch(index, touch, TouchEvent::kBegan);
	}

	void LinuxMouseListener::MoveTouch(int index, const Point& point)
	{
		auto touch = fTouches.find(index);

		if (touch != fTouches.end())
		{
			touch->second.last = point;

			// A listener may cancel the touches, which deletes this one.
			const Touch moved = touch->second;
			SendTouch(index, moved, TouchEvent::kMoved);
		}
	}

	void LinuxMouseListener::EndTouch(int index)
	{
		auto touch = fTouches.find(index);

		if (touch != fTouches.end())
		{
			const Touch ended = touch->second;
			fTouches.erase(touch);
			SendTouch(index, ended, TouchEvent::kEnded);
		}
	}

	void LinuxMouseListener::EndMouseTouch()
	{
		if (fIsMouseTouching)
		{
			fIsMouseTouching = false;
			EndTouch(kMouseTouchIndex);
		}
	}

	LinuxMouseListener::Point LinuxMouseListener::ToDevicePoint(const Point& point)
	{
		Point result = point;
		app->GetContext()->ConvertToDevicePoint(result.x, result.y);
		return result;
	}

	void LinuxMouseListener::SendMouse(MouseEvent::MouseEventType type, const Point& point, float scrollX, float scrollY, int modifierState) const
	{
		const ModifierKeys modifiers(modifierState);
		const Point position = ToDevicePoint(point);
		MouseEvent event(type, Rtt_IntToReal(position.x), Rtt_IntToReal(position.y), Rtt_FloatToReal(scrollX), Rtt_FloatToReal(scrollY), 0,
			(fButtons & SDL_BUTTON_LMASK) != 0, (fButtons & SDL_BUTTON_RMASK) != 0, (fButtons & SDL_BUTTON_MMASK) != 0,
			modifiers.isShiftDown, modifiers.isAltDown, modifiers.isCtrlDown, modifiers.isCommandDown);
		app->GetRuntime()->DispatchEvent(event);
	}

	void LinuxMouseListener::SendTouch(int index, const Touch& touch, TouchEvent::Phase phase) const
	{
		// A touch can end while the project is suspended, which does not hear of it.
		if (app->IsSuspended())
		{
			return;
		}

		const Point last = ToDevicePoint(touch.last);
		const Point start = ToDevicePoint(touch.start);
		TouchEvent event(Rtt_IntToReal(last.x), Rtt_IntToReal(last.y), Rtt_IntToReal(start.x), Rtt_IntToReal(start.y), phase);

		// it must not be ZERO!
		event.SetId((void*)(intptr_t)(index + 1));

		Runtime* runtime = app->GetRuntime();

		if (runtime->Platform().GetDevice().DoesNotify(MPlatformDevice::kMultitouchEvent))
		{
			runtime->DispatchEvent(MultitouchEvent(&event, 1));
		}
		else if (index == 0)
		{
			runtime->DispatchEvent(event);
		}
	}

	void LinuxMouseListener::SendTap(const Point& point, int tapCount) const
	{
		const Point position = ToDevicePoint(point);
		app->GetRuntime()->DispatchEvent(TapEvent(Rtt_IntToReal(position.x), Rtt_IntToReal(position.y), tapCount));
	}
}
