//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#pragma once

#include <sys/inotify.h>
#include <sys/types.h>
#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <thread>

namespace Rtt
{
	/// Finds out whether a file in a project's folder or its subfolders has changed
	class LinuxProjectWatcher
	{
	public:
		LinuxProjectWatcher();
		~LinuxProjectWatcher() { Stop(); }

		void Start(const std::string& folder);
		void Stop();

		/// Returns true when a file was changed, created, moved or deleted since the last call.
		/// Hidden files and the temporary files of editors and databases do not count.
		bool HasChanged() { return fHasChanged.exchange(false); }

		/// Returns true when changes in some or all folders are not noticed. The log tells why.
		bool IsIncomplete() const { return fHasWarned; }

	private:
		typedef std::chrono::steady_clock Clock;

		struct FileState
		{
			dev_t device;
			ino_t number;
			off_t size;
			timespec time;

			bool operator==(const FileState& other) const;
		};

		std::thread fThread;
		std::atomic<bool> fIsStopping;
		std::atomic<bool> fHasChanged;

		/// Wakes the thread up to end it
		int fStopEvent;

		// Only the thread uses what follows.

		void Run();
		bool Open();
		void Close();
		void CheckRoot();
		void ReadEvents();
		void HandleEvent(const inotify_event& event);
		void ReadNextFolder();
		void ForgetFolder(const std::string& folder);
		void AddChange(const std::string& path);
		void CheckChanges();
		void Warn(const std::string& folder, int error);

		static bool GetFileState(const std::string& path, FileState& state);

		std::string fRoot;
		FileState fRootState;
		bool fIsRootWatched;
		Clock::time_point fRootCheckTime;

		int fInotify;
		std::atomic<bool> fHasWarned;

		/// The watched folders by their watch descriptor
		std::map<int, std::string> fFolders;

		/// Folders that are not read yet. Files in the new ones are changes.
		std::deque<std::string> fUnreadFolders;
		std::deque<std::string> fNewFolders;

		std::map<std::string, FileState> fFiles;

		/// Files that may differ from fFiles
		std::set<std::string> fChangedPaths;
		Clock::time_point fFirstChangeTime;
		Clock::time_point fLastChangeTime;

		/// Files that a program is writing, with the time when it began
		std::map<std::string, Clock::time_point> fOpenFiles;
	};
}
