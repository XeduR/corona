//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Core/Rtt_Build.h"
#include "Rtt_LinuxCrashDetector.h"
#include <errno.h>
#include <fcntl.h>
#include <filesystem>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>
#include <vector>

using namespace std;

namespace Rtt
{
	static const char kPrefix[] = "running-";

	// Returns the locked file, or -1 when it cannot be opened or a program that still runs has locked it.
	static int Lock(const string& path, int flags)
	{
		const int file = open(path.c_str(), O_RDWR | O_CLOEXEC | flags, 0600);

		if (file >= 0 && flock(file, LOCK_EX | LOCK_NB) != 0)
		{
			close(file);
			return -1;
		}

		return file;
	}

	LinuxCrashDetector::LinuxCrashDetector()
		: fFile(-1)
	{
	}

	LinuxCrashDetector::~LinuxCrashDetector()
	{
		for (const auto& crash : fCrashes)
		{
			close(crash.first);
		}

		if (fFile >= 0)
		{
			unlink(fPath.c_str());
			close(fFile);
		}
	}

	bool LinuxCrashDetector::Start(const string& folder)
	{
		vector<string> paths;
		error_code error;

		for (const auto& entry : filesystem::directory_iterator(folder, error))
		{
			if (entry.path().filename().string().compare(0, strlen(kPrefix), kPrefix) == 0)
			{
				paths.push_back(entry.path().string());
			}
		}

		for (const string& path : paths)
		{
			const int file = Lock(path, 0);

			if (file >= 0)
			{
				fCrashes.push_back({ file, path });
			}
		}

		fPath = folder + "/" + kPrefix + to_string(getpid());
		fFile = Lock(fPath, O_CREAT);

		if (fFile < 0)
		{
			Rtt_LogException("WARNING: A crash of this run will not be reported, because %s cannot be made: %s\n", fPath.c_str(), strerror(errno));
		}

		return !fCrashes.empty();
	}

	void LinuxCrashDetector::OnReported()
	{
		for (const auto& crash : fCrashes)
		{
			unlink(crash.second.c_str());
			close(crash.first);
		}

		fCrashes.clear();
	}
}
