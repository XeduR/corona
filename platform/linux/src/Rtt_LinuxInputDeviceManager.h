//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef __Rtt_LinuxInputDeviceManager__
#define __Rtt_LinuxInputDeviceManager__

#include "Input/Rtt_PlatformInputDeviceManager.h"
#include "Rtt_LinuxInputDevice.h"
#include <string>
#include <vector>

namespace Rtt
{
	class Runtime;

	/// Stores a collection of all input devices that Corona supports and assigns them
	/// unique identifiers and descriptors for easy lookup within native code and in Lua.
	class LinuxInputDeviceManager : public PlatformInputDeviceManager
	{
	public:
		typedef LinuxInputDeviceManager Self;

		LinuxInputDeviceManager(Rtt_Allocator* allocatorPointer);
		virtual ~LinuxInputDeviceManager();

		/// Starts SDL's controller support and adds the devices that are connected
		void Start();

		/// Allows events, which have no listeners before main.lua has run
		void OnMainLoaded() { fIsMainLoaded = true; }

		/// Handles the event if it comes from a joystick or a game controller
		/// @return Returns false for any other event.
		bool OnEvent(const SDL_Event& event, Runtime& runtime);

		/// Sends the events that could not be sent when they happened. The runtime must not be suspended.
		void Update(Runtime& runtime);

	protected:
		virtual PlatformInputDevice* CreateUsing(const InputDeviceDescriptor& descriptor) override;
		virtual void Destroy(PlatformInputDevice* devicePointer) override;

	private:
		std::vector<LinuxInputDevice*> GetLinuxDevices() const;
		LinuxInputDevice* FindDevice(SDL_JoystickID instanceId) const;
		LinuxInputDevice* AddJoystick(int joystickIndex);

		bool fIsStarted;
		bool fIsMainLoaded;
		bool fHasPendingEvents;
	};
}; // namespace Rtt

#endif //__Rtt_LinuxInputDeviceManager__
