//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <stdint.h>
#include <string>
#include <vector>

namespace Rtt
{
	/// Lets a second launch of an app hand its arguments to the instance that is already running
	class LinuxSingleInstance
	{
	public:
		struct Launch
		{
			std::string workingDirectory;
			std::vector<std::string> arguments;
		};

		LinuxSingleInstance() : fSocket(-1), fLastListenTime(0) {}
		~LinuxSingleInstance();

		/// Becomes the instance that answers for the given name.
		/// Returns false when another process of this user is that instance and has received the launch.
		bool Start(const std::string& name, const Launch& launch);

		/// Becomes the instance that answers for the given name. A running one receives a launch without arguments first,
		/// upon which it has to end. Returns false when it still runs after a few seconds.
		bool Replace(const std::string& name);

		/// Fetches the next launch another process has handed over. Returns false when there is none.
		bool Receive(Launch& launch);

	private:
		/// Takes the name if no other process has it. Returns false and sets errno otherwise.
		bool Listen();

		std::string fName;
		int fSocket;
		uint32_t fLastListenTime;
	};
}; // namespace Rtt
