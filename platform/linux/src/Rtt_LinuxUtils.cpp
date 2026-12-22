#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxContext.h"
#include "Rtt_LinuxCrypto.h"
#include "string.h"
#include <errno.h>
#include <limits.h>
#include <unistd.h>
#include <dirent.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <fstream>
#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <sys/time.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <spawn.h>


#include <openssl/evp.h>


using namespace std;

#define SOLAR2D_BASEDIR ".Solar2D"

int SortVectorByName(string a, string b)
{
	return a < b;
}

string& ltrim(string& str, const string& chars)
{
	str.erase(0, str.find_first_not_of(chars));
	return str;
}

string& rtrim(string& str, const string& chars)
{
	str.erase(str.find_last_not_of(chars) + 1);
	return str;
}

string& trim(string& str, const string& chars)
{
	return ltrim(rtrim(str, chars), chars);
}

void splitString(vector<string>& cont, const string& str, const string& delims)
{
	const char* s = str.c_str();
	const char* delim = strstr(s, delims.c_str());
	while (delim)
	{
		string item(s, delim - s);
		cont.push_back(trim(item));
		s = delim + delims.size();
		delim = strstr(s, delims.c_str());
	}
	if (*s != 0)
		cont.push_back(s);
}

const char* GetStartupPath(string* exeFileName)
{
	static char buf[PATH_MAX + 1];
	ssize_t count = readlink("/proc/self/exe", buf, PATH_MAX);
	buf[count] = 0;

	// remove file name
	char* filename = strrchr(buf, '/');
	Rtt_ASSERT(filename);

	if (exeFileName)
	{
		*exeFileName = filename + 1;
	}

	*filename = 0;

	return buf;
}

void CloseInheritedFiles(posix_spawn_file_actions_t* actions)
{
	// posix_spawn_file_actions_addclosefrom_np needs glibc 2.34, and release builds have to run on 2.31.
	DIR* folder = opendir("/proc/self/fd");

	if (folder == NULL)
	{
		Rtt_LogException("Failed to list the open files: %s\n", strerror(errno));
		return;
	}

	while (const dirent* entry = readdir(folder))
	{
		const int file = atoi(entry->d_name);

		if (file > STDERR_FILENO)
		{
			posix_spawn_file_actions_addclose(actions, file);
		}
	}

	closedir(folder);
}

const char* GetHomePath()
{
	const char* homeDir = NULL;

	if ((homeDir = getenv("HOME")) == NULL)
	{
		homeDir = getpwuid(getuid())->pw_dir;
	}

	return homeDir;
}

string CalculateMD5(const string& filename)
{
	Rtt::LinuxCrypto crypto;
	U8 digest[Rtt::MCrypto::kMaxDigestSize];
	size_t digestLen = crypto.GetDigestLength(Rtt::MCrypto::kMD5Algorithm);
	Rtt::Data<const char> data(filename.c_str(), (int)filename.length());
	crypto.CalculateDigest(Rtt::MCrypto::kMD5Algorithm, data, digest);

	string hex;
	for (unsigned int i = 0; i < digestLen; i++)
	{
		char s[3];
		snprintf(s, sizeof(s), "%02X", digest[i]);
		hex += s;
	}
	return hex;
}

string GetRecentDocsPath()
{
	string path = GetHomePath();
	path.append("/" SOLAR2D_BASEDIR "/recent.conf");
	return path;
}

string GetSandboxPath(const string& sandboxName)
{
	string path = GetHomePath();
	path.append("/" SOLAR2D_BASEDIR "/Sandbox/");
	path.append(sandboxName);
	return path;
}

string GetProjectSandboxName(const string& projectFolder)
{
	// A file name has at most 255 bytes, and the hash with its hyphen takes 33 of them.
	const size_t kMaxNameLength = 200;

	string name = projectFolder.substr(projectFolder.rfind('/') + 1);

	if (name.size() > kMaxNameLength)
	{
		size_t length = kMaxNameLength;

		// A UTF-8 character stays whole.
		while (length > 0 && (name[length] & 0xC0) == 0x80)
		{
			--length;
		}

		name.resize(length);
	}

	return (name.empty() ? "" : name + "-") + CalculateMD5(projectFolder);
}

bool MakePrivateDirectory(const string& path)
{
	if (mkdir(path.c_str(), 0700) == 0 || errno == EEXIST)
	{
		return true;
	}

	size_t separator = path.find_last_of('/');

	if (errno != ENOENT || separator == string::npos || separator == 0)
	{
		return false;
	}

	return MakePrivateDirectory(path.substr(0, separator)) && (mkdir(path.c_str(), 0700) == 0 || errno == EEXIST);
}

// Reads XDG_PICTURES_DIR from the file xdg-user-dirs keeps, whose values are "$HOME/folder" or "/folder" with shell escapes.
static string ReadPicturesPath()
{
	static const string kKey = "XDG_PICTURES_DIR=\"";
	static const string kHome = "$HOME";

	const char* configHome = getenv("XDG_CONFIG_HOME");
	const string configPath = configHome && configHome[0] == '/' ? string(configHome) : string(GetHomePath()) + "/.config";

	ifstream file(configPath + "/user-dirs.dirs");
	string path;

	for (string line; getline(file, line);)
	{
		const size_t start = line.find_first_not_of(" \t");

		if (start == string::npos || line.compare(start, kKey.length(), kKey) != 0)
		{
			continue;
		}

		string value = line.substr(start + kKey.length());
		path.clear();

		if (value.compare(0, kHome.length(), kHome) == 0)
		{
			path = GetHomePath();
			value.erase(0, kHome.length());
		}

		for (size_t i = 0; i < value.length() && value[i] != '"'; ++i)
		{
			if (value[i] == '\\' && i + 1 < value.length())
			{
				++i;
			}

			path += value[i];
		}
	}

	return path;
}

string GetPicturesPath()
{
	string path = ReadPicturesPath();

	if (path.empty())
	{
		const char* variable = getenv("XDG_PICTURES_DIR");
		path = variable ? variable : "";
	}

	if (path.empty() || path[0] != '/')
	{
		path = string(GetHomePath()) + "/Pictures";
	}

	return path;
}

string GetConfigPath(const string& sandboxName)
{
	return GetSandboxPath(sandboxName) + "/app.conf";
}

string GetKeystorePath(const string& sandboxName)
{
	return GetSandboxPath(sandboxName) + "/keystore.conf";
}

string GetPluginsPath()
{
	string path = GetHomePath();
	path.append("/" SOLAR2D_BASEDIR "/Plugins");
	return path;
}

string GetUserSkinsPath()
{
	string path = GetHomePath();
	path.append("/" SOLAR2D_BASEDIR "/Skins");
	return path;
}

bool ReadRecentDocs(vector<pair<string, string>>& recentDocs)
{
	recentDocs.clear();
	ifstream f(GetRecentDocsPath());
	if (f.is_open())
	{
		string line;
		while (getline(f, line))
		{
			// Both the name and the path can contain "=", but a name has no slash.
			size_t separator = line.find("=/");

			if (separator != string::npos && separator > 0)
			{
				recentDocs.push_back(make_pair(line.substr(0, separator), line.substr(separator + 1)));
			}
		}
		f.close();
		return recentDocs.size() > 0;
	}
	return false;
}

// Replaces the file at once, so that a crash or a second Simulator never leaves half of it.
static void WriteRecentDocs(const vector<pair<string, string>>& recentDocs)
{
	string path = GetRecentDocsPath();
	string temporaryPath = path + "." + to_string(getpid());
	ofstream f(temporaryPath);

	for (const auto& recentDoc : recentDocs)
	{
		f << recentDoc.first << "=" << recentDoc.second << "\n";
	}

	f.close();

	if (f.fail() || rename(temporaryPath.c_str(), path.c_str()) != 0)
	{
		Rtt_LogException("Failed to save the recent projects in %s: %s\n", path.c_str(), strerror(errno));
		remove(temporaryPath.c_str());
	}
}

static void EraseRecentDoc(vector<pair<string, string>>& recentDocs, const string& path)
{
	auto hasPath = [&path](const pair<string, string>& recentDoc) { return recentDoc.second == path; };
	recentDocs.erase(remove_if(recentDocs.begin(), recentDocs.end(), hasPath), recentDocs.end());
}

void UpdateRecentDocs(const string& appName, const string& path)
{
	const size_t kMaxRecentDocs = 10;

	vector<pair<string, string>> recentDocs;
	ReadRecentDocs(recentDocs);
	EraseRecentDoc(recentDocs, path);
	recentDocs.insert(recentDocs.begin(), make_pair(appName, path));

	if (recentDocs.size() > kMaxRecentDocs)
	{
		recentDocs.resize(kMaxRecentDocs);
	}

	WriteRecentDocs(recentDocs);
}

void RemoveRecentDoc(const string& path)
{
	vector<pair<string, string>> recentDocs;
	ReadRecentDocs(recentDocs);
	EraseRecentDoc(recentDocs, path);
	WriteRecentDocs(recentDocs);
}

UserLocale GetUserLocale()
{
	UserLocale locale;
	string name;

	for (const char* variable : { "LC_ALL", "LC_MESSAGES", "LANG" })
	{
		const char* value = getenv(variable);

		if (value && *value)
		{
			name = value;
			break;
		}
	}

	// language[_COUNTRY][.encoding][@modifier]
	size_t modifierIndex = name.find('@');
	string modifier = modifierIndex == string::npos ? "" : name.substr(modifierIndex + 1);
	name = name.substr(0, name.find_first_of(".@"));

	size_t separatorIndex = name.find('_');
	locale.language = name.substr(0, separatorIndex);
	locale.country = separatorIndex == string::npos ? "" : name.substr(separatorIndex + 1);

	// "C" and "POSIX" name no language, and programs show their untranslated English texts in them.
	if (locale.language.size() < 2 || locale.language.size() > 3)
	{
		locale.language = "en";
		locale.country = "US";
	}

	if (modifier == "latin")
	{
		locale.script = "Latn";
	}
	else if (modifier == "cyrillic")
	{
		locale.script = "Cyrl";
	}
	else if (locale.language == "zh")
	{
		bool isTraditional = locale.country == "TW" || locale.country == "HK" || locale.country == "MO";
		locale.script = isTraditional ? "Hant" : "Hans";
	}

	return locale;
}

// Starts a program without a shell. Returns its process id, or -1 when it could not be started.
static pid_t StartProgram(const vector<string>& arguments, int outputFile, int errorFile = -1)
{
	vector<char*> pointers;

	for (const string& argument : arguments)
	{
		pointers.push_back(const_cast<char*>(argument.c_str()));
	}

	pointers.push_back(NULL);

	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attributes;
	posix_spawn_file_actions_init(&actions);
	posix_spawnattr_init(&attributes);

	if (outputFile >= 0)
	{
		posix_spawn_file_actions_adddup2(&actions, outputFile, STDOUT_FILENO);
	}

	if (errorFile >= 0)
	{
		posix_spawn_file_actions_adddup2(&actions, errorFile, STDERR_FILENO);
	}

	CloseInheritedFiles(&actions);

	// Ctrl+C in the terminal this app runs in must not end the program too.
	posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);

	pid_t processId = -1;
	int errorCode = posix_spawnp(&processId, pointers[0], &actions, &attributes, pointers.data(), environ);
	posix_spawnattr_destroy(&attributes);
	posix_spawn_file_actions_destroy(&actions);

	if (errorCode != 0)
	{
		Rtt_LogException("Failed to run %s: %s\n", pointers[0], strerror(errorCode));
		return -1;
	}

	return processId;
}

// Runs a program that ends soon and returns the first line it prints. Sets wasFound to false when there is no such program.
static string QueryProgram(const vector<string>& arguments, bool& wasFound)
{
	int files[2];
	wasFound = false;

	if (pipe2(files, O_CLOEXEC) != 0)
	{
		return "";
	}

	pid_t processId = StartProgram(arguments, files[1]);
	close(files[1]);

	string output;
	char buffer[256];
	ssize_t count;

	while (processId > 0 && (count = read(files[0], buffer, sizeof(buffer))) > 0)
	{
		output.append(buffer, count);
	}

	close(files[0]);

	if (processId > 0)
	{
		wasFound = true;
		waitpid(processId, NULL, 0);
	}

	return output.substr(0, output.find('\n'));
}

static string GetURLScheme(const string& url)
{
	size_t colonIndex = url.find(':');

	if (colonIndex == string::npos || colonIndex < 2 || !isalpha((unsigned char)url[0]))
	{
		return "";
	}

	string scheme = url.substr(0, colonIndex);

	for (char& c : scheme)
	{
		if (!isalnum((unsigned char)c) && c != '+' && c != '-' && c != '.')
		{
			return "";
		}

		c = tolower((unsigned char)c);
	}

	return scheme;
}

static string GetPathFromFileURL(const string& url)
{
	string path = url.substr(strlen("file:"));

	if (path.compare(0, 2, "//") == 0)
	{
		size_t pathIndex = path.find('/', 2);
		path = pathIndex == string::npos ? "" : path.substr(pathIndex);
	}

	string result;

	for (size_t i = 0; i < path.size(); i++)
	{
		if (path[i] == '%' && i + 2 < path.size() && isxdigit((unsigned char)path[i + 1]) && isxdigit((unsigned char)path[i + 2]))
		{
			result += (char)strtol(path.substr(i + 1, 2).c_str(), NULL, 16);
			i += 2;
		}
		else
		{
			result += path[i];
		}
	}

	return result;
}

// Returns false when the program cannot be started or fails right away.
static bool OpenWithProgram(const vector<string>& arguments, int outputFile = -1)
{
	pid_t processId = StartProgram(arguments, outputFile, outputFile);

	if (processId < 0)
	{
		return false;
	}

	// xdg-open reports an unknown URL within moments, but it can also run for as long as the program it opened.
	for (int i = 0; i < 50; i++)
	{
		int status = 0;

		if (waitpid(processId, &status, WNOHANG) == processId)
		{
			return WIFEXITED(status) && WEXITSTATUS(status) == 0;
		}

		this_thread::sleep_for(chrono::milliseconds(10));
	}

	thread([processId]() { waitpid(processId, NULL, 0); }).detach();
	return true;
}

bool OpenURL(const string& url)
{
	return !url.empty() && OpenWithProgram({ "xdg-open", url });
}

static string GetLiveServerPath()
{
	return string(GetStartupPath(NULL)) + "/Solar2DLiveServer";
}

string GetLiveServerProblem()
{
	const string path = GetLiveServerPath();
	return access(path.c_str(), F_OK) == 0 ? "" : "Corona Live Server is not available, because '" + path + "' does not exist.";
}

bool OpenLiveServer(const string& argument)
{
	vector<string> arguments = { GetLiveServerPath() };

	if (!argument.empty())
	{
		arguments.push_back(argument);
	}

	// Somebody can read the output of this app to its end, which a server that stays open would hold up.
	const int nullFile = open("/dev/null", O_WRONLY | O_CLOEXEC);
	const bool isOpen = OpenWithProgram(arguments, nullFile);

	if (nullFile >= 0)
	{
		close(nullFile);
	}
	return isOpen;
}

bool OpenInEditor(const string& projectFolder)
{
	// These show the project's other files only when they get its folder too.
	static const map<string, string> kFolderEditors = {
		{ "code.desktop", "code" },
		{ "code_code.desktop", "code" },
		{ "codium.desktop", "codium" },
		{ "codium_codium.desktop", "codium" },
		{ "sublime_text.desktop", "subl" },
		{ "sublime-text_subl.desktop", "subl" },
	};

	const string path = projectFolder + "/main.lua";
	bool wasFound = false;
	const auto editor = kFolderEditors.find(QueryProgram({ "xdg-mime", "query", "default", "text/x-lua" }, wasFound));

	if (editor != kFolderEditors.end() && OpenWithProgram({ editor->second, "--add", projectFolder, path }))
	{
		return true;
	}

	return OpenURL(path);
}

int CanOpenURL(const string& url)
{
	string scheme = GetURLScheme(url);
	string mimeType;
	bool wasFound = false;

	if (scheme.empty() || scheme == "file")
	{
		string path = scheme.empty() ? url : GetPathFromFileURL(url);

		if (access(path.c_str(), F_OK) != 0)
		{
			return 0;
		}

		mimeType = QueryProgram({ "xdg-mime", "query", "filetype", path }, wasFound);
	}
	else
	{
		mimeType = "x-scheme-handler/" + scheme;
	}

	if (mimeType.empty())
	{
		return wasFound ? 0 : -1;
	}

	string handler = QueryProgram({ "xdg-mime", "query", "default", mimeType }, wasFound);

	if (!wasFound)
	{
		return -1;
	}

	return handler.empty() ? 0 : 1;
}

string FindLaunchURL(const vector<string>& arguments)
{
	for (const string& argument : arguments)
	{
		if (!GetURLScheme(argument).empty() || (argument[0] == '/' && access(argument.c_str(), F_OK) == 0))
		{
			return argument;
		}
	}

	return "";
}

//
// Encrypt/Decrypt
//

static const size_t kPasswordKeySize = 32;
static const size_t kNonceSize = 12;
static const size_t kTagSize = 16;

// Hexadecimal digits without it are a value of an older version, encrypted with a key that is the same for all users.
static const char kEncryptedPrefix[] = "v2:";

typedef unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> CipherContext;

static string ToHex(const string& data)
{
	string hex;
	for (unsigned char byte : data)
	{
		char digits[3];
		snprintf(digits, sizeof(digits), "%02X", byte);
		hex.append(digits);
	}
	return hex;
}

// Returns an empty string for anything but pairs of hexadecimal digits.
static string FromHex(const string& hex)
{
	if (hex.size() % 2 != 0 || hex.find_first_not_of("0123456789ABCDEFabcdef") != string::npos)
	{
		return "";
	}

	string data;
	for (size_t i = 0; i < hex.size(); i += 2)
	{
		data.push_back((char)strtol(hex.substr(i, 2).c_str(), NULL, 16));
	}
	return data;
}

static string GetPasswordKeyPath()
{
	return GetSandboxPath(HOMESCREEN_ID) + "/keystore.key";
}

enum PasswordKeyState
{
	kMissingKey,
	kUnreadableKey,
	kDamagedKey,
	kValidKey
};

// The key is empty unless the state is kValidKey, and errno holds the reason for kUnreadableKey.
static PasswordKeyState ReadPasswordKey(string& key)
{
	key.clear();

	const int file = open(GetPasswordKeyPath().c_str(), O_RDONLY | O_CLOEXEC);
	if (file < 0)
	{
		return errno == ENOENT ? kMissingKey : kUnreadableKey;
	}

	// one byte more than a key has, so a longer file counts as damaged
	char buffer[kPasswordKeySize + 1];
	const ssize_t count = read(file, buffer, sizeof(buffer));
	const int readError = errno;
	close(file);

	if (count < 0)
	{
		errno = readError;
		return kUnreadableKey;
	}
	if (count != (ssize_t)kPasswordKeySize)
	{
		return kDamagedKey;
	}

	key.assign(buffer, kPasswordKeySize);
	return kValidKey;
}

bool IsPasswordKeyUnreadable()
{
	string key;
	return ReadPasswordKey(key) == kUnreadableKey;
}

// Returns the path of a new file that only the user can read, or an empty string with the reason in errno.
static string WriteTemporaryKey(const string& key)
{
	string path = GetPasswordKeyPath() + ".XXXXXX";
	const int file = mkostemp(&path[0], O_CLOEXEC);
	if (file < 0)
	{
		return "";
	}

	const bool isWritten = write(file, key.data(), key.size()) == (ssize_t)key.size() && fsync(file) == 0;
	const int writeError = errno;
	close(file);

	if (!isWritten)
	{
		unlink(path.c_str());
		errno = writeError;
		return "";
	}
	return path;
}

// Several Simulators can get here at the same time, and only one of them may replace the file.
static bool ReplaceDamagedKey(const string& temporaryPath)
{
	const string path = GetPasswordKeyPath();
	const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (file < 0)
	{
		return false;
	}

	bool isReplaced = false;
	if (flock(file, LOCK_EX) == 0)
	{
		string key;
		const PasswordKeyState state = ReadPasswordKey(key);
		isReplaced = state == kValidKey || (state == kDamagedKey && rename(temporaryPath.c_str(), path.c_str()) == 0);
	}

	const int replaceError = errno;
	close(file);
	errno = replaceError;
	return isReplaced;
}

// Returns the key of this user, made on first use, or an empty string after logging why there is none.
static string GetOrMakePasswordKey()
{
	string key;
	const PasswordKeyState state = ReadPasswordKey(key);
	const string path = GetPasswordKeyPath();

	if (state == kValidKey)
	{
		return key;
	}
	if (state == kUnreadableKey)
	{
		Rtt_LogException("ERROR: Failed to read %s: %s\n", path.c_str(), strerror(errno));
		return "";
	}

	string newKey(kPasswordKeySize, 0);
	if (getrandom(&newKey[0], newKey.size(), 0) != (ssize_t)newKey.size())
	{
		Rtt_LogException("ERROR: Failed to make a key for the saved passwords: %s\n", strerror(errno));
		return "";
	}

	const string temporaryPath = WriteTemporaryKey(newKey);
	if (temporaryPath.empty())
	{
		Rtt_LogException("ERROR: Failed to save %s: %s\n", path.c_str(), strerror(errno));
		return "";
	}

	// link() fails when another Simulator has made the key in the meantime
	const bool isPublished = state == kDamagedKey ? ReplaceDamagedKey(temporaryPath) : link(temporaryPath.c_str(), path.c_str()) == 0 || errno == EEXIST;
	if (!isPublished)
	{
		Rtt_LogException("ERROR: Failed to save %s: %s\n", path.c_str(), strerror(errno));
	}
	unlink(temporaryPath.c_str());

	if (isPublished && ReadPasswordKey(key) != kValidKey)
	{
		Rtt_LogException("ERROR: Failed to read %s\n", path.c_str());
	}
	return key;
}

string Encrypt(const string& str)
{
	const string key = GetOrMakePasswordKey();
	if (key.empty())
	{
		return "";
	}

	string nonce(kNonceSize, 0);
	string ciphertext(str.size(), 0);
	string tag(kTagSize, 0);
	int length = 0;
	int finalLength = 0;
	CipherContext context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);

	if (getrandom(&nonce[0], nonce.size(), 0) != (ssize_t)nonce.size()
		|| !context
		|| EVP_EncryptInit_ex(context.get(), EVP_aes_256_gcm(), NULL, (const unsigned char*)key.data(), (const unsigned char*)nonce.data()) != 1
		|| EVP_EncryptUpdate(context.get(), (unsigned char*)&ciphertext[0], &length, (const unsigned char*)str.data(), (int)str.size()) != 1
		|| EVP_EncryptFinal_ex(context.get(), (unsigned char*)&ciphertext[0] + length, &finalLength) != 1
		|| EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG, (int)kTagSize, &tag[0]) != 1)
	{
		Rtt_LogException("ERROR: Failed to encrypt a password\n");
		return "";
	}

	return kEncryptedPrefix + ToHex(nonce + ciphertext + tag);
}

static string DecryptOldValue(const string& str)
{
	static const char kOldKey[] = "01234567890123456789012345678901";
	static const char kOldVector[] = "0123456789012345";

	const string ciphertext = FromHex(str);
	string result(ciphertext.size() + EVP_MAX_BLOCK_LENGTH, 0);
	int length = 0;
	int finalLength = 0;
	CipherContext context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);

	if (ciphertext.empty()
		|| !context
		|| EVP_DecryptInit_ex(context.get(), EVP_aes_256_cbc(), NULL, (const unsigned char*)kOldKey, (const unsigned char*)kOldVector) != 1
		|| EVP_DecryptUpdate(context.get(), (unsigned char*)&result[0], &length, (const unsigned char*)ciphertext.data(), (int)ciphertext.size()) != 1
		|| EVP_DecryptFinal_ex(context.get(), (unsigned char*)&result[0] + length, &finalLength) != 1)
	{
		return "";
	}

	result.resize(length + finalLength);
	return result;
}

string Decrypt(const string& str)
{
	const size_t prefixLength = strlen(kEncryptedPrefix);
	if (str.compare(0, prefixLength, kEncryptedPrefix) != 0)
	{
		return DecryptOldValue(str);
	}

	string key;
	ReadPasswordKey(key);
	const string data = FromHex(str.substr(prefixLength));
	if (key.empty() || data.size() < kNonceSize + kTagSize)
	{
		return "";
	}

	string tag = data.substr(data.size() - kTagSize);
	const string ciphertext = data.substr(kNonceSize, data.size() - kNonceSize - kTagSize);
	string result(ciphertext.size(), 0);
	int length = 0;
	int finalLength = 0;
	CipherContext context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);

	if (!context
		|| EVP_DecryptInit_ex(context.get(), EVP_aes_256_gcm(), NULL, (const unsigned char*)key.data(), (const unsigned char*)data.data()) != 1
		|| EVP_DecryptUpdate(context.get(), (unsigned char*)&result[0], &length, (const unsigned char*)ciphertext.data(), (int)ciphertext.size()) != 1
		|| EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG, (int)kTagSize, &tag[0]) != 1
		|| EVP_DecryptFinal_ex(context.get(), (unsigned char*)&result[0] + length, &finalLength) != 1)
	{
		return "";
	}
	return result;
}
