//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxConsole.h"
#include "Rtt_LinuxUtils.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <ext/stdio_sync_filebuf.h>
#include <iostream>
#include <mutex>
#include <string>

extern char** environ;

namespace Rtt
{
	// Output that a console started later still shows.
	static const size_t kMaxHistorySize = 65536;

	// Large enough that a burst of output does not wait for the console.
	static const int kPipeSize = 1024 * 1024;

	static const int kMaxWaitMilliseconds = 100;

	struct Output
	{
		std::mutex mutex;

		// The stdout and stderr this process was started with.
		int targets[2] = { -1, -1 };

		// The output of child processes, while it is copied.
		int childOutputs[2] = { -1, -1 };

		// The read end stays open here as well, so that a write after the console has ended raises no SIGPIPE.
		int readEnd = -1;
		int writeEnd = -1;

		bool isConsoleStuck = false;
		size_t numLostBytes = 0;
		std::string history;
	};

	// Never freed, because output is still written while the process exits.
	static Output* sOutput = NULL;

	static std::atomic<pid_t> sConsolePid(0);
	static pid_t sOwnPid = 0;

	static bool WriteToConsole(Output& output, const char* data, size_t size)
	{
		while (size > 0)
		{
			const ssize_t numWritten = write(output.writeEnd, data, size);

			if (numWritten > 0)
			{
				data += numWritten;
				size -= numWritten;
				continue;
			}

			if (errno == EINTR)
			{
				continue;
			}

			pollfd waiter = { output.writeEnd, POLLOUT, 0 };

			// A console that hangs costs the Simulator this wait once, not for every line.
			if (errno != EAGAIN || output.isConsoleStuck || poll(&waiter, 1, kMaxWaitMilliseconds) <= 0)
			{
				output.isConsoleStuck = true;
				output.numLostBytes += size;
				return false;
			}
		}

		output.isConsoleStuck = false;
		return true;
	}

	static void SendToConsole(Output& output, const char* data, size_t size)
	{
		if (output.writeEnd < 0)
		{
			return;
		}

		if (output.numLostBytes > 0)
		{
			const std::string note = "\nWARNING: The console was busy and misses " + std::to_string(output.numLostBytes) + " bytes of output here.\n";
			pollfd waiter = { output.writeEnd, POLLOUT, 0 };

			// The pipe takes a write of this size whole or not at all.
			if (poll(&waiter, 1, 0) <= 0 || write(output.writeEnd, note.data(), note.length()) < 0)
			{
				output.numLostBytes += size;
				return;
			}

			output.numLostBytes = 0;
			output.isConsoleStuck = false;
		}

		WriteToConsole(output, data, size);
	}

	// Returns how much of the data the original stdout or stderr took.
	static size_t WriteOutput(Output& output, int index, const char* data, size_t size)
	{
		size_t numWritten = 0;

		while (numWritten < size)
		{
			const ssize_t result = write(output.targets[index], data + numWritten, size - numWritten);

			if (result > 0)
			{
				numWritten += result;
			}
			else if (result == 0 || errno != EINTR)
			{
				break;
			}
		}

		output.history.append(data, size);

		if (output.history.length() > kMaxHistorySize * 2)
		{
			const size_t lineEnd = output.history.find('\n', output.history.length() - kMaxHistorySize);
			output.history.erase(0, lineEnd == std::string::npos ? output.history.length() - kMaxHistorySize : lineEnd + 1);
		}

		SendToConsole(output, data, size);

		return numWritten;
	}

	static void CopyChildOutput(Output& output)
	{
		// More than a pipe holds, yet bounded, because a child can write as fast as this reads.
		static const int kMaxReads = 8;

		char buffer[16384];

		for (int i = 0; i < 2; i++)
		{
			for (int j = 0; j < kMaxReads && output.childOutputs[i] >= 0; j++)
			{
				const ssize_t size = read(output.childOutputs[i], buffer, sizeof(buffer));

				if (size <= 0)
				{
					break;
				}

				WriteOutput(output, i, buffer, size);
			}
		}
	}

	static ssize_t WriteStream(void* cookie, const char* data, size_t size)
	{
		const int index = cookie == &sOutput->targets[0] ? 0 : 1;
		std::lock_guard<std::mutex> lock(sOutput->mutex);

		// What a finished child has written comes before what is written about it here.
		CopyChildOutput(*sOutput);

		return WriteOutput(*sOutput, index, data, size);
	}

	static bool ReplaceStreams()
	{
		if (sOutput)
		{
			return true;
		}

		fflush(stdout);
		fflush(stderr);

		Output* output = new Output;
		FILE* streams[2] = {};
		cookie_io_functions_t functions = {};
		functions.write = WriteStream;

		for (int i = 0; i < 2; i++)
		{
			output->targets[i] = fcntl(i + 1, F_DUPFD_CLOEXEC, 3);
			streams[i] = fopencookie(&output->targets[i], "w", functions);

			if (!streams[i])
			{
				Rtt_LogException("WARNING: The output cannot be copied to the console. %s\n", strerror(errno));
				return false;
			}

			setvbuf(streams[i], NULL, _IONBF, 0);
		}

		sOutput = output;
		stdout = streams[0];
		stderr = streams[1];

		// These hold on to the stream they were made for.
		std::cout.rdbuf(new __gnu_cxx::stdio_sync_filebuf<char>(stdout));
		std::cerr.rdbuf(new __gnu_cxx::stdio_sync_filebuf<char>(stderr));
		std::clog.rdbuf(new __gnu_cxx::stdio_sync_filebuf<char>(stderr));

		return true;
	}

	// Starts a console that shows its input, or one that runs an app.
	static int Launch(const std::string& consolePath, int stdinFile, const std::string& appPath, pid_t* pid)
	{
		posix_spawn_file_actions_t actions;
		posix_spawnattr_t attributes;
		posix_spawn_file_actions_init(&actions);
		posix_spawnattr_init(&attributes);

		posix_spawn_file_actions_adddup2(&actions, stdinFile, STDIN_FILENO);

		// The console outlives a crash, and the project's sockets would stay open with it.
		CloseInheritedFiles(&actions);

		// Held back until the console can handle it.
		sigset_t mask;
		sigemptyset(&mask);
		sigaddset(&mask, SIGUSR1);
		posix_spawnattr_setsigmask(&attributes, &mask);
		posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK);

		char* const arguments[] = { const_cast<char*>(consolePath.c_str()), appPath.empty() ? NULL : const_cast<char*>(appPath.c_str()), NULL };
		const int error = posix_spawn(pid, consolePath.c_str(), &actions, &attributes, arguments, environ);

		posix_spawnattr_destroy(&attributes);
		posix_spawn_file_actions_destroy(&actions);

		return error;
	}

	// The console stays open when the Simulator crashes, because that does not get here.
	static void CloseConsole()
	{
		const pid_t pid = sConsolePid;

		if (pid > 0 && getpid() == sOwnPid)
		{
			kill(pid, SIGTERM);
		}
	}

	void LinuxConsole::Start()
	{
		if (sConsolePid > 0 || !ReplaceStreams())
		{
			return;
		}

		int pipeEnds[2] = { -1, -1 };

		if (pipe2(pipeEnds, O_CLOEXEC) != 0)
		{
			Rtt_LogException("WARNING: The console cannot be started. %s\n", strerror(errno));
			return;
		}

		// The smaller size that a user with many pipes is left with works too.
		fcntl(pipeEnds[1], F_SETPIPE_SZ, kPipeSize);
		fcntl(pipeEnds[1], F_SETFL, O_NONBLOCK);

		std::string consolePath = GetStartupPath(NULL);
		consolePath.append("/Solar2DConsole");

		pid_t pid = 0;
		const int error = Launch(consolePath, pipeEnds[0], "", &pid);

		if (error != 0)
		{
			close(pipeEnds[0]);
			close(pipeEnds[1]);
			Rtt_LogException("WARNING: The console '%s' cannot be started. %s\n", consolePath.c_str(), strerror(error));
			return;
		}

		{
			std::lock_guard<std::mutex> lock(sOutput->mutex);
			sOutput->readEnd = pipeEnds[0];
			sOutput->writeEnd = pipeEnds[1];
			sOutput->isConsoleStuck = false;
			sOutput->numLostBytes = 0;
			SendToConsole(*sOutput, sOutput->history.data(), sOutput->history.length());
		}

		sConsolePid = pid;

		if (sOwnPid == 0)
		{
			sOwnPid = getpid();
			atexit(CloseConsole);
		}
	}

	void LinuxConsole::Show()
	{
		Update();

		if (sConsolePid > 0)
		{
			kill(sConsolePid, SIGUSR1);
		}
		else
		{
			Start();
		}
	}

	bool LinuxConsole::RunApp(const std::string& appPath)
	{
		std::string consolePath = GetStartupPath(NULL);
		consolePath.append("/Solar2DConsole");

		pid_t pid = 0;
		const int nullFile = open("/dev/null", O_RDONLY | O_CLOEXEC);
		const int error = nullFile >= 0 ? Launch(consolePath, nullFile, appPath, &pid) : errno;

		if (nullFile >= 0)
		{
			close(nullFile);
		}

		if (error != 0)
		{
			Rtt_LogException("ERROR: The console '%s' cannot be started. %s\n", consolePath.c_str(), strerror(error));
			return false;
		}

		std::thread([pid]() { waitpid(pid, NULL, 0); }).detach();

		return true;
	}

	void LinuxConsole::Update()
	{
		int status = 0;

		if (sConsolePid <= 0)
		{
			return;
		}

		if (waitpid(sConsolePid, &status, WNOHANG) == 0)
		{
			std::lock_guard<std::mutex> lock(sOutput->mutex);

			if (sOutput->numLostBytes > 0)
			{
				SendToConsole(*sOutput, "", 0);
			}

			return;
		}

		sConsolePid = 0;

		{
			std::lock_guard<std::mutex> lock(sOutput->mutex);
			close(sOutput->readEnd);
			close(sOutput->writeEnd);
			sOutput->readEnd = -1;
			sOutput->writeEnd = -1;
		}

		if (WIFSIGNALED(status))
		{
			Rtt_LogException("WARNING: The console was ended by signal %d.\n", WTERMSIG(status));
		}
		else if (WEXITSTATUS(status) != 0)
		{
			Rtt_LogException("WARNING: The console ended with exit code %d.\n", WEXITSTATUS(status));
		}
	}

	LinuxConsole::ChildOutput::ChildOutput()
		: fIsActive(false)
		, fIsQuitting(false)
	{
		if (!sOutput || sOutput->childOutputs[0] >= 0)
		{
			return;
		}

		int pipes[2][2] = { { -1, -1 }, { -1, -1 } };

		if (pipe2(pipes[0], O_CLOEXEC) != 0 || pipe2(pipes[1], O_CLOEXEC) != 0)
		{
			Rtt_LogException("WARNING: The console cannot show the output of the build tools. %s\n", strerror(errno));
			close(pipes[0][0]);
			close(pipes[0][1]);
			return;
		}

		{
			std::lock_guard<std::mutex> lock(sOutput->mutex);

			for (int i = 0; i < 2; i++)
			{
				fcntl(pipes[i][0], F_SETFL, O_NONBLOCK);
				dup2(pipes[i][1], i + 1);
				close(pipes[i][1]);
				sOutput->childOutputs[i] = pipes[i][0];
			}
		}

		fIsActive = true;
		fThread = std::thread(&ChildOutput::Run, this);
	}

	LinuxConsole::ChildOutput::~ChildOutput()
	{
		if (!fIsActive)
		{
			return;
		}

		fIsQuitting = true;
		fThread.join();

		std::lock_guard<std::mutex> lock(sOutput->mutex);

		for (int i = 0; i < 2; i++)
		{
			if (sOutput->targets[i] >= 0)
			{
				dup2(sOutput->targets[i], i + 1);
			}
			else
			{
				close(i + 1);
			}
		}

		CopyChildOutput(*sOutput);

		for (int i = 0; i < 2; i++)
		{
			close(sOutput->childOutputs[i]);
			sOutput->childOutputs[i] = -1;
		}
	}

	void LinuxConsole::ChildOutput::Run()
	{
		pollfd waiters[2] = { { sOutput->childOutputs[0], POLLIN, 0 }, { sOutput->childOutputs[1], POLLIN, 0 } };

		while (!fIsQuitting)
		{
			if (poll(waiters, 2, kMaxWaitMilliseconds) > 0)
			{
				std::lock_guard<std::mutex> lock(sOutput->mutex);
				CopyChildOutput(*sOutput);
			}
		}
	}
}
