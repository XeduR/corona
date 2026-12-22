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
#include "Rtt_DeviceOrientation.h"
#include "Rtt_LinuxContext.h"
#include "Rtt_LinuxDeviceFrame.h"
#include "Rtt_PlatformSimulator.h"
#include "Rtt_TargetDevice.h"
#include <SDL.h>
#include <string>

namespace Rtt
{
	/// The values of the "Custom Device" dialog, which the preferences keep
	struct CustomDevice
	{
		CustomDevice(const Config& preferences);

		void Save(Config& preferences) const;

		std::string name;

		/// The device type of its skin, such as "android"
		std::string platform;
		int width;
		int height;
	};

	/// The device that the Simulator shows, with its zoom and its rotation. The preferences keep all of them.
	class LinuxSimulatedDevice
	{
	public:
		LinuxSimulatedDevice(Config& preferences);

		/// Finds the skins and loads the one that was shown last.
		void Load();

		/// Makes the device of another skin the next one. Returns false and the reason when that is not possible.
		bool Select(TargetDevice::Skin skin, std::string& error);

		/// Replaces the device with the next one. The project that used it must have ended.
		void UseNext();

		TargetDevice::Skin GetSkin() const { return fSkin; }
		const PlatformSimulator::Config& GetConfig() const { return *fConfig; }

		/// The device of the project that starts next
		const PlatformSimulator::Config& GetNextConfig() const { return fNextSkin == TargetDevice::kUnknownSkin ? *fConfig : *fNextConfig; }

		/// Turns the device for a project that starts. Until the user has zoomed, its screen is made to fit the available size.
		void Start(DeviceOrientation::Type orientation, const SDL_Point& availableSize);

		DeviceOrientation::Type GetOrientation() const { return fOrientation; }
		void SetOrientation(DeviceOrientation::Type orientation);

		bool CanZoomIn() const;
		bool CanZoomOut() const;
		void ZoomIn();
		void ZoomOut();

		/// The device as the window shows it now
		DeviceView GetView() const { return GetView(fOrientation, fZoom); }

		/// Its picture, which is not loaded for a device that is shown as a bare screen
		const LinuxDeviceFrame& GetFrame() const { return *fFrame; }

	private:
		DeviceView GetView(DeviceOrientation::Type orientation, int zoom) const;
		DeviceView GetFramedView(DeviceOrientation::Type orientation, double scale) const;
		int GetFittingZoom(const SDL_Point& availableSize) const;
		void SetZoom(int zoom);

		bool LoadSkin(TargetDevice::Skin skin);
		bool SaveCustomSkin(const CustomDevice& device) const;

		Config& fPreferences;
		PlatformSimulator::Config fConfigs[2];
		PlatformSimulator::Config* fConfig;
		PlatformSimulator::Config* fNextConfig;
		LinuxDeviceFrame fFrames[2];
		LinuxDeviceFrame* fFrame;
		LinuxDeviceFrame* fNextFrame;
		TargetDevice::Skin fSkin;

		/// Unknown while no other device has been selected
		TargetDevice::Skin fNextSkin;
		DeviceOrientation::Type fOrientation;

		/// Each step doubles or halves the size, and 0 shows the pixels of the device as they are.
		int fZoom;
	};
}
