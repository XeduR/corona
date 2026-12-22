#!/bin/bash
if [ "$(uname)" = "Linux" ]
then
    sdk=

    for variable in ANDROID_HOME ANDROID_SDK_ROOT
    do
        if [ -z "$sdk" ] && [ -n "${!variable}" ]
        then
            sdk=${!variable}

            if [ ! -d "$sdk" ]
            then
                echo "ERROR: $variable is set to '$sdk', which is not a folder. Set it to the folder of an Android SDK, or unset it." >&2
                exit 1
            fi
        fi
    done

    # Android Studio's default location
    if [ -z "$sdk" ] && [ -d "$HOME/Android/Sdk" ]
    then
        sdk=$HOME/Android/Sdk
    fi

    # Gradle downloads the packages it needs to this folder, as it does on macOS and Windows
    if [ -z "$sdk" ]
    then
        sdk="$HOME/.Solar2D/Android Build/sdk"
        mkdir -p "$sdk" || exit 1
    fi

    # Only a download of missing packages needs the licence, so an SDK that cannot be written to stays usable
    accepted=$sdk/licenses/android-sdk-license

    if mkdir -p "$sdk/licenses" 2>/dev/null && [ -w "$sdk/licenses" ]
    then
        while read -r license || [ -n "$license" ]
        do
            if [ -n "$license" ] && ! grep -qsxF "$license" "$accepted"
            then
                printf '\n%s\n' "$license" >> "$accepted"
            fi
        done < ../sdk/licenses/android-sdk-license
    fi

    # Backslashes are escapes in a properties file
    printf 'sdk.dir=%s\n' "${sdk//\\/\\\\}" > local.properties
elif [ "$ANDROID_HOME" ]
then
    echo "sdk.dir=${ANDROID_HOME}" > local.properties
    mkdir -p "${ANDROID_HOME}/licenses"
    (echo '' ; cat ../sdk/licenses/android-sdk-license ; echo '') >> "${ANDROID_HOME}/licenses/android-sdk-license"
    cp "${ANDROID_HOME}/licenses/android-sdk-license" "${ANDROID_HOME}/licenses/android-sdk-license.bak"
    sort < "${ANDROID_HOME}/licenses/android-sdk-license.bak" | uniq > "${ANDROID_HOME}/licenses/android-sdk-license"
    rm "${ANDROID_HOME}/licenses/android-sdk-license.bak"
else
    mkdir -p "${HOME}/Library/Application Support/Corona/Android Build/sdk/licenses"
    cp ../sdk/licenses/android-sdk-license "${HOME}/Library/Application Support/Corona/Android Build/sdk/licenses/"
    echo "sdk.dir=${HOME}/Library/Application Support/Corona/Android Build/sdk" > local.properties
fi
