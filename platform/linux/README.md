# Solar2D on Linux

How to build the Solar2D Simulator from source on Linux, and how to build apps with it.

## Supported systems

Solar2D builds on 64-bit x86 (x86-64) systems. ARM and 32-bit x86 are not supported.

| Family | Distributions | Packages |
| --- | --- | --- |
| apt | Ubuntu, Debian, Linux Mint | installed by `setup_dev.sh` |
| pacman | Arch, CachyOS, EndeavourOS, Manjaro | installed by `setup_dev.sh` |
| dnf | Fedora, Nobara | installed by `setup_dev.sh` |
| zypper | openSUSE | listed by `setup_dev.sh`, installed by you |

The release has to be one that its distribution still supports. Ubuntu 20.04 is too old for a build from source.

## Build the Simulator

Clone the repository with its submodules:

```sh
git clone --recursive https://github.com/coronalabs/corona.git
cd corona
```

Install the packages the build needs. The script shows its commands and asks before it runs them. `--yes` skips the question, and `--print` only prints the commands.

```sh
bash platform/linux/setup_dev.sh
```

Configure and build:

```sh
cmake -S . -B build -G Ninja
cmake --build build
```

The programs are now in `build`, and start from there:

```sh
build/Solar2DSimulator
```

### Web views

`native.newWebView()` and `native.showWebPopup()` need the Chromium Embedded Framework (CEF), and a compiler with C++20 such as GCC 10. Without CEF, everything else is built, and a web view only logs that it is not available.

This downloads CEF, about 250 MB, into `platform/linux/cef` and adds the web views to the build:

```sh
bash platform/linux/get_cef.sh
cmake -S . -B build
cmake --build build
```

To keep CEF in another folder, give that folder to `get_cef.sh`, and to CMake as `-DCEF_ROOT=/path/to/folder`.

Chromium runs its pages in a sandbox where the system lets programs create user namespaces. Elsewhere web views run without it, and the log says so.

## Install

For all users, into `/usr/local/bin/Solar2D`:

```sh
sudo cmake --install build
```

For your user only, into `~/.local/bin/Solar2D`:

```sh
cmake --install build --prefix ~/.local
```

Both add "Solar2D Simulator" to the application menu of the desktop.

## Run a project

Give the project's folder or its `main.lua`:

```sh
build/Solar2DSimulator /path/to/project
```

The options are those of the Simulators on Windows and macOS:

- `-singleton`: closes the Simulator that was started earlier with this option.
- `-debug`: connects the project to a Lua debugger on port 8171.
- `-allowluaexit`: lets `os.exit()` in a project end the Simulator. Without it, the project is closed and the Simulator stays open.
- `-no-console`: prints to the terminal and opens no console window.
- `-skin NAME`: starts with this device and remembers it. Each project that is opened later starts on it too, and a relaunch keeps the device chosen in View > View As. An unknown name gives a warning and the Samsung Galaxy S21. The name is that of the custom device, or that of a skin file without `.lua`, for example `iPhoneX`. The skin files are in `Resources/Skins` beside the Simulator and in `~/.Solar2D/Skins`.
- `-run FILE`: runs a Lua script that was compiled with `luac`, without a window and without a display, and ends. `print()` goes to standard output, and `os.exit()` sets the exit code. The script has the libraries that need no running app, such as `io`, `lfs`, `json`, `sqlite3`, `socket` and `crypto`. `display`, `system`, `Runtime`, `timer`, `transition`, `network`, `physics`, `store`, `composer` and `widget` are missing. A file that is not a compiled script is ignored with a warning, and the Simulator starts.

`Solar2DConsole` runs a built Linux app and shows its output. The arguments after `-args` go to the app, and without a path it asks for the app:

```sh
build/Solar2DConsole /path/to/Hello.Linux/Hello -args one two
```

"Open in Editor" opens `main.lua` in the program your desktop uses for Lua files. To choose one, for example Visual Studio Code:

```sh
xdg-mime default code.desktop text/x-lua
```

## Add the app templates

The Simulator builds apps from templates. The build above makes the template of Linux apps. The other three are made separately, and the Simulator cannot build apps for a platform until its template is there.

### HTML5

The template is built with [Emscripten](https://github.com/emscripten-core/emsdk) 2.0.34. With `emsdk_env.sh` of that version loaded in the shell, run:

```sh
cd platform/emscripten/gmake
bash build_template.sh
cd ../../..
cmake --build build
```

The Linux build takes the first of these files that is not empty:

- `platform/resources/webtemplate.zip`
- `platform/emscripten/webtemplate.zip`, which `build_template.sh` writes

### Android

The template and the engine library need:

- JDK 17, which `setup_dev.sh` installs where the distribution has it
- an Android SDK with `platforms;android-36`, `build-tools;35.0.0`, `ndk;18.1.5063045` and `cmake;3.22.1`, and its licences accepted
- network access for Gradle

Set `JAVA_HOME` to the JDK and `ANDROID_HOME` to the SDK, then run:

```sh
cd platform/android
./gradlew installAppTemplateAndAARToSim -PcoronaResourcesDir="$PWD/../../build/Resources" -PcoronaNativeOutputDir="$PWD/../../CoronaEnterprise/Corona"
cd ../..
cmake -S . -B build
cmake --build build
```

This writes `android-template.zip` and `Corona.aar` into `CoronaEnterprise/Corona/android`. CMake copies them into the Simulator's resources when it configures, which is why it runs again.

After a change to the template only, `installAppTemplateToSim` with the same arguments builds `android-template.zip` without the library.

### Windows

Only a Windows build of Solar2D makes the template of Windows apps. Copy `Resources\AppTemplates\Win32\Template.zip` of a Solar2D installation on Windows to `platform/resources/win32template.zip`, then build again:

```sh
cmake --build build
```

The Linux build takes the first of these files that is not empty:

- `platform/resources/win32template.zip`
- `platform/windows/Bin/Corona/Resources/AppTemplates/Win32/Template.zip`, which a Windows build in the same checkout writes

## Build Android apps

Building an app needs JDK 17 and network access for Gradle. Set `JAVA_HOME` when the JDK is not in `PATH`, `/usr/lib/jvm`, `~/.jdks` or `~/.sdkman`.

The Android SDK is the first of these that is set or exists:

- `ANDROID_HOME`
- `ANDROID_SDK_ROOT`
- `~/Android/Sdk`, where Android Studio installs it
- `~/.Solar2D/Android Build/sdk`, which the build creates

Gradle downloads missing SDK packages into that folder, and the build adds the acceptance of the Android SDK licence to its `licenses` folder. The build dialog asks once for that acceptance, before the first build that downloads packages. An SDK the build cannot write to needs `platforms;android-36` and `build-tools;35.0.0`.

"Copy to Device" installs the built app on the connected device or emulator and starts it. It needs `adb`, from `PATH` or from `platform-tools` in one of the folders above. With several devices it takes the one that `ANDROID_SERIAL` names, or the last one that `adb devices` lists.

## Web views in Linux apps

A Linux app shows web views with the `webview` folder beside its program, about 390 MB. The build adds it when a Lua file of the project or of a plugin calls `native.newWebView()` or `native.showWebPopup()`, except in files that `excludeFiles` leaves out. To decide yourself, set this in `build.settings`:

```lua
settings = {
	linux = {
		webView = true, -- or false
	},
}
```

The folder comes from `Resources/webview` of the Simulator. For `Solar2DBuilder`, `linuxwebview` in the JSON file names another folder. Without the folder, for example on Windows and macOS, the app is built with a warning that says what to copy.

## Make the release package

The package runs on 64-bit x86 systems with glibc 2.31 or newer, which Ubuntu 20.04 and Debian 11 have. It is built with the Steam Runtime sniper SDK, in its container image `registry.gitlab.steamos.cloud/steamrt/sniper/sdk`:

```sh
apt-get update && apt-get install libevent-dev
YEAR=2026 BUILD_NUMBER=3733 bash platform/linux/build_release.sh build-release
python3 platform/linux/package_release.py build-release --out output
```

This writes `output/Solar2D-Linux-2026.3733-x64.tgz`. Add the app templates and CEF to the source tree before the build, as described above. `package_release.py` lists what the package lacks.

- Outside the image, give both scripts the folder of the unpacked SDK with `--sysroot`.
- `build_release.sh build-release -DLIVE_SERVER=OFF` builds without Corona Live Server, and then needs no `libevent-dev`.
- `--appdir output/Solar2D.AppDir` also writes the folder for an AppImage. `bash platform/linux/gh_action_appimage.sh output/Solar2D.AppDir output/Solar2D.AppImage` then makes the AppImage.
- `package_release.py` fails when a program needs a newer glibc or a library that is neither in the package nor listed in `package_libraries.py`.

To install the package for your user, unpack it and run `install.sh`. `install.sh --prefix FOLDER` installs into another folder. `~/.local/bin/Solar2D/uninstall.sh` removes the installation. The Simulator also starts without it, from `bin/Solar2D/Solar2DSimulator` in the unpacked folder.

## Live builds

An Android app that was built with "Create Live Build" takes changes of the project from this computer and restarts with them. "Corona Live Server" in the Simulator's File menu shows the projects it serves, and a live build adds its project there. On Android 14 the app shows a black screen the first time it is opened after installing. Close it and open it again, also when it stops taking changes later.

Devices in the same network find the server through Avahi, whose daemon has to run. Without it, remove the `#` in front of `ip` and `port` in the project's `.CoronaLiveBuild` file, set them to the address of this computer and to 20604, and build the app again. A firewall has to let TCP port 20604 through.

## Build apps from the command line

`Solar2DBuilder` builds an app from a JSON file with the settings of the build. `projectPath` and `dstPath` are absolute paths. Save this as `app.json`:

```json
{
	"platform": "linux",
	"appName": "Hello",
	"appVersion": "1.0",
	"projectPath": "/path/to/project",
	"dstPath": "/path/to/output"
}
```

```sh
build/Solar2DBuilder build app.json
```

`platform` is `linux`, `html5`, `android` or `win32`. Some platforms take more settings:

- `android` needs `androidAppPackage`, for example `com.example.hello`, and takes `androidVersionCode`. It signs the app with a debug key unless `certificatePath` names a keystore, with `keystorePassword`, `keystoreAlias` and `keystoreAliasPassword`.
- `win32` takes `exeFileName`, `versionString`, `companyName`, `copyright` and `appDescription`.
- `linux` and `html5` leave out the images of the widget library when `includeStandardResources` is `false`.

`build/Solar2DBuilder` without arguments lists its other commands.
