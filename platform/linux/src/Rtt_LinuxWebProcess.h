//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_LinuxWebChannel.h"
#include <map>
#include <memory>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace Rtt
{
	class LinuxWebBrowser;

	/// The program Solar2DWebView, which runs the browser of all web views of a project outside of the app
	class LinuxWebProcess
	{
	public:
		/// The cookies and the cache of the project are kept in the folder.
		LinuxWebProcess(const std::string& cacheFolder);

		/// Ends the program and waits until it has saved the cookies.
		~LinuxWebProcess();

		LinuxWebProcess(const LinuxWebProcess&) = delete;
		LinuxWebProcess& operator=(const LinuxWebProcess&) = delete;

		/// Starts the program unless it runs already. Returns false if that is not possible.
		bool Start();

		int AddBrowser(LinuxWebBrowser* browser);
		void RemoveBrowser(int id);

		/// Deletes a browser that may be calling a listener at the moment.
		void DeleteLater(LinuxWebBrowser* browser);

		void Send(const WebMessage& message);

		/// Tells the browser in the next update that a page cannot be loaded because the program does not run.
		void FailLater(int id, const std::string& url);

		/// Handles what the program has sent since the last frame. Listeners of the project are called from here.
		void Update();
		void SetSuspended(bool isSuspended);

	private:
		bool Launch(const std::string& programPath);
		void HandleMessage(WebMessage& message);

		/// Asks the program for an answer from time to time. Returns false once the answer is overdue.
		bool CheckAnswer();
		void HandlePicture(LinuxWebBrowser* browser, WebMessage& message);
		LinuxWebBrowser* FindBrowser(int id) const;

		/// Waits for the program to end by itself, then ends it. Returns its status as waitpid() does.
		int WaitForEnd(int maxMilliseconds);
		void OnEnded();

		std::string fCacheFolder;
		std::unique_ptr<WebChannel> fChannel;
		pid_t fProcessId;
		bool fIsSuspended;
		bool fHasWarned;

		/// Whether the program has answered since its start
		bool fHasAnswered;
		bool fIsAnswerPending;
		uint32_t fLastCheckTime;

		/// Milliseconds since the last ping or its answer
		uint32_t fWaitTime;

		int fLastBrowserId;
		std::map<int, LinuxWebBrowser*> fBrowsers;
		std::vector<std::unique_ptr<LinuxWebBrowser>> fDeletedBrowsers;
		std::vector<std::pair<int, std::string>> fFailures;
	};
}; // namespace Rtt
