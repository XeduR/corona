#
# build Solar2DWebView, the program that shows web views, with the files it needs in Resources/webview
#

set(CEF_ROOT "${CORONA_ROOT}/platform/linux/cef" CACHE PATH "Folder of the Chromium Embedded Framework, from platform/linux/get_cef.sh")
set(CEF_LIBRARY "${CEF_ROOT}/Release/libcef.so")

if(NOT EXISTS "${CEF_LIBRARY}")
	message(STATUS "Web views: off, no CEF in ${CEF_ROOT}, use platform/linux/get_cef.sh to download it")
	return()
endif()

message(STATUS "Web views: CEF in ${CEF_ROOT}")

set(WEBVIEW_DIR "${CMAKE_CURRENT_BINARY_DIR}/Resources/webview")

# the C++ interface that CEF ships as source code
file(GLOB_RECURSE CEF_WRAPPER_SOURCES "${CEF_ROOT}/libcef_dll/*.cc")
list(FILTER CEF_WRAPPER_SOURCES EXCLUDE REGEX "(_win|_mac|_dylib)\\.cc$")

add_library(cef_wrapper STATIC ${CEF_WRAPPER_SOURCES})
target_compile_definitions(cef_wrapper PRIVATE WRAPPING_CEF_SHARED)

add_executable(Solar2DWebView
	${CORONA_ROOT}/platform/linux/src/Rtt_LinuxWebChannel.cpp
	${CORONA_ROOT}/platform/linux/src/webview/Rtt_WebViewMain.cpp
	${CORONA_ROOT}/platform/linux/src/webview/Rtt_WebViewApp.cpp
	${CORONA_ROOT}/platform/linux/src/webview/Rtt_WebViewPage.cpp
	${CORONA_ROOT}/platform/linux/src/webview/Rtt_WebViewPicture.cpp
)

# the headers of CEF need C++20, and none of the engine's
set_target_properties(cef_wrapper Solar2DWebView PROPERTIES INCLUDE_DIRECTORIES "${CEF_ROOT}")
target_compile_options(cef_wrapper PRIVATE -std=c++20 -fno-strict-aliasing -Wno-attributes)
target_compile_options(Solar2DWebView PRIVATE -std=c++20 -fno-strict-aliasing -Wno-attributes)
target_include_directories(Solar2DWebView PRIVATE ${SDL2_INCLUDE_DIRS})
target_link_libraries(Solar2DWebView PRIVATE cef_wrapper "${CEF_LIBRARY}" pthread)

set_target_properties(Solar2DWebView PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${WEBVIEW_DIR}"
	BUILD_WITH_INSTALL_RPATH ON
	INSTALL_RPATH "$ORIGIN"
)

# most of the library is symbols
if(NOT CMAKE_STRIP)
	message(FATAL_ERROR "*** no strip, use 'sudo apt install binutils' to install it")
endif()

add_custom_command(OUTPUT "${WEBVIEW_DIR}/libcef.so"
	COMMAND ${CMAKE_COMMAND} -E make_directory "${WEBVIEW_DIR}"
	COMMAND ${CMAKE_STRIP} -o "${WEBVIEW_DIR}/libcef.so" "${CEF_LIBRARY}"
	DEPENDS "${CEF_LIBRARY}"
	COMMENT "Stripping libcef.so"
	VERBATIM)

set(WEBVIEW_FILES
	Release/libvk_swiftshader.so
	Release/libvulkan.so.1
	Release/vk_swiftshader_icd.json
	Release/v8_context_snapshot.bin
	Resources/chrome_100_percent.pak
	Resources/chrome_200_percent.pak
	Resources/icudtl.dat
	Resources/resources.pak
	LICENSE.txt
	CREDITS.html
)

set(WEBVIEW_OUTPUTS "${WEBVIEW_DIR}/libcef.so")

foreach(WEBVIEW_FILE IN LISTS WEBVIEW_FILES)
	get_filename_component(WEBVIEW_FILE_NAME "${WEBVIEW_FILE}" NAME)

	add_custom_command(OUTPUT "${WEBVIEW_DIR}/${WEBVIEW_FILE_NAME}"
		COMMAND ${CMAKE_COMMAND} -E copy "${CEF_ROOT}/${WEBVIEW_FILE}" "${WEBVIEW_DIR}/${WEBVIEW_FILE_NAME}"
		DEPENDS "${CEF_ROOT}/${WEBVIEW_FILE}"
		VERBATIM)
	list(APPEND WEBVIEW_OUTPUTS "${WEBVIEW_DIR}/${WEBVIEW_FILE_NAME}")
endforeach()

# the texts for each grammatical gender only differ in Chrome's own windows
file(GLOB WEBVIEW_LOCALES "${CEF_ROOT}/Resources/locales/*.pak")
list(FILTER WEBVIEW_LOCALES EXCLUDE REGEX "_(FEMININE|MASCULINE|NEUTER)\\.pak$")
file(MAKE_DIRECTORY "${WEBVIEW_DIR}")
file(COPY ${WEBVIEW_LOCALES} DESTINATION "${WEBVIEW_DIR}/locales")

add_custom_target(webview_files ALL DEPENDS ${WEBVIEW_OUTPUTS})
add_dependencies(Solar2DWebView webview_files)
