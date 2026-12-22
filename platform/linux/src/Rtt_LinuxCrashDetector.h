//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#pragma once

#include <string>
#include <utility>
#include <vector>

namespace Rtt
{
	/// Finds out whether an earlier run of this program ended without closing it.
	///
	/// Every run keeps a locked file while it is open. The system frees the lock when a program crashes, but leaves the file.
	struct LinuxCrashDetector
	{
		LinuxCrashDetector();
		~LinuxCrashDetector();

		/// Starts to watch over this run. Returns true if a run with this folder has crashed whose report nobody has seen.
		bool Start(const std::string& folder);

		/// Forgets the crashes that Start() has found. Without this, the next run finds them too.
		void OnReported();

	private:

		/// The files of the runs that crashed, locked so that no other run reports them, and their paths
		std::vector<std::pair<int, std::string>> fCrashes;

		std::string fPath;
		int fFile;
	};
}
