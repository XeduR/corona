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

		/// Finds the skins and loads the one with the given name, or without a name the one that was shown last.
		void Load(const std::string& name);

		/// Makes the device of another skin the next one. Returns false and the reason when that is not possible.
		bool Select(TargetDevice::Skin skin, std::string& error);

		/// Selects the custom device by its name, or the skin with the label. Prints a warning for an unknown label and selects the default skin.
		bool SelectByName(const std::string& name);

		/// Replaces the device with the next one. The project that used it must have ended.
		void UseNext();

		TargetDevice::Skin GetSkin() const { return fSkin; }
		const DeviceConfig& GetConfig() const { return *fConfig; }

		/// The device of the project that starts next
		const DeviceConfig& GetNextConfig() const { return fNextSkin == TargetDevice::kUnknownSkin ? *fConfig : *fNextConfig; }

		/// Turns the device for a project that starts. Until the user has zoomed, its screen is made to fit the available size.
		void Start(DeviceOrientation::Type orientation, const SDL_Point& availableSize);

		DeviceOrientation::Type GetOrientation() const { return fOrientation; }
		void SetOrientation(DeviceOrientation::Type orientation);

		/// How far its picture is turned
		DeviceOrientation::Type GetPictureOrientation() const { return GetPictureOrientation(fOrientation); }

		/// Replaces the screen of a foldable device with its other one, which stays the screen of this skin until the Simulator ends.
		/// Until the user has zoomed, it is made to fit the available size. Returns false and the reason when the skin cannot be loaded.
		bool Fold(const SDL_Point& availableSize, std::string& error);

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
		DeviceOrientation::Type GetPictureOrientation(DeviceOrientation::Type orientation) const;
		int GetFittingZoom(const SDL_Point& availableSize) const;
		void SetZoom(int zoom);

		/// Sets the zoom that the user has chosen, or the one that fits the available size.
		void ResetZoom(const SDL_Point& availableSize);

		bool LoadSkin(TargetDevice::Skin skin);
		bool SaveCustomSkin(const CustomDevice& device) const;

		Config& fPreferences;
		DeviceConfig fConfigs[2];
		DeviceConfig* fConfig;
		DeviceConfig* fNextConfig;
		LinuxDeviceFrame fFrames[2];
		LinuxDeviceFrame* fFrame;
		LinuxDeviceFrame* fNextFrame;
		TargetDevice::Skin fSkin;

		/// Unknown while no other device has been selected
		TargetDevice::Skin fNextSkin;

		/// The foldable device that the user has unfolded, or unknown
		TargetDevice::Skin fUnfoldedSkin;
		DeviceOrientation::Type fOrientation;

		/// Each step doubles or halves the size, and 0 shows the pixels of the device as they are.
		int fZoom;
	};
}
