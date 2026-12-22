//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxLiveServer.h"
#include "Rtt_LinuxUtils.h"
#include "CoronaLiveServer/CoronaHTTPServer.h"
#include "CoronaLiveServer/CoronaLiveServerCore.h"
#include <SDL.h>
#include <string.h>
#include <filesystem>
#include <fstream>

using namespace std;

namespace Rtt
{
	static const char kServiceType[] = "_corona_live._tcp";
	static const char kProjectKey[] = "project=";
	static const char kNetworkError[] = "Unable to listen network socket. Please, check your firewall and network settings.";

	// Milliseconds between two attempts to serve a project that could not be served
	static const Uint32 kRetryInterval = 2000;

	static string GetErrorText(int error)
	{
		switch (error)
		{
		case -1:
			return "Invalid path to the project.";

		case -2:
			return "Project's .CoronaLiveBuild does not contain valid project key.";

		case -3:
			return "Already serving different project with the same key.";

		case -4:
			return kNetworkError;

		case -5:
			return "Unable to listen to network socket. Unknown error had occurred.";

		default:
			return "Unknown error had occurred";
		}
	}

	static string GetFolder(const string& path)
	{
		error_code errorCode;
		string folder = filesystem::absolute(path, errorCode).lexically_normal().string();

		if (folder.size() > 1)
		{
			rtrim(folder, "/");
		}
		return folder;
	}

	LinuxLiveServer::LinuxLiveServer()
		: fRetryTime(0)
	{
		Load();
	}

	LinuxLiveServer::~LinuxLiveServer()
	{
	}

	string LinuxLiveServer::GetSettingsPath()
	{
		return string(GetHomePath()) + "/.Solar2D/liveserver.conf";
	}

	bool LinuxLiveServer::IsConfigured(const string& folder)
	{
		error_code errorCode;
		return filesystem::is_regular_file(folder + "/.CoronaLiveBuild", errorCode);
	}

	void LinuxLiveServer::Load()
	{
		ifstream file(GetSettingsPath());

		for (string line; getline(file, line);)
		{
			if (line.compare(0, strlen(kProjectKey), kProjectKey) == 0)
			{
				Project& project = fProjects.emplace_back();
				project.path = line.substr(strlen(kProjectKey));
				Serve(project);
			}
		}
	}

	string LinuxLiveServer::Save() const
	{
		const string path = GetSettingsPath();
		MakePrivateDirectory(filesystem::path(path).parent_path().string());
		ofstream file(path, ios::trunc);

		for (const Project& project : fProjects)
		{
			// The file has one project per line.
			if (project.path.find('\n') == string::npos)
			{
				file << kProjectKey << project.path << "\n";
			}
		}

		file.close();
		return file.fail() ? "The list of projects could not be saved to " + path : "";
	}

	void LinuxLiveServer::Serve(Project& project)
	{
		if (!fServer)
		{
			fServer.reset(new Rtt_LiveServer);
		}

		const bool isConfigured = IsConfigured(project.path);
		const int port = isConfigured ? fServer->Add(project.path) : 0;

		if (port <= 0)
		{
			fServer->Remove(project.path);
			project.watcher.Stop();
			project.port = 0;
			project.error = isConfigured ? GetErrorText(port) : "Selected project is not configured";
			return;
		}

		if (project.port == 0)
		{
			project.watcher.Start(project.path);
		}

		project.error.clear();
		project.port = port;

		if (!fAnnouncer.IsStarted())
		{
			fAnnouncer.Start(kServiceType, port);
		}
	}

	string LinuxLiveServer::Add(const string& path)
	{
		string folder = GetFolder(path);
		const string mainLua = "/main.lua";

		if (folder.size() > mainLua.size() && folder.compare(folder.size() - mainLua.size(), mainLua.size(), mainLua) == 0)
		{
			folder.resize(folder.size() - mainLua.size());
		}

		auto project = fProjects.begin();
		while (project != fProjects.end() && project->path != folder)
		{
			++project;
		}

		// A project that is added again can have a new key.
		const bool isNew = project == fProjects.end();
		if (isNew)
		{
			project = fProjects.emplace(fProjects.end());
			project->path = folder;
		}

		Serve(*project);

		if (!project->error.empty())
		{
			const string error = project->error + "\n\n" + folder;

			if (isNew)
			{
				fProjects.erase(project);
			}
			return error;
		}

		return isNew ? Save() : "";
	}

	string LinuxLiveServer::Remove(const string& path)
	{
		if (fServer)
		{
			fServer->Remove(path);
		}

		fProjects.remove_if([&path](const Project& project) { return project.path == path; });
		return Save();
	}

	bool LinuxLiveServer::Update()
	{
		bool hasChanged = fAnnouncer.Update();
		const bool isRetrying = SDL_GetTicks() - fRetryTime >= kRetryInterval;

		if (isRetrying)
		{
			fRetryTime = SDL_GetTicks();
		}

		for (Project& project : fProjects)
		{
			if (!project.error.empty())
			{
				if (isRetrying)
				{
					const string oldError = project.error;
					Serve(project);
					hasChanged = hasChanged || project.error != oldError;
				}
			}
			else if (project.watcher.HasChanged())
			{
				project.changeTime = time(NULL);
				fServer->Update(project.path);
				hasChanged = true;
			}
		}

		return hasChanged;
	}

	string LinuxLiveServer::SetHTML5Folder(const string& path)
	{
		const string folder = GetFolder(path);
		error_code errorCode;

		if (!filesystem::is_directory(folder, errorCode))
		{
			return "The folder does not exist:\n\n" + folder;
		}

		if (!fHTTPServer)
		{
			fHTTPServer.reset(new Rtt_HTTPServer);
		}

		if (fHTTPServer->GetServerAddress().empty())
		{
			fHTTPServer.reset();
			return kNetworkError;
		}

		fHTTPServer->Set(folder);
		fHTML5Folder = folder;
		return "";
	}

	string LinuxLiveServer::GetHTML5Address() const
	{
		return fHTTPServer ? fHTTPServer->GetServerAddress() : "";
	}
}
