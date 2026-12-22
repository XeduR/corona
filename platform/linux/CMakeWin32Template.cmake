include("${CMAKE_CURRENT_LIST_DIR}/CMakeStageTemplate.cmake")

# only a Windows build makes this template: the first place is for one from a release, the second is where a build in this checkout writes it
stage_template("Windows apps" "AppTemplates/Win32/Template.zip"
  "Copy Resources/AppTemplates/Win32/Template.zip of a Solar2D installation on Windows to platform/resources/win32template.zip and build again to add it."
  "platform/resources/win32template.zip" "platform/windows/Bin/Corona/Resources/AppTemplates/Win32/Template.zip")
