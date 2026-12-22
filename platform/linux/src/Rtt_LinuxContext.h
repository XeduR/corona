//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef Rtt_LINUX_CONTEXT_H
#define Rtt_LINUX_CONTEXT_H

#include "Rtt_Event.h"
#include "Core/Rtt_Types.h"
#include "Rtt_Runtime.h"
#include "Core/Rtt_Math.h"
#include "Core/Rtt_Array.h"
#include "Rtt_LinuxAppWindow.h"
#include "Rtt_LinuxProjectSettings.h"
#include "Rtt_PlatformSimulator.h"
#include "shared/Rtt_NativeWindowMode.h"
#include "Rtt_LinuxInputDeviceManager.h"
#include "Rtt_LinuxSimulatorServices.h"
#include "Rtt_LinuxRuntime.h"
#include "Rtt_LinuxRuntimeDelegate.h"
#include "Rtt_LinuxKeyListener.h"
#include "Rtt_LinuxMouseListener.h"
#include "Rtt_LinuxContainer.h"
#include "Rtt_LinuxUtils.h"
#include <string>
#include <SDL.h>

#define HOMESCREEN_ID "homescreen"

namespace Rtt
{
	class SolarApp;
	class LinuxPlatform;

	struct Config
	{
		Config();
		Config(const std::string& path, bool crypted = false);
		~Config();

		as_value& operator[](const std::string& name);
		const as_value& operator[](const std::string& name) const;
		bool HasItem(const std::string& name) const
		{
			const auto& it = fConfig.find(name);
			return it != fConfig.end();
		}

		void Load(const std::string& path, bool crypted = false);
		void Save();

	private:

		std::map<std::string, std::string> ReadFile() const;

		std::map<std::string, as_value> fConfig;

		/// The values the file had when it was last read or written
		std::map<std::string, std::string> fSavedValues;
		std::string fPath;
		bool fIsCrypted;
	};

	/// Where a device is in the window, below the menu
	struct DeviceView
	{
		/// The size of the device, with its frame when it has one
		SDL_Point size;

		/// The part of it that the project is shown in
		SDL_Rect screen;
	};

	struct SolarAppContext : public ref_counted
	{
		/// The simulated device is NULL in a built app and for the welcome screen.
		SolarAppContext(SDL_Window* window, const PlatformSimulator::Config* simulatedDevice = NULL);
		virtual ~SolarAppContext();

		/// A number that no other context of this process has, also after this one is deleted
		Uint32 GetId() const { return fId; }

		bool IsInitialized() const { return NULL != fRuntime; }

		Runtime* GetRuntime() { return fRuntime; }
		LinuxRuntimeDelegate* GetDelegate() { return fRuntimeDelegate; }
		const Runtime* GetRuntime() const { return fRuntime; }
		void Pause(bool sendApplicationEvents = true);
		void Resume(bool sendApplicationEvents = true);
		void RestartRenderer();
		int GetFPS() const { return fRuntime ? fRuntime->GetFPS() : 30; }
		int GetWidth() const;
		void SetWidth(int val);
		int GetHeight() const;
		void SetHeight(int val);
		DeviceOrientation::Type GetOrientation() const { return fRuntimeDelegate->fOrientation; }
		void SetOrientation(DeviceOrientation::Type t);
		const ProjectSettings* GetProjectSettings() const { return fProjectSettings;}
		void Flush();
		bool LoadApp(const std::string& appPath);
		const std::string& GetAppPath() const { return fPathToApp; }
		LinuxPlatform* GetPlatform() const { return fPlatform; }
		LinuxInputDeviceManager& GetInputDeviceManager() const;
		const std::string& GetAppName() const { return fAppName; }

		/// The name of the folder that holds the files and settings of the project
		const std::string& GetSandboxName() const { return fSandboxName; }
		const std::string& GetSaveFolder() const { return fSaveFolder; }
		const LinuxRuntimeDelegate* GetRuntimeDelegate() const { return fRuntimeDelegate; }
		void advance();
		static int Print(lua_State* L);		// re-defined global.print
		void DispatchEvent(const MEvent& e)
		{
			if (fRuntime)
			{
				fRuntime->DispatchEvent(e);
			}
		}

		void SetSize(int w, int h);

		const PlatformSimulator::Config* GetSimulatedDevice() const { return fSimulatedDevice; }

		/// Shows the simulated device in another size. The project does not notice.
		void SetView(const DeviceView& view);

		/// Turns the simulated device, which is then in this place of the window, and tells the project.
		void Rotate(DeviceOrientation::Type orientation, const DeviceView& view);

		/// The part of the window, below the menu, that the project is shown in
		SDL_Rect GetScreenArea() const;

		/// The width of the window's content, or 0 before it has one
		int GetViewWidth() const { return fView.size.x; }

		/// Whether the window also shows the frame of a device around the screen
		bool HasDeviceFrame() const;

		/// The size of the simulated device's screen in the window, relative to its real one
		float GetZoomScale() const;

		/// Converts a point of the window, below the menu, to the pixels of the simulated device.
		void ConvertToDevicePoint(int& x, int& y) const;

		/// The window as the project may change it, or NULL in the Simulator
		LinuxAppWindow* GetAppWindow() const { return fAppWindow; }

		/// Gives the runtime the size that the window of a built app has now.
		void UpdateSurfaceSize();

		std::string GetTitle() const;
		void SetTitle(const std::string& title);

	private:

		void Init();

		const Uint32 fId;
		LinuxRuntime* fRuntime;
		LinuxRuntimeDelegate* fRuntimeDelegate;
		std::string fPathToApp;
		std::string fAppName;
		std::string fSandboxName;
		LinuxPlatform* fPlatform;
		bool fTouchDeviceExist;
		bool fIsDebApp;
		LinuxSimulatorServices* fLinuxSimulatorServices;
		std::string fSaveFolder;
		ProjectSettings* fProjectSettings;
		const PlatformSimulator::Config* fSimulatedDevice;

		/// Unused in a built app
		DeviceView fView;

		SDL_Window* fWindow;
		LinuxAppWindow* fAppWindow;
		Config fConfig;
		bool fBeginRunLoop;
	};
}; // namespace Rtt

#endif // Rtt_LINUX_CONTEXT_H
