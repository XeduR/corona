#
# stage an app template that is not in the repository, in config time and on every build
# needs CORONA_ROOT and RESOURCES
#

# copies the first of the sources that is not empty
function(stage_template DESCRIPTION STAGED_NAME HOW_TO_GET)
  set(STAGED_TEMPLATE "${RESOURCES}/${STAGED_NAME}")

  foreach(candidate ${ARGN})
    set(TEMPLATE "${CORONA_ROOT}/${candidate}")

    if(EXISTS "${TEMPLATE}")
      file(SIZE "${TEMPLATE}" TEMPLATE_SIZE)

      if(TEMPLATE_SIZE GREATER 0)
        configure_file("${TEMPLATE}" "${STAGED_TEMPLATE}" COPYONLY)
        return()
      endif()
    endif()
  endforeach()

  # an empty file would hide that there is no template
  if(EXISTS "${STAGED_TEMPLATE}")
    file(SIZE "${STAGED_TEMPLATE}" TEMPLATE_SIZE)

    if(TEMPLATE_SIZE EQUAL 0)
      file(REMOVE "${STAGED_TEMPLATE}")
    endif()
  endif()

  if(EXISTS "${STAGED_TEMPLATE}")
    message(STATUS "The staged template for ${DESCRIPTION}, ${STAGED_TEMPLATE}, has no source file in the tree.")
  else()
    message(STATUS "No template for ${DESCRIPTION}. ${HOW_TO_GET}")
  endif()
endfunction()
