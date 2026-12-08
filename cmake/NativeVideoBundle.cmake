# Give the bundle the libraries actually selected by the imported pkg-config
# target before its fallback search directories. Linker cache overrides may
# select another kit even when pkg-config still reports an older directory.
# The caller owns the output list and the target; this function does no I/O
# beyond testing the candidate paths and does not mutate either input.
function(congregation_video_bundle_arguments output imported_target)
    if(NOT TARGET "${imported_target}")
        message(FATAL_ERROR "The selected video codec target is unavailable: ${imported_target}")
    endif()
    set(_arguments)
    get_target_property(_libraries "${imported_target}" INTERFACE_LINK_LIBRARIES)
    if(_libraries)
        foreach(_library IN LISTS _libraries)
            # Static archives have no Mach-O install name and do not belong in
            # the bundle's runtime dependency graph.
            if(IS_ABSOLUTE "${_library}" AND _library MATCHES "\\.dylib$" AND EXISTS "${_library}")
                get_filename_component(_directory "${_library}" DIRECTORY)
                list(APPEND _arguments --library-dir "${_directory}" --library "${_library}")
            endif()
        endforeach()
    endif()
    foreach(_directory IN LISTS ARGN)
        list(APPEND _arguments --library-dir "${_directory}")
    endforeach()
    set("${output}" "${_arguments}" PARENT_SCOPE)
endfunction()
