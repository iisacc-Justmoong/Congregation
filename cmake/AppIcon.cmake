# Keep the application icon separate from toolbar glyphs and the editable UI.
set(CONGREGATION_APP_ICON_VARIANT_DIRECTORY "" CACHE PATH
    "Optional generated platform app-icon directory for a separate build variant")
if(CONGREGATION_APP_ICON_VARIANT_DIRECTORY)
    set(_congregation_icon_master "${CONGREGATION_APP_ICON_VARIANT_DIRECTORY}/common/Congregation.png")
    set(_congregation_icon_macos "${CONGREGATION_APP_ICON_VARIANT_DIRECTORY}/macos/Appicon.icns")
    set(_congregation_icon_windows "${CONGREGATION_APP_ICON_VARIANT_DIRECTORY}/windows/Appicon.ico")
    foreach(_icon IN ITEMS "${_congregation_icon_master}" "${_congregation_icon_macos}"
            "${_congregation_icon_windows}" "${CONGREGATION_APP_ICON_VARIANT_DIRECTORY}/manifest.json")
        if(NOT EXISTS "${_icon}")
            message(FATAL_ERROR "The selected Congregation icon variant is incomplete: ${_icon}")
        endif()
    endforeach()
else()
    set(_congregation_icon_master "${CMAKE_SOURCE_DIR}/resources/AppIcon/Congregation.png")
    set(_congregation_icon_macos "${CMAKE_SOURCE_DIR}/resources/Appicon.icns")
    set(_congregation_icon_windows "${CMAKE_SOURCE_DIR}/resources/Appicon.ico")
endif()

set(_app_icon_sources)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(_app_icon_resources "${CMAKE_BINARY_DIR}/ipados/AppIcon.xcassets")
    file(MAKE_DIRECTORY "${_app_icon_resources}/AppIcon.appiconset")
    configure_file("${_congregation_icon_master}" "${_app_icon_resources}/AppIcon.appiconset/AppIcon.png" COPYONLY)
    file(WRITE "${_app_icon_resources}/AppIcon.appiconset/Contents.json" "{\"images\":[{\"filename\":\"AppIcon.png\",\"idiom\":\"universal\",\"platform\":\"ios\",\"size\":\"1024x1024\"}],\"info\":{\"author\":\"xcode\",\"version\":1}}\n")
elseif(APPLE)
    set(_app_icon_resources "${_congregation_icon_macos}")
elseif(WIN32)
    enable_language(RC)
    set(CONGREGATION_APP_ICON_RC "${_congregation_icon_windows}")
    configure_file("${CMAKE_SOURCE_DIR}/cmake/AppIcon.rc.in"
        "${CMAKE_BINARY_DIR}/AppIcon.rc" @ONLY)
    set(_app_icon_sources "${CMAKE_BINARY_DIR}/AppIcon.rc")
    set(_app_icon_resources "${_congregation_icon_master}")
else()
    set(_app_icon_resources "${_congregation_icon_master}")
endif()
add_custom_target(CongregationAppIconCheck
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/generate_app_icons.py" --check
    COMMENT "Verify Congregation app-icon sources and platform resources" VERBATIM)
if(APPLE)
    add_custom_target(CongregationAppIcons
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/generate_app_icons.py"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Regenerate platform icons from the Illustrator PNG master" VERBATIM)
endif()
