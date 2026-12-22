#ifndef Rtt_LinuxUtils
#define Rtt_LinuxUtils

#include <stdlib.h>
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include <mutex>
#include <future>
#include <functional>
#include <chrono>
#include <spawn.h>
#include "Rtt_LinuxContainer.h"

int SortVectorByName(std::string a, std::string b);

const char* GetStartupPath(std::string* exeFileName);
const char* GetHomePath();
std::string CalculateMD5(const std::string& filename);
std::string GetRecentDocsPath();
std::string GetSandboxPath(const std::string& sandboxName);

// The name of the sandbox that a project has in the Simulator, one for each project path
std::string GetProjectSandboxName(const std::string& projectFolder);

// Creates a folder and its missing parents, readable by the user only. An existing folder keeps its permissions.
bool MakePrivateDirectory(const std::string& path);

std::string GetPicturesPath();
std::string GetConfigPath(const std::string& sandboxName);
std::string GetKeystorePath(const std::string& sandboxName);
std::string GetPluginsPath();

// The folder where the user keeps skins of their own
std::string GetUserSkinsPath();

// The recent projects, latest first, as pairs of the project's name and the path of its main.lua
bool ReadRecentDocs(std::vector<std::pair<std::string, std::string>>& recentDocs);
void UpdateRecentDocs(const std::string& appName, const std::string& path);
void RemoveRecentDoc(const std::string& path);

std::string& ltrim(std::string& str, const std::string& chars);
std::string& rtrim(std::string& str, const std::string& chars);
std::string& trim(std::string& str, const std::string& chars = "\t\n\v\f\r ");
void splitString(std::vector<std::string>& cont, const std::string& str, const std::string& delims);

// Makes a program that is about to be started close every file and socket but its standard streams.
void CloseInheritedFiles(posix_spawn_file_actions_t* actions);

// Opens a URL, file or folder in the program the desktop has for it.
bool OpenURL(const std::string& url);

// Opens a project's main.lua in the editor the desktop has for Lua files. Returns false when it has none.
bool OpenInEditor(const std::string& projectFolder);

// Starts Corona Live Server, or hands the argument to the one that runs. The argument is a project, "html5:" and a folder, or empty.
bool OpenLiveServer(const std::string& argument);

// Returns why Corona Live Server cannot be started, or an empty string.
std::string GetLiveServerProblem();

// Returns 1 when the desktop has a program for the URL, file or folder, 0 when it has none and -1 when it cannot tell.
int CanOpenURL(const std::string& url);

// Returns the first URL or absolute path of an existing file or folder, or an empty string.
std::string FindLaunchURL(const std::vector<std::string>& arguments);

// The language and region of the user, from the environment
struct UserLocale
{
	std::string language;	// ISO 639, such as "en"
	std::string script;	// ISO 15924, such as "Hans", or empty
	std::string country;	// ISO 3166, such as "US", or empty

	std::string GetLanguageTag() const { return script.empty() ? language : language + "-" + script; }
	std::string GetIdentifier() const { return country.empty() ? GetLanguageTag() : GetLanguageTag() + "_" + country; }
};

UserLocale GetUserLocale();

// For the saved passwords, with a key that belongs to the user. Both return an empty string when they fail.
std::string Encrypt(const std::string& str);
std::string Decrypt(const std::string& str);

// True when the key exists but cannot be read, so the saved passwords cannot be read now either.
bool IsPasswordKeyUnreadable();

//
// simple thread wrapper
//
struct mythread : public ref_counted
{
	mythread()
		: m_go(false)
	{
	}

	virtual ~mythread()
	{
		stop();
	}

	// template functions MUST be implemented in the.h file, not in the.cpp
	template<typename F>
	void start(F func)
	{
		if (!m_go)
		{
			// [=] means keep alive 'func'
			m_go = true;
			m_promise = std::promise<bool>();
			m_thread = std::thread([=] {thread_func(func); });
		}
	}

	void stop()
	{
		if (m_go)
		{
			m_go = false;
			m_promise.get_future().get();
		}
		if (m_thread.joinable())
			m_thread.detach();
	}

	inline bool is_running() const { return m_go; }

private:

	// template functions MUST be implemented in the.h file, not in the.cpp
	template<typename F>
	void thread_func(F func)
	{
		// running in separate thread
		func();

		m_promise.set_value_at_thread_exit(true);
		stop();
	}

	std::atomic<bool> m_go;
	std::thread m_thread;
	std::promise<bool> m_promise;
};


#endif // Rtt_LinuxUtils
