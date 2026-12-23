//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxSimulatedDevice.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_FileSystem.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace std;

namespace Rtt
{
	static const char kSkinPreference[] = "skin";
	static const char kZoomPreference[] = "zoom";

	// In degrees, as in the preferences of the Windows Simulator
	static const char kRotationPreference[] = "rotation";

	// The name of the custom device in the preferences
	static const char kCustomSkinLabel[] = "CustomDevice";

	static const int kMaxZoom = 0;
	static const int kMinZoom = -3;

	// The narrowest content that Windows allows in a window with a title bar
	static const int kMinViewWidth = 130;

	static string GetSystemSkinsPath()
	{
		return string(GetStartupPath(NULL)) + "/Resources/Skins";
	}

	// The other skins have the extension .lua, so this one is not listed among them.
	static string GetCustomSkinPath()
	{
		return GetUserSkinsPath() + "/CustomDevice.lua.tmp";
	}

	static string GetText(const Config& preferences, const string& name, const string& defaultValue)
	{
		return preferences.HasItem(name) ? preferences[name].to_string() : defaultValue;
	}

	static int GetNumber(const Config& preferences, const string& name, int defaultValue)
	{
		return preferences.HasItem(name) ? preferences[name].to_int() : defaultValue;
	}

	static string EscapeLuaString(const string& text)
	{
		string result;

		for (char letter : text)
		{
			if (letter == '\\' || letter == '"')
			{
				result += '\\';
			}

			result += letter;
		}

		return result;
	}

	static void ReplaceAll(string& text, const string& name, const string& value)
	{
		for (size_t i = text.find(name); i != string::npos; i = text.find(name, i + value.size()))
		{
			text.replace(i, name.size(), value);
		}
	}

	static void FindSkins(const string& folder, vector<string>& paths)
	{
		error_code error;

		for (filesystem::directory_iterator item(folder, error), end; !error && item != end; item.increment(error))
		{
			error_code itemError;

			if (item->path().extension() == ".lua" && item->is_regular_file(itemError))
			{
				paths.push_back(item->path().string());
			}
		}

		if (error)
		{
			Rtt_LogException("ERROR: Failed to list the skins in %s: %s\n", folder.c_str(), error.message().c_str());
		}
	}

	//
	// CustomDevice
	//

	CustomDevice::CustomDevice(const Config& preferences)
		: name(GetText(preferences, "customDeviceName", "My Custom Device"))
		, platform(GetText(preferences, "customDevicePlatform", "android"))
		, width(GetNumber(preferences, "customDeviceWidth", 1280))
		, height(GetNumber(preferences, "customDeviceHeight", 720))
	{
	}

	void CustomDevice::Save(Config& preferences) const
	{
		preferences["customDeviceName"] = name;
		preferences["customDevicePlatform"] = platform;
		preferences["customDeviceWidth"] = width;
		preferences["customDeviceHeight"] = height;
		preferences.Save();
	}

	//
	// DeviceConfig
	//

	DeviceConfig::DeviceConfig(Rtt_Allocator& allocator)
		: PlatformSimulator::Config(allocator)
		, naturalOrientation(DeviceOrientation::kUpright)
		, isUnfolded(false)
	{
	}

	bool DeviceConfig::Load(const string& path, bool isUnfoldedWanted)
	{
		PlatformSimulator::LoadConfig(path.c_str(), *this, isUnfoldedWanted);

		if (!configLoaded || screenWidth <= 0 || screenHeight <= 0)
		{
			return false;
		}

		isUnfolded = isFoldable && isUnfoldedWanted;
		naturalOrientation = DeviceOrientation::kUpright;

		// The wide screen of a foldable device is drawn for landscapeLeft.
		if (isFoldable && screenWidth > screenHeight)
		{
			naturalOrientation = DeviceOrientation::kSidewaysLeft;
			swap(screenWidth, screenHeight);
			swap(iosPointWidth, iosPointHeight);
		}

		return true;
	}

	bool DeviceConfig::GetHinge(DeviceOrientation::Type orientation, MPlatform::ReservedRegion& hinge, bool& isVertical) const
	{
		if (!isUnfolded)
		{
			return false;
		}

		// The device lies flat, so the hinge does not separate the parts of the screen.
		hinge.kind = MPlatform::ReservedRegion::kDivision;
		hinge.isActive = false;
		PlatformSimulator::HingeBoundsForOrientation(unfoldedHingeIsVertical, unfoldedScreenIsWide, orientation,
			Rtt_FloatToReal(screenWidth), Rtt_FloatToReal(screenHeight), hinge.x, hinge.y, hinge.width, hinge.height, isVertical);

		return true;
	}

	//
	// LinuxSimulatedDevice
	//

	LinuxSimulatedDevice::LinuxSimulatedDevice(Config& preferences)
		: fPreferences(preferences)
		, fConfigs{ *Rtt_AllocatorCreate(), *Rtt_AllocatorCreate() }
		, fConfig(&fConfigs[0])
		, fNextConfig(&fConfigs[1])
		, fFrame(&fFrames[0])
		, fNextFrame(&fFrames[1])
		, fSkin(TargetDevice::kUnknownSkin)
		, fNextSkin(TargetDevice::kUnknownSkin)
		, fUnfoldedSkin(TargetDevice::kUnknownSkin)
		, fOrientation(DeviceOrientation::kUpright)
		, fZoom(kMaxZoom)
	{
	}

	void LinuxSimulatedDevice::Load(const string& name)
	{
		if (!Rtt_IsDirectory(GetUserSkinsPath().c_str()))
		{
			Rtt_MakeDirectory(GetUserSkinsPath().c_str());
		}

		vector<string> paths;
		FindSkins(GetSystemSkinsPath(), paths);
		FindSkins(GetUserSkinsPath(), paths);

		vector<char*> skinFiles;

		for (string& path : paths)
		{
			skinFiles.push_back(&path[0]);
		}

		TargetDevice::Initialize(skinFiles.data(), (int)skinFiles.size());

		const int rotation = GetNumber(fPreferences, kRotationPreference, 0);
		fOrientation = rotation == 90 ? DeviceOrientation::kSidewaysLeft
			: rotation == 180 ? DeviceOrientation::kUpsideDown
			: rotation == 270 ? DeviceOrientation::kSidewaysRight
			: DeviceOrientation::kUpright;

		if (TargetDevice::fSkinCount == 0)
		{
			Rtt_LogException("ERROR: There are no skins in %s\n", GetSystemSkinsPath().c_str());
			return;
		}

		if (!name.empty() && SelectByName(name))
		{
			UseNext();
			return;
		}

		string label = GetText(fPreferences, kSkinPreference, "");
		string error;

		if (label == kCustomSkinLabel && Select(TargetDevice::kCustomSkin, error))
		{
			UseNext();
			return;
		}

		// The preference can also be the file name of the skin.
		if (filesystem::path(label).extension() == ".lua")
		{
			label = filesystem::path(label).stem().string();
		}

		const bool isDefault = label.empty() || label == kCustomSkinLabel;
		const TargetDevice::Skin skin = isDefault ? TargetDevice::fDefaultSkinID : TargetDevice::SkinForLabel(label.c_str());

		if (!LoadSkin(skin))
		{
			LoadSkin(TargetDevice::fDefaultSkinID);
		}

		UseNext();
	}

	bool LinuxSimulatedDevice::SelectByName(const string& name)
	{
		TargetDevice::Skin skin = TargetDevice::kCustomSkin;

		if (name != CustomDevice(fPreferences).name)
		{
			// For an unknown label, this prints a warning and returns the default skin.
			skin = TargetDevice::SkinForLabel(name.c_str());
		}

		string error;

		if (!Select(skin, error))
		{
			Rtt_LogException("WARNING: Skin '%s' is ignored: %s\n", name.c_str(), error.c_str());
			return false;
		}

		return true;
	}

	bool LinuxSimulatedDevice::LoadSkin(TargetDevice::Skin skin)
	{
		const string path = skin == TargetDevice::kCustomSkin ? GetCustomSkinPath() : TargetDevice::LuaObjectFileFromSkin(skin);
		const bool isValid = fNextConfig->Load(path, skin == fUnfoldedSkin);
		fNextSkin = isValid ? skin : TargetDevice::kUnknownSkin;
		fNextFrame->Clear();

		if (isValid && !fNextConfig->deviceImageFile.IsEmpty())
		{
			fNextFrame->Load((filesystem::path(path).parent_path() / fNextConfig->deviceImageFile.GetString()).string());
		}

		return isValid;
	}

	void LinuxSimulatedDevice::UseNext()
	{
		if (fNextSkin == TargetDevice::kUnknownSkin)
		{
			return;
		}

		swap(fConfig, fNextConfig);
		swap(fFrame, fNextFrame);
		fNextFrame->Clear();
		fSkin = fNextSkin;
		fNextSkin = TargetDevice::kUnknownSkin;
		fPreferences[kSkinPreference] = fSkin == TargetDevice::kCustomSkin ? kCustomSkinLabel : TargetDevice::LabelForSkin(fSkin);
		fPreferences.Save();
	}

	bool LinuxSimulatedDevice::Select(TargetDevice::Skin skin, string& error)
	{
		if (skin == TargetDevice::kCustomSkin)
		{
			const CustomDevice device(fPreferences);

			if (device.width <= 0 || device.height <= 0)
			{
				error = "Device configuration to simulate has an invalid screen width and height.";
				return false;
			}

			if (!SaveCustomSkin(device))
			{
				error = "Failed to load device configuration for the simulator.";
				return false;
			}
		}

		if (!LoadSkin(skin))
		{
			error = !fNextConfig->configLoaded ? "Failed to load device configuration for the simulator."
				: "Device configuration to simulate has an invalid screen width and height.";
			return false;
		}

		return true;
	}

	bool LinuxSimulatedDevice::Fold(const SDL_Point& availableSize, string& error)
	{
		const TargetDevice::Skin previousSkin = fUnfoldedSkin;
		fUnfoldedSkin = fConfig->isUnfolded ? TargetDevice::kUnknownSkin : fSkin;

		if (!Select(fSkin, error))
		{
			fUnfoldedSkin = previousSkin;
			return false;
		}

		UseNext();
		ResetZoom(availableSize);
		return true;
	}

	bool LinuxSimulatedDevice::SaveCustomSkin(const CustomDevice& device) const
	{
		const string templatePath = GetSystemSkinsPath() + "/CustomDevice.lua.template";
		ifstream source(templatePath);
		stringstream content;
		content << source.rdbuf();
		string skin = content.str();

		if (!source || skin.empty())
		{
			Rtt_LogException("ERROR: Failed to read %s\n", templatePath.c_str());
			return false;
		}

		ReplaceAll(skin, "{customDeviceWidth}", to_string(device.width));
		ReplaceAll(skin, "{customDeviceHeight}", to_string(device.height));
		ReplaceAll(skin, "{customDeviceIsRotatable}", "true");
		ReplaceAll(skin, "{customDevicePlatform}", device.platform);
		ReplaceAll(skin, "{customDeviceManufacturer}", "unknown");

		// The name comes last, because it can contain anything.
		ReplaceAll(skin, "{customDeviceName}", EscapeLuaString(device.name));

		ofstream target(GetCustomSkinPath());
		target << skin;
		target.close();

		if (!target)
		{
			Rtt_LogException("ERROR: Failed to write %s\n", GetCustomSkinPath().c_str());
			return false;
		}

		return true;
	}

	void LinuxSimulatedDevice::Start(DeviceOrientation::Type orientation, const SDL_Point& availableSize)
	{
		// A desktop has the same screen whichever way the project is turned, but the size in a skin is that of the upright device.
		if (fConfig->platform == TargetDevice::kLinuxPlatform && !fConfig->supportsScreenRotation
			&& fConfig->isUprightOrientationPortrait == DeviceOrientation::IsSideways(orientation))
		{
			swap(fConfig->screenWidth, fConfig->screenHeight);
			fConfig->isUprightOrientationPortrait = !fConfig->isUprightOrientationPortrait;
		}

		SetOrientation(orientation);
		ResetZoom(availableSize);
	}

	void LinuxSimulatedDevice::SetOrientation(DeviceOrientation::Type orientation)
	{
		fOrientation = orientation;
		fPreferences[kRotationPreference] = orientation == DeviceOrientation::kSidewaysLeft ? 90
			: orientation == DeviceOrientation::kUpsideDown ? 180
			: orientation == DeviceOrientation::kSidewaysRight ? 270
			: 0;

		SetZoom(fZoom);
	}

	DeviceOrientation::Type LinuxSimulatedDevice::GetPictureOrientation(DeviceOrientation::Type orientation) const
	{
		return DeviceOrientation::GetRelativeOrientation(fConfig->naturalOrientation, orientation);
	}

	DeviceView LinuxSimulatedDevice::GetView(DeviceOrientation::Type orientation, int zoom) const
	{
		const double scale = pow(2.0, zoom);

		if (fFrame->IsLoaded())
		{
			return GetFramedView(orientation, scale);
		}

		const bool isUpright = fConfig->supportsScreenRotation ? !DeviceOrientation::IsSideways(orientation) : fConfig->isUprightOrientationPortrait;
		const int width = (int)(floorf(fConfig->screenWidth) * scale);
		const int height = (int)(floorf(fConfig->screenHeight) * scale);
		const SDL_Point size = { max(isUpright ? width : height, 1), max(isUpright ? height : width, 1) };

		return { size, { 0, 0, size.x, size.y } };
	}

	DeviceView LinuxSimulatedDevice::GetFramedView(DeviceOrientation::Type orientation, double scale) const
	{
		const int width = fFrame->GetWidth();
		const int height = fFrame->GetHeight();
		const bool isPictureSideways = DeviceOrientation::IsSideways(fConfig->naturalOrientation);
		const float screenWidth = isPictureSideways ? fConfig->screenHeight : fConfig->screenWidth;
		const float screenHeight = isPictureSideways ? fConfig->screenWidth : fConfig->screenHeight;

		// The origin of a skin is at the bottom left.
		const int left = (int)(fConfig->screenOriginX + 0.5f);
		const int right = (int)(fConfig->screenOriginX + screenWidth + 0.5f);
		const int top = height - (int)(fConfig->screenOriginY + screenHeight + 0.5f);
		const int bottom = height - (int)(fConfig->screenOriginY + 0.5f);

		// The size of the picture and the edges of the screen in it, turned with the device
		SDL_Point size = { width, height };
		SDL_Point first = { left, top };
		SDL_Point last = { right, bottom };

		switch (GetPictureOrientation(orientation))
		{
		case DeviceOrientation::kSidewaysLeft:
			size = { height, width };
			first = { height - bottom, left };
			last = { height - top, right };
			break;

		case DeviceOrientation::kUpsideDown:
			first = { width - right, height - bottom };
			last = { width - left, height - top };
			break;

		case DeviceOrientation::kSidewaysRight:
			size = { height, width };
			first = { top, width - right };
			last = { bottom, width - left };
			break;

		default:
			break;
		}

		auto toView = [scale](int length) { return (int)floor(length * scale); };
		const SDL_Rect screen = { toView(first.x), toView(first.y), max(toView(last.x) - toView(first.x), 1), max(toView(last.y) - toView(first.y), 1) };

		return { { max(toView(size.x), 1), max(toView(size.y), 1) }, screen };
	}

	int LinuxSimulatedDevice::GetFittingZoom(const SDL_Point& availableSize) const
	{
		for (int zoom = kMaxZoom; zoom > kMinZoom; zoom--)
		{
			const SDL_Point upright = GetView(DeviceOrientation::kUpright, zoom).size;
			const SDL_Point sideways = GetView(DeviceOrientation::kSidewaysRight, zoom).size;

			if (max(upright.x, sideways.x) <= availableSize.x && max(upright.y, sideways.y) <= availableSize.y)
			{
				return zoom;
			}
		}

		return kMinZoom;
	}

	void LinuxSimulatedDevice::ResetZoom(const SDL_Point& availableSize)
	{
		SetZoom(fPreferences.HasItem(kZoomPreference) ? fPreferences[kZoomPreference].to_int() : GetFittingZoom(availableSize));
	}

	void LinuxSimulatedDevice::SetZoom(int zoom)
	{
		zoom = min(max(zoom, kMinZoom), kMaxZoom);

		while (zoom < kMaxZoom && GetView(fOrientation, zoom).size.x < kMinViewWidth)
		{
			zoom++;
		}

		fZoom = zoom;
	}

	bool LinuxSimulatedDevice::CanZoomIn() const
	{
		return fZoom < kMaxZoom;
	}

	bool LinuxSimulatedDevice::CanZoomOut() const
	{
		return fZoom > kMinZoom && GetView(fOrientation, fZoom - 1).size.x >= kMinViewWidth;
	}

	void LinuxSimulatedDevice::ZoomIn()
	{
		SetZoom(fZoom + 1);
		fPreferences[kZoomPreference] = fZoom;
		fPreferences.Save();
	}

	void LinuxSimulatedDevice::ZoomOut()
	{
		SetZoom(fZoom - 1);
		fPreferences[kZoomPreference] = fZoom;
		fPreferences.Save();
	}
}
