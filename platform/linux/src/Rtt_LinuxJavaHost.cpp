//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_JavaHost.h"
#include "Rtt_LinuxUtils.h"

#include <algorithm>
#include <dirent.h>
#include <fstream>
#include <langinfo.h>
#include <limits.h>
#include <locale.h>
#include <mutex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace std;

namespace Rtt
{
	// The Android template is built and tested with this version.
	static const int kPreferredJavaVersion = 17;

	// The newest version the template's Gradle runs on.
	static const int kNewestJavaVersion = 23;

	// Returns 0 when the folder is not a complete JDK, and tells what is wrong with it.
	static int GetJdkVersion(const string& jdkPath, string& problem)
	{
		if (access(jdkPath.c_str(), F_OK) != 0)
		{
			problem = "does not exist";
			return 0;
		}

		for (const char* tool : { "java", "javac", "keytool", "jarsigner" })
		{
			if (access((jdkPath + "/bin/" + tool).c_str(), X_OK) != 0)
			{
				problem = string("is not a JDK, because it has no bin/") + tool;
				return 0;
			}
		}

		static const string kKey = "JAVA_VERSION=\"";
		ifstream file(jdkPath + "/release");

		for (string line; getline(file, line);)
		{
			if (line.compare(0, kKey.length(), kKey) == 0)
			{
				const string version = line.substr(kKey.length());

				// Java 8 calls itself 1.8
				return atoi(version.c_str() + (version.compare(0, 2, "1.") == 0 ? 2 : 0));
			}
		}

		problem = "has no \"release\" file with the version of the JDK";
		return 0;
	}

	static bool IsUsableVersion(int version)
	{
		return version >= kPreferredJavaVersion && version <= kNewestJavaVersion;
	}

	// An empty string when JAVA_HOME is not set, or is set to a usable JDK.
	static string GetJavaHomeProblem()
	{
		const char* javaHome = getenv("JAVA_HOME");

		if (javaHome == NULL || *javaHome == 0)
		{
			return "";
		}

		string problem;
		const int version = GetJdkVersion(javaHome, problem);

		if (IsUsableVersion(version))
		{
			return "";
		}

		if (version != 0)
		{
			problem = "holds Java " + to_string(version) + ", and Android builds need " + to_string(kPreferredJavaVersion) + " to " + to_string(kNewestJavaVersion);
		}

		return string("JAVA_HOME is set to '") + javaHome + "', which " + problem + ".";
	}

	static void AddSubfolders(const string& folder, vector<string>& result)
	{
		DIR* dir = opendir(folder.c_str());

		if (dir == NULL)
		{
			return;
		}

		vector<string> found;

		while (const dirent* entry = readdir(dir))
		{
			if (entry->d_name[0] != '.')
			{
				found.push_back(folder + "/" + entry->d_name);
			}
		}

		closedir(dir);
		sort(found.begin(), found.end());
		result.insert(result.end(), found.begin(), found.end());
	}

	static string FindJdk()
	{
		vector<string> candidates = { string(GetStartupPath(NULL)) + "/jre" };
		const char* javaHome = getenv("JAVA_HOME");

		if (javaHome != NULL && *javaHome != 0)
		{
			candidates.push_back(javaHome);
		}

		// "java" in PATH is usually a chain of links into the JDK's bin folder.
		const char* searchPath = getenv("PATH");
		stringstream folders(searchPath ? searchPath : "");

		for (string folder; getline(folders, folder, ':');)
		{
			char resolved[PATH_MAX];

			if (realpath((folder + "/java").c_str(), resolved) != NULL)
			{
				const string java(resolved);
				static const string kSuffix = "/bin/java";

				if (java.length() > kSuffix.length() && java.compare(java.length() - kSuffix.length(), kSuffix.length(), kSuffix) == 0)
				{
					candidates.push_back(java.substr(0, java.length() - kSuffix.length()));
				}
			}
		}

		const string home = GetHomePath();
		AddSubfolders("/usr/lib/jvm", candidates);
		AddSubfolders(home + "/.jdks", candidates);
		AddSubfolders(home + "/.sdkman/candidates/java", candidates);

		string newer;

		for (const string& candidate : candidates)
		{
			string problem;
			const int version = GetJdkVersion(candidate, problem);

			if (version == kPreferredJavaVersion)
			{
				return candidate;
			}

			if (newer.empty() && IsUsableVersion(version))
			{
				newer = candidate;
			}
		}

		if (!newer.empty())
		{
			Rtt_LogException("WARNING: Java 17 does not seem to be available, using %s. If the build fails, install JDK 17.", newer.c_str());
		}

		return newer;
	}

	const char* JavaHost::GetJdkPath()
	{
		static mutex sMutex;
		static string sJdkPath;
		static string sLoggedWarning;

		// Dialogs and builds ask from different threads, and each keeps what it was given.
		static thread_local string sResult;

		lock_guard<mutex> lock(sMutex);
		string problem;

		// A JDK can be installed or removed while the Simulator runs.
		if (sJdkPath.empty() || GetJdkVersion(sJdkPath, problem) == 0)
		{
			sJdkPath = FindJdk();
			const string javaHomeProblem = GetJavaHomeProblem();

			const string warning = javaHomeProblem.empty() ? "" : javaHomeProblem + (sJdkPath.empty() ? " No other JDK was found." : " Using '" + sJdkPath + "' in its place.");

			if (!warning.empty() && warning != sLoggedWarning)
			{
				Rtt_LogException("WARNING: %s\n", warning.c_str());
			}

			sLoggedWarning = warning;
		}

		sResult = sJdkPath;
		return sResult.c_str();
	}

	const char* JavaHost::GetMissingJdkMessage()
	{
		return "Building for Android requires JDK 17, which was not found. Install it (the package is openjdk-17-jdk on Debian and Ubuntu), or set JAVA_HOME to its folder.";
	}

	const char* JavaHost::GetLocaleOverride()
	{
		const char* result = "";
		locale_t current = newlocale(LC_CTYPE_MASK, "", (locale_t)0);

		if (current == (locale_t)0 || strcmp(nl_langinfo_l(CODESET, current), "UTF-8") != 0)
		{
			result = "LC_ALL=C.UTF-8 ";
		}

		if (current != (locale_t)0)
		{
			freelocale(current);
		}

		return result;
	}
}
