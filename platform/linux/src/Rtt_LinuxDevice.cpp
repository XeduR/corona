//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxDevice.h"
#include "Rtt_LinuxUtils.h"
#ifdef Rtt_AUTHORING_SIMULATOR
#include "Rtt_LinuxApp.h"
#endif
#include <SDL.h>
#include <algorithm>
#include <dirent.h>
#include <fstream>
#include <string.h>
#include <sys/utsname.h>

namespace Rtt
{
#ifdef Rtt_AUTHORING_SIMULATOR
	/// Tells a new listener the state of the simulated device, once Runtime:addEventListener() has returned.
	class LinuxFoldEventTask : public Task
	{
	public:
		LinuxFoldEventTask(SolarAppContext& context) : fContext(context) {}
		void operator()(Scheduler& sender) override { fContext.DispatchFoldEvent(); }

	private:
		SolarAppContext& fContext;
	};
#endif

	static utsname uts;

	static std::string ReadFirstLine(const std::string& filePath)
	{
		std::ifstream file(filePath);
		std::string line;
		std::getline(file, line);

		// Device tree files end with a null character.
		line = line.c_str();
		return trim(line);
	}

	static std::string ReadMachineId()
	{
		for (const char* filePath : { "/etc/machine-id", "/var/lib/dbus/machine-id" })
		{
			std::string id = ReadFirstLine(filePath);

			if (id.size() == 32)
			{
				return id;
			}
		}

		return "";
	}

	static std::string ReadFirstMacAddress()
	{
		const std::string kNetworkDir = "/sys/class/net/";
		std::vector<std::string> names;

		if (DIR* dir = opendir(kNetworkDir.c_str()))
		{
			while (const dirent* entry = readdir(dir))
			{
				if (entry->d_name[0] != '.')
				{
					names.push_back(entry->d_name);
				}
			}

			closedir(dir);
		}

		std::sort(names.begin(), names.end());

		for (const std::string& name : names)
		{
			std::string address = ReadFirstLine(kNetworkDir + name + "/address");

			if (!address.empty() && address.find_first_not_of("0:") != std::string::npos)
			{
				return address;
			}
		}

		return "";
	}

#pragma region Constructors / Destructors
	LinuxDevice::LinuxDevice(Rtt_Allocator& allocator)
		: fAllocator(allocator),
		fInputDeviceManager(&allocator),
		fOrientation(DeviceOrientation::kUnknown),
		fSimulatedDevice(NULL)
	{
	}

	LinuxDevice::~LinuxDevice()
	{
	}

#pragma endregion

#pragma region Public Member Functions

	void LinuxDevice::SetOrientation(DeviceOrientation::Type orientation)
	{
		fOrientation = orientation;
	}

	void LinuxDevice::Vibrate() const
	{
	}

	void LinuxDevice::SetAccelerometerInterval(U32 frequency) const
	{
	}

	void LinuxDevice::SetGyroscopeInterval(U32 frequency) const
	{
	}

	bool LinuxDevice::HasEventSource(EventType type) const
	{
		switch (type)
		{
		case MPlatformDevice::kGyroscopeEvent:
		case MPlatformDevice::kHeadingEvent:
			return false;

		case MPlatformDevice::kFoldEvent:
			return fSimulatedDevice && fSimulatedDevice->isFoldable;

		case MPlatformDevice::kMultitouchEvent:
			// Windows lets every window receive touches, also without a touch screen.
			return true;

		case MPlatformDevice::kAccelerometerEvent:
		case MPlatformDevice::kOrientationEvent:
		case MPlatformDevice::kLocationEvent:
			return fSimulatedDevice != NULL;

		case MPlatformDevice::kInputDeviceStatusEvent:
			return !fSimulatedDevice || fSimulatedDevice->supportsInputDevices;

		case MPlatformDevice::kKeyEvent:
			return !fSimulatedDevice || fSimulatedDevice->supportsKeyEvents;

		case MPlatformDevice::kMouseEvent:
			// The Simulator sends mouse events on every skin.
			return true;

		default:
			Rtt_ASSERT_NOT_REACHED();
			return false;
		}
	}

	void LinuxDevice::BeginNotifications(EventType type) const
	{
		fTracker.BeginNotifications(type);

#ifdef Rtt_AUTHORING_SIMULATOR
		// Every Simulator reports this location in Palo Alto once.
		if (type == MPlatformDevice::kLocationEvent && app->GetRuntime())
		{
			LocationEvent event(37.448485, -122.158911, 0.0, 50.0, -1.0, -1.0, (double)time(NULL));
			app->GetRuntime()->DispatchEvent(event);
		}

		if (type == MPlatformDevice::kFoldEvent && fSimulatedDevice && app->GetRuntime())
		{
			if (fSimulatedDevice->isFoldable)
			{
				Runtime& runtime = *app->GetRuntime();
				runtime.GetScheduler().Append(Rtt_NEW(runtime.Allocator(), LinuxFoldEventTask(*app->GetContext())));
			}
			else
			{
				Rtt_Log("WARNING: Simulator skin is not foldable, so no 'fold' events will be sent. Choose a foldable skin such as Pixel 10 Pro Fold or iPhone Duo.\n");
			}
		}
#endif
	}

	void LinuxDevice::EndNotifications(EventType type) const
	{
		fTracker.EndNotifications(type);
	}

	bool LinuxDevice::DoesNotify(EventType type) const
	{
		return fTracker.DoesNotify(type);
	}

	const char* LinuxDevice::GetModel() const
	{
		if (fSimulatedDevice)
		{
			return fSimulatedDevice->displayName.GetString();
		}

		if (fModel.empty())
		{
			fModel = ReadFirstLine("/sys/devices/virtual/dmi/id/product_name");

			if (fModel.empty())
			{
				fModel = ReadFirstLine("/proc/device-tree/model");
			}

			if (fModel.empty())
			{
				fModel = "Unknown";
			}
		}

		return fModel.c_str();
	}

	const char* LinuxDevice::GetName() const
	{
		uname(&uts);
		return uts.nodename;
	}

	const char* LinuxDevice::GetUniqueIdentifier(IdentifierType t) const
	{
		if (t != MPlatformDevice::kDeviceIdentifier)
		{
			return NULL;
		}

		if (fDeviceIdentifier.empty())
		{
			std::string id = ReadMachineId();

			if (id.empty())
			{
				id = ReadFirstMacAddress();
			}

			if (id.empty())
			{
				Rtt_LogException("Warning: Unable to fetch a machine ID ('deviceID' not set)\n");
				id = "0";
			}

			// The machine id is confidential, and the prefix keeps its hash different from the one another program would show.
			fDeviceIdentifier = CalculateMD5("solar2d:" + id);
			std::transform(fDeviceIdentifier.begin(), fDeviceIdentifier.end(), fDeviceIdentifier.begin(), ::tolower);
		}

		return fDeviceIdentifier.c_str();
	}

	MPlatformDevice::EnvironmentType LinuxDevice::GetEnvironment() const
	{
#ifdef Rtt_SIMULATOR
		return kSimulatorEnvironment;
#endif
		return kDeviceEnvironment;
	}

	const char* LinuxDevice::GetPlatformName() const
	{
		uname(&uts);
		return uts.sysname ? uts.sysname : "";
	}

	const char* LinuxDevice::GetPlatformVersion() const
	{
		if (fPlatformVersion.empty())
		{
			uname(&uts);
			int major = 0;
			int minor = 0;
			fPlatformVersion = sscanf(uts.release, "%d.%d", &major, &minor) == 2 ? std::to_string(major) + "." + std::to_string(minor) : "Unknown";
		}

		return fPlatformVersion.c_str();
	}

	const char* LinuxDevice::GetProductName() const
	{
		return "";
	}

	const char* LinuxDevice::GetArchitectureInfo() const
	{
		uname(&uts);
		return uts.machine ? uts.machine : "";
	}

	PlatformInputDeviceManager& LinuxDevice::GetInputDeviceManager()
	{
		return fInputDeviceManager;
	}

	void LinuxDevice::SetLocationAccuracy(Real meters) const
	{
	}

	void LinuxDevice::SetLocationThreshold(Real meters) const
	{
	}

	DeviceOrientation::Type LinuxDevice::GetOrientation() const
	{
		return fOrientation;
	}

	const char* LinuxDevice::GetPlatform() const
	{
		return fSimulatedDevice ? fSimulatedDevice->osName.GetString() : "linux";
	}

	const char* LinuxDevice::GetManufacturer() const
	{
		if (fSimulatedDevice)
		{
			return fSimulatedDevice->displayManufacturer.GetString();
		}

		if (fManufacturer.empty())
		{
			fManufacturer = ReadFirstLine("/sys/devices/virtual/dmi/id/sys_vendor");

			if (fManufacturer.empty())
			{
				fManufacturer = "Unknown";
			}
		}

		return fManufacturer.c_str();
	}

#pragma endregion
}; // namespace Rtt
