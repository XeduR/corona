//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include <stdlib.h>
#include <math.h>
#include <sstream>
#include <fstream>
#include "Rtt_LuaContext.h"
#include "Rtt_LuaFile.h"
#include "Rtt_MPlatform.h"
#include "Rtt_PlatformAppPackager.h"
#include "Rtt_PlatformPlayer.h"
#include "Rtt_PlatformSimulator.h"
#include "Rtt_RenderingStream.h"
#include "Rtt_Runtime.h"
#include "Rtt_SimulatorAnalytics.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_LinuxSimulatorServices.h"
#include "Rtt_LinuxSimulatorView.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_SimulatorRecents.h"
#include "Rtt_WebAppPackager.h"
#include "Rtt_LinuxAppPackager.h"
#include "Rtt_AndroidAppPackager.h"
#include "Core/Rtt_FileSystem.h"

using namespace std;

namespace Rtt
{
	LinuxPlatformServices::LinuxPlatformServices(MPlatform* platform)
		: fPlatform(platform)
	{
	}

	// Returns a preference of the Simulator, which Solar2DBuilder uses too, or an empty string.
	static string ReadSavedPreference(const string& key)
	{
		ifstream file(GetConfigPath(HOMESCREEN_ID));

		for (string line; getline(file, line);)
		{
			if (line.compare(0, key.size() + 1, key + "=") == 0)
			{
				return line.substr(key.size() + 1);
			}
		}

		return "";
	}

	void LinuxPlatformServices::GetPreference(const char* key, String* value) const
	{
		const char* variable = getenv(key);
		const string preference = variable ? variable : ReadSavedPreference(key);

		if (!preference.empty())
		{
			value->Set(preference.c_str());
		}
	}

	/// Gets a list of recent projects.
	void LinuxSimulatorView::GetRecentDocs(Rtt::LightPtrArray<Rtt::RecentProjectInfo>* listPointer)
	{
		if (listPointer)
		{
			listPointer->Clear();

			vector<pair<string, string>> recentDocs;
			if (ReadRecentDocs(recentDocs))
			{
				for (int i = 0; i < recentDocs.size(); i++)
				{
					const string& appName = recentDocs[i].first;
					const string& appPath = recentDocs[i].second;

					if (!Rtt_FileExists(appPath.c_str()))
					{
						continue;
					}

					// Create a recent project info object.
					RecentProjectInfo* infoPointer = new RecentProjectInfo();
					if (!infoPointer)
					{
						continue;
					}

					// Copy the project's folder name to the info object.
					String sTitle;
					sTitle.Append(appName.c_str());
					infoPointer->formattedString = sTitle;

					// The welcome screen looks for the icon of the project in this folder.
					String sPath;
					sPath.Append(appPath.substr(0, appPath.rfind('/')).c_str());
					infoPointer->fullURLString = sPath;

					// Add the info object to the given collection.
					listPointer->Append(infoPointer);
				}
			}
		}
	}
} // namespace Rtt
