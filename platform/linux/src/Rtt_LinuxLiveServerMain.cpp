//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxLiveServerWindow.h"
#include <filesystem>

int main(int argc, char* argv[])
{
	std::error_code error;
	const Rtt::LinuxSingleInstance::Launch launch = { std::filesystem::current_path(error).string(), std::vector<std::string>(argv + 1, argv + argc) };
	Rtt::LinuxSingleInstance instance;

	// Its settings file is what two instances would fight over.
	if (!instance.Start(Rtt::LinuxLiveServer::GetSettingsPath(), launch))
	{
		return 0;
	}

	Rtt::LiveServerWindow window;

	if (!window.Open())
	{
		return 1;
	}

	window.HandleLaunch(launch);
	window.Run(instance);

	return 0;
}
