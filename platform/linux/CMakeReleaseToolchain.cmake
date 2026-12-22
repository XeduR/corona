#
# toolchain of the release build: gcc 14 of the Steam Runtime sniper SDK, which has glibc 2.31
# build_release.sh sets SNIPER_SYSROOT and SNIPER_LINKS when the SDK is a folder and not the running system
#

set(SDK_TRIPLET "x86_64-linux-gnu")

if(NOT SNIPER_SYSROOT)
	set(CMAKE_C_COMPILER "gcc-14")
	set(CMAKE_CXX_COMPILER "g++-14")
else()
	list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES SNIPER_SYSROOT SNIPER_LINKS)

	set(CMAKE_SYSTEM_NAME Linux)
	set(CMAKE_SYSTEM_PROCESSOR x86_64)

	set(CMAKE_SYSROOT "${SNIPER_SYSROOT}")
	set(CMAKE_C_COMPILER "${SNIPER_SYSROOT}/usr/lib/gcc-14/bin/${SDK_TRIPLET}-gcc-14")
	set(CMAKE_CXX_COMPILER "${SNIPER_SYSROOT}/usr/lib/gcc-14/bin/${SDK_TRIPLET}-g++-14")

	# the compiler looks for its C++ headers in the running system
	set(CXX_HEADERS "${SNIPER_SYSROOT}/usr/lib/gcc-14/${SDK_TRIPLET}/include/c++/14")
	set(CMAKE_CXX_FLAGS_INIT "-isystem ${CXX_HEADERS} -isystem ${CXX_HEADERS}/${SDK_TRIPLET} -isystem ${CXX_HEADERS}/backward")

	set(CMAKE_EXE_LINKER_FLAGS_INIT "-L${SNIPER_LINKS}/usr/lib/${SDK_TRIPLET}")
	set(CMAKE_SHARED_LINKER_FLAGS_INIT "-L${SNIPER_LINKS}/usr/lib/${SDK_TRIPLET}")

	set(CMAKE_LIBRARY_ARCHITECTURE "${SDK_TRIPLET}")
	set(CMAKE_FIND_ROOT_PATH "${SNIPER_LINKS}" "${SNIPER_SYSROOT}")
	set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
	set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
	set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
	set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

	set(ENV{PKG_CONFIG_SYSROOT_DIR} "${SNIPER_SYSROOT}")
	set(ENV{PKG_CONFIG_LIBDIR} "${SNIPER_SYSROOT}/usr/lib/${SDK_TRIPLET}/pkgconfig:${SNIPER_SYSROOT}/usr/share/pkgconfig")
endif()

# libcurl.so of the SDK is the GnuTLS build, and this one uses the OpenSSL that the engine links
set(CURL_LIBRARY_RELEASE "${SNIPER_SYSROOT}/usr/lib/${SDK_TRIPLET}/libcurl.so.4" CACHE FILEPATH "libcurl with OpenSSL")

# the package puts libraries in lib beside the programs; an rpath also finds what those libraries need, a runpath does not
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
set(CMAKE_INSTALL_RPATH "$ORIGIN/lib")
string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -Wl,--disable-new-dtags")
