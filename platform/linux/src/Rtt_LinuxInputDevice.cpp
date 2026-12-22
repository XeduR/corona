//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Config.h"
#include "Rtt_LinuxInputDevice.h"
#include "Rtt_LinuxKeyListener.h"
#include "Rtt_Event.h"
#include "Rtt_KeyName.h"
#include "Rtt_Runtime.h"
#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace std;

namespace Rtt
{
	static const int kTriggerMax = 255;
	static const int kHatMax = SDL_JOYSTICK_AXIS_MAX;
	static const Uint32 kVibrationMilliseconds = 100;

	struct KeyInfo
	{
		const char* name;
		int nativeCode;
	};

	static const map<int, KeyInfo> kControllerKeys =
	{
		{ SDL_CONTROLLER_BUTTON_DPAD_UP, { KeyName::kUp, BTN_DPAD_UP } },
		{ SDL_CONTROLLER_BUTTON_DPAD_DOWN, { KeyName::kDown, BTN_DPAD_DOWN } },
		{ SDL_CONTROLLER_BUTTON_DPAD_LEFT, { KeyName::kLeft, BTN_DPAD_LEFT } },
		{ SDL_CONTROLLER_BUTTON_DPAD_RIGHT, { KeyName::kRight, BTN_DPAD_RIGHT } },
		{ SDL_CONTROLLER_BUTTON_A, { KeyName::kButtonA, BTN_A } },
		{ SDL_CONTROLLER_BUTTON_B, { KeyName::kButtonB, BTN_B } },
		{ SDL_CONTROLLER_BUTTON_X, { KeyName::kButtonX, BTN_X } },
		{ SDL_CONTROLLER_BUTTON_Y, { KeyName::kButtonY, BTN_Y } },
		{ SDL_CONTROLLER_BUTTON_START, { KeyName::kButtonStart, BTN_START } },
		{ SDL_CONTROLLER_BUTTON_BACK, { KeyName::kButtonSelect, BTN_SELECT } },
		{ SDL_CONTROLLER_BUTTON_LEFTSHOULDER, { KeyName::kLeftShoulderButton1, BTN_TL } },
		{ SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, { KeyName::kRightShoulderButton1, BTN_TR } },
		{ SDL_CONTROLLER_BUTTON_LEFTSTICK, { KeyName::kLeftJoystickButton, BTN_THUMBL } },
		{ SDL_CONTROLLER_BUTTON_RIGHTSTICK, { KeyName::kRightJoystickButton, BTN_THUMBR } },
	};

	static const char* const kJoystickKeyNames[] =
	{
		KeyName::kButton1, KeyName::kButton2, KeyName::kButton3, KeyName::kButton4,
		KeyName::kButton5, KeyName::kButton6, KeyName::kButton7, KeyName::kButton8,
		KeyName::kButton9, KeyName::kButton10, KeyName::kButton11, KeyName::kButton12,
		KeyName::kButton13, KeyName::kButton14, KeyName::kButton15, KeyName::kButton16
	};

	static const InputAxisType* const kGenericAxisTypes[] =
	{
		&InputAxisType::kGeneric1, &InputAxisType::kGeneric2, &InputAxisType::kGeneric3, &InputAxisType::kGeneric4,
		&InputAxisType::kGeneric5, &InputAxisType::kGeneric6, &InputAxisType::kGeneric7, &InputAxisType::kGeneric8,
		&InputAxisType::kGeneric9, &InputAxisType::kGeneric10, &InputAxisType::kGeneric11, &InputAxisType::kGeneric12,
		&InputAxisType::kGeneric13, &InputAxisType::kGeneric14, &InputAxisType::kGeneric15, &InputAxisType::kGeneric16
	};

	/// Names the axis the way DirectInput names the same HID usage
	static const InputAxisType* GetAxisTypeOf(int evdevCode)
	{
		switch (evdevCode)
		{
		case ABS_X:
		case ABS_WHEEL:
			return &InputAxisType::kX;

		case ABS_Y:
		case ABS_GAS:
			return &InputAxisType::kY;

		case ABS_Z:
			return &InputAxisType::kZ;

		case ABS_RX:
			return &InputAxisType::kRotationX;

		case ABS_RY:
			return &InputAxisType::kRotationY;

		case ABS_RZ:
		case ABS_RUDDER:
		case ABS_BRAKE:
			return &InputAxisType::kRotationZ;

		case ABS_THROTTLE:
			return &InputAxisType::kThrottle;

		default:
			return &InputAxisType::kUnknown;
		}
	}

	/// Returns the kernel's codes of the joystick's axes, which SDL numbers in this order
	static vector<int> GetAxisCodes(SDL_Joystick* joystick)
	{
		const int axisCount = SDL_JoystickNumAxes(joystick);
		vector<int> codes;

#if SDL_VERSION_ATLEAST(2, 24, 0)
		const char* devicePath = SDL_JoystickPath(joystick);
		const int file = devicePath ? open(devicePath, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;

		if (file >= 0)
		{
			unsigned char bits[ABS_MAX / 8 + 1] = {};

			if (ioctl(file, EVIOCGBIT(EV_ABS, sizeof(bits)), bits) >= 0)
			{
				for (int code = ABS_X; code < ABS_MAX; code++)
				{
					const bool isHat = code >= ABS_HAT0X && code <= ABS_HAT3Y;

					if (!isHat && (bits[code / 8] & (1 << (code % 8))))
					{
						codes.push_back(code);
					}
				}
			}

			close(file);
		}
#endif

		if ((int)codes.size() != axisCount)
		{
			// SDL does not tell the codes, and most joysticks have their axes in this order.
			codes = { ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_THROTTLE };
			codes.resize(axisCount, ABS_MISC);
		}

		return codes;
	}

	bool LinuxInputDevice::Axis::operator==(const Axis& other) const
	{
		return source == other.source && type == other.type && minValue == other.minValue && maxValue == other.maxValue && accuracy == other.accuracy;
	}

	bool LinuxInputDevice::Settings::operator==(const Settings& other) const
	{
		return productName == other.productName && displayName == other.displayName && playerNumber == other.playerNumber
			&& canVibrate == other.canVibrate && axes == other.axes;
	}

	LinuxInputDevice::LinuxInputDevice(const InputDeviceDescriptor& descriptor)
		: Super(descriptor)
		, fJoystick(NULL)
		, fController(NULL)
		, fWasReportedConnected(false)
		, fWasReconfigured(false)
	{
	}

	LinuxInputDevice::~LinuxInputDevice()
	{
		Close();
	}

	const char* LinuxInputDevice::GetProductName()
	{
		return fSettings.productName.c_str();
	}

	const char* LinuxInputDevice::GetDisplayName()
	{
		return fSettings.displayName.c_str();
	}

	const char* LinuxInputDevice::GetPermanentStringId()
	{
		return fPermanentId.c_str();
	}

	int LinuxInputDevice::GetPlayerNumber()
	{
		return fSettings.playerNumber;
	}

	InputDeviceConnectionState LinuxInputDevice::GetConnectionState()
	{
		return fJoystick ? InputDeviceConnectionState::kConnected : InputDeviceConnectionState::kDisconnected;
	}

	bool LinuxInputDevice::CanVibrate()
	{
		return fSettings.canVibrate;
	}

	void LinuxInputDevice::Vibrate()
	{
		if (fJoystick && fSettings.canVibrate && SDL_JoystickRumble(fJoystick, 0xFFFF, 0xFFFF, kVibrationMilliseconds) != 0)
		{
			Rtt_LogException("Couldn't vibrate %s: %s\n", GetDisplayName(), SDL_GetError());
		}
	}

	InputDeviceType LinuxInputDevice::GetTypeOf(int joystickIndex)
	{
		switch (SDL_JoystickGetDeviceType(joystickIndex))
		{
		case SDL_JOYSTICK_TYPE_GAMECONTROLLER:
		case SDL_JOYSTICK_TYPE_ARCADE_PAD:
		case SDL_JOYSTICK_TYPE_ARCADE_STICK:
			return InputDeviceType::kGamepad;

		case SDL_JOYSTICK_TYPE_WHEEL:
			return InputDeviceType::kSteeringWheel;

		case SDL_JOYSTICK_TYPE_FLIGHT_STICK:
			return InputDeviceType::kFlightStick;

		case SDL_JOYSTICK_TYPE_DANCE_PAD:
			return InputDeviceType::kDancePad;

		case SDL_JOYSTICK_TYPE_GUITAR:
			return InputDeviceType::kGuitar;

		case SDL_JOYSTICK_TYPE_DRUM_KIT:
			return InputDeviceType::kDrumSet;

		default:
			return SDL_IsGameController(joystickIndex) ? InputDeviceType::kGamepad : InputDeviceType::kJoystick;
		}
	}

	string LinuxInputDevice::GetHardwareIdOf(SDL_Joystick* joystick)
	{
		char guid[33] = {};
		SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(joystick), guid, sizeof(guid));

		string id = string("SDL:") + guid;
		const char* serial = SDL_JoystickGetSerial(joystick);

		if (serial && *serial)
		{
			id += string(":") + serial;
		}

		return id;
	}

	vector<LinuxInputDevice::Axis> LinuxInputDevice::GetControllerAxes(SDL_JoystickType type)
	{
		auto stick = [](SDL_GameControllerAxis source, const InputAxisType& axisType) -> Axis
		{
			return { source, &axisType, SDL_JOYSTICK_AXIS_MIN, SDL_JOYSTICK_AXIS_MAX, 0 };
		};

		auto trigger = [](SDL_GameControllerAxis source, const InputAxisType& axisType, float accuracy) -> Axis
		{
			return { source, &axisType, 0, kTriggerMax, accuracy };
		};

		switch (type)
		{
		case SDL_JOYSTICK_TYPE_WHEEL:
			return {
				stick(SDL_CONTROLLER_AXIS_LEFTX, InputAxisType::kWheel),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, InputAxisType::kGas, 0),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, InputAxisType::kBrake, 0)
			};

		case SDL_JOYSTICK_TYPE_ARCADE_PAD:
		case SDL_JOYSTICK_TYPE_ARCADE_STICK:
			// The triggers are buttons, so nothing between their ends means anything.
			return {
				trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, InputAxisType::kLeftTrigger, kTriggerMax / 2),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, InputAxisType::kRightTrigger, kTriggerMax / 2)
			};

		case SDL_JOYSTICK_TYPE_FLIGHT_STICK:
			return {
				stick(SDL_CONTROLLER_AXIS_LEFTX, InputAxisType::kX),
				stick(SDL_CONTROLLER_AXIS_LEFTY, InputAxisType::kY),
				stick(SDL_CONTROLLER_AXIS_RIGHTX, InputAxisType::kHatX),
				stick(SDL_CONTROLLER_AXIS_RIGHTY, InputAxisType::kHatY),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, InputAxisType::kRudder, 0),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, InputAxisType::kThrottle, 0)
			};

		case SDL_JOYSTICK_TYPE_GUITAR:
			return {
				stick(SDL_CONTROLLER_AXIS_RIGHTY, InputAxisType::kOrientation),
				stick(SDL_CONTROLLER_AXIS_RIGHTX, InputAxisType::kWhammyBar),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, InputAxisType::kLeftTrigger, 0),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, InputAxisType::kRightTrigger, 0)
			};

		case SDL_JOYSTICK_TYPE_DANCE_PAD:
		case SDL_JOYSTICK_TYPE_DRUM_KIT:
			return {};

		default:
			return {
				stick(SDL_CONTROLLER_AXIS_LEFTX, InputAxisType::kLeftX),
				stick(SDL_CONTROLLER_AXIS_LEFTY, InputAxisType::kLeftY),
				stick(SDL_CONTROLLER_AXIS_RIGHTX, InputAxisType::kRightX),
				stick(SDL_CONTROLLER_AXIS_RIGHTY, InputAxisType::kRightY),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, InputAxisType::kLeftTrigger, 0),
				trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, InputAxisType::kRightTrigger, 0)
			};
		}
	}

	vector<LinuxInputDevice::Axis> LinuxInputDevice::GetJoystickAxes(SDL_Joystick* joystick)
	{
		// Half of DirectInput's smallest step
		const float accuracy = 0.5f;

		vector<Axis> axes;
		size_t genericCount = 0;

		for (int code : GetAxisCodes(joystick))
		{
			const InputAxisType* type = GetAxisTypeOf(code);

			if (type == &InputAxisType::kUnknown && genericCount < SDL_arraysize(kGenericAxisTypes))
			{
				type = kGenericAxisTypes[genericCount++];
			}

			axes.push_back({ (int)axes.size(), type, SDL_JOYSTICK_AXIS_MIN, SDL_JOYSTICK_AXIS_MAX, accuracy });
		}

		for (int hat = 0; hat < SDL_JoystickNumHats(joystick); hat++)
		{
			axes.push_back({ -1, &InputAxisType::kHatX, -kHatMax, kHatMax, 0 });
			axes.push_back({ -1, &InputAxisType::kHatY, -kHatMax, kHatMax, 0 });
		}

		return axes;
	}

	void LinuxInputDevice::Connect(SDL_Joystick* joystick, const string& hardwareId, const string& permanentId)
	{
		Close();

		const bool isNew = fHardwareId.empty();
		fJoystick = joystick;
		fHardwareId = hardwareId;
		fPermanentId = permanentId;

		const SDL_JoystickID instanceId = SDL_JoystickInstanceID(joystick);

		for (int index = 0; index < SDL_NumJoysticks(); index++)
		{
			if (SDL_JoystickGetDeviceInstanceID(index) == instanceId && SDL_IsGameController(index))
			{
				fController = SDL_GameControllerOpen(index);

				if (!fController)
				{
					Rtt_LogException("Couldn't open %s as a game controller: %s\n", SDL_JoystickNameForIndex(index), SDL_GetError());
				}
			}
		}

		const char* name = fController ? SDL_GameControllerName(fController) : SDL_JoystickName(joystick);
		Settings settings;
		settings.productName = name ? name : "";
		settings.displayName = settings.productName;
		settings.playerNumber = SDL_JoystickGetPlayerIndex(joystick) + 1;
		settings.canVibrate = SDL_JoystickHasRumble(joystick);
		settings.axes = fController ? GetControllerAxes(SDL_JoystickGetType(joystick)) : GetJoystickAxes(joystick);

		if (settings.playerNumber > 0)
		{
			settings.displayName += " (Player " + to_string(settings.playerNumber) + ")";
		}

		ApplySettings(settings);

		// The settings of a new device are not a change.
		fWasReconfigured = fWasReconfigured && !isNew;

		// SDL reads the present positions only here.
		SDL_JoystickUpdate();

		if (!fController)
		{
			// Like DirectInput, a joystick sends an axis for the first time when it moves.
			for (size_t index = 0; index < settings.axes.size(); index++)
			{
				const int source = settings.axes[index].source;
				fAxisValues[index] = source >= 0 ? SDL_JoystickGetAxis(joystick, source) : 0;
			}
		}
	}

	void LinuxInputDevice::Disconnect()
	{
		Close();

		Settings settings = fSettings;
		settings.playerNumber = 0;
		settings.displayName = settings.productName;
		ApplySettings(settings);
	}

	void LinuxInputDevice::Close()
	{
		if (fController)
		{
			SDL_GameControllerClose(fController);
			fController = NULL;
		}

		if (fJoystick)
		{
			SDL_JoystickClose(fJoystick);
			fJoystick = NULL;
		}

		fAxisValues.clear();
		fKeyStates.clear();
	}

	void LinuxInputDevice::ApplySettings(const Settings& settings)
	{
		if (settings == fSettings)
		{
			return;
		}

		fWasReconfigured = true;

		if (!(settings.axes == fSettings.axes))
		{
			RemoveAllAxes();

			for (const Axis& axis : settings.axes)
			{
				PlatformInputAxis* coronaAxis = AddAxis();
				coronaAxis->SetType(*axis.type);
				coronaAxis->SetIsAbsolute(true);
				coronaAxis->SetMinValue(Rtt_IntToReal(axis.minValue));
				coronaAxis->SetMaxValue(Rtt_IntToReal(axis.maxValue));
				coronaAxis->SetAccuracy(Rtt_FloatToReal(axis.accuracy));
			}
		}

		fSettings = settings;
	}

	bool LinuxInputDevice::IsBoundTo(SDL_JoystickID instanceId) const
	{
		return fJoystick && SDL_JoystickInstanceID(fJoystick) == instanceId;
	}

	void LinuxInputDevice::ReportStatus(Runtime& runtime)
	{
		const bool isConnected = fJoystick != NULL;
		const bool hasConnectionStateChanged = isConnected != fWasReportedConnected;

		if (!hasConnectionStateChanged && !fWasReconfigured)
		{
			return;
		}

		InputDeviceStatusEvent event(this, hasConnectionStateChanged, fWasReconfigured);
		fWasReportedConnected = isConnected;
		fWasReconfigured = false;
		runtime.DispatchEvent(event);
	}

	void LinuxInputDevice::ReportInput(Runtime& runtime)
	{
		if (fController)
		{
			for (const auto& key : kControllerKeys)
			{
				OnButton(key.first, SDL_GameControllerGetButton(fController, (SDL_GameControllerButton)key.first), runtime);
			}

			for (const Axis& axis : fSettings.axes)
			{
				OnAxis(axis.source, SDL_GameControllerGetAxis(fController, (SDL_GameControllerAxis)axis.source), runtime);
			}
		}
		else if (fJoystick)
		{
			for (int button = 0; button < SDL_JoystickNumButtons(fJoystick); button++)
			{
				OnButton(button, SDL_JoystickGetButton(fJoystick, button), runtime);
			}

			for (int axis = 0; axis < SDL_JoystickNumAxes(fJoystick); axis++)
			{
				OnAxis(axis, SDL_JoystickGetAxis(fJoystick, axis), runtime);
			}

			for (int hat = 0; hat < SDL_JoystickNumHats(fJoystick); hat++)
			{
				OnHat(hat, SDL_JoystickGetHat(fJoystick, hat), runtime);
			}
		}
	}

	void LinuxInputDevice::OnEvent(const SDL_Event& event, Runtime& runtime)
	{
		// SDL releases everything on a lost device before it says that the device is gone, and Windows does not.
		if (!SDL_JoystickGetAttached(fJoystick))
		{
			return;
		}

		// SDL sends the events of a joystick for a game controller too.
		if (fController)
		{
			switch (event.type)
			{
			case SDL_CONTROLLERAXISMOTION:
				OnAxis(event.caxis.axis, event.caxis.value, runtime);
				break;

			case SDL_CONTROLLERBUTTONDOWN:
			case SDL_CONTROLLERBUTTONUP:
				OnButton(event.cbutton.button, event.cbutton.state == SDL_PRESSED, runtime);
				break;
			}
		}
		else
		{
			switch (event.type)
			{
			case SDL_JOYAXISMOTION:
				OnAxis(event.jaxis.axis, event.jaxis.value, runtime);
				break;

			case SDL_JOYHATMOTION:
				OnHat(event.jhat.hat, event.jhat.value, runtime);
				break;

			case SDL_JOYBUTTONDOWN:
			case SDL_JOYBUTTONUP:
				OnButton(event.jbutton.button, event.jbutton.state == SDL_PRESSED, runtime);
				break;
			}
		}
	}

	void LinuxInputDevice::OnAxis(int source, int value, Runtime& runtime)
	{
		const bool isTrigger = fController && (source == SDL_CONTROLLER_AXIS_TRIGGERLEFT || source == SDL_CONTROLLER_AXIS_TRIGGERRIGHT);

		if (isTrigger)
		{
			value = (int)lround((double)value * kTriggerMax / SDL_JOYSTICK_AXIS_MAX);
		}

		for (size_t index = 0; index < fSettings.axes.size(); index++)
		{
			if (fSettings.axes[index].source == source)
			{
				SendAxis(index, value, runtime);
				break;
			}
		}
	}

	void LinuxInputDevice::OnHat(int hat, Uint8 position, Runtime& runtime)
	{
		int x = ((position & SDL_HAT_RIGHT) ? 1 : 0) - ((position & SDL_HAT_LEFT) ? 1 : 0);
		int y = ((position & SDL_HAT_DOWN) ? 1 : 0) - ((position & SDL_HAT_UP) ? 1 : 0);

		if (hat == 0)
		{
			const pair<KeyInfo, bool> keys[] =
			{
				{ { KeyName::kUp, BTN_DPAD_UP }, y < 0 },
				{ { KeyName::kDown, BTN_DPAD_DOWN }, y > 0 },
				{ { KeyName::kLeft, BTN_DPAD_LEFT }, x < 0 },
				{ { KeyName::kRight, BTN_DPAD_RIGHT }, x > 0 }
			};

			for (bool isDown : { false, true })
			{
				for (const auto& key : keys)
				{
					if (key.second == isDown)
					{
						SendKey(key.first.name, key.first.nativeCode, isDown, runtime);
					}
				}
			}
		}

		// The two axes give a direction of the same length in the corners too.
		const double length = (x != 0 && y != 0) ? kHatMax * M_SQRT1_2 : kHatMax;
		const size_t firstIndex = SDL_JoystickNumAxes(fJoystick) + hat * 2;

		SendAxis(firstIndex, (int)lround(x * length), runtime);
		SendAxis(firstIndex + 1, (int)lround(y * length), runtime);
	}

	void LinuxInputDevice::OnButton(int button, bool isDown, Runtime& runtime)
	{
		if (fController)
		{
			auto key = kControllerKeys.find(button);

			if (key != kControllerKeys.end())
			{
				SendKey(key->second.name, key->second.nativeCode, isDown, runtime);
			}
		}
		else if (button >= 0 && button < (int)SDL_arraysize(kJoystickKeyNames))
		{
			SendKey(kJoystickKeyNames[button], BTN_JOYSTICK + button, isDown, runtime);
		}
	}

	void LinuxInputDevice::SendAxis(size_t index, int value, Runtime& runtime)
	{
		PlatformInputAxis* axis = GetAxes().GetByIndex((S32)index);

		if (!axis)
		{
			return;
		}

		value = min(max(value, fSettings.axes[index].minValue), fSettings.axes[index].maxValue);
		auto last = fAxisValues.find(index);

		if (last != fAxisValues.end() && last->second == value)
		{
			return;
		}

		fAxisValues[index] = value;
		runtime.DispatchEvent(AxisEvent(this, axis, Rtt_IntToReal(value)));
	}

	void LinuxInputDevice::SendKey(const char* keyName, int nativeCode, bool isDown, Runtime& runtime)
	{
		if (fKeyStates[nativeCode] == isDown)
		{
			return;
		}

		fKeyStates[nativeCode] = isDown;
		const ModifierKeys modifiers(SDL_GetModState());
		runtime.DispatchEvent(KeyEvent(this, isDown ? KeyEvent::kDown : KeyEvent::kUp, keyName, nativeCode,
			modifiers.isShiftDown, modifiers.isAltDown, modifiers.isCtrlDown, modifiers.isCommandDown));
	}
} // namespace Rtt
