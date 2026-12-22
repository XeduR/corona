//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Config.h"
#include "Rtt_LinuxInputDeviceManager.h"
#include "Rtt_Runtime.h"

using namespace std;

namespace Rtt
{
	LinuxInputDeviceManager::LinuxInputDeviceManager(Rtt_Allocator* allocatorPointer)
		: PlatformInputDeviceManager(allocatorPointer)
		, fIsStarted(false)
		, fIsMainLoaded(false)
		, fHasPendingEvents(false)
	{
	}

	LinuxInputDeviceManager::~LinuxInputDeviceManager()
	{
		if (!fIsStarted)
		{
			return;
		}

		// The base class deletes the devices after SDL has closed the subsystem.
		for (LinuxInputDevice* device : GetLinuxDevices())
		{
			device->Disconnect();
		}

		SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
	}

	void LinuxInputDeviceManager::Start()
	{
		// Windows sends the input of a controller to an app in the background too.
		SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

		if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
		{
			Rtt_LogException("Game controllers are not available: %s\n", SDL_GetError());
			return;
		}

		fIsStarted = true;
		fHasPendingEvents = true;

		for (int index = 0; index < SDL_NumJoysticks(); index++)
		{
			AddJoystick(index);
		}
	}

	bool LinuxInputDeviceManager::OnEvent(const SDL_Event& event, Runtime& runtime)
	{
		// The SDL_JoystickID of the device; SDL_JOYDEVICEADDED has an index in its place
		SDL_JoystickID instanceId = 0;

		switch (event.type)
		{
		case SDL_JOYDEVICEADDED:
		case SDL_JOYDEVICEREMOVED:
			instanceId = event.jdevice.which;
			break;

		case SDL_JOYAXISMOTION:
			instanceId = event.jaxis.which;
			break;

		case SDL_JOYHATMOTION:
			instanceId = event.jhat.which;
			break;

		case SDL_JOYBUTTONDOWN:
		case SDL_JOYBUTTONUP:
			instanceId = event.jbutton.which;
			break;

		case SDL_CONTROLLERAXISMOTION:
			instanceId = event.caxis.which;
			break;

		case SDL_CONTROLLERBUTTONDOWN:
		case SDL_CONTROLLERBUTTONUP:
			instanceId = event.cbutton.which;
			break;

		default:
			return false;
		}

		if (!fIsStarted)
		{
			return true;
		}

		if (event.type == SDL_JOYDEVICEADDED)
		{
			AddJoystick(event.jdevice.which);
			fHasPendingEvents = true;
		}
		else if (LinuxInputDevice* device = FindDevice(instanceId))
		{
			if (event.type == SDL_JOYDEVICEREMOVED)
			{
				device->Disconnect();
				fHasPendingEvents = true;
			}
			else if (runtime.IsSuspended())
			{
				fHasPendingEvents = true;
			}
			else if (!fHasPendingEvents)
			{
				device->OnEvent(event, runtime);
			}
		}

		if (fHasPendingEvents && !runtime.IsSuspended())
		{
			Update(runtime);
		}

		return true;
	}

	void LinuxInputDeviceManager::Update(Runtime& runtime)
	{
		if (!fHasPendingEvents || !fIsMainLoaded)
		{
			return;
		}

		fHasPendingEvents = false;

		for (LinuxInputDevice* device : GetLinuxDevices())
		{
			device->ReportStatus(runtime);
			device->ReportInput(runtime);
		}
	}

	LinuxInputDevice* LinuxInputDeviceManager::AddJoystick(int joystickIndex)
	{
		const SDL_JoystickID instanceId = SDL_JoystickGetDeviceInstanceID(joystickIndex);

		if (instanceId < 0 || FindDevice(instanceId))
		{
			return NULL;
		}

		SDL_Joystick* joystick = SDL_JoystickOpen(joystickIndex);

		if (!joystick)
		{
			Rtt_LogException("Couldn't open a game controller: %s\n", SDL_GetError());
			return NULL;
		}

		const InputDeviceType type = LinuxInputDevice::GetTypeOf(joystickIndex);
		const string hardwareId = LinuxInputDevice::GetHardwareIdOf(joystick);
		LinuxInputDevice* device = NULL;
		int sameHardwareCount = 0;

		for (LinuxInputDevice* knownDevice : GetLinuxDevices())
		{
			if (knownDevice->GetHardwareId() == hardwareId && knownDevice->GetDescriptor().GetDeviceType().Equals(type))
			{
				sameHardwareCount++;

				if (!device && !knownDevice->GetConnectionState().IsConnected())
				{
					device = knownDevice;
				}
			}
		}

		string permanentId;

		if (device)
		{
			permanentId = device->GetPermanentStringId();
		}
		else
		{
			device = static_cast<LinuxInputDevice*>(Add(type));
			permanentId = hardwareId;

			if (sameHardwareCount > 0)
			{
				permanentId += "#" + to_string(sameHardwareCount + 1);
			}
		}

		device->Connect(joystick, hardwareId, permanentId);
		return device;
	}

	vector<LinuxInputDevice*> LinuxInputDeviceManager::GetLinuxDevices() const
	{
		const ReadOnlyInputDeviceCollection& collection = GetDevices();
		vector<LinuxInputDevice*> devices;

		for (int index = 0; index < collection.GetCount(); index++)
		{
			devices.push_back(static_cast<LinuxInputDevice*>(collection.GetByIndex(index)));
		}

		return devices;
	}

	LinuxInputDevice* LinuxInputDeviceManager::FindDevice(SDL_JoystickID instanceId) const
	{
		for (LinuxInputDevice* device : GetLinuxDevices())
		{
			if (device->IsBoundTo(instanceId))
			{
				return device;
			}
		}

		return NULL;
	}

	PlatformInputDevice* LinuxInputDeviceManager::CreateUsing(const InputDeviceDescriptor& descriptor)
	{
		return Rtt_NEW(GetAllocator(), LinuxInputDevice(descriptor));
	}

	void LinuxInputDeviceManager::Destroy(PlatformInputDevice* devicePointer)
	{
		Rtt_DELETE(devicePointer);
	}
}
