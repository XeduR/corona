#ifndef Rtt_Linux_Mouse_Listener
#define Rtt_Linux_Mouse_Listener

#include "Rtt_Event.h"
#include "Core/Rtt_Types.h"
#include "Rtt_Runtime.h"
#include "Rtt_LinuxContainer.h"
#include <SDL.h>
#include <map>

namespace Rtt
{
	/// Turns the pointer's and the touchscreen's input into "mouse", "touch" and "tap" events
	struct LinuxMouseListener : public ref_counted
	{
		LinuxMouseListener();

		/// @param modifierState The SDL_Keymod at the time of the event
		void OnEvent(const SDL_Event& evt, SDL_Window* window, int modifierState);

		/// Ends a touch whose release goes to another window, such as a dialog that the touch has opened
		void OnReleaseElsewhere(const SDL_Event& evt);

		/// Ends every touch with the phase "cancelled"
		void CancelTouches();

		/// Forgets every touch and button without an event
		void Reset();

	private:
		struct Point
		{
			bool IsWithin(int distance, const Point& other) const;

			int x;
			int y;
		};

		struct Touch
		{
			Point start;
			Point last;
			bool canBecomeTap;
		};

		static constexpr int kMouseTouchIndex = 0;

		void OnFinger(const SDL_TouchFingerEvent& event, SDL_Window* window);

		/// Converts a point of the window to the pixels of the simulated device, which the project knows.
		static Point ToDevicePoint(const Point& point);

		void SendMouse(MouseEvent::MouseEventType type, const Point& point, float scrollX, float scrollY, int modifierState) const;
		void SendTouch(int index, const Touch& touch, TouchEvent::Phase phase) const;
		void SendTap(const Point& point, int tapCount) const;

		void BeginTouch(int index, const Point& point);
		void MoveTouch(int index, const Point& point);
		void EndTouch(int index);
		void EndMouseTouch();

		std::map<int, Touch> fTouches;
		std::map<SDL_FingerID, int> fFingerIndexes;

		/// Whether the touch with the mouse's index is the mouse's, since the first finger has the same index
		bool fIsMouseTouching;

		/// The SDL_BUTTON masks of the buttons that the events so far have left down
		Uint32 fButtons;

		int fFingerTapCount;
		Uint32 fFingerTapTime;
		Point fFingerTapPoint;
	};
};

#endif // Rtt_Linux_Mouse_Listener
