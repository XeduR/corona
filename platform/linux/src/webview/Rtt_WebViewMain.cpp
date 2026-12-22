//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_WebViewApp.h"
#include "include/base/cef_compiler_specific.h"
#include <errno.h>
#include <fcntl.h>
#include <filesystem>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std;

namespace
{
	const int kMaxLockAttempts = 50;
	const useconds_t kLockDelay = 100 * 1000;

	bool WriteFile(const char* path, const string& text)
	{
		const int file = open(path, O_WRONLY | O_CLOEXEC);

		if (file < 0)
		{
			return false;
		}

		const bool isWritten = write(file, text.data(), text.size()) == (ssize_t)text.size();
		close(file);
		return isWritten;
	}

	/// Whether a program without privileges can make the namespaces that Chromium's sandbox consists of.
	/// Some systems allow the user namespace but nothing inside of it, so the check goes on to the others.
	bool HasSandbox()
	{
		// Chromium refuses to run with its sandbox as root.
		if (geteuid() == 0)
		{
			return false;
		}

		const uid_t user = getuid();
		const gid_t group = getgid();
		const pid_t process = fork();

		if (process < 0)
		{
			return false;
		}

		if (process == 0)
		{
			const bool isAllowed = unshare(CLONE_NEWUSER) == 0
				&& WriteFile("/proc/self/setgroups", "deny")
				&& WriteFile("/proc/self/uid_map", to_string(user) + " " + to_string(user) + " 1")
				&& WriteFile("/proc/self/gid_map", to_string(group) + " " + to_string(group) + " 1")
				&& unshare(CLONE_NEWPID | CLONE_NEWNET) == 0;
			_exit(isAllowed ? 0 : 1);
		}

		int status = 0;

		while (waitpid(process, &status, 0) < 0 && errno == EINTR)
		{
		}

		return WIFEXITED(status) && WEXITSTATUS(status) == 0;
	}

	/// Chromium allows one program at a time in a folder. The program of the project's last run may still be saving into it.
	bool Lock(const string& folder)
	{
		const int file = open((folder + "/Solar2DWebView.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);

		if (file < 0)
		{
			return false;
		}

		for (int i = 0; i < kMaxLockAttempts; i++)
		{
			if (flock(file, LOCK_EX | LOCK_NB) == 0)
			{
				// Chromium's own locks stay behind after a crash.
				for (const char* name : { "/SingletonLock", "/SingletonSocket", "/SingletonCookie" })
				{
					unlink((folder + name).c_str());
				}

				// The file stays open and locked until the program ends.
				return true;
			}

			usleep(kLockDelay);
		}

		close(file);
		return false;
	}

	string GetProgramFolder()
	{
		error_code error;
		return filesystem::read_symlink("/proc/self/exe", error).parent_path().string();
	}
}

// Chromium changes the value that protects the stack while this function runs in one of its other processes.
NO_STACK_PROTECTOR int main(int argc, char* argv[])
{
	// Chromium starts this program again for its other processes.
	CefMainArgs arguments(argc, argv);
	int exitCode = CefExecuteProcess(arguments, nullptr, nullptr);

	if (exitCode >= 0)
	{
		return exitCode;
	}

	// The app passes its socket as the standard input.
	const int socket = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 0);
	const int emptyInput = open("/dev/null", O_RDONLY | O_CLOEXEC);

	if (socket < 0 || emptyInput < 0 || dup2(emptyInput, STDIN_FILENO) < 0)
	{
		fprintf(stderr, "ERROR: The web view program has no input. %s\n", strerror(errno));
		return EXIT_FAILURE;
	}

	close(emptyInput);

	Rtt::WebChannel channel(socket, true);
	Rtt::WebMessage message;

	if (!channel.Receive(message) || message.GetCommand() != Rtt::WebCommand::kStart)
	{
		fprintf(stderr, "Solar2DWebView shows the web views of Solar2D apps and is started by them.\n");
		return EXIT_FAILURE;
	}

	const string cacheFolder = message.ReadString();
	const string languages = message.ReadString();
	const string programFolder = GetProgramFolder();
	const bool hasSandbox = HasSandbox();

	CefRefPtr<Rtt::WebViewApp> app = new Rtt::WebViewApp(channel, hasSandbox);
	CefSettings settings;
	string temporaryFolder;

	if (Lock(cacheFolder))
	{
		CefString(&settings.root_cache_path) = cacheFolder;
		CefString(&settings.cache_path) = cacheFolder;
	}
	else
	{
		char folder[] = "/tmp/Solar2DWebView-XXXXXX";

		if (!mkdtemp(folder))
		{
			app->Log(string("ERROR: Web views cannot be shown without a folder for their files. ") + strerror(errno));
			return EXIT_FAILURE;
		}

		// Without a cache path, nothing is saved.
		temporaryFolder = folder;
		CefString(&settings.root_cache_path) = temporaryFolder;
		app->Log("WARNING: Web views do not keep their cookies in this run, because '" + cacheFolder + "' is in use or cannot be written.");
	}

	settings.no_sandbox = !hasSandbox;
	settings.windowless_rendering_enabled = true;
	settings.log_severity = LOGSEVERITY_DISABLE;
	CefString(&settings.log_file) = "/dev/null";
	CefString(&settings.resources_dir_path) = programFolder;
	CefString(&settings.locales_dir_path) = programFolder + "/locales";
	CefString(&settings.accept_language_list) = languages;

	exitCode = EXIT_FAILURE;

	if (CefInitialize(arguments, settings, app, nullptr))
	{
		CefRunMessageLoop();
		CefShutdown();
		exitCode = EXIT_SUCCESS;
	}

	if (!temporaryFolder.empty())
	{
		error_code error;
		filesystem::remove_all(temporaryFolder, error);
	}

	// The thread that reads the messages still uses the channel.
	_exit(exitCode);
}
