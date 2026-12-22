//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxAndroidDevice.h"
#include "Rtt_LinuxBuildThread.h"
#include "Rtt_LinuxUtils.h"
#include "ListKeyStore.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

using namespace std;

namespace Rtt
{
	static const char kActivity[] = "com.ansca.corona.CoronaActivity";

	static string Quote(string argument)
	{
		ReplaceString(argument, "'", "'\\''");
		return "'" + argument + "'";
	}

	// The packages that Gradle downloads for the Android template, as folders of the SDK
	static const char* const kSdkPackages[] = { "platforms/android-36", "build-tools/35.0.0", "platform-tools" };

	// The places where setup.sh of the Android template looks for the SDK, in its order
	static vector<string> GetSdkFolders()
	{
		vector<string> folders;

		for (const char* variable : { "ANDROID_HOME", "ANDROID_SDK_ROOT" })
		{
			const char* sdk = getenv(variable);

			if (sdk != NULL && *sdk != 0)
			{
				folders.push_back(sdk);
			}
		}

		const string home = GetHomePath();
		folders.push_back(home + "/Android/Sdk");
		folders.push_back(home + "/.Solar2D/Android Build/sdk");
		return folders;
	}

	static string FindAdb()
	{
		vector<string> candidates;
		const char* searchPath = getenv("PATH");
		stringstream folders(searchPath ? searchPath : "");

		for (string folder; getline(folders, folder, ':');)
		{
			candidates.push_back(folder + "/adb");
		}

		for (const string& sdk : GetSdkFolders())
		{
			candidates.push_back(sdk + "/platform-tools/adb");
		}

		for (const string& candidate : candidates)
		{
			if (access(candidate.c_str(), X_OK) == 0)
			{
				return candidate;
			}
		}

		return "";
	}

	// Runs adb and collects what it prints.
	class Adb
	{
	public:
		Adb(const string& path)
			: fPath(path)
			, fOutputPath("/tmp/Solar2D-XXXXXX")
		{
			const int file = mkstemp(&fOutputPath[0]);

			if (file >= 0)
			{
				close(file);
			}
			else
			{
				fOutputPath.clear();
			}
		}

		~Adb()
		{
			if (!fOutputPath.empty())
			{
				unlink(fOutputPath.c_str());
			}
		}

		Adb(const Adb&) = delete;
		Adb& operator=(const Adb&) = delete;

		void SetDevice(const string& serial) { fSerial = serial; }

		bool Run(const vector<string>& arguments, string& output) const
		{
			if (fOutputPath.empty())
			{
				output = "Failed to create a temporary file.";
				return false;
			}

			string command = Quote(fPath);

			if (!fSerial.empty())
			{
				command += " -s " + Quote(fSerial);
			}

			for (const string& argument : arguments)
			{
				command += " " + Quote(argument);
			}

			command += " </dev/null >" + Quote(fOutputPath) + " 2>&1";
			const bool isSuccess = LinuxBuildThread::RunCommand(command.c_str()) == 0;

			ifstream file(fOutputPath);
			stringstream content;
			content << file.rdbuf();
			output = content.str();
			trim(output);
			return isSuccess;
		}

	private:
		string fPath;
		string fSerial;
		string fOutputPath;
	};

	// The last ready device of the list is the one that was connected last.
	static string FindDevice(const Adb& adb, string& problem)
	{
		string list;

		if (!adb.Run({ "devices" }, list))
		{
			problem = "adb cannot list the connected devices.\n\n" + list;
			return "";
		}

		// the device that adb itself would take
		const char* wantedSerial = getenv("ANDROID_SERIAL");
		const string wanted = wantedSerial ? wantedSerial : "";

		string result;
		stringstream lines(list);

		for (string line; getline(lines, line);)
		{
			const size_t tab = line.find('\t');

			if (tab == string::npos)
			{
				continue;
			}

			const string serial = line.substr(0, tab);
			const string state = line.substr(tab + 1);

			if (!wanted.empty() && serial != wanted)
			{
				continue;
			}

			if (state == "device")
			{
				result = serial;
			}
			else
			{
				problem = "The Android device " + serial + " is not ready: " + state;

				if (state == "unauthorized")
				{
					problem += "\n\nUnlock the device, and allow USB debugging in the message that it shows.";
				}
			}
		}

		if (result.empty() && problem.empty())
		{
			problem = wanted.empty() ? "No Android device was found. Connect a device that has USB debugging on, or start an emulator."
				: "The Android device " + wanted + " was not found, which ANDROID_SERIAL is set to.";
		}

		return result;
	}

	bool LinuxAndroidDevice::IsSdkIncomplete()
	{
		const vector<string> folders = GetSdkFolders();
		const auto exists = [](const string& folder) { return access(folder.c_str(), F_OK) == 0; };

		// a variable that names a missing folder ends the build before a download
		const bool hasVariable = folders.size() > 2;
		const string sdk = hasVariable || exists(folders[0]) ? folders[0] : folders.back();

		if (exists(sdk) ? access(sdk.c_str(), W_OK) != 0 : hasVariable)
		{
			return false;
		}

		return any_of(begin(kSdkPackages), end(kSdkPackages), [&](const char* package) { return !exists(sdk + "/" + package); });
	}

	bool LinuxAndroidDevice::RunApp(const string& apkPath, const string& package, string& message)
	{
		const string adbPath = FindAdb();

		if (adbPath.empty())
		{
			message = "The program adb was not found, which copies apps to a device. Install it (the package is adb on Debian and Ubuntu), or set ANDROID_HOME to an Android SDK with platform-tools.";
			return false;
		}

		Adb adb(adbPath);
		const string serial = FindDevice(adb, message);

		if (serial.empty())
		{
			return false;
		}

		adb.SetDevice(serial);
		string output;
		string model;

		if (!adb.Run({ "shell", "getprop", "ro.product.model" }, model) || model.empty())
		{
			model = serial;
		}

		Rtt_Log("Installing %s on %s\n", apkPath.c_str(), model.c_str());

		if (!adb.Run({ "install", "-r", apkPath }, output))
		{
			message = "The app could not be installed on " + model + ".\n\n" + output;
			return false;
		}

		adb.Run({ "shell", "input", "keyevent", "KEYCODE_WAKEUP" }, output);

		// "am" reports some errors only in its text
		if (!adb.Run({ "shell", "am", "start", "-n", package + "/" + kActivity }, output) || output.find("Error") != string::npos)
		{
			message = "The app is installed on " + model + ", but it could not be started.\n\n" + output;
			return false;
		}

		message = "Your application was installed on " + model + " and started.";
		return true;
	}
}
