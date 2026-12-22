//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxBuildThread.h"
#include "Rtt_Lua.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

extern char** environ;

namespace Rtt
{
	static const auto kMinPollInterval = std::chrono::milliseconds(1);
	static const auto kMaxPollInterval = std::chrono::milliseconds(20);

	// How long a process may take to end by itself before it is killed.
	static const auto kTimeToEnd = std::chrono::milliseconds(1500);
	static const auto kTimeToDie = std::chrono::milliseconds(3000);

	static thread_local const std::atomic<bool>* sStopRequest = NULL;

	struct Process
	{
		pid_t id;
		pid_t parent;
		char state;

		// tells a process from a later one with the same id
		unsigned long long startTime;
	};

	static std::vector<Process> ReadProcesses()
	{
		std::vector<Process> processes;
		std::error_code error;

		for (const auto& entry : std::filesystem::directory_iterator("/proc", error))
		{
			const pid_t id = atoi(entry.path().filename().c_str());

			if (id <= 0)
			{
				continue;
			}

			std::ifstream file(entry.path() / "stat");
			std::string line;
			std::getline(file, line);

			// the name in front can contain spaces and parentheses
			const size_t nameEnd = line.rfind(')');
			Process process = { id, 0, 0, 0 };

			if (nameEnd != std::string::npos && sscanf(line.c_str() + nameEnd + 1, " %c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %*u %*u %*d %*d %*d %*d %*d %*d %llu", &process.state, &process.parent, &process.startTime) == 3)
			{
				processes.push_back(process);
			}
		}

		return processes;
	}

	static bool IsSameProcess(const Process& first, const Process& second)
	{
		return first.id == second.id && first.startTime == second.startTime;
	}

	// Adds the children that the processes of the tree have started since the last call, and returns the processes that still run.
	static std::vector<Process> UpdateTree(std::vector<Process>& tree, pid_t root)
	{
		const std::vector<Process> processes = ReadProcesses();
		std::vector<Process> running;
		bool hasNewProcess = true;

		while (hasNewProcess)
		{
			hasNewProcess = false;

			for (const Process& process : processes)
			{
				const bool isKnown = std::any_of(tree.begin(), tree.end(), [&](const Process& known) { return IsSameProcess(known, process); });
				const bool isInTree = process.id == root || std::any_of(tree.begin(), tree.end(), [&](const Process& known) { return known.id == process.parent; });

				if (!isKnown && isInTree)
				{
					tree.push_back(process);
					hasNewProcess = true;
				}
			}
		}

		for (const Process& process : processes)
		{
			if (process.state != 'Z' && std::any_of(tree.begin(), tree.end(), [&](const Process& known) { return IsSameProcess(known, process); }))
			{
				running.push_back(process);
			}
		}

		return running;
	}

	LinuxBuildThread::LinuxBuildThread()
		: fIsStopRequested(false)
		, fIsRunning(false)
	{
	}

	LinuxBuildThread::~LinuxBuildThread()
	{
		RequestStop();

		if (fThread.joinable())
		{
			fThread.join();
		}
	}

	void LinuxBuildThread::Start(const std::function<void()>& build)
	{
		Rtt_ASSERT(!fIsRunning);

		if (fThread.joinable())
		{
			fThread.join();
		}

		fIsStopRequested = false;
		fIsRunning = true;
		fThread = std::thread([this, build]()
		{
			sStopRequest = &fIsStopRequested;
			build();
			sStopRequest = NULL;
			fIsRunning = false;
		});
	}

	bool LinuxBuildThread::IsStopRequested()
	{
		return sStopRequest && *sStopRequest;
	}

	void LinuxBuildThread::EndProcessTree(pid_t root)
	{
		// A process whose parent has ended belongs to another one, so the ones found at first are remembered.
		std::vector<Process> tree;
		std::vector<Process> signalled;
		const auto startTime = std::chrono::steady_clock::now();

		for (;;)
		{
			const std::vector<Process> running = UpdateTree(tree, root);
			const auto elapsedTime = std::chrono::steady_clock::now() - startTime;

			if (running.empty())
			{
				return;
			}

			if (elapsedTime > kTimeToDie)
			{
				Rtt_LogException("WARNING: The process %d of the stopped build is still running.\n", (int)running[0].id);
				return;
			}

			for (const Process& process : running)
			{
				const bool isSignalled = std::any_of(signalled.begin(), signalled.end(), [&](const Process& other) { return IsSameProcess(other, process); });

				if (elapsedTime > kTimeToEnd)
				{
					kill(process.id, SIGKILL);
				}
				else if (!isSignalled)
				{
					kill(process.id, SIGTERM);
					signalled.push_back(process);
				}
			}

			std::this_thread::sleep_for(kMaxPollInterval);
		}
	}

	static int RunShellCommand(const char* command, bool isOutputShown)
	{
		if (LinuxBuildThread::IsStopRequested())
		{
			return -1;
		}

		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init(&actions);

		if (!isOutputShown)
		{
			posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
		}

		char* const arguments[] = { const_cast<char*>("sh"), const_cast<char*>("-c"), const_cast<char*>(command), NULL };
		pid_t processId = 0;
		const int error = posix_spawn(&processId, "/bin/sh", &actions, NULL, arguments, environ);
		posix_spawn_file_actions_destroy(&actions);

		if (error != 0)
		{
			Rtt_LogException("ERROR: Failed to run a command of the build. %s\n", strerror(error));
			return -1;
		}

		auto interval = kMinPollInterval;

		for (;;)
		{
			int status = 0;
			const pid_t result = waitpid(processId, &status, WNOHANG);

			if (result == processId)
			{
				return status;
			}

			if (result < 0 && errno != EINTR)
			{
				return -1;
			}

			if (LinuxBuildThread::IsStopRequested())
			{
				LinuxBuildThread::EndProcessTree(processId);
				waitpid(processId, &status, 0);
				return status != 0 ? status : -1;
			}

			std::this_thread::sleep_for(interval);
			interval = std::min(interval * 2, kMaxPollInterval);
		}
	}

	int LinuxBuildThread::RunCommand(const char* command)
	{
		return sStopRequest ? RunShellCommand(command, true) : system(command);
	}

	static int Execute(lua_State* L)
	{
		const bool isOutputShown = lua_toboolean(L, lua_upvalueindex(1));
		lua_pushinteger(L, RunShellCommand(luaL_checkstring(L, 1), isOutputShown));
		return 1;
	}

	void LinuxBuildThread::RegisterCommands(lua_State* L)
	{
		if (!sStopRequest)
		{
			return;
		}

		lua_getglobal(L, "os");

		// execute2() is the one that drops what the command prints
		lua_pushboolean(L, true);
		lua_pushcclosure(L, Execute, 1);
		lua_setfield(L, -2, "execute");

		lua_pushboolean(L, false);
		lua_pushcclosure(L, Execute, 1);
		lua_setfield(L, -2, "execute2");

		lua_pop(L, 1);
	}
}
