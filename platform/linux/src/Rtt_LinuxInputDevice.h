//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef __Rtt_LinuxInputDevice__
#define __Rtt_LinuxInputDevice__

#include "Input/Rtt_PlatformInputDevice.h"
#include "Input/Rtt_InputAxisType.h"
#include "Input/Rtt_InputDeviceConnectionState.h"
#include <SDL.h>
#include <map>
#include <string>
#include <vector>

namespace Rtt
{
	class Runtime;

	/// A game controller or a joystick. The object stays when the hardware is disconnected and takes it back later.
	class LinuxInputDevice : public PlatformInputDevice
	{
	public:
		typedef PlatformInputDevice Super;

		LinuxInputDevice(const InputDeviceDescriptor& descriptor);
		virtual ~LinuxInputDevice();

		virtual const char* GetProductName() override;
		virtual const char* GetDisplayName() override;
		virtual const char* GetPermanentStringId() override;
		virtual int GetPlayerNumber() override;
		virtual InputDeviceConnectionState GetConnectionState() override;
		virtual bool CanVibrate() override;
		virtual void Vibrate() override;

		static InputDeviceType GetTypeOf(int joystickIndex);

		/// Returns an id that is the same for controllers of the same model without a serial number
		static std::string GetHardwareIdOf(SDL_Joystick* joystick);

		/// Takes over the opened joystick and closes it later
		void Connect(SDL_Joystick* joystick, const std::string& hardwareId, const std::string& permanentId);
		void Disconnect();

		bool IsBoundTo(SDL_JoystickID instanceId) const;
		const std::string& GetHardwareId() const { return fHardwareId; }

		void OnEvent(const SDL_Event& event, Runtime& runtime);

		/// Sends an "inputDeviceStatus" event if the device has changed since the last one
		void ReportStatus(Runtime& runtime);

		/// Sends the values that have changed without an event, such as while the runtime was suspended
		void ReportInput(Runtime& runtime);

	private:
		struct Axis
		{
			bool operator==(const Axis& other) const;

			/// An SDL_GameControllerAxis or the axis of a joystick, or -1 for a hat
			int source;
			const InputAxisType* type;
			int minValue;
			int maxValue;
			float accuracy;
		};

		struct Settings
		{
			bool operator==(const Settings& other) const;

			std::string productName;
			std::string displayName;
			int playerNumber = 0;
			bool canVibrate = false;
			std::vector<Axis> axes;
		};

		static std::vector<Axis> GetControllerAxes(SDL_JoystickType type);
		static std::vector<Axis> GetJoystickAxes(SDL_Joystick* joystick);

		int GetControllerAxisValue(int source) const;
		void ApplySettings(const Settings& settings);
		void Close();

		void OnAxis(int source, int value, Runtime& runtime);
		void OnHat(int hat, Uint8 position, Runtime& runtime);
		void OnButton(int button, bool isDown, Runtime& runtime);
		void SendAxis(size_t index, int value, Runtime& runtime);
		void SendKey(const char* keyName, int nativeCode, bool isDown, Runtime& runtime);

		SDL_Joystick* fJoystick;
		SDL_GameController* fController;
		std::string fHardwareId;
		std::string fPermanentId;
		Settings fSettings;

		bool fWasReportedConnected;
		bool fWasReconfigured;

		std::map<size_t, int> fAxisValues;
		std::map<int, bool> fKeyStates;
	};
}; // namespace Rtt

#endif //__Rtt_LinuxInputDevice__
