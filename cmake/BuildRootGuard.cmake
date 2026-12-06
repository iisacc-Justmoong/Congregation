# Permit the project's build/ directory and iiSDKBuilder's isolated build/
# directories inside it. Resolve real paths first so an escaping symlink cannot
# redirect generated files outside the owner-controlled build tree. The caller
# owns both directory paths; this check does not create or delete anything.
function(congregation_require_repository_build source_directory binary_directory)
    file(REAL_PATH "${source_directory}" _source)
    file(REAL_PATH "${binary_directory}" _binary)
    set(_build_root "${_source}/build")
    cmake_path(IS_PREFIX _build_root "${_binary}" NORMALIZE _inside_build_root)
    cmake_path(GET _binary FILENAME _build_leaf)
    if(NOT _inside_build_root OR NOT _build_leaf STREQUAL "build")
        message(FATAL_ERROR "Configure Congregation in a build/ directory within the repository build/ tree")
    endif()
endfunction()
