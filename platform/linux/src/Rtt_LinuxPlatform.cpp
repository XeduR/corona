//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Core/Rtt_FileSystem.h"
#include "Rtt_GPUStream.h"
#include "Rtt_LuaContext.h"
#include "Rtt_LuaLibNative.h"
#include "Rtt_Runtime.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_LinuxAudioPlayer.h"
#include "Rtt_LinuxAudioRecorder.h"
#include "Rtt_LinuxBitmap.h"
#include "Rtt_LinuxEventSound.h"
//#include "Rtt_LinuxFBConnect.h"
#include "Rtt_LinuxFont.h"
#include "Rtt_LinuxImageProvider.h"
//#include "Rtt_LinuxMapViewObject.h"
#include "Rtt_LinuxScreenSurface.h"
#include "Rtt_LinuxSoundMixer.h"
//#include "Rtt_LinuxStoreProvider.h"
#include "Rtt_LinuxTextBoxObject.h"
#include "Rtt_LinuxVideoObject.h"
#include "Rtt_LinuxVideoPlayer.h"
#include "Rtt_LinuxVideoProvider.h"
#include "Rtt_LinuxWebPopup.h"
#include "Rtt_LinuxWebProcess.h"
#include "Rtt_LinuxWebView.h"
#include "Rtt_LinuxContainer.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_PreferenceCollection.h"
#include "Rtt_Freetype.h"
#include <pwd.h>
#include <algorithm>
#include <errno.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits.h>
#include <sstream>
#include <stdlib.h>
#include <string.h>
#include <system_error>
#include <unistd.h>

using namespace std;

namespace Rtt
{
	LinuxPlatform::LinuxPlatform(const char* resourceDir, const char* documentsDir, const char* temporaryDir,
		const char* cachesDir, const char* systemCachesDir, const char* skinDir, const char* installDir)
		: fAllocator(Rtt_AllocatorCreate()),
		fDevice(*fAllocator),
		fSoundMixer(NULL),
		fAudioPlayer(NULL),
		fVideoPlayer(NULL),
		fImageProvider(NULL),
		fVideoProvider(NULL),
		fWebPopup(NULL),
		fWebProcess(NULL),
		fResourceDir(fAllocator),
		fProjectResourceDir(fAllocator),
		fDocumentsDir(fAllocator),
		fTemporaryDir(fAllocator),
		fCachesDir(fAllocator),
		fSystemCachesDir(fAllocator),
		fInstallDir(fAllocator),
		fSkinDir(fAllocator),
		fStoreProvider(NULL),
		fFBConnect(NULL),
		fScreenSurface(NULL)
	{
		fResourceDir.Set(resourceDir);
		fProjectResourceDir.Set(resourceDir);
		fDocumentsDir.Set(documentsDir);
		fTemporaryDir.Set(temporaryDir);
		fCachesDir.Set(cachesDir);
		fSystemCachesDir.Set(systemCachesDir);
		fSkinDir.Set(skinDir);
		fInstallDir.Set(installDir);
		fStatusBarMode = MPlatform::StatusBarMode::kTranslucentStatusBar;

		// The project that ran before in the Simulator may have left it off.
		SetIdleTimer(true);
	}

	LinuxPlatform::~LinuxPlatform()
	{
		Rtt_DELETE(fFBConnect);
		Rtt_DELETE(fStoreProvider);
		Rtt_DELETE(fWebPopup);
		Rtt_DELETE(fWebProcess);
		Rtt_DELETE(fVideoPlayer);
		Rtt_DELETE(fAudioPlayer);
		Rtt_DELETE(fSoundMixer);
		Rtt_DELETE(fImageProvider);
		Rtt_DELETE(fVideoProvider);

		// it will be deleted in Rtt_Display by Rtt_DELETE( fTarget );
		//Rtt_DELETE(fScreenSurface);
	}

	MPlatformDevice& LinuxPlatform::GetDevice() const
	{
		return const_cast<LinuxDevice&>(fDevice);
	}

	PlatformSurface* LinuxPlatform::CreateScreenSurface() const
	{
		Rtt_ASSERT(fScreenSurface == NULL);
		fScreenSurface = Rtt_NEW(fAllocator, LinuxScreenSurface());
		return fScreenSurface;
	}

	PlatformSurface* LinuxPlatform::CreateOffscreenSurface(const PlatformSurface& parent) const
	{
		return Rtt_NEW(fAllocator, LinuxOffscreenSurface(parent));
	}

	int LinuxPlatform::CanOpenURL(const char* url) const
	{
		return ::CanOpenURL(url);
	}

	bool LinuxPlatform::OpenURL(const char* url) const
	{
		return ::OpenURL(url);
	}

	PlatformVideoPlayer* LinuxPlatform::GetVideoPlayer(const Rtt::ResourceHandle<lua_State>& handle) const
	{
		if (!fVideoPlayer)
		{
			fVideoPlayer = Rtt_NEW(&GetAllocator(), LinuxVideoPlayer(handle));
		}

		return fVideoPlayer;
	}

	PlatformImageProvider* LinuxPlatform::GetImageProvider(const Rtt::ResourceHandle<lua_State>& handle) const
	{
		if (!fImageProvider)
		{
			fImageProvider = Rtt_NEW(&GetAllocator(), LinuxImageProvider(handle));
		}

		return fImageProvider;
	}

	PlatformVideoProvider* LinuxPlatform::GetVideoProvider(const Rtt::ResourceHandle<lua_State>& handle) const
	{
		if (!fVideoProvider)
		{
			fVideoProvider = Rtt_NEW(fAllocator, LinuxVideoProvider(handle));
		}

		return fVideoProvider;
	}

	PlatformStoreProvider* LinuxPlatform::GetStoreProvider(const ResourceHandle<lua_State>& handle) const
	{
		return NULL;
	}

	void LinuxPlatform::SetIdleTimer(bool enabled) const
	{
		if (enabled)
		{
			SDL_EnableScreenSaver();
		}
		else
		{
			SDL_DisableScreenSaver();
		}
	}

	bool LinuxPlatform::GetIdleTimer() const
	{
		return SDL_IsScreenSaverEnabled();
	}

	NativeAlertRef LinuxPlatform::ShowNativeAlert(const char* title, const char* msg, const char** buttonLabels, U32 numButtons, LuaResource* resource) const
	{
		return app->ShowNativeAlert(title, msg, buttonLabels, numButtons, resource);
	}

	void LinuxPlatform::CancelNativeAlert(NativeAlertRef alert, S32 index) const
	{
		// Lua counts the buttons from one.
		app->CancelNativeAlert(alert, index - 1);
	}

	Rtt_Allocator& LinuxPlatform::GetAllocator() const
	{
		return *fAllocator;
	}

	RenderingStream* LinuxPlatform::CreateRenderingStream(bool antialias) const
	{
		RenderingStream* result = Rtt_NEW(fAllocator, GPUStream(fAllocator));
		result->SetProperty(RenderingStream::kFlipHorizontalAxis, true);
		return result;
	}

	PlatformTimer* LinuxPlatform::CreateTimerWithCallback(MCallback& callback) const
	{
		return Rtt_NEW(fAllocator, LinuxTimer(callback));
	}

	PlatformBitmap* LinuxPlatform::CreateBitmap(const char* path, bool convertToGrayscale) const
	{
		PlatformBitmap* result = NULL;

		if (path)
		{
			if (convertToGrayscale)
			{
				result = Rtt_NEW(&GetAllocator(), LinuxMaskFileBitmap(GetAllocator(), path));
			}
			else
			{
				result = Rtt_NEW(&GetAllocator(), LinuxFileBitmap(GetAllocator(), path));
			}
		}

		if (result && result->GetFormat() == PlatformBitmap::kUndefined)
		{
			// failed to load bitmap
			Rtt_DELETE(result);
			result = NULL;
		}

		return result;
	}

	bool LinuxPlatform::FileExists(const char* filename) const
	{
		// Validate.
		if (Rtt_StringIsEmpty(filename))
		{
			return false;
		}

		// Determine if the given file name exists.
		bool fileExists = false;
		FILE* file = fopen(filename, "r");

		if (file)
		{
			fileExists = true;
			fclose(file);
		}

		return fileExists;
	}

	void LinuxPlatform::PathForFile(const char* filename, MPlatform::Directory baseDir, U32 flags, String& result) const
	{
		// Initialize result to an empty string in case the file was not found.
		result.Set(NULL);

		// Where the file is expected first
		string expectedPath;

		// Fetch the path for the given file.
		if (filename && strstr(filename, "://"))
		{
			// The given file name is a URL.
			// Accept it as is and ignore the base directory.
			result.Set(filename);
		}
		else
		{
			// Create an absolute path by appending the file name to the base directory.
			switch (baseDir)
			{
			case MPlatform::kResourceDir:
			case MPlatform::kSystemResourceDir:
			{
				PathForFile(filename, fResourceDir.GetString(), result);

				// Without a file name, the caller wants the directory.
				if (Rtt_StringIsEmpty(filename))
				{
					break;
				}

				flags |= MPlatform::kTestFileExists;

				if (!FileExists(result.GetString()))
				{
					expectedPath = result.GetString();
					string resourcesDir(fInstallDir.GetString());
					resourcesDir += "/Resources";
					PathForFile(filename, resourcesDir.c_str(), result);

					if (!FileExists(result.GetString()))
					{
						PathForFile(filename, MPlatform::kPluginsDir, MPlatform::kDefaultPathFlags, result);
					}
				}
				break;
			}

			case MPlatform::kProjectResourceDir:
			{
				PathForFile(filename, fProjectResourceDir.GetString(), result);
				break;
			}

			case MPlatform::kCachesDir:
			{
				PathForFile(filename, fCachesDir.GetString(), result);
				break;
			}

			case MPlatform::kSystemCachesDir:
			{
				PathForFile(filename, fSystemCachesDir.GetString(), result);
				break;
			}

			case MPlatform::kTmpDir:
			{
				PathForFile(filename, fTemporaryDir.GetString(), result);
				break;
			}

			case MPlatform::kPluginsDir:
			{
				std::string pluginPath;

#ifdef Rtt_SIMULATOR
				pluginPath = GetHomePath();
				pluginPath.append("/.Solar2D/Plugins");
#else
				pluginPath = GetStartupPath(NULL);
#endif

				PathForFile(filename, pluginPath.c_str(), result);
				break;
			}

			case MPlatform::kSkinResourceDir:
			{
				PathForFile(filename, fSkinDir.GetString(), result);
				break;
			}

			case MPlatform::kUserSkinsDir:
			{
				PathForFile(filename, GetUserSkinsPath().c_str(), result);
				break;
			}

			case MPlatform::kDocumentsDir:
			default:
				PathForFile(filename, fDocumentsDir.GetString(), result);
				break;
			}
		}

		// Check if the file exists, if enabled.
		// Result will be set to an empty string if the file could not be found.
		if (flags & MPlatform::kTestFileExists)
		{
			if (FileExists(result.GetString()) == false)
			{
				if (expectedPath.empty() && !result.IsEmpty())
				{
					expectedPath = result.GetString();
				}

				const string otherPath = expectedPath.empty() ? expectedPath : fLetterCase.FindFile(expectedPath);

				if (!otherPath.empty())
				{
					Rtt_LogException("WARNING: case of filename '%s' differs on disk, where it is '%s'\n", expectedPath.c_str(), otherPath.c_str());
				}

				result.Set(NULL);
			}
		}
	}

	string LinuxPlatform::GetPagePath(const string& name, MPlatform::Directory baseDir) const
	{
		String path(fAllocator);
		const size_t suffix = name.find_first_of("?#");

		if (suffix != string::npos)
		{
			PathForFile(name.substr(0, suffix).c_str(), baseDir, MPlatform::kTestFileExists, path);

			if (!path.IsEmpty())
			{
				return path.GetString() + name.substr(suffix);
			}
		}

		PathForFile(name.c_str(), baseDir, MPlatform::kDefaultPathFlags, path);
		return path.IsEmpty() ? name : path.GetString();
	}

	void LinuxPlatform::SetProjectResourceDirectory(const char* filename)
	{
		fProjectResourceDir.Set(filename);
	}

	void LinuxPlatform::SetSkinResourceDirectory(const char* filename)
	{
		fSkinDir.Set(filename);
	}

	void LinuxPlatform::PathForFile(const char* filename, const char* baseDir, String& result) const
	{
		result.Set(NULL);

		if (!Rtt_StringIsEmpty(filename))
		{
			// Append absolute path to the given directory.
			result.Append(baseDir);

			// Append directory separator, if not already there.
			size_t npl = strlen(result.GetString());

			if (npl > 0 && result.GetString()[npl - 1] != '/')
			{
				result.Append("/");
			}

			// Append the file name.
			result.Append(filename);
		}
		else
		{
			// File name not provided. So, just provide the directory path.
			result.Set(baseDir);
		}
	}

	void LinuxPlatform::HttpPost(const char* url, const char* key, const char* value) const
	{
		// Rtt_ASSERT_NOT_IMPLEMENTED();
	}

	PlatformEventSound* LinuxPlatform::CreateEventSound(const ResourceHandle<lua_State>& handle, const char* filePath) const
	{
		LinuxEventSound* sound = Rtt_NEW(fAllocator, LinuxEventSound(handle, GetSoundMixer(handle)));
		sound->Load(filePath);
		return sound;
	}

	void LinuxPlatform::ReleaseEventSound(PlatformEventSound* soundID) const
	{
		// Lua collects the sound of media.playEventSound( fileName ) while it plays.
		if (soundID)
		{
			soundID->ReleaseOnComplete();
		}
	}

	void LinuxPlatform::PlayEventSound(PlatformEventSound* soundID) const
	{
		soundID->Play();
	}

	PlatformAudioPlayer* LinuxPlatform::GetAudioPlayer(const ResourceHandle<lua_State>& handle) const
	{
		if (!fAudioPlayer)
		{
			fAudioPlayer = Rtt_NEW(fAllocator, LinuxAudioPlayer(handle, GetSoundMixer(handle)));
		}

		return fAudioPlayer;
	}

	LinuxSoundMixer& LinuxPlatform::GetSoundMixer(const ResourceHandle<lua_State>& handle) const
	{
		if (!fSoundMixer)
		{
			fSoundMixer = Rtt_NEW(fAllocator, LinuxSoundMixer(*LuaContext::GetRuntime(handle.Dereference())));
		}

		return *fSoundMixer;
	}

	PlatformAudioRecorder* LinuxPlatform::CreateAudioRecorder(const Rtt::ResourceHandle<lua_State>& handle, const char* filePath) const
	{
		return Rtt_NEW(fAllocator, LinuxAudioRecorder(handle, *fAllocator, filePath));
	}

	void LinuxPlatform::RaiseError(MPlatform::Error e, const char* reason) const
	{
		const char kNull[] = "(null)";

		if (!reason)
		{
			reason = kNull;
		}

		Rtt_TRACE(("MPlatformFactory error(%d): %s\n", e, kNull));
	}

	// The formats Windows accepts in media.save().
	static bool IsImageFile(const char* filePath)
	{
		static const string kSignatures[] = { "\x89PNG", "\xFF\xD8\xFF", "GIF8", "BM", string("II*\0", 4), string("MM\0*", 4) };

		char start[4] = {};
		ifstream file(filePath, ios::binary);
		file.read(start, sizeof(start));

		const string found(start, (size_t)file.gcount());

		for (const string& signature : kSignatures)
		{
			if (found.compare(0, signature.length(), signature) == 0)
			{
				return true;
			}
		}

		return false;
	}

	// Calls save( path ) with "Picture 1", "Picture 2" and so on, until it succeeds or fails for another reason than a taken name.
	static bool SaveToPhotoLibrary(const string& extension, const function<bool(const filesystem::path&, error_code&)>& save)
	{
		static const int kMaxPictures = 10000;

#ifdef Rtt_AUTHORING_SIMULATOR
		const string appName = "Solar2D Simulator";
#else
		const string appName = app->GetAppName();
#endif

		const filesystem::path folder = filesystem::path(GetPicturesPath()) / appName;
		error_code error;
		filesystem::create_directories(folder, error);

		for (int index = 1; !error && index <= kMaxPictures; ++index)
		{
			const filesystem::path target = folder / ("Picture " + to_string(index) + extension);

			if (save(target, error))
			{
				return true;
			}

			if (error == errc::file_exists)
			{
				error.clear();
			}
		}

		Rtt_LogException("WARNING: The picture could not be saved to '%s'. %s\n", folder.c_str(), error.message().c_str());
		return false;
	}

	bool LinuxPlatform::SaveImageToPhotoLibrary(const char* filePath) const
	{
		if (!IsImageFile(filePath))
		{
			Rtt_LogException("WARNING: media.save() cannot save '%s', because it is not an image.\n", filePath);
			return false;
		}

		return SaveToPhotoLibrary(filesystem::path(filePath).extension().string(), [filePath](const filesystem::path& target, error_code& error)
		{
			return filesystem::copy_file(filePath, target, error);
		});
	}

	bool LinuxPlatform::SaveBitmap(PlatformBitmap* bitmap, const char* filePath, float jpegQuality) const
	{
		return LinuxBaseBitmap::SaveBitmap(fAllocator, bitmap, filePath);
	}

	bool LinuxPlatform::AddBitmapToPhotoLibrary(PlatformBitmap* bitmap) const
	{
		return SaveToPhotoLibrary(".png", [this, bitmap](const filesystem::path& target, error_code& error)
		{
			if (filesystem::exists(target, error))
			{
				error = make_error_code(errc::file_exists);
				return false;
			}

			if (!SaveBitmap(bitmap, target.c_str(), 1.0f))
			{
				error = make_error_code(errc::io_error);
				return false;
			}

			return true;
		});
	}

	void LinuxPlatform::SetStatusBarMode(MPlatform::StatusBarMode newValue) const
	{
		fStatusBarMode = newValue;
	}

	MPlatform::StatusBarMode LinuxPlatform::GetStatusBarMode() const
	{
		return fStatusBarMode;
	}

	int LinuxPlatform::GetStatusBarHeight() const
	{
		return app->IsRunningOnSimulator() ? 20 : 0;
	}

	int LinuxPlatform::GetTopStatusBarHeightPixels() const
	{
		return GetStatusBarHeight();
	}

	int LinuxPlatform::GetBottomStatusBarHeightPixels() const
	{
		return 0;
	}

	int LinuxPlatform::SetSync(lua_State* L) const
	{
		return 0;
	}

	int LinuxPlatform::GetSync(lua_State* L) const
	{
		return 0;
	}

	void LinuxPlatform::BeginRuntime(const Runtime& runtime) const
	{
	}

	void LinuxPlatform::EndRuntime(const Runtime& runtime) const
	{
	}

	PlatformExitCallback* LinuxPlatform::GetExitCallback()
	{
		return app->GetExitCallback();
	}

	bool LinuxPlatform::RequestSystem(lua_State* L, const char* actionName, int optionsIndex) const
	{
		if (Rtt_StringCompareNoCase(actionName, "exitApplication") == 0)
		{
			const DeviceConfig* device = app->GetSimulatedDevice();

			if (!device)
			{
				PushEvent(SDL_QUIT);
				return true;
			}

			if (device->supportsExitRequests)
			{
				Rtt_Log("native.requestExit() called - application will close\n");
				app->PushProjectEvent(sdl::OnCloseProject);
				return true;
			}

			CoronaLuaError(L, "native.requestExit() is not supported on device \"%s\".", device->displayName.GetString());
			return false;
		}

		CoronaLuaError(L, "system.request() was given unknown command \"%s\".", actionName);
		return false;
	}

	void LinuxPlatform::RuntimeErrorNotification(const char* errorType, const char* message, const char* stacktrace) const
	{
		char** data = new char* [3];
		data[0] = strdup(errorType ? errorType : "");
		data[1] = strdup(message ? message : "");
		data[2] = strdup(stacktrace ? stacktrace : "");
		app->PushProjectEvent(sdl::OnRuntimeError, data);
	}

	const MCrypto& LinuxPlatform::GetCrypto() const
	{
		return fCrypto;
	}

	static string ToString(const String& text)
	{
		return text.GetString() ? text.GetString() : "";
	}

	void LinuxPlatform::GetPreference(Category category, Rtt::String* value) const
	{
		// Validate.
		if (value == NULL)
		{
			return;
		}

		// Fetch the requested preference value.
		string result;
		const DeviceConfig* device = app->GetSimulatedDevice();

		switch (category)
		{
		case kLocaleLanguage:
			result = GetUserLocale().language;
			break;
		case kLocaleCountry:
			result = GetUserLocale().country;
			break;
		case kLocaleIdentifier:
		case kUILanguage:
		{
			result = GetUserLocale().GetIdentifier();
			break;
		}
		case kDefaultStatusBarFile:
			result = device ? ToString(device->statusBarDefaultFile) : "";
			break;
		case kDarkStatusBarFile:
			result = device ? ToString(device->statusBarBlackFile) : "";
			break;
		case kTranslucentStatusBarFile:
			result = device ? ToString(device->statusBarTranslucentFile) : "";
			break;
		case kLightTransparentStatusBarFile:
			result = device ? ToString(device->statusBarLightTransparentFile) : "";
			break;
		case kDarkTransparentStatusBarFile:
			result = device ? ToString(device->statusBarDarkTransparentFile) : "";
			break;
		case kScreenDressingFile:
			result = device ? ToString(device->screenDressingFile) : "";
			break;
		case kStatusBarHeight:
			result = device && device->statusBarHeight > 0 ? to_string(device->statusBarHeight) : "";
			break;
		case kScreenNaturalOrientation:
			result = device && device->naturalOrientation != DeviceOrientation::kUpright ? DeviceOrientation::StringForType(device->naturalOrientation) : "";
			break;
		case kSubscription:
			break;
		default:
			//Rtt_ASSERT_NOT_REACHED();
			break;
		}

		// Copy the requested preference string to the given value.
		// Set's value to NULL (an empty string) if the given preference is not supported.
		value->Set(result.c_str());
	}

	void LinuxPlatform::SetActivityIndicator(bool visible) const
	{
		app->SetActivityIndicator(visible);
	}

	LinuxWebProcess& LinuxPlatform::UseWebProcess() const
	{
		if (!fWebProcess)
		{
			fWebProcess = new LinuxWebProcess(string(fSystemCachesDir.GetString()) + "/WebView");
		}
		return *fWebProcess;
	}

	PlatformWebPopup* LinuxPlatform::GetWebPopup() const
	{
		if (!fWebPopup)
		{
			fWebPopup = new LinuxWebPopup(UseWebProcess());
		}
		return fWebPopup;
	}

	bool LinuxPlatform::CanShowPopup(const char* name) const
	{
		return false;
	}

	bool LinuxPlatform::ShowPopup(lua_State* L, const char* name, int optionsIndex) const
	{
		return false;
	}

	bool LinuxPlatform::HidePopup(const char* name) const
	{
		return false;
	}

	PlatformDisplayObject* LinuxPlatform::CreateNativeTextBox(const Rect& bounds) const
	{
		return new LinuxTextBoxObject(bounds, false);
	}

	PlatformDisplayObject* LinuxPlatform::CreateNativeTextField(const Rect& bounds) const
	{
		return new LinuxTextBoxObject(bounds, true);
	}

	void LinuxPlatform::SetKeyboardFocus(PlatformDisplayObject* object) const
	{
		// The Lua function passes on every display object, also those the engine draws itself.
		if (object && !app->IsNativeObject(object))
		{
			Rtt_LogException("WARNING: native.setKeyboardFocus() was given an object that is not a native text field or text box.\n");
			return;
		}

		app->SetNativeFocus(static_cast<LinuxDisplayObject*>(object));
	}

	PlatformDisplayObject* LinuxPlatform::CreateNativeMapView(const Rect& bounds) const
	{
		return NULL;
	}

	PlatformDisplayObject* LinuxPlatform::CreateNativeWebView(const Rect& bounds) const
	{
		return new LinuxWebView(UseWebProcess(), bounds);
	}

	PlatformDisplayObject* LinuxPlatform::CreateNativeVideo(const Rect& bounds) const
	{
		return Rtt_NEW(&GetAllocator(), LinuxVideoObject(bounds));
	}

	PlatformDisplayObject* LinuxPlatform::GetNativeDisplayObjectById(const int objectId) const
	{
		return NULL;
	}

	// For a device whose skin names no font size, as in the Windows Simulator
	static const float kFallbackFontSize = 16;

	Rtt_Real LinuxPlatform::GetStandardFontSize() const
	{
		const DeviceConfig* device = app->GetSimulatedDevice();

		if (!device)
		{
			return kDesktopFontSize;
		}

		return device->defaultFontSize >= 1 ? device->defaultFontSize : kFallbackFontSize;
	}

	float LinuxPlatform::GetSimulatorZoomScale() const
	{
		return app->GetContext() ? app->GetContext()->GetZoomScale() : 1;
	}

	S32 LinuxPlatform::GetFontNames(lua_State* L, int index) const
	{
		vector<string> families = glyph_freetype_provider::getInstalledFamilies();

		for (size_t i = 0; i < families.size(); i++)
		{
			lua_pushstring(L, families[i].c_str());
			lua_rawseti(L, index, i + 1);
		}

		return (S32)families.size();
	}

	PlatformFont* LinuxPlatform::CreateFont(PlatformFont::SystemFont fontType, Rtt_Real size) const
	{
		return Rtt_NEW(fAllocator, LinuxFont(*fAllocator, fontType, size));
	}

	PlatformFont* LinuxPlatform::CreateFont(const char* fontName, Rtt_Real size) const
	{
		// A font that is not in a file has a name without one of these endings.
		if (fontName && (Rtt_StringEndsWithNoCase(fontName, ".ttf") || Rtt_StringEndsWithNoCase(fontName, ".otf") || Rtt_StringEndsWithNoCase(fontName, ".ttc")))
		{
			String path(fAllocator);
			PathForFile(fontName, MPlatform::kResourceDir, MPlatform::kTestFileExists, path);
		}

		bool isBold = false;
		return Rtt_NEW(fAllocator, LinuxFont(*fAllocator, fontName, size, isBold));
	}

	void LinuxPlatform::SetTapDelay(Rtt_Real delay) const
	{
		// todo:
	}

	Rtt_Real LinuxPlatform::GetTapDelay() const
	{
		return 1.0f;
	}

	PlatformFBConnect* LinuxPlatform::GetFBConnect() const
	{
		return 0;
	}

	void* LinuxPlatform::CreateAndScheduleNotification(lua_State* L, int index) const
	{
		return NULL;
	}

	void LinuxPlatform::ReleaseNotification(void* notificationId) const
	{
	}

	void LinuxPlatform::CancelNotification(void* notificationId) const
	{
		if (notificationId == NULL)
		{
			//TODO: Cancel all notifications.
		}
		else
		{
			//TODO: Cancel the given notification by its ID.
		}
	}

	void LinuxPlatform::FlurryInit(const char* applicationKey) const
	{
	}

	void LinuxPlatform::FlurryEvent(const char* eventId) const
	{
	}

	void LinuxPlatform::SetNativeProperty(lua_State* L, const char* key, int valueIndex) const
	{
		// Validate arguments.
		if (!L || Rtt_StringIsEmpty(key) || !valueIndex)
		{
			return;
		}

		// Handle the given property value.
		// The Simulator's window does not belong to the project.
		LinuxAppWindow* window = app->GetContext()->GetAppWindow();

		if (Rtt_StringCompare(key, "windowMode") == 0)
		{
			if (window && lua_type(L, valueIndex) == LUA_TSTRING)
			{
				const char* modeName = lua_tostring(L, valueIndex);
				const NativeWindowMode* mode = NativeWindowMode::FromStringId(modeName);

				if (!mode)
				{
					Rtt_LogException("native.setProperty() was given an invalid \"windowMode\" value name: %s", modeName);
					return;
				}

				window->SetMode(*mode);
				app->GetContext()->UpdateSurfaceSize();
			}
		}
		else if (Rtt_StringCompare(key, "windowSize") == 0)
		{
			if (window && lua_type(L, valueIndex) == LUA_TTABLE)
			{
				int width;
				int height;
				window->GetNormalSize(&width, &height);

				lua_getfield(L, valueIndex, "width");
				if (lua_type(L, -1) == LUA_TNUMBER)
				{
					width = (int)lua_tointeger(L, -1);
				}
				lua_pop(L, 1);

				lua_getfield(L, valueIndex, "height");
				if (lua_type(L, -1) == LUA_TNUMBER)
				{
					height = (int)lua_tointeger(L, -1);
				}
				lua_pop(L, 1);

				window->SetNormalSize(width, height);
				app->GetContext()->UpdateSurfaceSize();
			}
		}
		// window title text
		else if (Rtt_StringCompare(key, "windowTitleText") == 0)
		{
			if (window && lua_type(L, valueIndex) == LUA_TSTRING)
			{
				app->SetTitle(lua_tostring(L, valueIndex));
			}
		}
		// mouse cursor
		else if (Rtt_StringCompare(key, "mouseCursorVisible") == 0)
		{
			const DeviceConfig* device = app->GetSimulatedDevice();

			if (device)
			{
				CoronaLuaWarning(L, "native.setProperty(\"%s\") is not supported on device: \"%s\"", key, device->displayName.GetString());
			}
			else if (lua_type(L, valueIndex) == LUA_TBOOLEAN)
			{
				app->SetCursorVisible(lua_toboolean(L, valueIndex));
			}
			else
			{
				CoronaLuaWarning(L, "native.setProperty(\"%s\") was given an invalid value type.", key);
			}
		}
		// mouse cursor type
		else if (Rtt_StringCompare(key, "mouseCursor") == 0)
		{
			if (lua_type(L, valueIndex) == LUA_TSTRING)
			{
				app->SetCursor(lua_tostring(L, valueIndex));
			}
			else
			{
				CoronaLuaWarning(L, "native.setProperty(\"%s\") was given an invalid cursor style.", key);
			}
		}
		else if (Rtt_StringCompare(key, "simulatorDemoMode") == 0)
		{
			// plugin.simDemoMode sets it. An app has no menu to hide.
			if (app->IsRunningOnSimulator() && lua_toboolean(L, valueIndex))
			{
				app->PushProjectEvent(sdl::OnStartDemoMode);
			}
		}
	}

	int LinuxPlatform::PushNativeProperty(lua_State* L, const char* key) const
	{
		// Validate.
		if (!L)
		{
			return 0;
		}

		int pushedValues = 0;

		// Push the requested native property information to Lua.
		LinuxAppWindow* window = app->GetContext()->GetAppWindow();

		if (Rtt_StringCompare(key, "windowTitleText") == 0)
		{
			if (window)
			{
				lua_pushstring(L, app->GetTitle().c_str());
				pushedValues = 1;
			}
		}
		else if (Rtt_StringCompare(key, "windowMode") == 0)
		{
			if (window)
			{
				lua_pushstring(L, window->GetMode().GetStringId());
				pushedValues = 1;
			}
		}
		else if (Rtt_StringCompare(key, "mouseCursorVisible") == 0)
		{
			const DeviceConfig* device = app->GetSimulatedDevice();

			if (!device || device->supportsMouse)
			{
				lua_pushboolean(L, app->IsCursorVisible());
				pushedValues = 1;
			}
			else
			{
				CoronaLuaWarning(L, "native.getProperty(\"%s\") is not supported on device: \"%s\"", key, device->displayName.GetString());
			}
		}
		else
		{
			// The given key is unknown. Log a warning.
			if (Rtt_StringIsEmpty(key))
			{
				Rtt_LogException("native.getProperty() was given a nil or empty string key.");
			}
			else
			{
				Rtt_LogException("native.getProperty() was given unknown key: %s", key);
			}
		}

		// Push nil if given a key that is unknown on this platform.
		if (pushedValues <= 0)
		{
			lua_pushnil(L);
			pushedValues = 1;
		}

		// Return the number of values pushed into Lua.
		return pushedValues;
	}

	int LinuxPlatform::PushSystemInfo(lua_State* L, const char* key) const
	{
		// Validate.
		if (!L)
		{
			return 0;
		}

		// Push the requested system information to Lua.
		if (Rtt_StringCompare(key, "appName") == 0)
		{
			// Fetch the application's name.
			lua_pushstring(L, app->GetAppName().c_str());
		}
		else if (Rtt_StringCompare(key, "appVersionString") == 0)
		{
			// The version is unknown to the Simulator.
			lua_pushstring(L, app->IsRunningOnSimulator() ? "" : app->GetVersion().c_str());
		}
		else if (Rtt_StringCompare(key, "bundleID") == 0)
		{
			// The same placeholder as in Windows apps, which have no bundle ID either
			lua_pushstring(L, "com.coronalabs.NewApp");
		}
		else if (Rtt_StringCompare(key, "isoCountryCode") == 0)
		{
			// Fetch the ISO 3166-1 country code.
			lua_pushstring(L, GetUserLocale().country.c_str());
		}
		else if (Rtt_StringCompare(key, "isoLanguageCode") == 0)
		{
			// Fetch the ISO 639 language code with an ISO 15924 script code appended to it if available.
			// Note: This will return a 3 letter ISO 639-2 code if current language is not in the 2 letter ISO 639-1 standard.
			//       For example, this can happen with the Hawaiian language, which will return "haw".
			string languageTag = GetUserLocale().GetLanguageTag();
			transform(languageTag.begin(), languageTag.end(), languageTag.begin(), ::tolower);
			lua_pushstring(L, languageTag.c_str());
		}
		else if (Rtt_StringCompare(key, "foldState") == 0 && app->GetSimulatedDevice() && app->GetSimulatedDevice()->isFoldable)
		{
			lua_pushstring(L, FoldEvent::StringForState(app->GetSimulatedDevice()->isUnfolded ? FoldEvent::kOpen : FoldEvent::kClosed));
		}
		else
		{
			// Push nil if given a key that is unknown on this platform.
			lua_pushnil(L);
		}

		// Return the number of values pushed into Lua.
		return 1;
	}

	void LinuxPlatform::NetworkBaseRequest(lua_State* L, const char* url, const char* method, LuaResource* listener, int paramsIndex, const char* path) const
	{
	}

	void LinuxPlatform::NetworkRequest(lua_State* L, const char* url, const char* method, LuaResource* listener, int paramsIndex) const
	{
		NetworkBaseRequest(L, url, method, listener, paramsIndex, NULL);
	}

	void LinuxPlatform::NetworkDownload(lua_State* L, const char* url, const char* method, LuaResource* listener, int paramsIndex, const char* filename, MPlatform::Directory baseDir) const
	{
		Runtime& runtime = *LuaContext::GetRuntime(L);
		const MPlatform& platform = runtime.Platform();

		String filePath(runtime.GetAllocator());
		platform.PathForFile(filename, baseDir, MPlatform::kDefaultPathFlags, filePath);
		NetworkBaseRequest(L, url, method, listener, paramsIndex, filePath.GetString());
	}

	PlatformReachability* LinuxPlatform::NewReachability(const ResourceHandle<lua_State>& handle, PlatformReachability::PlatformReachabilityType type, const char* address) const
	{
		return Rtt_NEW(fAllocator, PlatformReachability(handle, type, address));
	}

	bool LinuxPlatform::SupportsNetworkStatus() const
	{
		return false;
	}

	PlatformBitmap* LinuxPlatform::CreateBitmapMask(const char str[], const PlatformFont& font, Real w, Real h, const char alignment[], Real& baselineOffset) const
	{
		return Rtt_NEW(&GetAllocator(), LinuxTextBitmap(GetAllocator(), str, font, (int)(w + 0.5f), (int)(h + 0.5f), alignment, baselineOffset));
	}

	FontMetricsMap LinuxPlatform::GetFontMetrics(const PlatformFont& font) const
	{
		FontMetricsMap ret;
		float ascent = 0;
		float descent = 0;
		float height = 0;
		float leading = 0;

		glyph_freetype_provider* gp = getGlyphProvider();
		if (gp)
		{
			gp->getMetrics(font.Name(), font.Size(), &ascent, &descent, &height, &leading);
		}

		ret["ascent"] = ascent;
		ret["descent"] = descent;
		ret["leading"] = leading;
		ret["height"] = height;
		return ret;
	}

	void LinuxPlatform::GetSafeAreaInsetsPixels(Rtt_Real& top, Rtt_Real& left, Rtt_Real& bottom, Rtt_Real& right) const
	{
		top = left = bottom = right = 0;

		const DeviceConfig* device = app->GetSimulatedDevice();

		if (!device)
		{
			return;
		}

		const DeviceOrientation::Type orientation = fDevice.GetOrientation();
		const bool isStatusBarVisible = fStatusBarMode != MPlatform::kHiddenStatusBar;

		if (!DeviceOrientation::IsSideways(orientation))
		{
			top = device->safeScreenInsetTop + (isStatusBarVisible ? device->safeScreenInsetStatusBar : 0);
			left = device->safeScreenInsetLeft;
			bottom = device->safeScreenInsetBottom;
			right = device->safeScreenInsetRight;
			return;
		}

		const bool isLandscapeLeft = orientation == DeviceOrientation::kSidewaysLeft;

		if (isLandscapeLeft && device->safeLandscapeLeftScreenInsetTop >= 0)
		{
			top = device->safeLandscapeLeftScreenInsetTop;
			left = Max(device->safeLandscapeLeftScreenInsetLeft, 0.0f);
			bottom = Max(device->safeLandscapeLeftScreenInsetBottom, 0.0f);
			right = Max(device->safeLandscapeLeftScreenInsetRight, 0.0f);
		}
		else
		{
			top = device->safeLandscapeScreenInsetTop;
			left = device->safeLandscapeScreenInsetLeft;
			bottom = device->safeLandscapeScreenInsetBottom;
			right = device->safeLandscapeScreenInsetRight;

			// The landscape insets of a skin are those of landscapeRight.
			if (isLandscapeLeft)
			{
				Swap(left, right);
			}
		}

		if (isStatusBarVisible)
		{
			(device->isLandscapeStatusBarInsetOnRight ? right : top) += device->safeLandscapeScreenInsetStatusBar;
		}
	}

	int LinuxPlatform::GetReservedRegionsPixels(ReservedRegion* outRegions, int maxCount) const
	{
	#ifdef Rtt_AUTHORING_SIMULATOR
		const DeviceConfig* device = app->GetSimulatedDevice();

		if (device && outRegions && maxCount > 0)
		{
			// The regions of a foldable device stay with the content in an orientation that the project does not support.
			const DeviceOrientation::Type orientation = device->isFoldable ? app->GetContext()->GetContentOrientation() : fDevice.GetOrientation();
			int count = PlatformSimulator::ReservedRegionsForOrientation(device->reservedRegions, orientation,
				Rtt_FloatToReal(device->screenWidth), Rtt_FloatToReal(device->screenHeight), outRegions, maxCount);

			bool isVertical = false;

			if (count < maxCount && device->GetHinge(orientation, outRegions[count], isVertical))
			{
				count++;
			}

			return count;
		}
	#endif

		return 0;
	}

	static bool IsPreferenceCategorySupported(const char* categoryName, string& errorMessage)
	{
		if (Rtt_StringCompare(categoryName, Preference::kCategoryNameApp) == 0 || Rtt_StringCompare(categoryName, Preference::kCategoryNameSimulator) == 0)
		{
			return true;
		}

		errorMessage = "Given unknown preference category name \"";
		errorMessage += categoryName ? categoryName : "";
		errorMessage += "\"";
		return false;
	}

	static string EscapePreferenceKey(const char* keyName)
	{
		string escapedKey;

		for (const char* c = keyName; *c != '\0'; c++)
		{
			if (*c == '/')
			{
				escapedKey += "%2F";
			}
			else if (*c == '%')
			{
				escapedKey += "%25";
			}
			else
			{
				escapedKey += *c;
			}
		}

		return escapedKey;
	}

	// Every preference is a file of its own. A key that is a file name is used as it is, after "category.".
	// Any other key follows "category:", escaped, or as a checksum when it is too long.
	static string GetPreferencePath(const String& directory, const char* categoryName, const char* keyName)
	{
		string fileName = string(categoryName) + "." + keyName;

		if (strpbrk(keyName, "/%") || fileName.length() > NAME_MAX)
		{
			fileName = string(categoryName) + ":" + EscapePreferenceKey(keyName);

			if (fileName.length() > NAME_MAX)
			{
				// It has no "%", so it never equals an escaped key.
				fileName = string(categoryName) + ":" + CalculateMD5(keyName);
			}
		}

		return string(directory.GetString()) + "/" + fileName;
	}

	// Early Linux builds saved keys with "/" or "%" under these names, which two keys can share. Empty for any other key.
	static string GetLegacyPreferencePath(const String& directory, const char* categoryName, const char* keyName)
	{
		if (!strpbrk(keyName, "/%"))
		{
			return "";
		}

		string fileName = string(categoryName) + "." + (strchr(keyName, '/') ? EscapePreferenceKey(keyName) : keyName);
		return fileName.length() > NAME_MAX ? "" : string(directory.GetString()) + "/" + fileName;
	}

	static PreferenceValue::StringResult GetStoredString(const PreferenceValue& value)
	{
		if (value.GetType() != PreferenceValue::kTypeFloatDouble)
		{
			return value.ToString();
		}

		// PreferenceValue::ToString() keeps six digits, which changes larger numbers.
		double number = value.ToFloatDouble().GetValue();
		string text;

		for (int precision = 15; precision <= 17 && (text.empty() || strtod(text.c_str(), NULL) != number); precision += 2)
		{
			ostringstream stream;
			stream.imbue(locale::classic());
			stream << setprecision(precision) << number;
			text = stream.str();
		}

		return PreferenceValue::StringResult::SucceededWith(Rtt_MakeSharedConstStdStringPtr(text.c_str()));
	}

	Preference::ReadValueResult LinuxPlatform::GetPreference(const char* categoryName, const char* keyName) const
	{
		string errorMessage;

		if (!IsPreferenceCategorySupported(categoryName, errorMessage))
		{
			return Preference::ReadValueResult::FailedWith(errorMessage.c_str());
		}

		if (Rtt_StringIsEmpty(keyName))
		{
			return Preference::ReadValueResult::kPreferenceNotFound;
		}

		ifstream file(GetPreferencePath(fSystemCachesDir, categoryName, keyName), ios::binary);

		if (!file)
		{
			string legacyPath = GetLegacyPreferencePath(fSystemCachesDir, categoryName, keyName);

			if (!legacyPath.empty())
			{
				file.clear();
				file.open(legacyPath, ios::binary);
			}
		}

		if (!file.is_open())
		{
			return Preference::ReadValueResult::kPreferenceNotFound;
		}

		string value((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
		return Preference::ReadValueResult::SucceededWith(PreferenceValue(Rtt_MakeSharedConstStdStringPtr(value.c_str(), value.length())));
	}

	OperationResult LinuxPlatform::SetPreferences(const char* categoryName, const PreferenceCollection& preferences) const
	{
		string errorMessage;

		if (!IsPreferenceCategorySupported(categoryName, errorMessage))
		{
			return OperationResult::FailedWith(errorMessage.c_str());
		}

		// Write every value to a temporary file first, so that a failure leaves all of the old values in place.
		vector<pair<string, string>> paths;

		for (int index = 0; index < preferences.GetCount() && errorMessage.empty(); index++)
		{
			auto preferencePointer = preferences.GetByIndex(index);

			if (!preferencePointer)
			{
				continue;
			}

			PreferenceValue::StringResult value = GetStoredString(preferencePointer->GetValue());

			if (value.HasFailed())
			{
				errorMessage = value.GetUtf8Message() ? value.GetUtf8Message() : "Failed to convert the value to a string.";
				break;
			}

			// Several instances of an app can write at the same time. Only the user can read the file that mkstemp() creates.
			string temporaryPath = string(fSystemCachesDir.GetString()) + "/~XXXXXX";
			int descriptor = mkstemp(&temporaryPath[0]);
			bool isWritten = false;

			if (descriptor >= 0)
			{
				paths.push_back(make_pair(temporaryPath, GetPreferencePath(fSystemCachesDir, categoryName, preferencePointer->GetKeyName())));

				FILE* file = fdopen(descriptor, "wb");
				size_t length = value.GetValue().NotNull() ? value.GetValue()->length() : 0;
				isWritten = length == 0 || fwrite(value.GetValue()->data(), 1, length, file) == length;
				isWritten = fclose(file) == 0 && isWritten;
			}

			if (!isWritten)
			{
				errorMessage = "Failed to write the preference \"";
				errorMessage += preferencePointer->GetKeyName();
				errorMessage += "\": ";
				errorMessage += strerror(errno);
			}
		}

		for (const auto& path : paths)
		{
			if (!errorMessage.empty())
			{
				unlink(path.first.c_str());
			}
			else if (rename(path.first.c_str(), path.second.c_str()) != 0)
			{
				errorMessage = "Failed to write " + path.second + ": " + strerror(errno);
				unlink(path.first.c_str());
			}
		}

		return errorMessage.empty() ? OperationResult::kSucceeded : OperationResult::FailedWith(errorMessage.c_str());
	}

	OperationResult LinuxPlatform::DeletePreferences(const char* categoryName, const char** keyNameArray, U32 keyNameCount) const
	{
		string errorMessage;

		if (!IsPreferenceCategorySupported(categoryName, errorMessage))
		{
			return OperationResult::FailedWith(errorMessage.c_str());
		}

		if (!keyNameArray)
		{
			return OperationResult::FailedWith("Key array cannot be null.");
		}

		for (U32 i = 0; i < keyNameCount; i++)
		{
			if (!keyNameArray[i])
			{
				continue;
			}

			string path = GetPreferencePath(fSystemCachesDir, categoryName, keyNameArray[i]);

			if (unlink(path.c_str()) != 0 && errno != ENOENT)
			{
				errorMessage = "Failed to delete " + path + ": " + strerror(errno);
			}

			string legacyPath = GetLegacyPreferencePath(fSystemCachesDir, categoryName, keyNameArray[i]);

			if (!legacyPath.empty() && unlink(legacyPath.c_str()) != 0 && errno != ENOENT)
			{
				errorMessage = "Failed to delete " + legacyPath + ": " + strerror(errno);
			}
		}

		return errorMessage.empty() ? OperationResult::kSucceeded : OperationResult::FailedWith(errorMessage.c_str());
	}

	void LinuxPlatform::Suspend() const
	{
	}

	void LinuxPlatform::Resume() const
	{
	}

	void LinuxPlatform::setWindow(void* ctx)
	{
		Rtt_ASSERT(fScreenSurface);
		fScreenSurface->setWindow(ctx);
	}

#ifdef Rtt_AUTHORING_SIMULATOR
	void LinuxPlatform::SetCursorForRect(const char* cursorName, int x, int y, int width, int height) const
	{
		if (Rtt_StringCompareNoCase(cursorName, "arrow") == 0)
		{
		}
		else if (Rtt_StringCompareNoCase(cursorName, "closedHand") == 0)
		{
		}
		else if (Rtt_StringCompareNoCase(cursorName, "openHand") == 0)
		{
		}
		else if (Rtt_StringCompareNoCase(cursorName, "crosshair") == 0)
		{
		}
		else if (Rtt_StringCompareNoCase(cursorName, "notAllowed") == 0)
		{
		}
		else if (Rtt_StringCompareNoCase(cursorName, "pointingHand") == 0)
		{
		}
		else
		{
			// Remove any rect with these bounds...
			return;
		}

		// Store the rectangle within the control's client area that the give mouse cursor should be displayed.
	}
#endif

}; // namespace Rtt
