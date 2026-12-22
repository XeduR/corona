//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#include "Core/Rtt_Build.h"
#include "Rtt_LinuxProjectWatcher.h"
#include <errno.h>
#include <filesystem>
#include <poll.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

namespace
{
	// How often the thread looks whether the project's folder is still the same one
	const chrono::milliseconds kRootCheckPeriod(500);

	// How long no other file may change before the changes are reported, so that saving or copying is over
	const chrono::milliseconds kSettlingTime(300);

	// A file that stays open for longer, such as a log, does not hold the changes of other files back.
	const chrono::seconds kLongestDelay(10);

	bool EndsWith(const string& text, const string& ending)
	{
		return text.size() >= ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0;
	}

	bool IsIgnoredFile(const string& name)
	{
		// VS Code, JetBrains editors, and the files that SQLite keeps beside an open database
		static const char* const kEndings[] = { "~", ".vsctmp", "___jb_tmp___", "___jb_old___", "___jb_bak___", "-journal", "-wal", "-shm" };

		if (name.empty() || name[0] == '.' || (name.size() > 1 && name[0] == '#' && name.back() == '#'))
		{
			return true;
		}

		for (const char* ending : kEndings)
		{
			if (EndsWith(name, ending))
			{
				return true;
			}
		}

		return false;
	}

	bool IsIgnoredFolder(const string& name)
	{
		return name.empty() || name[0] == '.' || name.back() == '~' || name == "node_modules" || name == "bower_components" || name == "__pycache__";
	}

	// A link is complete at its creation, and nothing closes it.
	bool IsLink(const string& path)
	{
		struct stat info;
		return lstat(path.c_str(), &info) == 0 && (S_ISLNK(info.st_mode) || info.st_nlink > 1);
	}
}

namespace Rtt
{
	bool LinuxProjectWatcher::FileState::operator==(const FileState& other) const
	{
		return device == other.device && number == other.number && size == other.size
			&& time.tv_sec == other.time.tv_sec && time.tv_nsec == other.time.tv_nsec;
	}

	LinuxProjectWatcher::LinuxProjectWatcher()
		: fIsStopping(false)
		, fHasChanged(false)
		, fStopEvent(-1)
		, fRootState()
		, fIsRootWatched(false)
		, fInotify(-1)
		, fHasWarned(false)
	{
	}

	void LinuxProjectWatcher::Start(const string& folder)
	{
		Stop();
		fStopEvent = eventfd(0, EFD_CLOEXEC);

		if (fStopEvent < 0)
		{
			Warn(folder, errno);
			return;
		}

		fRoot = folder;
		fThread = thread(&LinuxProjectWatcher::Run, this);
	}

	void LinuxProjectWatcher::Stop()
	{
		if (fThread.joinable())
		{
			fIsStopping = true;
			eventfd_write(fStopEvent, 1);
			fThread.join();
			fIsStopping = false;
		}

		if (fStopEvent >= 0)
		{
			close(fStopEvent);
			fStopEvent = -1;
		}

		fFiles.clear();
		fChangedPaths.clear();
		fHasWarned = false;
		fHasChanged = false;
	}

	void LinuxProjectWatcher::Run()
	{
		if (!Open())
		{
			return;
		}

		fIsRootWatched = GetFileState(fRoot, fRootState);
		fRootCheckTime = Clock::now();

		if (fIsRootWatched)
		{
			fUnreadFolders.push_back(fRoot);
		}

		while (!fIsStopping)
		{
			const bool isReading = !fNewFolders.empty() || !fUnreadFolders.empty();
			const bool isWaiting = !fChangedPaths.empty() && fIsRootWatched;
			pollfd sources[] = { { fStopEvent, POLLIN, 0 }, { fInotify, POLLIN, 0 } };
			poll(sources, 2, isReading ? 0 : isWaiting ? 100 : kRootCheckPeriod.count());

			ReadEvents();

			if (Clock::now() - fRootCheckTime >= kRootCheckPeriod)
			{
				CheckRoot();
			}

			ReadNextFolder();
			CheckChanges();
		}

		Close();
	}

	bool LinuxProjectWatcher::Open()
	{
		fInotify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);

		if (fInotify < 0)
		{
			Warn(fRoot, errno);
			return false;
		}

		return true;
	}

	void LinuxProjectWatcher::Close()
	{
		if (fInotify >= 0)
		{
			close(fInotify);
			fInotify = -1;
		}

		fFolders.clear();
		fUnreadFolders.clear();
		fNewFolders.clear();
		fOpenFiles.clear();
	}

	// The watches follow a folder that is moved, so a project's folder that is moved or replaced needs new ones.
	void LinuxProjectWatcher::CheckRoot()
	{
		fRootCheckTime = Clock::now();
		FileState state;
		const bool exists = GetFileState(fRoot, state);

		if (fIsRootWatched && exists && state.device == fRootState.device && state.number == fRootState.number)
		{
			return;
		}

		if (fIsRootWatched)
		{
			fIsRootWatched = false;
			Close();

			for (const auto& file : fFiles)
			{
				AddChange(file.first);
			}
		}

		if (exists && (fInotify >= 0 || Open()))
		{
			fRootState = state;
			fIsRootWatched = true;
			fNewFolders.push_back(fRoot);
		}
	}

	void LinuxProjectWatcher::ReadEvents()
	{
		alignas(inotify_event) char buffer[16384];
		ssize_t size;

		while (!fIsStopping && fInotify >= 0 && (size = read(fInotify, buffer, sizeof(buffer))) > 0)
		{
			for (ssize_t i = 0; i < size;)
			{
				const inotify_event* event = (const inotify_event*)&buffer[i];
				i += sizeof(inotify_event) + event->len;
				HandleEvent(*event);
			}
		}
	}

	void LinuxProjectWatcher::HandleEvent(const inotify_event& event)
	{
		const auto folder = fFolders.find(event.wd);

		// After lost events, or when the project's folder is deleted, everything is read again.
		if ((event.mask & IN_Q_OVERFLOW) || ((event.mask & IN_IGNORED) && folder != fFolders.end() && folder->second == fRoot))
		{
			fRootState = FileState();
			fRootCheckTime = Clock::time_point();
			return;
		}

		if (folder == fFolders.end())
		{
			return;
		}

		if (event.mask & IN_IGNORED)
		{
			fFolders.erase(folder);
			return;
		}

		if (event.len == 0)
		{
			return;
		}

		const string name = event.name;
		const string path = folder->second + "/" + name;

		if (event.mask & IN_ISDIR)
		{
			if (IsIgnoredFolder(name))
			{
				return;
			}

			if (event.mask & IN_MOVED_FROM)
			{
				ForgetFolder(path);
			}
			else if (event.mask & (IN_CREATE | IN_MOVED_TO))
			{
				fNewFolders.push_back(path);
			}

			return;
		}

		if (IsIgnoredFile(name))
		{
			return;
		}

		if ((event.mask & IN_MODIFY) || ((event.mask & IN_CREATE) && !IsLink(path)))
		{
			fOpenFiles.emplace(path, Clock::now());
			return;
		}

		fOpenFiles.erase(path);
		AddChange(path);
	}

	void LinuxProjectWatcher::ReadNextFolder()
	{
		const bool isNew = !fNewFolders.empty();
		deque<string>& folders = isNew ? fNewFolders : fUnreadFolders;

		if (folders.empty())
		{
			return;
		}

		const string folder = folders.front();
		folders.pop_front();

		const uint32_t kEvents = IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE | IN_CREATE | IN_ONLYDIR;
		const int descriptor = inotify_add_watch(fInotify, folder.c_str(), kEvents);

		if (descriptor >= 0)
		{
			fFolders[descriptor] = folder;
		}
		else if (errno == ENOENT || errno == ENOTDIR)
		{
			return;
		}
		else
		{
			const bool isLimitReached = errno == ENOSPC;
			Warn(folder, errno);

			if (isLimitReached)
			{
				fUnreadFolders.clear();
			}

			if (!isNew)
			{
				return;
			}
		}

		error_code errorCode;

		for (filesystem::directory_iterator entry(folder, errorCode), end; !errorCode && entry != end && !fIsStopping; entry.increment(errorCode))
		{
			const string name = entry->path().filename().string();
			const string path = folder + "/" + name;
			error_code entryError;

			// A linked folder can contain the project itself.
			if (entry->is_directory(entryError) && !entry->is_symlink(entryError))
			{
				if (!IsIgnoredFolder(name))
				{
					folders.push_back(path);
				}
			}
			else if (IsIgnoredFile(name))
			{
				continue;
			}
			else if (isNew)
			{
				AddChange(path);
			}
			else
			{
				FileState state;

				if (GetFileState(path, state))
				{
					fFiles.emplace(path, state);
				}
			}
		}
	}

	void LinuxProjectWatcher::ForgetFolder(const string& folder)
	{
		const string start = folder + "/";

		for (auto it = fFolders.begin(); it != fFolders.end();)
		{
			if (it->second == folder || it->second.compare(0, start.size(), start) == 0)
			{
				inotify_rm_watch(fInotify, it->first);
				it = fFolders.erase(it);
			}
			else
			{
				++it;
			}
		}

		for (auto it = fOpenFiles.lower_bound(start); it != fOpenFiles.end() && it->first.compare(0, start.size(), start) == 0;)
		{
			it = fOpenFiles.erase(it);
		}

		for (auto it = fFiles.lower_bound(start); it != fFiles.end() && it->first.compare(0, start.size(), start) == 0; ++it)
		{
			AddChange(it->first);
		}
	}

	void LinuxProjectWatcher::AddChange(const string& path)
	{
		fLastChangeTime = Clock::now();

		if (fChangedPaths.empty())
		{
			fFirstChangeTime = fLastChangeTime;
		}

		fChangedPaths.insert(path);
	}

	void LinuxProjectWatcher::CheckChanges()
	{
		if (fChangedPaths.empty() || !fNewFolders.empty())
		{
			return;
		}

		const Clock::time_point now = Clock::now();

		if (now - fLastChangeTime < kSettlingTime && now - fFirstChangeTime < kLongestDelay)
		{
			return;
		}

		for (const auto& file : fOpenFiles)
		{
			if (now - file.second < kLongestDelay)
			{
				return;
			}
		}

		CheckRoot();

		if (!fIsRootWatched || !fNewFolders.empty())
		{
			return;
		}

		bool hasChanged = false;

		for (const string& path : fChangedPaths)
		{
			// Closing the file reports it.
			if (fOpenFiles.count(path) > 0)
			{
				continue;
			}

			const auto known = fFiles.find(path);
			FileState state;

			if (!GetFileState(path, state))
			{
				if (known != fFiles.end())
				{
					fFiles.erase(known);
					hasChanged = true;
				}
			}
			else if (known == fFiles.end() || !(known->second == state))
			{
				fFiles[path] = state;
				hasChanged = true;
			}
		}

		fChangedPaths.clear();

		if (hasChanged)
		{
			fHasChanged = true;
		}
	}

	void LinuxProjectWatcher::Warn(const string& folder, int error)
	{
		if (fHasWarned)
		{
			return;
		}

		fHasWarned = true;

		if (error == ENOSPC)
		{
			Rtt_LogException("WARNING: Changes in %s and other folders of the project will not be noticed, because the limit of watched folders, fs.inotify.max_user_watches, is reached.\n", folder.c_str());
		}
		else
		{
			Rtt_LogException("WARNING: Changes in %s will not be noticed: %s\n", folder.c_str(), strerror(error));
		}
	}

	bool LinuxProjectWatcher::GetFileState(const string& path, FileState& state)
	{
		struct stat info;

		// A link to a missing file has only its own state.
		if (stat(path.c_str(), &info) != 0 && lstat(path.c_str(), &info) != 0)
		{
			return false;
		}

		state = { info.st_dev, info.st_ino, info.st_size, info.st_mtim };
		return true;
	}
}
