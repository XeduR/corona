include("${CMAKE_CURRENT_LIST_DIR}/CMakeStageTemplate.cmake")

# platform/resources holds an empty placeholder unless a template was put there
stage_template("HTML5 apps" "webtemplate.zip"
  "Run platform/emscripten/gmake/build_template.sh and build again to add it."
  "platform/resources/webtemplate.zip" "platform/emscripten/webtemplate.zip")
