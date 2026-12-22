//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxConsoleApp.h"
#include "Rtt_LinuxUtils.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace Rtt
{
	static const int kWaitMilliseconds = 50;

	// Without the trap an app that prints would end when the console is closed.
	static const char kStartScript[] = "trap '' PIPE; cd \"${0%/*}\" && exec \"$0\" \"$@\"";

	static std::string GetExitMessage(int status)
	{
		if (WIFSIGNALED(status))
		{
			const int number = WTERMSIG(status);
			return "Application closed by signal " + std::to_string(number) + " (" + strsignal(number) + ").";
		}

		return "Application closed with exit code: " + std::to_string(WEXITSTATUS(status));
	}

	ConsoleApp::ConsoleApp(OutputHandler onOutput, ExitHandler onExit)
		: fOnOutput(onOutput)
		, fOnExit(onExit)
		, fProcessId(0)
		, fIsStopRequested(false)
		, fIsRunning(false)
		, fIsQuitting(false)
		, fOutput(-1)
	{
	}

	ConsoleApp::~ConsoleApp()
	{
		EndThread();
	}

	void ConsoleApp::EndThread()
	{
		if (fThread.joinable())
		{
			fIsQuitting = true;
			fThread.join();
			fIsQuitting = false;
		}

		if (fOutput >= 0)
		{
			close(fOutput);
			fOutput = -1;
		}
	}

	std::string ConsoleApp::Start(const std::string& path, const std::vector<std::string>& arguments)
	{
		if (fIsRunning)
		{
			return "Another one is running.";
		}

		EndThread();

		struct stat file = {};

		if (stat(path.c_str(), &file) != 0)
		{
			return strerror(errno);
		}

		if (!S_ISREG(file.st_mode))
		{
			return "It is not a file.";
		}

		if (access(path.c_str(), X_OK) != 0)
		{
			return strerror(errno);
		}

		int pipeEnds[2] = { -1, -1 };

		if (pipe2(pipeEnds, O_CLOEXEC) != 0)
		{
			return strerror(errno);
		}

		fcntl(pipeEnds[0], F_SETFL, O_NONBLOCK);

		std::vector<char*> pointers = { const_cast<char*>("sh"), const_cast<char*>("-c"), const_cast<char*>(kStartScript), const_cast<char*>(path.c_str()) };

		for (const std::string& argument : arguments)
		{
			pointers.push_back(const_cast<char*>(argument.c_str()));
		}

		pointers.push_back(NULL);

		posix_spawn_file_actions_t actions;
		posix_spawnattr_t attributes;
		posix_spawn_file_actions_init(&actions);
		posix_spawnattr_init(&attributes);

		posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
		posix_spawn_file_actions_adddup2(&actions, pipeEnds[1], STDOUT_FILENO);
		posix_spawn_file_actions_adddup2(&actions, pipeEnds[1], STDERR_FILENO);
		CloseInheritedFiles(&actions);

		// The programs that the app starts get its signals too, and Ctrl+C in the console's terminal reaches none of them.
		posix_spawnattr_setpgroup(&attributes, 0);
		posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);

		pid_t processId = 0;
		const int error = posix_spawn(&processId, "/bin/sh", &actions, &attributes, pointers.data(), environ);

		posix_spawnattr_destroy(&attributes);
		posix_spawn_file_actions_destroy(&actions);
		close(pipeEnds[1]);

		if (error != 0)
		{
			close(pipeEnds[0]);
			return strerror(error);
		}

		fOutput = pipeEnds[0];
		fProcessId = processId;
		fIsStopRequested = false;
		fIsRunning = true;
		fThread = std::thread(&ConsoleApp::Watch, this);

		return "";
	}

	void ConsoleApp::Stop()
	{
		std::lock_guard<std::mutex> lock(fProcessMutex);

		if (fProcessId > 0)
		{
			kill(-fProcessId, fIsStopRequested ? SIGKILL : SIGTERM);
			fIsStopRequested = true;
		}
	}

	// Reads what there is, and closes the pipe when nothing can come any more.
	void ConsoleApp::ReadOutput()
	{
		// More than a pipe holds, yet bounded, because an app can write as fast as this reads.
		static const int kMaxReads = 32;

		char buffer[65536];

		for (int i = 0; i < kMaxReads && fOutput >= 0; i++)
		{
			const ssize_t size = read(fOutput, buffer, sizeof(buffer));

			if (size > 0)
			{
				fOnOutput(buffer, size);
			}
			else if (size < 0 && errno == EINTR)
			{
				continue;
			}
			else if (size < 0 && errno == EAGAIN)
			{
				return;
			}
			else
			{
				close(fOutput);
				fOutput = -1;
			}
		}
	}

	// Thread function.
	void ConsoleApp::Watch()
	{
		// Programs that the app started can go on writing after it has ended, and block when nobody reads.
		while (!fIsQuitting && (fProcessId > 0 || fOutput >= 0))
		{
			pollfd waiter = { fOutput, POLLIN, 0 };
			poll(&waiter, 1, kWaitMilliseconds);

			int status = 0;
			bool hasExited = false;

			if (fProcessId > 0)
			{
				std::lock_guard<std::mutex> lock(fProcessMutex);

				if (waitpid(fProcessId, &status, WNOHANG) == fProcessId)
				{
					fProcessId = 0;
					hasExited = true;
				}
			}

			// What the app wrote last is in the pipe by now.
			ReadOutput();

			if (hasExited)
			{
				fIsRunning = false;
				fOnExit(GetExitMessage(status));
			}
		}
	}
}
