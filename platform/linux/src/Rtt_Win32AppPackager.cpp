//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Solar2D game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@Solar2D.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"

#include "Rtt_Win32AppPackager.h"

#include "Rtt_Lua.h"
#include "Rtt_LinuxBuildThread.h"
#include "Rtt_LinuxExeResources.h"
#include "Rtt_LinuxWindowsPaths.h"
#include "Rtt_MPlatform.h"
#include "Rtt_MPlatformServices.h"
#include "Rtt_Win32AppPackagerParams.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <set>
#include <system_error>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace fs = std::filesystem;

namespace Rtt
{
	namespace
	{
		// The result codes of the packager in platform/windows
		enum BuildResult
		{
			kSucceeded = 0,
			kInvalidParameters = 2,
			kFileError = 3,
			kCompileError = 5
		};

		const char kTemplateExeName[] = "Corona.App.exe";

		// Only the first characters of a tool's output fit into an error message.
		const size_t kMaxToolOutput = 2000;

		// Removes the folder with everything in it when a build ends, however it ends.
		class WorkDirectory
		{
		public:
			WorkDirectory(const fs::path &parent)
			{
				fs::create_directories(parent);

				std::string nameTemplate = (parent / "CLtmpXXXXXX").string();
				if (!mkdtemp(&nameTemplate[0]))
				{
					throw fs::filesystem_error("Failed to create a temporary directory", parent, std::error_code(errno, std::generic_category()));
				}
				fPath = nameTemplate;
			}

			~WorkDirectory()
			{
				std::error_code errorCode;
				fs::remove_all(fPath, errorCode);
				if (errorCode)
				{
					Rtt_LogException("WARNING: Failed to delete '%s': %s\n", fPath.c_str(), errorCode.message().c_str());
				}
			}

			WorkDirectory(const WorkDirectory &) = delete;
			WorkDirectory &operator=(const WorkDirectory &) = delete;

			const fs::path &GetPath() const { return fPath; }

		private:
			fs::path fPath;
		};

		void AppendReason(std::string &message, const std::string &reason)
		{
			message.append("\n\nReason:\n   ").append(reason);
		}

		std::string TrimTrailingSlashes(const char *directory)
		{
			std::string result(directory);
			result.erase(result.find_last_not_of('/') + 1);
			return result;
		}

		void SetMessageIfEmpty(AppPackagerParams &params, const char *message)
		{
			if (Rtt_StringIsEmpty(params.GetBuildMessage()))
			{
				params.SetBuildMessage(message);
			}
		}

		// Works like read(), and also returns 0 when the build is stopped.
		ssize_t ReadOutput(int pipeEnd, char *buffer, size_t size)
		{
			pollfd descriptor = { pipeEnd, POLLIN, 0 };
			int readyCount = 0;
			while (readyCount == 0)
			{
				if (LinuxBuildThread::IsStopRequested())
				{
					return 0;
				}
				readyCount = poll(&descriptor, 1, 20);
			}
			return readyCount < 0 ? -1 : read(pipeEnd, buffer, size);
		}

		// Runs a tool without a shell. Returns its exit code, or -1 when it did not run to its end.
		int RunTool(const std::vector<std::string> &arguments, std::string &output)
		{
			int pipeEnds[2];
			if (pipe2(pipeEnds, O_CLOEXEC) != 0)
			{
				output = strerror(errno);
				return -1;
			}

			posix_spawn_file_actions_t actions;
			posix_spawn_file_actions_init(&actions);
			posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
			posix_spawn_file_actions_adddup2(&actions, pipeEnds[1], STDOUT_FILENO);
			posix_spawn_file_actions_adddup2(&actions, pipeEnds[1], STDERR_FILENO);

			std::vector<char *> argumentPointers;
			for (const std::string &argument : arguments)
			{
				argumentPointers.push_back(const_cast<char *>(argument.c_str()));
			}
			argumentPointers.push_back(nullptr);

			pid_t processId = -1;
			const int spawnError = posix_spawn(&processId, argumentPointers[0], &actions, nullptr, argumentPointers.data(), environ);
			posix_spawn_file_actions_destroy(&actions);
			close(pipeEnds[1]);

			if (spawnError != 0)
			{
				close(pipeEnds[0]);
				output = arguments[0] + ": " + strerror(spawnError);
				return -1;
			}

			char buffer[4096];
			ssize_t byteCount;
			while ((byteCount = ReadOutput(pipeEnds[0], buffer, sizeof(buffer))) > 0 || (byteCount < 0 && errno == EINTR))
			{
				if (byteCount > 0 && output.size() < kMaxToolOutput)
				{
					output.append(buffer, std::min((size_t)byteCount, kMaxToolOutput - output.size()));
				}
			}
			close(pipeEnds[0]);

			if (LinuxBuildThread::IsStopRequested())
			{
				LinuxBuildThread::EndProcessTree(processId);
			}

			int status = 0;
			while (waitpid(processId, &status, 0) < 0)
			{
				if (errno != EINTR)
				{
					output = strerror(errno);
					return -1;
				}
			}
			return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
		}

		bool HasExtension(const std::string &fileName, const char *extension)
		{
			return Rtt_StringEndsWithNoCase(fileName.c_str(), extension);
		}

		// EscapeFileName() replaces only '/' on Linux.
		std::string GetExeFileName(const char *name)
		{
			std::string exeFileName(name);
			for (char &character : exeFileName)
			{
				if (strchr("/\\'\"*?|&<>:", character))
				{
					character = '_';
				}
			}

			if (!HasExtension(exeFileName, ".exe"))
			{
				exeFileName.append(".exe");
			}
			return exeFileName;
		}

		bool HasParentOrSelf(fs::path path, const fs::path &folder)
		{
			for (;; path = path.parent_path())
			{
				// Compares the folders themselves, which other spellings and links lead to as well
				std::error_code errorCode;
				if (fs::equivalent(path, folder, errorCode))
				{
					return true;
				}

				if (!path.has_relative_path())
				{
					return false;
				}
			}
		}

		// Deleting the folder would delete the project, or the link that leads to it.
		bool ContainsProject(const fs::path &folder, const fs::path &project)
		{
			return HasParentOrSelf(fs::canonical(project), folder) || HasParentOrSelf(fs::absolute(project), folder);
		}

		void FindInvalidNames(const fs::path &root, const fs::path &folder, std::set<std::string> &invalidPaths)
		{
			for (const fs::directory_entry &entry : fs::directory_iterator(root / folder))
			{
				const fs::path path = folder / entry.path().filename();
				if (!IsValidWindowsFileName(path.filename().string()))
				{
					invalidPaths.insert(path.string());
				}

				if (entry.is_directory() && !entry.is_symlink())
				{
					FindInvalidNames(root, path, invalidPaths);
				}
			}
		}

		void AppendPatterns(lua_State *L, int excludeFilesIndex, const char *platform, std::vector<std::string> &patterns)
		{
			lua_getfield(L, excludeFilesIndex, platform);
			if (lua_istable(L, -1))
			{
				const int tableIndex = lua_gettop(L);
				for (lua_pushnil(L); lua_next(L, tableIndex); lua_pop(L, 1))
				{
					if (lua_type(L, -1) == LUA_TSTRING && !Rtt_StringIsEmpty(lua_tostring(L, -1)))
					{
						patterns.push_back(lua_tostring(L, -1));
					}
				}
			}
			lua_pop(L, 1);
		}
	}

	Win32AppPackager::Win32AppPackager(const MPlatformServices &services)
		: PlatformAppPackager(services, TargetDevice::kWin32Platform)
	{
	}

	Win32AppPackager::~Win32AppPackager()
	{
	}

	int Win32AppPackager::Build(AppPackagerParams *params, const char *tempDirectoryPath)
	{
		if (!params)
		{
			Rtt_ASSERT(0);
			return kInvalidParameters;
		}

		Win32AppPackagerParams *win32Params = dynamic_cast<Win32AppPackagerParams *>(params);
		if (!win32Params ||
			Rtt_StringIsEmpty(tempDirectoryPath) ||
			Rtt_StringIsEmpty(params->GetAppName()) ||
			Rtt_StringIsEmpty(params->GetSrcDir()) ||
			Rtt_StringIsEmpty(params->GetDstDir()))
		{
			params->SetBuildMessage("Build() was given invalid parameters.");
			return kInvalidParameters;
		}

		// Has to be read before Lua files are compiled, because it can turn off the removal of debug information
		fExcludeFilePatterns.clear();
		ReadBuildSettings(params->GetSrcDir());

		try
		{
			WorkDirectory workDirectory(tempDirectoryPath);
			return BuildInDirectory(*win32Params, workDirectory.GetPath());
		}
		catch (const fs::filesystem_error &exception)
		{
			params->SetBuildMessage(exception.what());
			return kFileError;
		}
	}

	int Win32AppPackager::BuildInDirectory(Win32AppPackagerParams &params, const Path &workDirectory)
	{
		const Path destination(TrimTrailingSlashes(params.GetDstDir()));
		if (ContainsProject(destination, TrimTrailingSlashes(params.GetSrcDir())))
		{
			std::string message("The build would delete the project, because the project is in the folder that the app is built to:\n   ");
			message.append(destination.string());
			message.append("\n\nPlease choose another destination directory or another application name.");
			params.SetBuildMessage(message.c_str());
			return kInvalidParameters;
		}

		if (!RemoveOldBuild(params, destination, workDirectory))
		{
			return kFileError;
		}

		const Path objDirectory = workDirectory / "obj";
		const Path binDirectory = workDirectory / "Bin";
		const Path resourcesDirectory = binDirectory / "Resources";
		fs::create_directories(objDirectory);
		fs::create_directories(resourcesDirectory);

		const int result = AssembleApp(params, workDirectory, objDirectory, binDirectory);
		if (result != kSucceeded)
		{
			return result;
		}

		// An exe that cannot get the chosen name keeps the template's name, as on Windows
		const Path templateExeFile = binDirectory / kTemplateExeName;
		const std::string exeFileName = GetExeFileName(Rtt_StringIsEmpty(params.GetExeFileName()) ? params.GetAppName() : params.GetExeFileName());
		const Path existingFile = FindWindowsFile(binDirectory, exeFileName);
		Path exeFile = binDirectory / exeFileName;
		std::error_code renameError;

		if (!IsValidWindowsFileName(exeFileName) || (!existingFile.empty() && existingFile != templateExeFile))
		{
			renameError = std::make_error_code(std::errc::file_exists);
		}
		else
		{
			fs::rename(templateExeFile, exeFile, renameError);
		}

		if (renameError)
		{
			Rtt_LogException("WARNING: The exe file keeps the name '%s', because it cannot be renamed to '%s'.\n", kTemplateExeName, exeFileName.c_str());
			exeFile = templateExeFile;
		}

		if (!UpdateExeResources(params, exeFile, exeFileName))
		{
			return kInvalidParameters;
		}

		const Path assetsDirectory = workDirectory / "Assets";
		std::string error;
		if (!CopyAssets(params, assetsDirectory))
		{
			return kFileError;
		}

		std::set<std::string> invalidPaths;
		FindInvalidNames(assetsDirectory, Path(), invalidPaths);
		if (!invalidPaths.empty())
		{
			std::string message("Windows does not allow the names of these files or folders in the project:");
			for (const std::string &invalidPath : invalidPaths)
			{
				message.append("\n   ").append(invalidPath);
			}
			message.append("\n\nPlease rename them, or leave them out of the app with \"excludeFiles\" in the \"build.settings\" file.");
			params.SetBuildMessage(message.c_str());
			return kFileError;
		}

		if (!MergeWindowsDirectory(assetsDirectory, resourcesDirectory, error))
		{
			params.SetBuildMessage(error.c_str());
			return kFileError;
		}

		// The temporary directory is often on another file system, where only a copy works
		std::error_code moveError;
		if (destination.has_parent_path())
		{
			fs::create_directories(destination.parent_path(), moveError);
		}
		if (!moveError)
		{
			fs::rename(binDirectory, destination, moveError);
			if (moveError)
			{
				moveError.clear();
				fs::copy(binDirectory, destination, fs::copy_options::recursive | fs::copy_options::copy_symlinks, moveError);
			}
		}
		if (moveError)
		{
			std::string message("Failed to copy the app to the destination directory:\n   ");
			message.append(destination.string());
			AppendReason(message, moveError.message());
			params.SetBuildMessage(message.c_str());
			return kFileError;
		}

		return kSucceeded;
	}

	bool Win32AppPackager::RemoveOldBuild(Win32AppPackagerParams &params, const Path &destination, const Path &workDirectory)
	{
		std::error_code errorCode;
		if (!fs::is_directory(destination, errorCode))
		{
			fs::remove(destination, errorCode);
			if (errorCode)
			{
				Rtt_LogException("WARNING: Failed to delete '%s': %s\n", destination.c_str(), errorCode.message().c_str());
			}
			return true;
		}

		// A folder that can be moved can be replaced, and nothing is lost yet when it cannot
		Path movedDestination = workDirectory / "LastBuiltApp";
		fs::rename(destination, movedDestination, errorCode);
		if (errorCode)
		{
			movedDestination = destination;
			movedDestination += ".Backup";
			fs::rename(destination, movedDestination, errorCode);
		}

		if (errorCode)
		{
			std::string message("Unable to overwrite destination directory:\n   ");
			message.append(destination.string());
			AppendReason(message, errorCode.message());

			if (errorCode == std::errc::directory_not_empty || errorCode == std::errc::file_exists)
			{
				message.append("\n\nPlease move or delete this directory:\n   ").append(movedDestination.string());
			}
			else if (errorCode == std::errc::permission_denied || errorCode == std::errc::operation_not_permitted)
			{
				message.append("\n\nPlease check that you are allowed to change it and the directory it is in.");
			}

			params.SetBuildMessage(message.c_str());
			return false;
		}

		fs::remove_all(movedDestination, errorCode);
		if (errorCode)
		{
			Rtt_LogException("WARNING: Failed to delete '%s': %s\n", movedDestination.c_str(), errorCode.message().c_str());
		}
		return true;
	}

	int Win32AppPackager::AssembleApp(Win32AppPackagerParams &params, const Path &workDirectory, const Path &objDirectory, const Path &binDirectory)
	{
		const Path pluginsDirectory = workDirectory / "Plugins";
		if (!ExtractPlugins(params, pluginsDirectory))
		{
			SetMessageIfEmpty(params, "Failed to include the project's plugins. The messages above tell why.");
			return kFileError;
		}

		std::error_code errorCode;
		if (fs::exists(pluginsDirectory, errorCode) && !fs::is_empty(pluginsDirectory))
		{
			const int result = AddPlugins(params, pluginsDirectory, objDirectory, binDirectory);
			if (result != kSucceeded)
			{
				return result;
			}
		}

		// The template comes after the plugins, so that no plugin replaces a file of the engine
		const Path templateDirectory = workDirectory / "Template";
		std::string error;
		if (!ExtractTemplate(params, templateDirectory))
		{
			return kFileError;
		}
		if (!MergeWindowsDirectory(templateDirectory, binDirectory, error))
		{
			params.SetBuildMessage(error.c_str());
			return kFileError;
		}

		if (!CompileScripts(&params, objDirectory.c_str()))
		{
			SetMessageIfEmpty(params, "Failed to compile Lua scripts.");
			return kCompileError;
		}

		if (!ArchiveDirectoryTree(&params, objDirectory.c_str(), (binDirectory / "Resources" / "resource.car").c_str()))
		{
			SetMessageIfEmpty(params, "Failed to package compiled Lua scripts into a \"resource.car\" file.");
			return kFileError;
		}

		return kSucceeded;
	}

	bool Win32AppPackager::ExtractPlugins(Win32AppPackagerParams &params, const Path &pluginsDirectory)
	{
		// The downloader fails without this file, and a project without it has no plugins
		std::error_code errorCode;
		if (!fs::exists(Path(params.GetSrcDir()) / "build.settings", errorCode))
		{
			return true;
		}
		return DownloadPluginsHeadless(&params, "win32", pluginsDirectory.c_str());
	}

	int Win32AppPackager::AddPlugins(Win32AppPackagerParams &params, const Path &pluginsDirectory, const Path &objDirectory, const Path &binDirectory)
	{
		Win32AppPackagerParams::CoreSettings pluginSettings{};
		pluginSettings.AppName = params.GetAppName();
		pluginSettings.VersionString = params.GetVersion();
		pluginSettings.SourceDirectoryPath = pluginsDirectory.c_str();
		pluginSettings.DestinationDirectoryPath = binDirectory.c_str();

		Win32AppPackagerParams pluginParams(pluginSettings);
		if (!CompileScripts(&pluginParams, objDirectory.c_str()))
		{
			SetMessageIfEmpty(params, pluginParams.GetBuildMessage());
			SetMessageIfEmpty(params, "Failed to compile plugin Lua scripts.");
			return kCompileError;
		}

		const Path assetsDirectory = binDirectory / "corona-plugins" / "plugin";
		const Path nativeDirectory = pluginsDirectory.parent_path() / "NativePlugins";
		fs::create_directories(nativeDirectory);

		std::vector<Path> entries;
		for (const fs::directory_entry &entry : fs::directory_iterator(pluginsDirectory))
		{
			entries.push_back(entry.path());
		}

		std::sort(entries.begin(), entries.end());

		std::string error;
		for (const Path &entry : entries)
		{
			const std::string name = entry.filename().string();

			if (fs::is_directory(entry) && GetWindowsFileKey(name) == GetWindowsFileKey("plugin"))
			{
				if (!MergeWindowsDirectory(entry, assetsDirectory, error))
				{
					break;
				}
			}
			else if (HasExtension(name, ".dll") || HasExtension(name, ".exe") || HasExtension(name, ".manifest"))
			{
				fs::rename(entry, nativeDirectory / name);
			}
		}

		if (!error.empty() || !MergeWindowsDirectory(nativeDirectory, binDirectory, error))
		{
			std::string message("Failed to include plugin files.");
			AppendReason(message, error);
			params.SetBuildMessage(message.c_str());
			return kFileError;
		}

		// The code of Lua plugins goes into resource.car, only their assets are needed here
		if (fs::exists(assetsDirectory))
		{
			std::vector<Path> scripts;
			for (const fs::directory_entry &entry : fs::recursive_directory_iterator(assetsDirectory))
			{
				const std::string name = entry.path().filename().string();
				if (!entry.is_directory() && (HasExtension(name, ".lua") || HasExtension(name, ".lu")))
				{
					scripts.push_back(entry.path());
				}
			}

			for (const Path &script : scripts)
			{
				fs::remove(script);
			}
		}

		return kSucceeded;
	}

	bool Win32AppPackager::ExtractTemplate(Win32AppPackagerParams &params, const Path &templateDirectory)
	{
		String templatePath;
		fServices.Platform().PathForFile("AppTemplates/Win32/Template.zip", MPlatform::kSystemResourceDir, MPlatform::kDefaultPathFlags, templatePath);

		const Path templateFile(templatePath.GetString());
		std::error_code errorCode;
		const uintmax_t templateSize = fs::file_size(templateFile, errorCode);
		if (errorCode || templateSize == 0)
		{
			std::string message("Failed to open the Win32 app template:\n   ");
			message.append(templateFile.string());
			message.append("\n\nThe file is missing or empty. Only a Windows build of Solar2D makes it. Copy Resources\\AppTemplates\\Win32\\Template.zip there from a Solar2D installation on Windows.");
			params.SetBuildMessage(message.c_str());
			return false;
		}

		std::string output;
		if (RunTool({ "/usr/bin/unzip", "-q", "-o", templateFile.string(), "-d", templateDirectory.string() }, output) != 0)
		{
			std::string message("Failed to unzip Win32 app template:\n   ");
			message.append(templateFile.string());
			AppendReason(message, output);
			params.SetBuildMessage(message.c_str());
			return false;
		}

		return true;
	}

	bool Win32AppPackager::UpdateExeResources(Win32AppPackagerParams &params, const Path &exeFile, const std::string &exeFileName)
	{
		LinuxExeResources resources;
		if (!resources.Load(exeFile.c_str()))
		{
			std::string message("Failed to load Win32 app template's EXE file.");
			AppendReason(message, resources.GetError());
			params.SetBuildMessage(message.c_str());
			return false;
		}

		// The app is usable without its icon or version information, so the Windows packager carries on as well
		auto warnUnless = [&resources](bool succeeded, const char *what)
		{
			if (!succeeded)
			{
				Rtt_LogException("WARNING: Failed to write the %s to the exe file: %s\n", what, resources.GetError());
			}
		};

		const Path iconFile = FindWindowsFile(params.GetSrcDir(), "Icon-win32.ico");
		if (!iconFile.empty())
		{
			warnUnless(resources.SetIcon(iconFile.c_str()), "icon");
		}

		if (!Rtt_StringIsEmpty(params.GetVersion()))
		{
			warnUnless(resources.SetVersion(params.GetVersion()), "version");
		}

		const std::pair<const char *, const char *> versionStrings[] =
		{
			{ "ProductName", params.GetAppName() },
			{ "InternalName", params.GetAppName() },
			{ "FileDescription", params.GetAppDescription() },
			{ "CompanyName", params.GetCompanyName() },
			{ "LegalCopyright", params.GetCopyrightString() },
			{ "OriginalFilename", exeFileName.c_str() }
		};
		for (const auto &versionString : versionStrings)
		{
			if (!Rtt_StringIsEmpty(versionString.second))
			{
				warnUnless(resources.SetVersionString(versionString.first, versionString.second), versionString.first);
			}
		}

		warnUnless(resources.Commit(), "icon and version information");
		if (!Rtt_StringIsEmpty(resources.GetWarning()))
		{
			Rtt_LogException("WARNING: %s\n", resources.GetWarning());
		}
		return true;
	}

	bool Win32AppPackager::CopyAssets(Win32AppPackagerParams &params, const Path &assetsDirectory)
	{
		LightPtrArray<const char> patterns(&fServices.Platform().GetAllocator());
		patterns.Append("*.lua");
		patterns.Append("*.lu");
		patterns.Append("build.settings");

		// Windows hides these files, and its packager skips hidden files
		patterns.Append("Thumbs.db");
		patterns.Append("desktop.ini");

		for (const std::string &pattern : fExcludeFilePatterns)
		{
			patterns.Append(pattern.c_str());
		}

		fs::create_directories(assetsDirectory);

		// CopyDirectoryTree() joins paths wrongly when this ends with a slash
		const std::string sourceDirectory = TrimTrailingSlashes(params.GetSrcDir());

		CopyDirectoryTreeSettings copySettings{};
		copySettings.ParamsPointer = &params;
		copySettings.SourceDirectoryPath = sourceDirectory.c_str();
		copySettings.DestinationDirectoryPath = assetsDirectory.c_str();
		copySettings.ExcludeFilePatternArray = &patterns;
		return CopyDirectoryTree(copySettings);
	}

	void Win32AppPackager::OnReadingBuildSettings(lua_State *L, int index)
	{
		fExcludeFilePatterns.clear();

		lua_getfield(L, index, "excludeFiles");
		if (lua_istable(L, -1))
		{
			const int excludeFilesIndex = lua_gettop(L);
			AppendPatterns(L, excludeFilesIndex, "all", fExcludeFilePatterns);
			AppendPatterns(L, excludeFilesIndex, "win32", fExcludeFilePatterns);
		}
		lua_pop(L, 1);
	}
}
