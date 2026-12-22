#
# write the desktop entry for the prefix of the installation, in install time
#

set(PREFIX "${CMAKE_INSTALL_PREFIX}")

if(NOT IS_ABSOLUTE "${PREFIX}")
  get_filename_component(PREFIX "${PREFIX}" ABSOLUTE)
endif()

# quoting puts a backslash before these characters, and a string value doubles each backslash
string(REGEX REPLACE "([\\\"`$])" "\\\\\\1" SIMULATOR "${PREFIX}/bin/Solar2D/Solar2DSimulator")
string(REPLACE "\\" "\\\\" SIMULATOR "${SIMULATOR}")
string(REPLACE "%" "%%" SIMULATOR "${SIMULATOR}")

set(DESKTOP_ENTRY "${PREFIX}/share/applications/solar2d-simulator.desktop")
configure_file("${CMAKE_CURRENT_LIST_DIR}/solar2d-simulator.desktop.in" "$ENV{DESTDIR}${DESKTOP_ENTRY}" @ONLY)
list(APPEND CMAKE_INSTALL_MANIFEST_FILES "${DESKTOP_ENTRY}")
message(STATUS "Installing: $ENV{DESTDIR}${DESKTOP_ENTRY}")
