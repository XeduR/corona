//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Rtt_LinuxWebProcess.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxWebBrowser.h"
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std;

extern char** environ;

namespace Rtt
{
	static const char kProgramName[] = "Solar2DWebView";
	static const char kUnavailableMessage[] = "Web views are not available.";
	static const char kEndedMessage[] = "The web view has ended unexpectedly.";

	static const int kMaxQuitMilliseconds = 4000;
	static const int kMaxExitMilliseconds = 200;
	static const int kPollMilliseconds = 5;

	static const uint32_t kPingInterval = 2000;
	static const uint32_t kMaxAnswerTime = 30 * 1000;

	// The first start reads several hundred megabytes from the disk.
	static const uint32_t kMaxStartTime = 120 * 1000;

	// A longer pause between two frames is one of the app or the computer, which the program does not have to answer for.
	static const uint32_t kMaxFrameTime = 100;

	// What a program exits with when the system lacks one of its libraries
	static const int kMissingLibraryExitCode = 127;

	static string FindProgram()
	{
		const string startupPath = GetStartupPath(NULL);

		for (const char* folder : { "/webview/", "/Resources/webview/" })
		{
			const string path = startupPath + folder + kProgramName;

			if (access(path.c_str(), F_OK) == 0)
			{
				return path;
			}
		}

		return "";
	}

	/// The languages a page may be shown in, in the form of the HTTP header "Accept-Language"
	static string GetAcceptedLanguages()
	{
		const UserLocale locale = GetUserLocale();
		string languages = locale.language;

		if (!locale.country.empty())
		{
			languages = locale.language + "-" + locale.country + "," + languages;
		}

		return locale.language == "en" ? languages : languages + ",en";
	}

	LinuxWebProcess::LinuxWebProcess(const string& cacheFolder)
		: fCacheFolder(cacheFolder)
		, fProcessId(0)
		, fIsSuspended(false)
		, fHasWarned(false)
		, fHasAnswered(false)
		, fIsAnswerPending(false)
		, fLastCheckTime(0)
		, fWaitTime(0)
		, fLastBrowserId(0)
	{
	}

	LinuxWebProcess::~LinuxWebProcess()
	{
		fDeletedBrowsers.clear();

		if (fChannel)
		{
			// The program ends when it loses its connection.
			fChannel.reset();
			WaitForEnd(kMaxQuitMilliseconds);
		}
	}

	bool LinuxWebProcess::Start()
	{
		if (fChannel)
		{
			return true;
		}

		const string programPath = FindProgram();

		if (programPath.empty())
		{
			if (!fHasWarned)
			{
				fHasWarned = true;
				Rtt_LogException("WARNING: Web views are not available, because '%s/webview/%s' does not exist.\n", GetStartupPath(NULL), kProgramName);
			}
			return false;
		}

		return Launch(programPath);
	}

	bool LinuxWebProcess::Launch(const string& programPath)
	{
		int sockets[2];

		if (!MakePrivateDirectory(fCacheFolder))
		{
			Rtt_LogException("WARNING: The folder '%s' for the cookies of web views cannot be created.\n", fCacheFolder.c_str());
		}

		if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0)
		{
			Rtt_LogException("ERROR: The web view program cannot be started. %s\n", strerror(errno));
			return false;
		}

		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init(&actions);
		posix_spawn_file_actions_adddup2(&actions, sockets[1], STDIN_FILENO);
		CloseInheritedFiles(&actions);

		char* const arguments[] = { const_cast<char*>(programPath.c_str()), NULL };
		const int error = posix_spawn(&fProcessId, programPath.c_str(), &actions, NULL, arguments, environ);

		posix_spawn_file_actions_destroy(&actions);
		close(sockets[1]);

		if (error != 0)
		{
			close(sockets[0]);
			Rtt_LogException("ERROR: The web view program '%s' cannot be started. %s\n", programPath.c_str(), strerror(error));
			return false;
		}

		fChannel.reset(new WebChannel(sockets[0], false));
		fIsSuspended = false;
		Send(WebMessage(WebCommand::kStart).Add(fCacheFolder).Add(GetAcceptedLanguages()));

		fHasAnswered = false;
		fIsAnswerPending = true;
		fLastCheckTime = SDL_GetTicks();
		fWaitTime = 0;
		Send(WebMessage(WebCommand::kPing));
		return true;
	}

	int LinuxWebProcess::AddBrowser(LinuxWebBrowser* browser)
	{
		fBrowsers[++fLastBrowserId] = browser;
		return fLastBrowserId;
	}

	void LinuxWebProcess::RemoveBrowser(int id)
	{
		fBrowsers.erase(id);
	}

	void LinuxWebProcess::DeleteLater(LinuxWebBrowser* browser)
	{
		fDeletedBrowsers.emplace_back(browser);
	}

	LinuxWebBrowser* LinuxWebProcess::FindBrowser(int id) const
	{
		const auto it = fBrowsers.find(id);
		return it == fBrowsers.end() ? NULL : it->second;
	}

	void LinuxWebProcess::Send(const WebMessage& message)
	{
		if (fChannel)
		{
			fChannel->Send(message);
		}
	}

	void LinuxWebProcess::FailLater(int id, const string& url)
	{
		fFailures.push_back({ id, url });
	}

	void LinuxWebProcess::SetSuspended(bool isSuspended)
	{
		if (isSuspended != fIsSuspended)
		{
			fIsSuspended = isSuspended;
			Send(WebMessage(WebCommand::kSuspend).Add(isSuspended));
		}
		else if (fChannel)
		{
			fChannel->Flush();
		}
	}

	void LinuxWebProcess::Update()
	{
		vector<pair<int, string>> failures;
		failures.swap(fFailures);

		for (const auto& failure : failures)
		{
			if (LinuxWebBrowser* browser = FindBrowser(failure.first))
			{
				browser->OnUnavailable(failure.second, kUnavailableMessage);
			}
		}

		WebMessage message;

		while (fChannel && fChannel->Receive(message))
		{
			HandleMessage(message);
		}

		if (fChannel && (fChannel->IsClosed() || !CheckAnswer()))
		{
			OnEnded();
		}

		fDeletedBrowsers.clear();
	}

	bool LinuxWebProcess::CheckAnswer()
	{
		const uint32_t time = SDL_GetTicks();
		fWaitTime += min(time - fLastCheckTime, kMaxFrameTime);
		fLastCheckTime = time;

		if (!fIsAnswerPending)
		{
			if (fWaitTime > kPingInterval)
			{
				fIsAnswerPending = true;
				fWaitTime = 0;
				Send(WebMessage(WebCommand::kPing));
			}
		}
		else if (fWaitTime > (fHasAnswered ? kMaxAnswerTime : kMaxStartTime))
		{
			Rtt_LogException("ERROR: The web view program does not answer and is ended.\n");
			kill(fProcessId, SIGKILL);
			return false;
		}

		return true;
	}

	void LinuxWebProcess::HandleMessage(WebMessage& message)
	{
		if (message.GetEvent() == WebEvent::kPong)
		{
			fHasAnswered = true;
			fIsAnswerPending = false;
			fWaitTime = 0;
			return;
		}

		if (message.GetEvent() == WebEvent::kLog)
		{
			Rtt_LogException("%s\n", message.ReadString().c_str());
			return;
		}

		LinuxWebBrowser* browser = FindBrowser(message.ReadInt());

		if (message.GetEvent() == WebEvent::kPicture)
		{
			HandlePicture(browser, message);
		}
		else if (browser)
		{
			browser->HandleMessage(message);
		}
	}

	void LinuxWebProcess::HandlePicture(LinuxWebBrowser* browser, WebMessage& message)
	{
		const WebPicture picture = (WebPicture)message.ReadInt();
		const int width = message.ReadInt();
		const int height = message.ReadInt();

		SDL_Rect changedPart;
		changedPart.x = message.ReadInt();
		changedPart.y = message.ReadInt();
		changedPart.w = message.ReadInt();
		changedPart.h = message.ReadInt();

		const int file = message.ReadBool() ? fChannel->TakeFile() : -1;

		if (browser)
		{
			browser->OnPicture(picture, width, height, changedPart, file);
		}

		if (file >= 0)
		{
			close(file);
		}
	}

	int LinuxWebProcess::WaitForEnd(int maxMilliseconds)
	{
		int status = 0;

		for (int waited = 0; waited < maxMilliseconds; waited += kPollMilliseconds)
		{
			const pid_t result = waitpid(fProcessId, &status, WNOHANG);

			if (result == fProcessId || (result < 0 && errno != EINTR))
			{
				fProcessId = 0;
				return status;
			}

			usleep(kPollMilliseconds * 1000);
		}

		kill(fProcessId, SIGKILL);

		while (waitpid(fProcessId, &status, 0) < 0 && errno == EINTR)
		{
		}

		fProcessId = 0;
		return status;
	}

	void LinuxWebProcess::OnEnded()
	{
		fChannel.reset();
		const int status = WaitForEnd(kMaxExitMilliseconds);

		if (WIFEXITED(status) && WEXITSTATUS(status) == kMissingLibraryExitCode)
		{
			Rtt_LogException("ERROR: The web view program cannot run, because this system lacks a library that it needs.\n");
		}
		else if (WIFSIGNALED(status))
		{
			Rtt_LogException("ERROR: The web view program was ended by signal %d (%s).\n", WTERMSIG(status), strsignal(WTERMSIG(status)));
		}
		else
		{
			Rtt_LogException("ERROR: The web view program ended with exit code %d.\n", WEXITSTATUS(status));
		}

		// A listener may remove web views, or start the program again with a new request.
		const map<int, LinuxWebBrowser*> browsers = fBrowsers;

		for (const auto& entry : browsers)
		{
			entry.second->OnProcessEnded();
		}

		for (const auto& entry : browsers)
		{
			LinuxWebBrowser* browser = FindBrowser(entry.first);
			const string url = browser ? browser->TakeLostURL() : "";

			if (!url.empty())
			{
				browser->OnUnavailable(url, kEndedMessage);
			}
		}
	}
}; // namespace Rtt
