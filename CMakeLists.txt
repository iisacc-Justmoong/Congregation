cmake_minimum_required(VERSION 3.31)
include(cmake/single-app/Defaults.cmake)
include(cmake/BuildRootGuard.cmake)
congregation_require_repository_build("${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0 CACHE STRING "Minimum macOS version")
endif()
set(CONGREGATION_RELEASE_VERSION "0.2.2" CACHE STRING "Congregation release version for the selected distribution")
set(CONGREGATION_RELEASE_BUILD "5" CACHE STRING "Congregation macOS bundle build number")
set(CONGREGATION_RELEASE_CONTRACT "tests/release_version.json" CACHE STRING "Release-version contract relative to the project root")
if(NOT CONGREGATION_RELEASE_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$" OR
   NOT CONGREGATION_RELEASE_BUILD MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "Congregation release version or bundle build number is invalid")
endif()
project(Congregation VERSION "${CONGREGATION_RELEASE_VERSION}" LANGUAGES C CXX)
if(IS_ABSOLUTE "${CONGREGATION_RELEASE_CONTRACT}")
    set(_congregation_release_contract "${CONGREGATION_RELEASE_CONTRACT}")
else()
    set(_congregation_release_contract "${CMAKE_SOURCE_DIR}/${CONGREGATION_RELEASE_CONTRACT}")
endif()
set(IISDKBUILDER_INSTALL_NAME "iisacc Congregation" CACHE STRING "Installed application name")
set(CONGREGATION_BUNDLE_VERSION "${CONGREGATION_RELEASE_BUILD}")
if(MSVC)
    add_compile_options(/utf-8 /permissive-)
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
# SDK headers are project inputs, not immutable system headers. Track them in
# compiler dependency files so a staged SDK update recompiles the app.
set(CMAKE_NO_SYSTEM_FROM_IMPORTED ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTORCC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_DISABLE_FIND_PACKAGE_Qt5 ON)
set(CMAKE_DISABLE_FIND_PACKAGE_Qt6 ON)
set(CMAKE_DISABLE_FIND_PACKAGE_LVRS ON)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(_sdk_default "${CMAKE_SOURCE_DIR}/../../SDK/build/congregation-ipados/prefix")
elseif(EXISTS "${CMAKE_SOURCE_DIR}/../../SDK/build/congregation-web-account/prefix/include/iiAccountManager/BrowserSession.h")
    set(_sdk_default "${CMAKE_SOURCE_DIR}/../../SDK/build/congregation-web-account/prefix")
else()
    set(_sdk_default "${CMAKE_SOURCE_DIR}/../../SDK/build/congregation-native/prefix")
endif()
set(CONGREGATION_SDK_PREFIX "${_sdk_default}" CACHE PATH "Installed native iiSDK kit")
list(PREPEND CMAKE_PREFIX_PATH "${CONGREGATION_SDK_PREFIX}")
foreach(_package iiSDKCore iiCommandRegistry iiDocumentSession iiJson iiPaintEngine iiBrushTools iiFileProviderNative iiFileProviderCoreIO iiFileProviderCompatibility iiNetwork iiAccountManagerNative iiUpdateManagerNative iiSharedCanvasNative iiImageCodec LVUI iiGUI lunasvg plutovg)
    if(EXISTS "${CONGREGATION_SDK_PREFIX}/lib/cmake/${_package}")
        set(${_package}_DIR "${CONGREGATION_SDK_PREFIX}/lib/cmake/${_package}" CACHE PATH "Native kit package" FORCE)
    endif()
endforeach()
set(CONGREGATION_LVUI_PREFIX "" CACHE PATH "Optional staged independent LVUI package")
set(CONGREGATION_IIGUI_PREFIX "" CACHE PATH "Optional staged iiGUI package")
set(CONGREGATION_COLOR_MANAGER_PREFIX "" CACHE PATH "Optional staged iiColorManager package")
set(CONGREGATION_CORE_PREFIX "" CACHE PATH "Optional staged iiSDKCore package")
set(CONGREGATION_DOCUMENT_SESSION_PREFIX "" CACHE PATH "Optional staged iiDocumentSession package")
include(cmake/NativeSDKOverrides.cmake)
congregation_override_native_package("${CONGREGATION_LVUI_PREFIX}" LVUI)
congregation_override_native_package("${CONGREGATION_IIGUI_PREFIX}" iiGUI)
congregation_override_native_package("${CONGREGATION_COLOR_MANAGER_PREFIX}" iiColorManager)
congregation_override_native_package("${CONGREGATION_CORE_PREFIX}" iiSDKCore)
congregation_override_native_package("${CONGREGATION_DOCUMENT_SESSION_PREFIX}" iiDocumentSession)
if(CONGREGATION_IIGUI_PREFIX)
    foreach(_package lunasvg plutovg)
        if(EXISTS "${CONGREGATION_IIGUI_PREFIX}/lib/cmake/${_package}")
            set(${_package}_DIR "${CONGREGATION_IIGUI_PREFIX}/lib/cmake/${_package}" CACHE PATH "Native graphics dependency" FORCE)
        endif()
    endforeach()
endif()
set(CONGREGATION_ACCOUNT_MANAGER_PREFIX "" CACHE PATH "Optional staged iiAccountManager Native package")
if(CONGREGATION_ACCOUNT_MANAGER_PREFIX)
    set(iiAccountManagerNative_DIR "${CONGREGATION_ACCOUNT_MANAGER_PREFIX}/lib/cmake/iiAccountManagerNative" CACHE PATH "Society local account package" FORCE)
endif()
set(CONGREGATION_UPDATE_MANAGER_PREFIX "" CACHE PATH "Optional staged iiUpdateManager Native package")
if(CONGREGATION_UPDATE_MANAGER_PREFIX)
    set(iiUpdateManagerNative_DIR "${CONGREGATION_UPDATE_MANAGER_PREFIX}/lib/cmake/iiUpdateManagerNative" CACHE PATH "Society update package" FORCE)
endif()
set(CONGREGATION_PAINT_ENGINE_PREFIX "" CACHE PATH "Optional staged iiPaintEngine and iiBrushTools packages")
if(CONGREGATION_PAINT_ENGINE_PREFIX)
    foreach(_package iiPaintEngine iiBrushTools)
        set(${_package}_DIR "${CONGREGATION_PAINT_ENGINE_PREFIX}/lib/cmake/${_package}" CACHE PATH "Native paint package" FORCE)
    endforeach()
endif()
set(CONGREGATION_GRAPHIC_ADJUST_PREFIX "" CACHE PATH "Optional staged iiGraphicAdjust package")
if(CONGREGATION_GRAPHIC_ADJUST_PREFIX)
    set(iiGraphicAdjust_DIR "${CONGREGATION_GRAPHIC_ADJUST_PREFIX}/lib/cmake/iiGraphicAdjust" CACHE PATH "Native graphics package" FORCE)
endif()
set(CONGREGATION_SHARED_CANVAS_PREFIX "" CACHE PATH "Optional staged iiSharedCanvas Native package")
if(CONGREGATION_SHARED_CANVAS_PREFIX)
    set(iiSharedCanvasNative_DIR "${CONGREGATION_SHARED_CANVAS_PREFIX}/lib/cmake/iiSharedCanvasNative" CACHE PATH "Native canvas package" FORCE)
endif()
set(CONGREGATION_GENERAL_DOCUMENT_PREFIX "" CACHE PATH "Optional staged PDF object package")
if(CONGREGATION_GENERAL_DOCUMENT_PREFIX)
    set(iiGeneralDocument_DIR "${CONGREGATION_GENERAL_DOCUMENT_PREFIX}/lib/cmake/iiGeneralDocument" CACHE PATH "PDF object package" FORCE)
endif()
set(CONGREGATION_FILE_PROVIDER_PREFIX "" CACHE PATH "Optional staged iiFileProvider packages")
if(CONGREGATION_FILE_PROVIDER_PREFIX)
    foreach(_package iiFileProviderNative iiFileProviderCoreIO iiFileProviderCompatibility)
        set(${_package}_DIR "${CONGREGATION_FILE_PROVIDER_PREFIX}/lib/cmake/${_package}" CACHE PATH "Native file package" FORCE)
    endforeach()
endif()
include(CTest)
option(CONGREGATION_BUILD_GUI "Build the LVUI native application" ON)
option(CONGREGATION_TEST_INDEPENDENT_PREFERENCES "Build the headless independent LVUI Preferences migration test" OFF)
option(CONGREGATION_TEST_INDEPENDENT_TOOL_PANEL "Build the headless independent LVUI tool panel migration test" OFF)
option(CONGREGATION_TEST_INDEPENDENT_COLOR "Build the shared independent LVUI color model test" OFF)
option(CONGREGATION_TEST_INDEPENDENT_MAIN "Build the headless independent LVUI Main view test" OFF)
option(CONGREGATION_TEST_INDEPENDENT_WORKSPACE "Build the headless independent LVUI workspace test" OFF)
option(CONGREGATION_TEST_INDEPENDENT_SETUP "Build the headless independent LVUI new-canvas test" OFF)
option(CONGREGATION_TEST_INDEPENDENT_ASSETS "Build the inactive independent asset-library view test" OFF)
option(CONGREGATION_TEST_DOCUMENT_NOTES_VIEW "Build the headless document-note view test" OFF)
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
find_package(iiSDKCore 0.18 CONFIG REQUIRED COMPONENTS Runtime)
# The desktop layer-name filter uses the reusable Unicode service. Mobile kits
# retain their existing dependency contract until the service is staged there.
add_library(CongregationLayerNameSearch INTERFACE)
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$")
    set(CONGREGATION_TEXT_SERVICES_PREFIX "" CACHE PATH "Optional staged iiTextServices package")
    if(CONGREGATION_TEXT_SERVICES_PREFIX)
        set(iiTextServices_DIR "${CONGREGATION_TEXT_SERVICES_PREFIX}/lib/cmake/iiTextServices" CACHE PATH "Unicode text service" FORCE)
    endif()
    find_package(iiTextServices 0.1 CONFIG REQUIRED HINTS "$ENV{HOME}/.local/SDK/iiTextServices")
    target_link_libraries(CongregationLayerNameSearch INTERFACE iiTextServices::iiTextServices)
    set(_congregation_layer_name_filter 1)
else()
    set(_congregation_layer_name_filter 0)
endif()
add_compile_definitions(CONGREGATION_LAYER_NAME_FILTER=${_congregation_layer_name_filter})
set(CONGREGATION_COMMAND_REGISTRY_SOURCE "" CACHE PATH "Optional iiCommandRegistry source checkout for a target-specific build")
if(CONGREGATION_COMMAND_REGISTRY_SOURCE)
    add_library(CongregationCommandRegistrySource STATIC "${CONGREGATION_COMMAND_REGISTRY_SOURCE}/src/CommandRegistry.cpp")
    add_library(iiCommandRegistry::iiCommandRegistry ALIAS CongregationCommandRegistrySource)
    target_compile_features(CongregationCommandRegistrySource PUBLIC cxx_std_23)
    target_include_directories(CongregationCommandRegistrySource PUBLIC
        "${CONGREGATION_COMMAND_REGISTRY_SOURCE}/src" "${CONGREGATION_COMMAND_REGISTRY_SOURCE}/src/ModuleImports")
    target_link_libraries(CongregationCommandRegistrySource PRIVATE iiSDKCore::Runtime)
    set(_congregation_command_registry_license "${CONGREGATION_COMMAND_REGISTRY_SOURCE}/LICENSE")
else()
    find_package(iiCommandRegistry 0.1 CONFIG REQUIRED HINTS "$ENV{HOME}/.local/SDK/iiCommandRegistry")
    get_filename_component(_congregation_command_registry_prefix "${iiCommandRegistry_DIR}/../../.." ABSOLUTE)
    set(_congregation_command_registry_license "${_congregation_command_registry_prefix}/share/licenses/iiCommandRegistry/LICENSE")
endif()
if(NOT EXISTS "${_congregation_command_registry_license}")
    message(FATAL_ERROR "iiCommandRegistry license notice missing")
endif()
find_package(iiJson 0.1 CONFIG REQUIRED)
set(CONGREGATION_SOCIETY_CONTAINER_SOURCE "${CMAKE_SOURCE_DIR}/../../SDK/iiSocietyContainer" CACHE PATH "iiSocietyContainer source root")
include("${CONGREGATION_SOCIETY_CONTAINER_SOURCE}/cmake/MobileStorageTarget.cmake")
iisociety_add_mobile_storage()
find_package(iiFileProviderNative 0.9 CONFIG REQUIRED)
find_package(iiFileProviderCoreIO CONFIG REQUIRED)
find_package(iiFileProviderCompatibility 0.9 CONFIG REQUIRED)
# Older installed component exports do not publish the capability definitions
# consumed by the extensionless iiFileProvider entry header. Preserve the
# declared component dependencies when combining them with a newer Native
# package; current exports already provide the same definitions.
target_compile_definitions(iiFileProvider::CoreIO INTERFACE IISDK_IMPORT_IIFILEPROVIDER_COREIO=1)
target_compile_definitions(iiFileProvider::Compatibility INTERFACE IISDK_IMPORT_IIFILEPROVIDER_COMPATIBILITY=1)
find_package(iiNetwork 0.5 CONFIG REQUIRED)
find_package(iiAccountManagerNative CONFIG REQUIRED)
if(NOT iiAccountManagerNative_HAS_SOCIETY_SESSION)
    message(FATAL_ERROR "Rebuild iiAccountManager Native with Society session support; see docs/WEB_ACCOUNT.md")
endif()
find_package(iiUpdateManagerNative CONFIG REQUIRED)
get_filename_component(_congregation_update_include "${iiUpdateManagerNative_DIR}/../../../include" ABSOLUTE)
get_filename_component(_congregation_account_include "${iiAccountManagerNative_DIR}/../../../include" ABSOLUTE)
# Selection refinement requires the bounded neighborhood operations introduced in 0.5.6.
find_package(iiPaintEngine 0.5.6 CONFIG REQUIRED)
find_package(iiBrushTools 0.1.2 CONFIG REQUIRED)
# Desktop slice relations and source-video edits require the versioned history contract.
# Mobile kits keep their existing 0.35 contract until those kits are upgraded.
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$")
    find_package(iiSharedCanvasNative 0.53.1 CONFIG REQUIRED)
    find_package(iiGeneralDocument 0.5.0 CONFIG REQUIRED COMPONENTS Pdf)
    get_filename_component(_congregation_pdf_notices "${iiGeneralDocument_DIR}/../../../share/licenses" ABSOLUTE)
    if(NOT EXISTS "${_congregation_pdf_notices}/iiGeneralDocument/LICENSE" OR
       NOT EXISTS "${_congregation_pdf_notices}/iiGeneralDocument/pdf")
        message(FATAL_ERROR "iiGeneralDocument PDF license notices are missing")
    endif()
else()
    find_package(iiSharedCanvasNative 0.35.43 CONFIG REQUIRED)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    include(cmake/RequireStaticIOSSDK.cmake)
    congregation_require_static_ios_sdk(iiSharedCanvas::Native)
    congregation_require_static_ios_sdk(iiCommandRegistry::iiCommandRegistry)
endif()
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    find_package(iiGraphicAdjust 0.6.3 CONFIG REQUIRED)
else()
    find_package(iiGraphicAdjust 0.6.2 CONFIG REQUIRED)
endif()
get_filename_component(_congregation_graphic_notices "${iiGraphicAdjust_DIR}/../../../share/licenses" ABSOLUTE)
foreach(_notice IN ITEMS iiGraphicAdjust/LICENSE iiGraphicAdjust/photocraft/LICENSE-MIT iiGraphicAdjust/lightcraft/LICENSE-MIT)
    if(NOT EXISTS "${_congregation_graphic_notices}/${_notice}")
        message(FATAL_ERROR "iiGraphicAdjust license notice missing: ${_notice}")
    endif()
endforeach()
find_package(iiImageCodec 0.1 CONFIG REQUIRED)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(_congregation_video_default OFF)
else()
    set(_congregation_video_default ON)
endif()
option(CONGREGATION_VIDEO_IMPORT "Enable importing external video files as canvas layers" ${_congregation_video_default})
set(_congregation_visual_components Image)
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    list(APPEND _congregation_visual_components NeuralSegmentation Asset3D)
endif()
if(CONGREGATION_VIDEO_IMPORT)
    list(APPEND _congregation_visual_components Video)
endif()
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    find_package(iiVisualCodec 0.5.0 CONFIG REQUIRED COMPONENTS ${_congregation_visual_components})
else()
    find_package(iiVisualCodec 0.4.4 CONFIG REQUIRED COMPONENTS ${_congregation_visual_components})
endif()
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    # The script VM is a statically linked, permissively licensed dependency;
    # it has no host filesystem or process bindings. Source stays in the
    # repository so desktop builds do not depend on a runtime installation.
    find_package(Threads REQUIRED)
    add_library(CongregationQuickJS STATIC
        third_party/quickjs/quickjs.c third_party/quickjs/dtoa.c
        third_party/quickjs/libregexp.c third_party/quickjs/libunicode.c)
    target_include_directories(CongregationQuickJS PUBLIC "${CMAKE_SOURCE_DIR}/third_party/quickjs")
    target_compile_features(CongregationQuickJS PRIVATE c_std_11)
    target_compile_definitions(CongregationQuickJS PRIVATE QUICKJS_NG_BUILD _GNU_SOURCE)
    target_link_libraries(CongregationQuickJS PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
    if(WIN32)
        target_compile_definitions(CongregationQuickJS PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
        if(MSVC)
            target_compile_options(CongregationQuickJS PRIVATE /experimental:c11atomics)
        endif()
    else()
        target_link_libraries(CongregationQuickJS PUBLIC m)
    endif()
    add_library(CongregationScript STATIC App/Congregation/Agent/ScriptRunner.cpp App/Congregation/Agent/ScriptRunner.h)
    target_include_directories(CongregationScript PUBLIC App/Congregation)
    target_compile_features(CongregationScript PUBLIC cxx_std_23)
    target_link_libraries(CongregationScript PUBLIC iiJson::iiJson PRIVATE CongregationQuickJS)
    find_package(ii3DScene 0.3 CONFIG REQUIRED)
    find_package(ii3DRender 0.4 CONFIG REQUIRED)
    find_package(ii3DPrinting 0.1 CONFIG REQUIRED)
    add_library(CongregationScene3D STATIC
        App/Congregation/Scene/Scene3DBridge.cpp App/Congregation/Scene/Scene3DBridge.h
        App/Congregation/Scene/Scene3DPrintability.cpp App/Congregation/Scene/Scene3DPrintability.h
        App/Congregation/Scene/Scene3DArchive.cpp App/Congregation/Scene/Scene3DArchive.h
        App/Congregation/Scene/Scene3DArchiveState.cpp App/Congregation/Scene/Scene3DArchiveState.h
        App/Congregation/Scene/Scene3DMeshPresets.cpp App/Congregation/Scene/Scene3DMeshPresets.h
        App/Congregation/Scene/Scene3DExtrusionInput.cpp App/Congregation/Scene/Scene3DExtrusionInput.h
        App/Congregation/Scene/Scene3DLayerCapture.cpp App/Congregation/Scene/Scene3DLayerCapture.h
        App/Congregation/Scene/Scene3DPolicy.cpp App/Congregation/Scene/Scene3DPolicy.h
        App/Congregation/Scene/Scene3DMergePlan.cpp App/Congregation/Scene/Scene3DMergePlan.h
        App/Congregation/Scene/Scene3DJob.cpp App/Congregation/Scene/Scene3DJob.h
        App/Congregation/Scene/Scene3DPaintable.cpp App/Congregation/Scene/Scene3DPaintable.h)
    target_compile_features(CongregationScene3D PUBLIC cxx_std_23)
    target_include_directories(CongregationScene3D PUBLIC App/Congregation)
    target_link_libraries(CongregationScene3D PUBLIC ii3DScene::ii3DScene ii3DRender::ii3DRender
        iiVisualCodec::Asset3D iiSharedCanvas::Native iiPaintEngine::iiPaintEngine PRIVATE iiJson::iiJson iiGraphicAdjust::iiGraphicAdjust ii3DPrinting::ii3DPrinting)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    congregation_require_static_ios_sdk(iiVisualCodec::Image)
endif()
find_package(LibXml2 REQUIRED)
include(App/Congregation/Domain.cmake)
# Desktop Revert uses F12; mobile retains its independently staged baseline.
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$")
    find_package(iiGUI 0.6.4 CONFIG REQUIRED)
else()
    find_package(iiGUI 0.5.0 CONFIG REQUIRED)
endif()
get_target_property(_iigui_native_include iiGUI::iiGUI INTERFACE_INCLUDE_DIRECTORIES)
include_directories(BEFORE ${_iigui_native_include})
find_package(LVUI 0.1 CONFIG REQUIRED COMPONENTS Native Color)
get_target_property(_lvui_native_include LVUI::Native INTERFACE_INCLUDE_DIRECTORIES)
# The legacy aggregate kit also contains an older LVUI header tree. Prefer the
# package selected above consistently in every native target.
include_directories(BEFORE ${_lvui_native_include})
# The aggregate LVUI prefix may also contain an older iiGUI header tree.
include_directories(BEFORE ${_iigui_native_include})
# The aggregate SDK kit may contain an older iiJson facade. Match the
# selected iiJson target's headers to its library for native app targets.
get_target_property(_iijson_native_include iiJson::iiJson INTERFACE_INCLUDE_DIRECTORIES)
include_directories(BEFORE ${_iijson_native_include})
# iiNetwork also exposes headers that depend on the selected JSON value API.
get_target_property(_iinetwork_native_include iiNetwork::iiNetwork INTERFACE_INCLUDE_DIRECTORIES)
include_directories(BEFORE ${_iinetwork_native_include})
# Preserve one selected FileProvider declaration even when the aggregate kit
# also contains an older header with the same name.
get_target_property(_iifileprovider_native_include iiFileProvider::Native INTERFACE_INCLUDE_DIRECTORIES)
include_directories(BEFORE ${_iifileprovider_native_include})
# The image module supplies both its canonical header and a compatibility
# include; they must come from the same selected iiVisualCodec package.
get_target_property(_iivisualcodec_image_include iiVisualCodec::Image INTERFACE_INCLUDE_DIRECTORIES)
include_directories(BEFORE ${_iivisualcodec_image_include})
get_filename_component(_lvui_install_prefix "${LVUI_DIR}/../../.." ABSOLUTE)
set(_lvui_icon_notices "${_lvui_install_prefix}/share/LVUI/licenses")
if(NOT EXISTS "${_lvui_icon_notices}/LVRS-MIT.txt")
    message(FATAL_ERROR "The LVUI authored-icon license notice is missing")
endif()
# LVUI provides the color-source contract; its installed integration composes
# the application-owned adapter with iiColorManager.
find_package(iiColorManager 0.1.1 CONFIG REQUIRED COMPONENTS iiColorManager)
# Desktop printing uses a detached document and an explicitly selected native
# device. Mobile packages keep their existing dependency and resource set.
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    find_package(iiPrint CONFIG REQUIRED)
    # Desktop generation shares one explicit SDK backend with headless tests;
    # mobile builds retain their existing dependency set.
    set(CONGREGATION_LOCAL_DIFFUSION_PREFIX "" CACHE PATH "Optional staged iiLocalDiffusion package")
    if(CONGREGATION_LOCAL_DIFFUSION_PREFIX)
        set(iiLocalDiffusion_DIR "${CONGREGATION_LOCAL_DIFFUSION_PREFIX}/lib/cmake/iiLocalDiffusion" CACHE PATH "Generation package" FORCE)
        if(EXISTS "${CONGREGATION_LOCAL_DIFFUSION_PREFIX}/lib/cmake/json-c/json-c-config.cmake")
            set(json-c_DIR "${CONGREGATION_LOCAL_DIFFUSION_PREFIX}/lib/cmake/json-c" CACHE PATH "Generation JSON dependency" FORCE)
        endif()
    endif()
    find_package(iiLocalDiffusion 0.6.2 CONFIG REQUIRED HINTS "$ENV{HOME}/.local/SDK/iiLocalDiffusion")
    if(NOT iiLocalDiffusion_NATIVE_DIFFUSION)
        message(FATAL_ERROR "Congregation generation requires iiLocalDiffusion with native diffusion enabled")
    endif()
    add_library(CongregationGeneration STATIC
        App/Congregation/Generation/SocietyModelCatalog.cpp App/Congregation/Generation/SocietyModelCatalog.h
        App/Congregation/Generation/LocalDiffusionModelInspection.cpp App/Congregation/Generation/LocalDiffusionModelInspection.h
        App/Congregation/Generation/GenerationJob.cpp App/Congregation/Generation/GenerationJob.h
        App/Congregation/Generation/GenerationSelection.cpp App/Congregation/Generation/GenerationSelection.h
        App/Congregation/Generation/LocalDiffusionJob.cpp App/Congregation/Generation/LocalDiffusionJob.h)
    target_compile_features(CongregationGeneration PUBLIC cxx_std_23)
    target_include_directories(CongregationGeneration PUBLIC App/Congregation)
    target_link_libraries(CongregationGeneration PUBLIC iiSharedCanvas::Native iiLocalDiffusion::iiLocalDiffusion
        iiLocalDiffusion::ModelPackaging)
    # Existing build/ caches can have recorded a developer's CPATH as an
    # implicit compiler include. Builder removes CPATH from child processes,
    # so CMake must not suppress this explicit SDK usage requirement.
    get_filename_component(_congregation_diffusion_include "${iiLocalDiffusion_DIR}/../../../include" ABSOLUTE)
    if(_congregation_diffusion_include IN_LIST CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
        if(MSVC)
            target_compile_options(CongregationGeneration PUBLIC "/I${_congregation_diffusion_include}")
        else()
            target_compile_options(CongregationGeneration PUBLIC "SHELL:-I '${_congregation_diffusion_include}'")
        endif()
    endif()
    # Object-mask capture and planning are detached values shared by the
    # document owner and inference worker; neither owns a native window.
    add_library(CongregationObjectMask STATIC
        App/Congregation/Canvas/ObjectMaskCapture.cpp App/Congregation/Canvas/ObjectMaskCapture.h
        App/Congregation/Canvas/ObjectMaskPlan.cpp App/Congregation/Canvas/ObjectMaskPlan.h)
    target_compile_features(CongregationObjectMask PUBLIC cxx_std_23)
    target_include_directories(CongregationObjectMask PUBLIC App/Congregation)
    target_link_libraries(CongregationObjectMask PUBLIC iiSharedCanvas::Native iiVisualCodec::Image)
    # A detached semantic job is shared by desktop windows and independent
    # agent sessions; model files and document ownership remain with callers.
    add_library(CongregationSemanticSelection STATIC
        App/Congregation/Application/SemanticModelResources.cpp App/Congregation/Application/SemanticModelResources.h
        App/Congregation/Application/ObjectInstanceResources.cpp App/Congregation/Application/ObjectInstanceResources.h
        App/Congregation/Application/ObjectMaskJob.cpp App/Congregation/Application/ObjectMaskJob.h App/Congregation/Application/ObjectMaskTicket.h
        App/Congregation/Application/SemanticInference.cpp App/Congregation/Application/SemanticInference.h
        App/Congregation/Application/SemanticSelectionJob.cpp App/Congregation/Application/SemanticSelectionJob.h
        App/Congregation/Application/SemanticSelectionSnapshot.cpp App/Congregation/Application/SemanticSelectionSnapshot.h
        App/Congregation/Application/SemanticSelectionTicket.h App/Congregation/Canvas/SemanticSelection.cpp App/Congregation/Canvas/SemanticSelection.h)
    target_compile_features(CongregationSemanticSelection PUBLIC cxx_std_23)
    target_include_directories(CongregationSemanticSelection PUBLIC App/Congregation)
    target_link_libraries(CongregationSemanticSelection PUBLIC CongregationObjectMask iiSharedCanvas::Native iiVisualCodec::NeuralSegmentation
        PRIVATE iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_library(CongregationPrint STATIC
        App/Congregation/Print/PrintDefaults.cpp App/Congregation/Print/PrintDefaults.h
        App/Congregation/Print/PrintInvocation.cpp App/Congregation/Print/PrintInvocation.h
        App/Congregation/Print/PrintResources.cpp App/Congregation/Print/PrintResources.h
        App/Congregation/Print/PrintFrame.cpp App/Congregation/Print/PrintFrame.h
        App/Congregation/Print/PrintPagePlan.cpp App/Congregation/Print/PrintPagePlan.h
        App/Congregation/Print/PrintSnapshot.cpp App/Congregation/Print/PrintSnapshot.h)
    target_compile_features(CongregationPrint PUBLIC cxx_std_23)
    target_include_directories(CongregationPrint PUBLIC App/Congregation)
    target_link_libraries(CongregationPrint PUBLIC iiSharedCanvas::Native iiPrint::iiPrint
        PRIVATE iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    if(WIN32)
        target_sources(CongregationPrint PRIVATE
            App/Congregation/Print/PrintWindowsRaster.cpp App/Congregation/Print/PrintWindowsSubmit.cpp
            App/Congregation/Print/PrintWindowsNative.cpp App/Congregation/Print/PrintWindowsPrinter.cpp
            App/Congregation/Print/PrintWindowsJob.cpp App/Congregation/Print/PrintWindowsCleanup.cpp
            App/Congregation/Print/PrintWindowsDeviceJob.cpp)
        target_link_libraries(CongregationPrint PRIVATE gdi32 winspool)
    else()
        find_package(Cups REQUIRED)
        find_package(ZLIB REQUIRED)
        target_sources(CongregationPrint PRIVATE
            App/Congregation/Print/PrintProfile.cpp App/Congregation/Print/PrintPdf.cpp
            App/Congregation/Print/PrintCupsSubmit.cpp App/Congregation/Print/PrintCupsNative.cpp
            App/Congregation/Print/PrintCupsServer.cpp App/Congregation/Print/PrintCupsPrinter.cpp
            App/Congregation/Print/PrintCupsDefaults.cpp App/Congregation/Print/PrintCupsPagePolicy.cpp
            App/Congregation/Print/PrintCupsJob.cpp App/Congregation/Print/PrintCupsDeviceJob.cpp)
        target_link_libraries(CongregationPrint PRIVATE Cups::Cups ZLIB::ZLIB
            iiColorManager::iiColorManager iiFileProvider::Native
            iiFileProvider::CoreIO iiFileProvider::Compatibility)
    endif()
endif()
set(_lvui_color_adapter "${_lvui_install_prefix}/share/LVUI/examples/Integrations/App/ColorSelectionSurface.cpp")
if(NOT EXISTS "${_lvui_color_adapter}")
    message(FATAL_ERROR "The installed LVUI color integration source is missing")
endif()
# App-owned orchestration connects iiGUI inputs to the independent command registry.
add_library(CongregationCommandRoutes STATIC App/Congregation/Application/RulerCommands.cpp App/Congregation/Application/RulerCommands.h
    App/Congregation/Application/MenuShortcuts.cpp App/Congregation/Application/MenuShortcuts.h
    App/Congregation/Application/TextCutRouting.cpp App/Congregation/Application/TextCutRouting.h)
target_include_directories(CongregationCommandRoutes PUBLIC App/Congregation)
target_link_libraries(CongregationCommandRoutes PUBLIC iiCommandRegistry::iiCommandRegistry iiGUI::iiGUI)
target_compile_features(CongregationCommandRoutes PUBLIC cxx_std_23)
add_library(CongregationClipboard STATIC App/Congregation/Application/ClipboardImageCache.cpp App/Congregation/Application/ClipboardImageCache.h)
target_include_directories(CongregationClipboard PUBLIC App/Congregation)
target_compile_features(CongregationClipboard PUBLIC cxx_std_23)
target_link_libraries(CongregationClipboard PUBLIC iiSharedCanvas::Native)
add_library(CongregationEditorColor STATIC App/Congregation/Color/EditorColor.cpp App/Congregation/Color/EditorColor.h "${_lvui_color_adapter}")
target_compile_features(CongregationEditorColor PUBLIC cxx_std_23)
target_include_directories(CongregationEditorColor PUBLIC App/Congregation)
target_link_libraries(CongregationEditorColor PUBLIC LVUI::Color iiGUI::iiGUI PRIVATE iiColorManager::iiColorManager)
set(_style_profile "${CMAKE_SOURCE_DIR}/App/Congregation/Shared/Layout.lvui")
lvui_generate_styles(NAME CongregationStyle SOURCE "${_style_profile}" NAMESPACE congregation.native.style OUTPUT_VARIABLE _style_header)
add_custom_target(CongregationStyleHeader DEPENDS "${_style_header}")
add_library(CongregationStyle INTERFACE)
add_dependencies(CongregationStyle CongregationStyleHeader)
target_include_directories(CongregationStyle INTERFACE "${CMAKE_CURRENT_BINARY_DIR}")
# Desktop windows and agents share the detached query. Older mobile SDK kits
# retain their existing API requirement and do not compile this newer planner.
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    add_library(CongregationTimelineGap STATIC App/Congregation/Timeline/TimelineGap.cpp App/Congregation/Timeline/TimelineGap.h)
    target_compile_features(CongregationTimelineGap PUBLIC cxx_std_23)
    target_include_directories(CongregationTimelineGap PUBLIC App/Congregation)
    target_link_libraries(CongregationTimelineGap PUBLIC iiSharedCanvas::Native)
endif()
# Timeline views and independent agents both consume this detached planner;
# neither needs to acquire a dependency on the other's document owner.
add_library(CongregationTimelineSnap STATIC App/Congregation/Timeline/TimelineSnap.cpp App/Congregation/Timeline/TimelineSnap.h)
target_compile_features(CongregationTimelineSnap PUBLIC cxx_std_23)
target_include_directories(CongregationTimelineSnap PUBLIC App/Congregation)
target_link_libraries(CongregationTimelineSnap PUBLIC iiSharedCanvas::Native)
add_library(CongregationArtwork STATIC App/Congregation/Document/SelectedContent.cpp App/Congregation/Canvas/QuickMask.cpp App/Congregation/Canvas/Artwork.cpp App/Congregation/Canvas/ArtworkPattern.cpp App/Congregation/Canvas/PatternTiling.cpp App/Congregation/Canvas/PatternTiling.h App/Congregation/Canvas/ArtworkPerspective.cpp App/Congregation/Canvas/ArtworkSelectionPixels.cpp App/Congregation/Canvas/ArtworkAutoAdjust.cpp App/Congregation/Canvas/SelectionColorExpansion.cpp App/Congregation/Canvas/SelectionColorExpansion.h App/Congregation/Canvas/SelectionCropBounds.cpp App/Congregation/Canvas/SelectionCropBounds.h App/Congregation/Canvas/SelectionAffineTransform.cpp App/Congregation/Canvas/SelectionAffineTransform.h App/Congregation/Canvas/LayerCssExport.cpp App/Congregation/Canvas/LayerCssExport.h App/Congregation/Canvas/LayerSvgExport.cpp App/Congregation/Canvas/LayerSvgExport.h App/Congregation/Canvas/Artwork.h App/Congregation/Storage/SocietyFiles.cpp App/Congregation/Canvas/Shapes.cpp App/Congregation/Document/LegacyCanvas.cpp)
target_sources(CongregationArtwork PRIVATE App/Congregation/Application/EditCommand.cpp App/Congregation/Application/EditCommand.h
    App/Congregation/Application/EditFeatures.cpp App/Congregation/Application/EditFeatures.h)
target_sources(CongregationArtwork PRIVATE App/Congregation/Generation/GenerationApply.cpp App/Congregation/Generation/GenerationApply.h)
target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/TextRasterization.cpp App/Congregation/Canvas/TextRasterization.h App/Congregation/Canvas/ArtworkText.cpp)
target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/ProofPreview.cpp App/Congregation/Canvas/ProofPreview.h)
target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/VideoCachePolicy.cpp App/Congregation/Canvas/VideoCachePolicy.h
    App/Congregation/Canvas/VideoRasterization.cpp App/Congregation/Canvas/VideoRasterization.h App/Congregation/Canvas/ArtworkRasterizeVideo.cpp
    App/Congregation/Canvas/VectorMaskRasterization.cpp App/Congregation/Canvas/VectorMaskRasterization.h
    App/Congregation/Canvas/GroupVectorMaskRasterization.cpp App/Congregation/Canvas/GroupVectorMaskRasterization.h
    App/Congregation/Canvas/ArtworkRasterizeVectorMask.cpp)
target_sources(CongregationArtwork PRIVATE
    App/Congregation/Canvas/CustomShapeCapture.cpp App/Congregation/Canvas/CustomShapeCapture.h App/Congregation/Canvas/ArtworkCustomShape.cpp
    App/Congregation/Canvas/ShapeRasterization.cpp App/Congregation/Canvas/ShapeRasterization.h App/Congregation/Canvas/ArtworkRasterizeShapes.cpp
    App/Congregation/Canvas/LayerRasterization.cpp App/Congregation/Canvas/LayerRasterization.h App/Congregation/Canvas/ArtworkRasterizeLayers.cpp
    App/Congregation/Canvas/SnapSolver.cpp App/Congregation/Canvas/SnapSolver.h App/Congregation/Canvas/SnapSettings.cpp App/Congregation/Canvas/SnapSettings.h
    App/Congregation/Canvas/SnapLayerTargets.cpp App/Congregation/Canvas/SnapLayerTargets.h
    App/Congregation/Canvas/SampledBrush.cpp App/Congregation/Canvas/SampledBrush.h App/Congregation/Canvas/EmbeddedRenderBudget.h
    App/Congregation/Canvas/PatternCapture.cpp App/Congregation/Canvas/PatternCapture.h
    App/Congregation/Canvas/OpenAsCodec.cpp App/Congregation/Canvas/OpenAsCodec.h App/Congregation/Canvas/ArtworkOpenAs.cpp
    App/Congregation/Canvas/ArtworkRevealAll.cpp App/Congregation/Canvas/ArtworkVectorMask.cpp App/Congregation/Canvas/ArtworkLayerMaskApply.cpp App/Congregation/Canvas/ArtworkMaskFromTransparency.cpp App/Congregation/Canvas/ArtworkPixelAspect.cpp
    App/Congregation/Canvas/LayerContentGeometry.cpp App/Congregation/Canvas/LayerAlignment.cpp App/Congregation/Canvas/ArtworkLayerAlignment.cpp
    App/Congregation/Canvas/LayerGrouping.cpp App/Congregation/Canvas/ArtworkLayerGrouping.cpp
    App/Congregation/Canvas/LayerFixedTransform.cpp App/Congregation/Canvas/ArtworkFixedTransform.cpp App/Congregation/Canvas/ArtworkSelectedTransform.cpp App/Congregation/Canvas/ArtworkLinkedLayers.cpp
    App/Congregation/Canvas/ArtworkSaveCopy.cpp App/Congregation/Canvas/ArtworkSelectionFeather.cpp App/Congregation/Canvas/ArtworkSelectionResize.cpp
    App/Congregation/Canvas/ArtworkSelectionRefinement.cpp App/Congregation/Canvas/ArtworkImmediateFilters.cpp App/Congregation/Canvas/ArtworkPasteSpecial.cpp App/Congregation/Canvas/ArtworkCopySelection.cpp App/Congregation/Canvas/ArtworkLayerStyle.cpp App/Congregation/Canvas/LayerStyleCodec.cpp App/Congregation/Canvas/LayerStyleCodec.h App/Congregation/Canvas/ArtworkCombineShapes.cpp App/Congregation/Canvas/ArtworkVideoFrames.cpp
    App/Congregation/Canvas/LayerQuickExport.cpp App/Congregation/Canvas/LayerQuickExport.h
    App/Congregation/Canvas/LayerQuickExportFiles.cpp App/Congregation/Canvas/LayerQuickExportFiles.h)
target_compile_definitions(CongregationArtwork PRIVATE CONGREGATION_VIDEO_IMPORT=$<BOOL:${CONGREGATION_VIDEO_IMPORT}>)
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    # Consumers compiling the shared menu projection need the same SDK gate.
    target_compile_definitions(CongregationArtwork PUBLIC CONGREGATION_VIDEO_SOURCE_FRAME_API=1)
    target_compile_definitions(CongregationArtwork PUBLIC CONGREGATION_LAYER_SLICE_API=1)
    target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/NoteImport.cpp App/Congregation/Canvas/NoteImport.h App/Congregation/Canvas/ArtworkNotes.cpp)
    target_link_libraries(CongregationArtwork PUBLIC iiGeneralDocument::Pdf)
    target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/LayerSlicePlan.cpp App/Congregation/Canvas/LayerSlicePlan.h
        App/Congregation/Canvas/ColorModeConversion.cpp App/Congregation/Canvas/ColorModeConversion.h App/Congregation/Canvas/ArtworkColorMode.cpp
        App/Congregation/Canvas/MultichannelConversion.cpp App/Congregation/Canvas/NativeLayerMerge.cpp
        App/Congregation/Canvas/ShapeMergePolicy.cpp App/Congregation/Canvas/ShapeMergePolicy.h
        App/Congregation/Canvas/LayerSliceBudget.h App/Congregation/Canvas/LayerSliceOverlay.cpp App/Congregation/Canvas/LayerSliceOverlay.h
        App/Congregation/Canvas/SnapSliceTargets.cpp App/Congregation/Canvas/SnapSliceTargets.h App/Congregation/Canvas/ArtworkLayerSlices.cpp
        App/Congregation/Canvas/ScannedPhotoPlan.cpp App/Congregation/Canvas/ScannedPhotoPlan.h
        App/Congregation/Canvas/VideoReplacement.cpp App/Congregation/Canvas/VideoReplacement.h
        App/Congregation/Canvas/ArtworkScene3D.cpp App/Congregation/Canvas/Scene3DStroke.cpp App/Congregation/Canvas/Scene3DStroke.h App/Congregation/Canvas/ArtworkScripts.cpp App/Congregation/Scene/Scene3DWorkPath.cpp App/Congregation/Scene/Scene3DWorkPath.h
        App/Congregation/Canvas/WorkPathOverlay.cpp App/Congregation/Canvas/WorkPathOverlay.h
        App/Congregation/Canvas/GuidePlan.cpp App/Congregation/Canvas/GuidePlan.h App/Congregation/Canvas/ArtworkGuides.cpp
        App/Congregation/Canvas/ArtworkSequence.cpp App/Congregation/Timeline/SequenceCommands.cpp App/Congregation/Timeline/SequenceCommands.h
        App/Congregation/Timeline/SequenceMove.cpp App/Congregation/Timeline/SequenceMove.h
        App/Congregation/Timeline/SequenceFramePlan.cpp App/Congregation/Timeline/SequenceFramePlan.h App/Congregation/Timeline/SequenceEffectTime.h
        App/Congregation/Timeline/SequenceFrameCaptions.cpp App/Congregation/Timeline/SequenceFrameCaptions.h
        App/Congregation/Timeline/SequenceFrameDecode.cpp App/Congregation/Timeline/SequenceFrameDecode.h
        App/Congregation/Timeline/SequenceFrameComposite.cpp App/Congregation/Timeline/SequenceFrameComposite.h
        App/Congregation/Timeline/SequenceOpticalFlow.cpp App/Congregation/Timeline/SequenceOpticalFlow.h)
endif()
if(CONGREGATION_VIDEO_IMPORT)
    target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/VideoDecoder.cpp App/Congregation/Canvas/VideoDecoder.h)
    target_link_libraries(CongregationArtwork PRIVATE iiVisualCodec::Video)
endif()
target_compile_features(CongregationArtwork PUBLIC cxx_std_23)
target_include_directories(CongregationArtwork PUBLIC App/Congregation)
target_compile_definitions(CongregationArtwork PUBLIC CONGREGATION_NATIVE_WIDGET_ABI="${iiGUI_NATIVE_ABI_ID}")
# Load the selected paint engine before packages that also reference its install name.
target_link_libraries(CongregationArtwork PUBLIC iiPaintEngine::iiPaintEngine Congregation::Engine CongregationTimelineSnap iiColorManager::iiColorManager
    iiSharedCanvas::Native iiSocietyContainer::MobileStorage CongregationLayerNameSearch
    PRIVATE iiGUI::iiGUI iiBrushTools::iiBrushTools iiGraphicAdjust::iiGraphicAdjust iiVisualCodec::Image)
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    target_link_libraries(CongregationArtwork PRIVATE iiJson::iiJson)
endif()
if(TARGET CongregationTimelineGap)
    target_link_libraries(CongregationArtwork PUBLIC CongregationTimelineGap)
endif()
if(TARGET CongregationScene3D)
    target_link_libraries(CongregationArtwork PUBLIC CongregationScene3D)
endif()
if(TARGET CongregationObjectMask)
    target_sources(CongregationArtwork PRIVATE App/Congregation/Canvas/ArtworkObjectMasks.cpp)
    target_link_libraries(CongregationArtwork PRIVATE CongregationObjectMask)
endif()
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    # Resource resolution is shared by window and independent agent owners;
    # the returned profile bytes never carry file handles or system authority.
    add_library(CongregationProofResources STATIC
        App/Congregation/Application/ProofPreviewPolicy.cpp App/Congregation/Application/ProofPreviewPolicy.h
        App/Congregation/Application/ProofPreviewResources.cpp App/Congregation/Application/ProofPreviewResources.h
        App/Congregation/Application/ColorModeResources.cpp App/Congregation/Application/ColorModeResources.h)
    target_compile_features(CongregationProofResources PUBLIC cxx_std_23)
    target_include_directories(CongregationProofResources PUBLIC App/Congregation)
    target_link_libraries(CongregationProofResources PUBLIC CongregationArtwork
        PRIVATE CongregationPrint iiJson::iiJson iiFileProvider::Native)
    find_package(iiTimelineRender 0.1 CONFIG REQUIRED HINTS "$ENV{HOME}/.local/SDK/iiTimelineRender")
    find_package(iiAudioProcessing 0.1 CONFIG REQUIRED)
    find_package(iiDeviceMultimedia 0.2 CONFIG REQUIRED)
    add_library(CongregationSequenceRender STATIC
        App/Congregation/Application/SequenceRenderPolicy.cpp App/Congregation/Application/SequenceRenderPolicy.h
        App/Congregation/Application/SequenceCaptionPolicy.cpp App/Congregation/Application/SequenceCaptionPolicy.h
        App/Congregation/Application/SequenceCaptionRaster.cpp App/Congregation/Application/SequenceCaptionRaster.h
        App/Congregation/Application/SequenceRenderJob.cpp App/Congregation/Application/SequenceRenderJob.h
        App/Congregation/Application/SequenceRenderCache.cpp App/Congregation/Application/SequenceRenderCache.h
        App/Congregation/Application/SequenceAudioRender.cpp App/Congregation/Application/SequenceAudioRender.h
        App/Congregation/Application/SequenceAudioPlayback.cpp App/Congregation/Application/SequenceAudioPlayback.h)
    target_compile_features(CongregationSequenceRender PUBLIC cxx_std_23)
    target_include_directories(CongregationSequenceRender PUBLIC App/Congregation)
    target_link_libraries(CongregationSequenceRender PUBLIC CongregationArtwork iiTimelineRender::iiTimelineRender
        PRIVATE iiJson::iiJson iiFileProvider::Native iiGUI::iiGUI iiAudioProcessing::iiAudioProcessing
                iiDeviceMultimedia::iiDeviceMultimedia)
    if(WIN32)
        target_link_libraries(CongregationSequenceRender PRIVATE ole32)
    endif()
    target_compile_definitions(CongregationSequenceRender PRIVATE CONGREGATION_VIDEO_IMPORT=$<BOOL:${CONGREGATION_VIDEO_IMPORT}>)
    if(CONGREGATION_VIDEO_IMPORT)
        target_link_libraries(CongregationSequenceRender PRIVATE iiVisualCodec::Video)
    endif()
endif()
file(READ "${CMAKE_SOURCE_DIR}/resources/canvas-presets.json" _canvas_catalogue)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "resources/canvas-presets.json")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/CanvasCatalogue.generated.h" CONTENT "#pragma once\n#include <string_view>\nnamespace congregation::native::data { inline constexpr std::string_view canvas_catalogue = R\"CATALOG(${_canvas_catalogue})CATALOG\"; }\n")
add_library(CongregationCanvasSetup STATIC App/Congregation/Canvas/CanvasSetupModel.cpp)
target_compile_features(CongregationCanvasSetup PUBLIC cxx_std_23)
target_include_directories(CongregationCanvasSetup PUBLIC App/Congregation PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(CongregationCanvasSetup PUBLIC iiSDKCore::Runtime iiJson::iiJson)
add_library(CongregationToolSettings STATIC App/Congregation/Tools/ToolSettings.cpp App/Congregation/Tools/ToolSettingsBrush.cpp App/Congregation/Tools/GradientSettings.cpp App/Congregation/Timeline/TimelineModel.cpp App/Congregation/Tools/ToolPanelCatalog.cpp)
target_compile_features(CongregationToolSettings PUBLIC cxx_std_23)
target_include_directories(CongregationToolSettings PUBLIC App/Congregation)
target_link_libraries(CongregationToolSettings PUBLIC Congregation::Engine CongregationTimelineSnap iiSharedCanvas::Native iiBrushTools::iiBrushTools)
add_library(CongregationLayerPreview STATIC App/Congregation/Timeline/LayerPreview.cpp App/Congregation/Timeline/LayerPreview.h
    App/Congregation/Timeline/LayerGroupProjection.cpp App/Congregation/Timeline/LayerGroupProjection.h)
target_compile_features(CongregationLayerPreview PUBLIC cxx_std_23)
target_include_directories(CongregationLayerPreview PUBLIC App/Congregation)
target_link_libraries(CongregationLayerPreview PUBLIC iiSharedCanvas::Native iiGUI::iiGUI LVUI::Native CongregationLayerNameSearch)
add_library(CongregationPresentation STATIC App/Congregation/Shared/PresentationList.cpp App/Congregation/Shared/PresentationList.h)
target_compile_features(CongregationPresentation PUBLIC cxx_std_23)
target_include_directories(CongregationPresentation PUBLIC App/Congregation)
target_link_libraries(CongregationPresentation PUBLIC iiSDKCore::Runtime LVUI::Native)
if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    find_package(iiPresetManager 0.1 CONFIG REQUIRED)
    add_library(CongregationBrushPresets STATIC App/Congregation/Application/BrushPresetStore.cpp App/Congregation/Application/BrushPresetStore.h
        App/Congregation/Application/BrushPresetSession.cpp App/Congregation/Application/BrushPresetSession.h
        App/Congregation/Application/BrushPresetRuntime.cpp App/Congregation/Application/BrushPresetRuntime.h)
    target_include_directories(CongregationBrushPresets PUBLIC App/Congregation)
    target_compile_features(CongregationBrushPresets PUBLIC cxx_std_23)
    # The public value contract exposes paint-engine types only. Catalog,
    # persistence and JSON are implementation dependencies of this module.
    target_link_libraries(CongregationBrushPresets PUBLIC iiPaintEngine::iiPaintEngine
        PRIVATE iiPresetManager::iiPresetManager iiFileProvider::Native iiFileProvider::CoreIO
                iiFileProvider::Compatibility iiJson::iiJson)
    # Pattern persistence is desktop-owned and keeps its catalog dependencies private.
    add_library(CongregationPatternPresets STATIC App/Congregation/Application/PatternPresetStore.cpp App/Congregation/Application/PatternPresetStore.h
        App/Congregation/Application/PatternPresetSession.cpp App/Congregation/Application/PatternPresetSession.h)
    target_include_directories(CongregationPatternPresets PUBLIC App/Congregation)
    target_compile_features(CongregationPatternPresets PUBLIC cxx_std_23)
    target_link_libraries(CongregationPatternPresets PUBLIC iiSharedCanvas::Native
        PRIVATE iiPresetManager::iiPresetManager iiFileProvider::Native iiFileProvider::CoreIO
                iiFileProvider::Compatibility iiJson::iiJson)
    # Vector shape persistence owns no window or document; the canvas target
    # supplies bounded geometry validation while storage dependencies stay private.
    add_library(CongregationCustomShapePresets STATIC App/Congregation/Application/CustomShapePresetStore.cpp
        App/Congregation/Application/CustomShapePresetStore.h App/Congregation/Application/CustomShapePresetSession.cpp
        App/Congregation/Application/CustomShapePresetSession.h)
    target_include_directories(CongregationCustomShapePresets PUBLIC App/Congregation)
    target_compile_features(CongregationCustomShapePresets PUBLIC cxx_std_23)
    target_link_libraries(CongregationCustomShapePresets PUBLIC iiSharedCanvas::Native
        PRIVATE CongregationArtwork iiPresetManager::iiPresetManager iiFileProvider::Native
                iiFileProvider::CoreIO iiFileProvider::Compatibility iiJson::iiJson)
    # Migration orchestrates the existing independent, checked catalog stores.
    add_library(CongregationPresetMigration STATIC App/Congregation/Application/PresetMigration.cpp App/Congregation/Application/PresetMigration.h)
    target_include_directories(CongregationPresetMigration PUBLIC App/Congregation)
    target_compile_features(CongregationPresetMigration PUBLIC cxx_std_23)
    target_link_libraries(CongregationPresetMigration PUBLIC CongregationBrushPresets CongregationPatternPresets
        CongregationCustomShapePresets PRIVATE iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_library(CongregationPixelRatio STATIC App/Congregation/Application/PixelRatioCatalog.cpp App/Congregation/Application/PixelRatioCatalog.h
        App/Congregation/Application/PixelRatioBuiltins.h App/Congregation/Application/PixelRatioStore.cpp App/Congregation/Application/PixelRatioStore.h
        App/Congregation/Application/PixelRatioSession.cpp App/Congregation/Application/PixelRatioSession.h
        App/Congregation/Application/MeasurementScaleCatalog.cpp App/Congregation/Application/MeasurementScaleCatalog.h
        App/Congregation/Application/MeasurementDataPoints.cpp App/Congregation/Application/MeasurementDataPoints.h
        App/Congregation/Application/MeasurementDataPointMenu.h)
    target_include_directories(CongregationPixelRatio PUBLIC App/Congregation)
    target_compile_features(CongregationPixelRatio PUBLIC cxx_std_23)
    target_link_libraries(CongregationPixelRatio PUBLIC iiFileProvider::Native iiFileProvider::CoreIO
        iiFileProvider::Compatibility iiJson::iiJson iiSharedCanvas::Native)
endif()
# The agent is a plain executable with an explicitly supplied temporary root.
# It does not create a window and can be built without the GUI application.
option(CONGREGATION_BUILD_AGENT "Build the standalone headless agent" ON)
if(CONGREGATION_BUILD_AGENT AND CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    find_package(iiDocumentSession 0.1.1 CONFIG REQUIRED)
    add_executable(CongregationAgent App/Congregation/Agent/AgentMain.cpp
        App/Congregation/Agent/MaskAgent.cpp App/Congregation/Agent/MaskAgent.h
        App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
    target_compile_features(CongregationAgent PRIVATE cxx_std_23)
    if(MINGW)
        target_link_options(CongregationAgent PRIVATE -municode)
    endif()
    target_include_directories(CongregationAgent PRIVATE App/Congregation)
    target_compile_definitions(CongregationAgent PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1
        CONGREGATION_DESKTOP_PRINT=1 CONGREGATION_DESKTOP_SEMANTIC=1 CONGREGATION_SCRIPT_ENGINE=1 CONGREGATION_GENERATION_AGENT=1)
    target_link_libraries(CongregationAgent PRIVATE CongregationArtwork iiJson::iiJson
        iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets
        CongregationPrint CongregationSemanticSelection CongregationGeneration CongregationProofResources CongregationSequenceRender CongregationScript)
    install(TARGETS CongregationAgent RUNTIME DESTINATION bin)
    install(FILES App/Congregation/Agent/congregation_mask.py DESTINATION share/Congregation/agent)
endif()
lvui_generate(NAME ToolPanelView SOURCE App/Congregation/Tools/ToolPanel.lvui OUTPUT_VARIABLE _tool_panel_view STYLE_FILE "${_style_profile}" INCLUDES Tools/ToolPanelBackend.h)
lvui_generate(NAME InspectorPanelView SOURCE App/Congregation/Workspace/InspectorPanel.lvui OUTPUT_VARIABLE _inspector_panel_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/InspectorPanelBackend.h)
lvui_generate(NAME GenerationChoiceView SOURCE App/Congregation/Workspace/GenerationChoice.lvui OUTPUT_VARIABLE _generation_choice_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/GenerationChoiceBackend.h)
lvui_generate(NAME BrushLibraryView SOURCE App/Congregation/Workspace/BrushLibrary.lvui OUTPUT_VARIABLE _brush_library_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/InspectorPanelBackend.h)
lvui_generate(NAME AssetLibraryPanelView SOURCE App/Congregation/Assets/AssetLibrary.lvui OUTPUT_VARIABLE _asset_library_panel_view STYLE_FILE "${_style_profile}" INCLUDES Assets/AssetLibraryBackend.h)
lvui_generate(NAME GradientInspectorView SOURCE App/Congregation/Workspace/GradientInspector.lvui OUTPUT_VARIABLE _gradient_inspector_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/GradientInspectorState.h)
lvui_generate(NAME GlyphInspectorView SOURCE App/Congregation/Workspace/GlyphInspector.lvui OUTPUT_VARIABLE _glyph_inspector_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/InspectorPanelBackend.h)
lvui_generate(NAME HistogramInspectorView SOURCE App/Congregation/Workspace/HistogramInspector.lvui OUTPUT_VARIABLE _histogram_inspector_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/HistogramInspectorState.h)
lvui_generate(NAME NavigatorInspectorView SOURCE App/Congregation/Workspace/NavigatorInspector.lvui OUTPUT_VARIABLE _navigator_inspector_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/NavigatorInspectorState.h)
lvui_generate(NAME InspectorRailView SOURCE App/Congregation/Workspace/InspectorRail.lvui OUTPUT_VARIABLE _inspector_rail_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/InspectorRailState.h)
add_custom_target(CongregationToolPanelGenerated DEPENDS "${_tool_panel_view}" "${_inspector_panel_view}" "${_generation_choice_view}" "${_brush_library_view}" "${_asset_library_panel_view}" "${_gradient_inspector_view}" "${_glyph_inspector_view}" "${_histogram_inspector_view}" "${_navigator_inspector_view}" "${_inspector_rail_view}")
if(CONGREGATION_BUILD_GUI)
    include(cmake/AppIcon.cmake)
    find_package(iiGUI 0.5.0 CONFIG REQUIRED)
    lvui_generate(NAME MainView SOURCE App/Congregation/Workspace/Main.lvui OUTPUT_VARIABLE _main_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/EditorBackend.h Shared/NativeViewBackend.h)
    lvui_generate(NAME PreferencesView SOURCE App/Congregation/Preferences/Preferences.lvui OUTPUT_VARIABLE _preferences_view STYLE_FILE "${_style_profile}" INCLUDES Workspace/EditorBackend.h)
    lvui_generate(NAME CanvasSetupView SOURCE App/Congregation/Canvas/CanvasSetup.lvui OUTPUT_VARIABLE _setup_view STYLE_FILE "${_style_profile}" INCLUDES Canvas/CanvasSetupModel.h Shared/NativeViewBackend.h)
    add_custom_target(CongregationGeneratedViews DEPENDS "${_main_view}" "${_preferences_view}" "${_setup_view}")
    add_dependencies(CongregationGeneratedViews CongregationToolPanelGenerated)
    set(_workspace_sources App/Congregation/Canvas/CanvasSetupWindow.cpp App/Congregation/Canvas/CanvasSetupWindow.h App/Congregation/Application/MainWindow.cpp App/Congregation/Application/MainWindow.h App/Congregation/Workspace/WorkspaceView.cpp App/Congregation/Workspace/WorkspaceView.h
        App/Congregation/Shared/EditorPalette.cpp App/Congregation/Shared/EditorPalette.h
        App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/OwnedWidgetStyle.h App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanel.h App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelBackend.h App/Congregation/Tools/ToolPanelDesignRow.cpp App/Congregation/Tools/ToolPanelDesignRow.h
        App/Congregation/Timeline/TimelineView.cpp App/Congregation/Timeline/TimelineView.h)
    set(_figma_resources "${CMAKE_SOURCE_DIR}/resources/figma/coastal-house.png" "${CMAKE_SOURCE_DIR}/resources/figma/mountain-study.png"
        "${CMAKE_SOURCE_DIR}/resources/figma/playhead-marker.svg" "${CMAKE_SOURCE_DIR}/resources/figma/playhead-line.svg")
    foreach(_brush_study RANGE 1 6)
        list(APPEND _figma_resources "${CMAKE_SOURCE_DIR}/resources/figma/brush-study-${_brush_study}.png")
    endforeach()
    set(_mask_agent_python "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set(_congregation_runtime_resources ${_figma_resources} ${iiGUI_NATIVE_RESOURCES} ${_app_icon_resources} ${_mask_agent_python})
    set(_congregation_text_licenses)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/licenses")
        configure_file("${CMAKE_SOURCE_DIR}/third_party/quickjs/LICENSE"
            "${CMAKE_CURRENT_BINARY_DIR}/licenses/QuickJS-NG-MIT.txt" COPYONLY)
        set(_congregation_text_licenses
            "${CMAKE_SOURCE_DIR}/resources/licenses/iiTextServices-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/ICU-Unicode-3.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/iiDocumentSession-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/iiPrint-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/iiTimelineRender-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/ii3DScene-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/ii3DRender-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/ii3DPrinting-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/Manifold-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/Manifold-AUTHORS.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/Assimp-BSD-3-Clause.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/Clipper2-Boost-1.0.txt"
            "${CMAKE_CURRENT_BINARY_DIR}/licenses/QuickJS-NG-MIT.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/json-c-MIT.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/OpenSSL-Apache-2.0.txt"
            "${CMAKE_SOURCE_DIR}/resources/licenses/LittleCMS2-MIT.txt")
        foreach(_notice IN LISTS _congregation_text_licenses)
            if(NOT EXISTS "${_notice}")
                message(FATAL_ERROR "Desktop dependency license notice missing: ${_notice}")
            endif()
        endforeach()
        if(NOT APPLE)
            list(APPEND _congregation_runtime_resources ${_congregation_text_licenses})
        endif()
    endif()
    set(_congregation_bundle_resources)
    if(APPLE)
        set(_congregation_bundle_resources RESOURCES ${_congregation_runtime_resources})
    endif()
    iisdkcore_add_application(Congregation GUI SOURCES ${_app_icon_sources} ${_workspace_sources} App/Congregation/Application/Application.cpp App/Congregation/Application/CanvasToolBindings.cpp App/Congregation/Application/CanvasToolBindings.h App/Congregation/Application/ChildWindowGeneration.h App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorLayout.h App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Canvas/CanvasViewFitLayer.cpp App/Congregation/Canvas/CanvasView.h App/Congregation/Canvas/LayerContentBounds.cpp App/Congregation/Canvas/LayerContentBounds.h App/Congregation/Workspace/EditorBackend.cpp App/Congregation/Workspace/EditorBackend.h App/Congregation/Workspace/ToolPreferences.cpp App/Congregation/Workspace/ToolPreferences.h App/Congregation/Tools/ToolShortcuts.cpp App/Congregation/Tools/ToolShortcuts.h
        LIBRARIES CongregationCommandRoutes CongregationClipboard CongregationArtwork CongregationToolSettings CongregationCanvasSetup CongregationStyle CongregationPresentation CongregationEditorColor CongregationLayerPreview LVUI::Native iiGUI::iiGUI ${_congregation_bundle_resources})
    target_sources(Congregation PRIVATE App/Congregation/Storage/SocietyRecovery.cpp App/Congregation/Storage/SocietyRecovery.h)
    if(TARGET CongregationAgent)
        # A standard application build must also produce the installed agent.
        add_dependencies(Congregation CongregationAgent)
    endif()
    if(NOT APPLE)
        # Development builds reference the original files instead of copying
        # resources into the build tree. Existing unrelated files are protected.
        foreach(_resource IN LISTS _congregation_runtime_resources)
            get_filename_component(_resource_name "${_resource}" NAME)
            add_custom_command(TARGET Congregation POST_BUILD
                COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                    "${_resource}" "$<TARGET_FILE_DIR:Congregation>/resources/${_resource_name}"
                VERBATIM)
        endforeach()
        if(TARGET CongregationGeneration)
            add_custom_command(TARGET Congregation POST_BUILD
                COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                    "${iiLocalDiffusion_GENERATION_RESOURCES}/generation-defaults.json"
                    "$<TARGET_FILE_DIR:Congregation>/iiLocalDiffusion/resources/generation-defaults.json" VERBATIM)
        endif()
    endif()
    target_sources(Congregation PRIVATE App/Congregation/Agent/MaskAgent.cpp App/Congregation/Agent/MaskAgent.h)
    target_link_libraries(Congregation PRIVATE iiVisualCodec::Image)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        find_package(iiDocumentSession 0.1.1 CONFIG REQUIRED)
        target_sources(Congregation PRIVATE
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/DocumentWorkspace.h App/Congregation/Application/DuplicateRenderBudget.h
            App/Congregation/Application/ScannedPhotoPolicy.cpp App/Congregation/Application/ScannedPhotoPolicy.h
            App/Congregation/Application/DocumentWindow.cpp App/Congregation/Application/DocumentWindow.h
            App/Congregation/Application/DocumentMenu.cpp App/Congregation/Application/DocumentMenu.h
            App/Congregation/Application/RecentDocumentStore.cpp App/Congregation/Application/RecentDocumentStore.h
            App/Congregation/Application/PixelRatioMenu.cpp App/Congregation/Application/PixelRatioMenu.h
            App/Congregation/Application/WorkspaceHistoryPurge.cpp App/Congregation/Application/WorkspaceHistoryPurge.h
            App/Congregation/Application/PurgeAll.cpp App/Congregation/Application/PurgeAll.h)
        target_link_libraries(Congregation PRIVATE iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets CongregationPrint CongregationSemanticSelection CongregationGeneration CongregationProofResources CongregationSequenceRender CongregationScript)
        target_compile_definitions(Congregation PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1 CONGREGATION_DESKTOP_PRINT=1 CONGREGATION_DESKTOP_SEMANTIC=1 CONGREGATION_SCRIPT_ENGINE=1 CONGREGATION_GENERATION_AGENT=1)
        # Keep development resources in resources/ and link them into the
        # native app's resource directory before bundle signing.
        if(APPLE)
            set(_congregation_print_resource_dir "$<TARGET_BUNDLE_CONTENT_DIR:Congregation>/Resources")
        else()
            set(_congregation_print_resource_dir "$<TARGET_FILE_DIR:Congregation>/resources")
        endif()
        set(_print_defaults "${CMAKE_SOURCE_DIR}/resources/print-one-copy.json")
        set(_scanned_photo_policy "${CMAKE_SOURCE_DIR}/resources/scanned-photo-policy.json")
        set(_proof_policy "${CMAKE_SOURCE_DIR}/resources/proof-preview-policy.json")
        set(_color_mode_policy "${CMAKE_SOURCE_DIR}/resources/color-mode-policy.json")
        set(_proof_profile "${CMAKE_SOURCE_DIR}/resources/color/proof-fogra39l.icc")
        set(_proof_license "${CMAKE_SOURCE_DIR}/resources/licenses/FOGRA39L-CTAN-README.txt")
        set(_sequence_render_policy "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json")
        set(_sequence_caption_policy "${CMAKE_SOURCE_DIR}/resources/sequence-caption-policy.json")
        set(_scene_3d_policy "${CMAKE_SOURCE_DIR}/resources/scene-3d-policy.json")
        set(_scene_3d_mesh_presets "${CMAKE_SOURCE_DIR}/resources/scene-3d-mesh-presets.json")
        set(_shape_merge_policy "${CMAKE_SOURCE_DIR}/resources/shape-merge-policy.json")
        set(_script_policy "${CMAKE_SOURCE_DIR}/resources/script-policy.json")
        set(_print_profile "${CMAKE_SOURCE_DIR}/resources/color/print-srgb.icc")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_print_defaults}" "${_print_profile}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_scanned_photo_policy}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_proof_policy}" "${_proof_profile}" "${_proof_license}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_color_mode_policy}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_sequence_render_policy}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_sequence_caption_policy}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_scene_3d_policy}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_scene_3d_mesh_presets}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_shape_merge_policy}")
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_script_policy}")
        add_custom_command(TARGET Congregation POST_BUILD
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_scanned_photo_policy}" "${_congregation_print_resource_dir}/scanned-photo-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_proof_policy}" "${_congregation_print_resource_dir}/proof-preview-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_color_mode_policy}" "${_congregation_print_resource_dir}/color-mode-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_sequence_render_policy}" "${_congregation_print_resource_dir}/sequence-render-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_sequence_caption_policy}" "${_congregation_print_resource_dir}/sequence-caption-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_scene_3d_policy}" "${_congregation_print_resource_dir}/scene-3d-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_scene_3d_mesh_presets}" "${_congregation_print_resource_dir}/scene-3d-mesh-presets.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_shape_merge_policy}" "${_congregation_print_resource_dir}/shape-merge-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_script_policy}" "${_congregation_print_resource_dir}/script-policy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_proof_profile}" "${_congregation_print_resource_dir}/color/proof-fogra39l.icc"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_proof_license}" "${_congregation_print_resource_dir}/licenses/FOGRA39L-CTAN-README.txt"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_print_defaults}" "${_congregation_print_resource_dir}/print-one-copy.json"
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                --hardlink "${_print_profile}" "${_congregation_print_resource_dir}/color/print-srgb.icc"
            VERBATIM)
        # Keep all model bytes and license notices in the source resource tree;
        # hard links let a packaged app move independently without copies in
        # the build tree or silently replacing an unrelated destination.
        foreach(_model_file IN ITEMS models.json subject.param subject.bin sky.param sky.bin
                U2NET-LICENSE.txt SKY-LICENSE.txt NCNN-LICENSE.txt NOTICE.txt)
            set(_model_source "${CMAKE_SOURCE_DIR}/resources/models/semantic-selection/${_model_file}")
            set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_model_source}")
            add_custom_command(TARGET Congregation POST_BUILD
                COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                    --hardlink "${_model_source}" "${_congregation_print_resource_dir}/models/semantic-selection/${_model_file}"
                VERBATIM)
        endforeach()
        foreach(_model_file IN ITEMS model.json model.param model.bin provenance.json
                YOLACT-LICENSE.txt NCNN-LICENSE.txt NOTICE.txt)
            set(_model_source "${CMAKE_SOURCE_DIR}/resources/models/instance-segmentation/${_model_file}")
            set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS "${_model_source}")
            add_custom_command(TARGET Congregation POST_BUILD
                COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py"
                    --hardlink "${_model_source}" "${_congregation_print_resource_dir}/models/instance-segmentation/${_model_file}"
                VERBATIM)
        endforeach()
    endif()
    if(APPLE)
        set_source_files_properties("${_congregation_command_registry_license}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/licenses/iiCommandRegistry")
        target_sources(Congregation PRIVATE "${_congregation_command_registry_license}")
    endif()
    add_dependencies(Congregation CongregationAppIconCheck CongregationGeneratedViews)
    if(APPLE)
        # An icon-only update must rerun bundle packaging and its signature.
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS ${_app_icon_resources})
    endif()
    if(APPLE)
        set_source_files_properties(${_figma_resources} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/figma)
    endif()
    target_include_directories(Congregation PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(Congregation BEFORE PRIVATE ${_lvui_native_include})
    target_include_directories(Congregation BEFORE PRIVATE "${_congregation_update_include}" "${_congregation_account_include}")
    target_include_directories(Congregation BEFORE PRIVATE ${_iigui_native_include})
    target_compile_features(Congregation PRIVATE cxx_std_23)
    target_compile_definitions(Congregation PRIVATE CONGREGATION_VERSION="${PROJECT_VERSION}")
    set_target_properties(Congregation PROPERTIES CXX_EXTENSIONS OFF MACOSX_BUNDLE_GUI_IDENTIFIER com.iisacc.congregation.painter MACOSX_BUNDLE_BUNDLE_NAME Congregation MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}" MACOSX_BUNDLE_BUNDLE_VERSION "${CONGREGATION_BUNDLE_VERSION}" MACOSX_BUNDLE_ICON_FILE Appicon.icns)
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        foreach(_notice IN ITEMS iiGraphicAdjust/LICENSE iiGraphicAdjust/photocraft/LICENSE-MIT iiGraphicAdjust/lightcraft/LICENSE-MIT)
            get_filename_component(_notice_dir "${_notice}" DIRECTORY)
            set_source_files_properties("${_congregation_graphic_notices}/${_notice}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/licenses/${_notice_dir}")
            target_sources(Congregation PRIVATE "${_congregation_graphic_notices}/${_notice}")
        endforeach()
        set_source_files_properties("${_lvui_icon_notices}/LVRS-MIT.txt" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/licenses/LVUI")
        target_sources(Congregation PRIVATE "${_lvui_icon_notices}/LVRS-MIT.txt")
        set_source_files_properties("${CMAKE_SOURCE_DIR}/resources/licenses/iiColorManager-MIT.txt" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/licenses/iiColorManager")
        target_sources(Congregation PRIVATE "${CMAKE_SOURCE_DIR}/resources/licenses/iiColorManager-MIT.txt")
        include(cmake/iPadOS.cmake)
        congregation_configure_ipados(Congregation)
    elseif(APPLE)
        include(cmake/NativeBundleSDK.cmake)
        # iiSDKBuilder stages SDKs independently, so the GUI library must be
        # admitted explicitly alongside the other selected module locations.
        congregation_bundle_sdk_arguments(_congregation_gui_bundle_args iiGUI::iiGUI)
        congregation_bundle_sdk_arguments(_congregation_canvas_bundle_args iiSharedCanvas::Native)
        congregation_bundle_sdk_arguments(_congregation_lvui_bundle_args LVUI::Native)
        congregation_bundle_sdk_arguments(_congregation_account_bundle_args iiAccountManager::Native)
        congregation_bundle_sdk_arguments(_congregation_update_bundle_args iiUpdateManager::Native)
        congregation_bundle_sdk_arguments(_congregation_registry_bundle_args iiCommandRegistry::iiCommandRegistry)
        congregation_bundle_sdk_arguments(_congregation_json_bundle_args iiJson::iiJson)
        congregation_bundle_sdk_arguments(_congregation_network_bundle_args iiNetwork::iiNetwork)
        # A separately selected shared graphics SDK must be trusted by the
        # packager just like the other explicitly linked native SDKs.
        congregation_bundle_sdk_arguments(_congregation_graphic_bundle_args iiGraphicAdjust::iiGraphicAdjust)
        congregation_bundle_sdk_arguments(_congregation_text_bundle_args iiTextServices::iiTextServices)
        congregation_bundle_sdk_arguments(_congregation_document_bundle_args iiDocumentSession::iiDocumentSession)
        congregation_bundle_sdk_arguments(_congregation_pdf_bundle_args iiGeneralDocument::Pdf)
        congregation_bundle_sdk_arguments(_congregation_diffusion_bundle_args iiLocalDiffusion::iiLocalDiffusion)
        congregation_bundle_sdk_arguments(_congregation_model_bundle_args iiLocalDiffusion::ModelPackaging)
        get_filename_component(_congregation_diffusion_prefix "${iiLocalDiffusion_DIR}/../../.." ABSOLUTE)
        set(_congregation_diffusion_dependency_args)
        if(TARGET json-c::json-c)
            list(APPEND _congregation_diffusion_dependency_args --library-dir "$<TARGET_FILE_DIR:json-c::json-c>")
        else()
            foreach(_directory IN LISTS JSON_C_LIBRARY_DIRS)
                list(APPEND _congregation_diffusion_dependency_args --library-dir "${_directory}")
            endforeach()
        endif()
        # The SDK's own generation manifest and optional Metal library remain
        # inputs in its resource tree; the bundle receives links before signing.
        get_target_property(_congregation_diffusion_library iiLocalDiffusion::iiLocalDiffusion IMPORTED_LOCATION_RELEASE)
        get_filename_component(_congregation_diffusion_library_dir "${_congregation_diffusion_library}" DIRECTORY)
        add_custom_command(TARGET Congregation POST_BUILD
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py" --hardlink
                "${iiLocalDiffusion_GENERATION_RESOURCES}/generation-defaults.json"
                "$<TARGET_BUNDLE_CONTENT_DIR:Congregation>/Resources/iiLocalDiffusion/resources/generation-defaults.json"
            VERBATIM)
        if(EXISTS "${_congregation_diffusion_library_dir}/mlx.metallib")
            add_custom_command(TARGET Congregation POST_BUILD
                COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py" --hardlink
                    "${_congregation_diffusion_library_dir}/mlx.metallib"
                    "$<TARGET_BUNDLE_CONTENT_DIR:Congregation>/Frameworks/mlx.metallib" VERBATIM)
        endif()
        set(_congregation_assimp_bundle_args)
        if(TARGET assimp::assimp)
            congregation_bundle_sdk_arguments(_congregation_assimp_bundle_args assimp::assimp)
        endif()
        # Transitive native dependencies can be staged outside the SDK prefix.
        # Only directories explicitly selected by the build are trusted; the
        # bundle closure still validates every resolved file and its OS target.
        set(CONGREGATION_NATIVE_DEPENDENCY_DIRS "" CACHE STRING
            "Explicitly selected directories containing native bundle dependencies")
        set(_congregation_native_dependency_args)
        foreach(_directory IN LISTS CONGREGATION_NATIVE_DEPENDENCY_DIRS)
            if(NOT IS_DIRECTORY "${_directory}")
                message(FATAL_ERROR "Native dependency directory does not exist: ${_directory}")
            endif()
            list(APPEND _congregation_native_dependency_args --library-dir "${_directory}")
        endforeach()
        # Little CMS is a private dependency of the color SDK; the imported
        # target may be static or shared and is represented as UNKNOWN by its
        # finder. Only an explicitly selected dylib needs a bundle candidate.
        set(_congregation_lcms_bundle_args)
        if(TARGET LittleCMS2::LittleCMS2)
            get_target_property(_congregation_lcms LittleCMS2::LittleCMS2 IMPORTED_LOCATION)
            if(_congregation_lcms MATCHES "\\.dylib$")
                get_filename_component(_congregation_lcms_dir "${_congregation_lcms}" DIRECTORY)
                list(APPEND _congregation_lcms_bundle_args --library "${_congregation_lcms}"
                    --library-dir "${_congregation_lcms_dir}")
            endif()
        endif()
        set(_congregation_icu_bundle_args)
        foreach(_component IN ITEMS ICU::uc ICU::i18n)
            get_target_property(_icu_location ${_component} IMPORTED_LOCATION_RELEASE)
            if(NOT _icu_location)
                get_target_property(_icu_location ${_component} IMPORTED_LOCATION)
            endif()
            if(_icu_location)
                get_filename_component(_icu_directory "${_icu_location}" DIRECTORY)
                list(APPEND _congregation_icu_bundle_args --library-dir "${_icu_directory}")
            endif()
        endforeach()
        set(_congregation_vulkan_bundle_args)
        if(TARGET Vulkan::Vulkan)
            # FindVulkan may expose its selected library as UNKNOWN rather
            # than SHARED. Trust only that target's directory for transitive
            # loader dependencies, without guessing its archive type.
            get_target_property(_congregation_vulkan_type Vulkan::Vulkan TYPE)
            if(NOT _congregation_vulkan_type STREQUAL "INTERFACE_LIBRARY")
                list(APPEND _congregation_vulkan_bundle_args --library-dir "$<TARGET_FILE_DIR:Vulkan::Vulkan>")
            endif()
        endif()
        set(_congregation_video_bundle_args)
        if(CONGREGATION_VIDEO_IMPORT)
            # Preserve the exact libraries selected for linking, even when
            # pkg-config's reported search directories contain stale copies.
            include(cmake/NativeVideoBundle.cmake)
            congregation_video_bundle_arguments(_congregation_video_bundle_args PkgConfig::VisualFFmpeg
                ${VisualFFmpeg_LIBRARY_DIRS})
        endif()
        set_target_properties(Congregation PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/NativeInfo.plist.in" BUILD_RPATH "@executable_path/../Frameworks;${CONGREGATION_SDK_PREFIX}/lib")
        set_target_properties(Congregation PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}$<0:>"
            XCODE_ATTRIBUTE_CONFIGURATION_BUILD_DIR "${CMAKE_BINARY_DIR}")
        foreach(config IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
            set_property(TARGET Congregation PROPERTY RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}")
        endforeach()
        set_property(TARGET Congregation APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_SOURCE_DIR}/cmake/package_native_macos.py"
            "${CMAKE_SOURCE_DIR}/cmake/native_dependency_policy.py" ${_congregation_text_licenses})
        add_custom_command(TARGET Congregation POST_BUILD COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/cmake/package_native_macos.py" --bundle "$<TARGET_BUNDLE_DIR:Congregation>" --prefix "${CONGREGATION_SDK_PREFIX}"
            --license-dir "${_congregation_graphic_notices}"
            --license-dir "${_lvui_icon_notices}"
            --license-dir "${_congregation_pdf_notices}"
            --license-dir "${_congregation_diffusion_prefix}/share/licenses/iiLocalDiffusion"
            --license-dir "${_congregation_diffusion_prefix}/share/iiLocalDiffusion/licenses"
            --license-dir "${CMAKE_SOURCE_DIR}/resources/licenses"
            --library "$<TARGET_FILE:iiPaintEngine::iiPaintEngine>"
            --library "$<TARGET_FILE:iiColorManager::iiColorManager>"
            --library "$<TARGET_FILE:iiFileProvider::Native>"
            --library "$<TARGET_FILE:iiSDKCore::iiSDKCore>"
            --library-dir "$<TARGET_FILE_DIR:iiSDKCore::iiSDKCore>"
            --library-dir "$<TARGET_FILE_DIR:iiColorManager::iiColorManager>"
            --library-dir "$<TARGET_FILE_DIR:iiFileProvider::Native>"
            --library-dir "$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
            ${_congregation_gui_bundle_args} ${_congregation_canvas_bundle_args} ${_congregation_lvui_bundle_args}
            ${_congregation_account_bundle_args} ${_congregation_update_bundle_args} ${_congregation_registry_bundle_args}
            ${_congregation_graphic_bundle_args} ${_congregation_json_bundle_args} ${_congregation_network_bundle_args}
            ${_congregation_vulkan_bundle_args} ${_congregation_video_bundle_args}
            ${_congregation_text_bundle_args} ${_congregation_document_bundle_args} ${_congregation_pdf_bundle_args} ${_congregation_icu_bundle_args}
            ${_congregation_diffusion_bundle_args} ${_congregation_model_bundle_args} ${_congregation_diffusion_dependency_args}
            ${_congregation_lcms_bundle_args} ${_congregation_assimp_bundle_args}
            ${_congregation_native_dependency_args} VERBATIM)
        add_custom_target(CongregationInstaller
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/packaging/macos/create_installer.py" --xcode
            DEPENDS Congregation WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" USES_TERMINAL
            COMMENT "Sign the native application and create build/Congregation.pkg")
    endif()
endif()
include(cmake/VerifyNativeEngine.cmake)
if(BUILD_TESTING)
    # Device-print tests are desktop-only. In particular, an iOS or Android
    # test configuration must not acquire the desktop iiPrint/CUPS packages.
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    find_package(iiPrint CONFIG REQUIRED)
    find_package(ZLIB REQUIRED)
    add_executable(tests_print_page_plan tests/PrintPagePlan.cpp App/Congregation/Print/PrintPagePlan.cpp)
    target_include_directories(tests_print_page_plan PRIVATE App/Congregation)
    target_compile_features(tests_print_page_plan PRIVATE cxx_std_23)
    target_link_libraries(tests_print_page_plan PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_page_plan COMMAND tests_print_page_plan)
    add_executable(tests_print_snapshot tests/PrintSnapshot.cpp App/Congregation/Print/PrintSnapshot.cpp)
    target_include_directories(tests_print_snapshot PRIVATE App/Congregation)
    target_compile_features(tests_print_snapshot PRIVATE cxx_std_23)
    target_link_libraries(tests_print_snapshot PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.print_snapshot COMMAND tests_print_snapshot)
    add_executable(tests_print_defaults tests/PrintDefaults.cpp App/Congregation/Print/PrintDefaults.cpp)
    target_include_directories(tests_print_defaults PRIVATE App/Congregation)
    target_compile_features(tests_print_defaults PRIVATE cxx_std_23)
    target_link_libraries(tests_print_defaults PRIVATE iiPrint::iiPrint iiJson::iiJson)
    add_test(NAME Congregation.print_defaults COMMAND tests_print_defaults "${CMAKE_CURRENT_SOURCE_DIR}/resources/print-one-copy.json")
    add_executable(tests_print_resources tests/PrintResources.cpp App/Congregation/Print/PrintResources.cpp App/Congregation/Print/PrintDefaults.cpp)
    target_include_directories(tests_print_resources PRIVATE App/Congregation)
    target_compile_features(tests_print_resources PRIVATE cxx_std_23)
    target_link_libraries(tests_print_resources PRIVATE iiPrint::iiPrint iiJson::iiJson
        iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_test(NAME Congregation.print_resources COMMAND tests_print_resources "${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_test(NAME Congregation.print_resource_links COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/PrintResourceLinks.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/link_runtime_resource.py" "${CMAKE_CURRENT_SOURCE_DIR}/resources")
    add_executable(tests_print_cups_page_policy tests/PrintCupsPagePolicy.cpp App/Congregation/Print/PrintCupsPagePolicy.cpp)
    target_include_directories(tests_print_cups_page_policy PRIVATE App/Congregation)
    target_compile_features(tests_print_cups_page_policy PRIVATE cxx_std_23)
    target_link_libraries(tests_print_cups_page_policy PRIVATE iiPrint::iiPrint)
    add_test(NAME Congregation.print_cups_page_policy COMMAND tests_print_cups_page_policy)
    add_executable(tests_print_profile tests/PrintProfile.cpp App/Congregation/Print/PrintProfile.cpp)
    target_include_directories(tests_print_profile PRIVATE App/Congregation)
    target_compile_features(tests_print_profile PRIVATE cxx_std_23)
    target_link_libraries(tests_print_profile PRIVATE iiColorManager::iiColorManager iiFileProvider::Native
        iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_test(NAME Congregation.print_profile COMMAND tests_print_profile
             "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb.icc"
             "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb-v4-test.icc")
    add_executable(tests_print_frame tests/PrintFrame.cpp App/Congregation/Print/PrintFrame.cpp)
    target_include_directories(tests_print_frame PRIVATE App/Congregation)
    target_compile_features(tests_print_frame PRIVATE cxx_std_23)
    target_link_libraries(tests_print_frame PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_frame COMMAND tests_print_frame)
    add_executable(tests_print_pdf tests/PrintPdf.cpp App/Congregation/Print/PrintPdf.cpp)
    target_include_directories(tests_print_pdf PRIVATE App/Congregation)
    target_compile_features(tests_print_pdf PRIVATE cxx_std_23)
    target_link_libraries(tests_print_pdf PRIVATE iiSharedCanvas::Native iiPrint::iiPrint ZLIB::ZLIB)
    add_test(NAME Congregation.print_pdf COMMAND tests_print_pdf "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb.icc"
             "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb-v4-test.icc")
    add_executable(tests_print_flow tests/PrintFlow.cpp App/Congregation/Print/PrintFlow.cpp)
    target_include_directories(tests_print_flow PRIVATE App/Congregation)
    target_compile_features(tests_print_flow PRIVATE cxx_std_23)
    add_test(NAME Congregation.print_flow COMMAND tests_print_flow)
    add_executable(tests_print_cups_submit tests/PrintCupsSubmit.cpp App/Congregation/Print/PrintCupsSubmit.cpp)
    target_include_directories(tests_print_cups_submit PRIVATE App/Congregation)
    target_compile_features(tests_print_cups_submit PRIVATE cxx_std_23)
    add_test(NAME Congregation.print_cups_submit COMMAND tests_print_cups_submit)
    add_executable(tests_print_windows_raster tests/PrintWindowsRaster.cpp App/Congregation/Print/PrintWindowsRaster.cpp)
    target_include_directories(tests_print_windows_raster PRIVATE App/Congregation)
    target_compile_features(tests_print_windows_raster PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_raster PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_raster COMMAND tests_print_windows_raster)
    add_executable(tests_print_windows_submit tests/PrintWindowsSubmit.cpp App/Congregation/Print/PrintWindowsSubmit.cpp)
    target_include_directories(tests_print_windows_submit PRIVATE App/Congregation)
    target_compile_features(tests_print_windows_submit PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_submit PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_submit COMMAND tests_print_windows_submit)
    add_executable(tests_print_windows_job_fake tests/PrintWindowsJobFake.cpp App/Congregation/Print/PrintWindowsJob.cpp
        App/Congregation/Print/PrintWindowsSubmit.cpp App/Congregation/Print/PrintWindowsRaster.cpp App/Congregation/Print/PrintFrame.cpp App/Congregation/Print/PrintPagePlan.cpp)
    target_include_directories(tests_print_windows_job_fake PRIVATE App/Congregation)
    target_compile_features(tests_print_windows_job_fake PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_job_fake PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_job_fake COMMAND tests_print_windows_job_fake)
    add_executable(tests_print_windows_native_fake tests/PrintWindowsNativeFake.cpp App/Congregation/Print/PrintWindowsNative.cpp App/Congregation/Print/PrintWindowsSubmit.cpp)
    target_include_directories(tests_print_windows_native_fake BEFORE PRIVATE tests/fakes/windows-print App/Congregation)
    target_compile_features(tests_print_windows_native_fake PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_native_fake PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_native_fake COMMAND tests_print_windows_native_fake)
    add_executable(tests_print_windows_printer_fake tests/PrintWindowsPrinterFake.cpp App/Congregation/Print/PrintWindowsPrinter.cpp)
    target_include_directories(tests_print_windows_printer_fake BEFORE PRIVATE tests/fakes/windows-print App/Congregation)
    target_compile_features(tests_print_windows_printer_fake PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_printer_fake PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_printer_fake COMMAND tests_print_windows_printer_fake)
    add_executable(tests_print_windows_default_malformed tests/PrintWindowsDefaultMalformed.cpp App/Congregation/Print/PrintWindowsPrinter.cpp)
    target_include_directories(tests_print_windows_default_malformed BEFORE PRIVATE tests/fakes/windows-print App/Congregation)
    target_compile_features(tests_print_windows_default_malformed PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_default_malformed PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_default_malformed COMMAND tests_print_windows_default_malformed)
    add_executable(tests_print_windows_device_job_fake tests/PrintWindowsDeviceJobFake.cpp
        App/Congregation/Print/PrintWindowsDeviceJob.cpp App/Congregation/Print/PrintWindowsCleanup.cpp App/Congregation/Print/PrintWindowsPrinter.cpp App/Congregation/Print/PrintWindowsNative.cpp
        App/Congregation/Print/PrintWindowsSubmit.cpp App/Congregation/Print/PrintWindowsRaster.cpp App/Congregation/Print/PrintWindowsJob.cpp
        App/Congregation/Print/PrintFrame.cpp App/Congregation/Print/PrintPagePlan.cpp)
    target_include_directories(tests_print_windows_device_job_fake BEFORE PRIVATE tests/fakes/windows-print App/Congregation)
    target_compile_features(tests_print_windows_device_job_fake PRIVATE cxx_std_23)
    target_link_libraries(tests_print_windows_device_job_fake PRIVATE iiSharedCanvas::Native iiPrint::iiPrint)
    add_test(NAME Congregation.print_windows_device_job_fake COMMAND tests_print_windows_device_job_fake)
    if(UNIX AND NOT ANDROID)
        find_package(Cups REQUIRED)
        add_executable(tests_print_invocation_fake tests/PrintInvocationFake.cpp
            App/Congregation/Print/PrintInvocation.cpp App/Congregation/Print/PrintDefaults.cpp App/Congregation/Print/PrintProfile.cpp)
        target_include_directories(tests_print_invocation_fake PRIVATE App/Congregation)
        target_compile_features(tests_print_invocation_fake PRIVATE cxx_std_23)
        target_link_libraries(tests_print_invocation_fake PRIVATE iiSharedCanvas::Native iiPrint::iiPrint
            iiJson::iiJson iiColorManager::iiColorManager iiFileProvider::Native
            iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.print_invocation_fake COMMAND tests_print_invocation_fake
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/print-one-copy.json"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb.icc")
        add_executable(tests_print_cups_defaults_fake tests/PrintCupsDefaultsFake.cpp App/Congregation/Print/PrintCupsDefaults.cpp)
        target_include_directories(tests_print_cups_defaults_fake PRIVATE App/Congregation ${CUPS_INCLUDE_DIRS})
        target_compile_features(tests_print_cups_defaults_fake PRIVATE cxx_std_23)
        add_test(NAME Congregation.print_cups_defaults_fake COMMAND tests_print_cups_defaults_fake)
        add_executable(tests_print_cups_device_job_fake tests/PrintCupsDeviceJobFake.cpp
            App/Congregation/Print/PrintCupsDeviceJob.cpp App/Congregation/Print/PrintCupsServer.cpp App/Congregation/Print/PrintCupsPrinter.cpp
            App/Congregation/Print/PrintCupsDefaults.cpp App/Congregation/Print/PrintCupsPagePolicy.cpp App/Congregation/Print/PrintCupsJob.cpp
            App/Congregation/Print/PrintCupsNative.cpp App/Congregation/Print/PrintCupsSubmit.cpp App/Congregation/Print/PrintFrame.cpp
            App/Congregation/Print/PrintPagePlan.cpp App/Congregation/Print/PrintPdf.cpp App/Congregation/Print/PrintProfile.cpp)
        target_include_directories(tests_print_cups_device_job_fake PRIVATE App/Congregation ${CUPS_INCLUDE_DIRS})
        target_compile_features(tests_print_cups_device_job_fake PRIVATE cxx_std_23)
        target_link_libraries(tests_print_cups_device_job_fake PRIVATE Cups::Cups iiSharedCanvas::Native iiPrint::iiPrint
            ZLIB::ZLIB iiColorManager::iiColorManager iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.print_cups_device_job_fake COMMAND tests_print_cups_device_job_fake
                 "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb.icc")
        add_executable(tests_print_cups_job_fake tests/PrintCupsJobFake.cpp App/Congregation/Print/PrintCupsJob.cpp
            App/Congregation/Print/PrintCupsSubmit.cpp App/Congregation/Print/PrintFrame.cpp App/Congregation/Print/PrintPagePlan.cpp App/Congregation/Print/PrintPdf.cpp
            App/Congregation/Print/PrintProfile.cpp)
        target_include_directories(tests_print_cups_job_fake PRIVATE App/Congregation)
        target_compile_features(tests_print_cups_job_fake PRIVATE cxx_std_23)
        target_link_libraries(tests_print_cups_job_fake PRIVATE iiSharedCanvas::Native iiPrint::iiPrint ZLIB::ZLIB
            iiColorManager::iiColorManager iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.print_cups_job_fake COMMAND tests_print_cups_job_fake
                 "${CMAKE_CURRENT_SOURCE_DIR}/resources/color/print-srgb.icc")
        add_executable(tests_print_cups_native tests/PrintCupsNative.cpp App/Congregation/Print/PrintCupsNative.cpp App/Congregation/Print/PrintCupsSubmit.cpp
                       App/Congregation/Print/PrintCupsPrinter.cpp App/Congregation/Print/PrintCupsServer.cpp)
        target_include_directories(tests_print_cups_native PRIVATE App/Congregation)
        target_compile_features(tests_print_cups_native PRIVATE cxx_std_23)
        target_link_libraries(tests_print_cups_native PRIVATE Cups::Cups)
        add_test(NAME Congregation.print_cups_native COMMAND tests_print_cups_native)
        add_executable(tests_print_cups_native_fake tests/PrintCupsNativeFake.cpp App/Congregation/Print/PrintCupsNative.cpp App/Congregation/Print/PrintCupsSubmit.cpp)
        target_include_directories(tests_print_cups_native_fake PRIVATE App/Congregation ${CUPS_INCLUDE_DIRS})
        target_compile_features(tests_print_cups_native_fake PRIVATE cxx_std_23)
        add_test(NAME Congregation.print_cups_native_fake COMMAND tests_print_cups_native_fake)
        add_executable(tests_print_cups_printer_fake tests/PrintCupsPrinterFake.cpp App/Congregation/Print/PrintCupsPrinter.cpp)
        target_include_directories(tests_print_cups_printer_fake PRIVATE App/Congregation ${CUPS_INCLUDE_DIRS})
        target_compile_features(tests_print_cups_printer_fake PRIVATE cxx_std_23)
        # Standard PPD-to-PWG mapping is pure library data; all device calls
        # remain the test's in-memory CUPS symbols.
        target_link_libraries(tests_print_cups_printer_fake PRIVATE Cups::Cups)
        add_test(NAME Congregation.print_cups_printer_fake COMMAND tests_print_cups_printer_fake)
        add_executable(tests_print_cups_server_fake tests/PrintCupsServerFake.cpp App/Congregation/Print/PrintCupsServer.cpp)
        target_include_directories(tests_print_cups_server_fake PRIVATE App/Congregation ${CUPS_INCLUDE_DIRS})
        target_compile_features(tests_print_cups_server_fake PRIVATE cxx_std_23)
        add_test(NAME Congregation.print_cups_server_fake COMMAND tests_print_cups_server_fake)
    endif()
    endif() # desktop print tests
    add_executable(tests_canvas_snap_settings tests/CanvasSnapSettings.cpp App/Congregation/Canvas/SnapSettings.cpp)
    target_include_directories(tests_canvas_snap_settings PRIVATE App/Congregation)
    target_compile_features(tests_canvas_snap_settings PRIVATE cxx_std_23)
    add_test(NAME Congregation.canvas_snap_settings COMMAND tests_canvas_snap_settings)
    add_executable(tests_canvas_snap_layer_targets tests/CanvasSnapLayerTargets.cpp
        App/Congregation/Canvas/SnapLayerTargets.cpp App/Congregation/Canvas/LayerContentGeometry.cpp)
    target_include_directories(tests_canvas_snap_layer_targets PRIVATE App/Congregation)
    target_compile_features(tests_canvas_snap_layer_targets PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_snap_layer_targets PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.canvas_snap_layer_targets COMMAND tests_canvas_snap_layer_targets)
    add_executable(tests_canvas_snap_animated_targets tests/CanvasSnapAnimatedTargets.cpp
        App/Congregation/Canvas/SnapLayerTargets.cpp App/Congregation/Canvas/LayerContentGeometry.cpp)
    target_include_directories(tests_canvas_snap_animated_targets PRIVATE App/Congregation)
    target_compile_features(tests_canvas_snap_animated_targets PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_snap_animated_targets PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.canvas_snap_animated_targets COMMAND tests_canvas_snap_animated_targets)
    add_executable(tests_canvas_snap_solver tests/CanvasSnapSolver.cpp App/Congregation/Canvas/SnapSolver.cpp)
    target_include_directories(tests_canvas_snap_solver PRIVATE App/Congregation)
    target_compile_features(tests_canvas_snap_solver PRIVATE cxx_std_23)
    add_test(NAME Congregation.canvas_snap_solver COMMAND tests_canvas_snap_solver)
    add_executable(tests_error_notification_queue tests/ErrorNotificationQueue.cpp)
    target_compile_features(tests_error_notification_queue PRIVATE cxx_std_23)
    target_include_directories(tests_error_notification_queue PRIVATE App/Congregation)
    add_test(NAME Congregation.error_notification_queue COMMAND tests_error_notification_queue)
    add_executable(tests_global_application_menu tests/GlobalApplicationMenu.cpp)
    target_compile_features(tests_global_application_menu PRIVATE cxx_std_23)
    target_include_directories(tests_global_application_menu PRIVATE App/Congregation)
    target_link_libraries(tests_global_application_menu PRIVATE iiGUI::iiGUI)
    add_test(NAME Congregation.global_application_menu COMMAND tests_global_application_menu)
    add_executable(tests_layer_preview tests/LayerPreviewTest.cpp)
    target_link_libraries(tests_layer_preview PRIVATE CongregationLayerPreview)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        target_compile_definitions(tests_layer_preview PRIVATE CONGREGATION_VIDEO_SOURCE_FRAME_API=1)
    endif()
    add_test(NAME Congregation.layer_preview COMMAND tests_layer_preview)
    if(TARGET CongregationTimelineGap)
        add_executable(tests_timeline_gap tests/TimelineGap.cpp)
        target_compile_features(tests_timeline_gap PRIVATE cxx_std_23)
        target_include_directories(tests_timeline_gap PRIVATE App/Congregation)
        target_link_libraries(tests_timeline_gap PRIVATE CongregationTimelineGap)
        add_test(NAME Congregation.timeline_gap COMMAND tests_timeline_gap)
        add_executable(tests_timeline_gap_seek tests/TimelineGapSeek.cpp)
        target_compile_features(tests_timeline_gap_seek PRIVATE cxx_std_23)
        target_include_directories(tests_timeline_gap_seek PRIVATE App/Congregation)
        target_link_libraries(tests_timeline_gap_seek PRIVATE CongregationTimelineGap CongregationToolSettings)
        add_test(NAME Congregation.timeline_gap_seek COMMAND tests_timeline_gap_seek)
    endif()
    add_executable(tests_timeline_gap_menu tests/TimelineGapMenu.cpp)
    target_link_libraries(tests_timeline_gap_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.timeline_gap_menu COMMAND tests_timeline_gap_menu)
    add_executable(tests_timeline_snap tests/TimelineSnap.cpp)
    target_include_directories(tests_timeline_snap PRIVATE App/Congregation)
    target_compile_features(tests_timeline_snap PRIVATE cxx_std_23)
    target_link_libraries(tests_timeline_snap PRIVATE CongregationTimelineSnap)
    add_test(NAME Congregation.timeline_snap COMMAND tests_timeline_snap)
    add_executable(tests_timeline_snap_range tests/TimelineSnapRange.cpp)
    target_compile_features(tests_timeline_snap_range PRIVATE cxx_std_23)
    target_include_directories(tests_timeline_snap_range PRIVATE App/Congregation)
    target_link_libraries(tests_timeline_snap_range PRIVATE CongregationTimelineSnap)
    add_test(NAME Congregation.timeline_snap_range COMMAND tests_timeline_snap_range)
    add_executable(tests_timeline_extended tests/TimelineExtendedRange.cpp)
    target_compile_features(tests_timeline_extended PRIVATE cxx_std_23)
    target_include_directories(tests_timeline_extended PRIVATE App/Congregation)
    target_link_libraries(tests_timeline_extended PRIVATE CongregationToolSettings)
    add_test(NAME Congregation.timeline_extended_range COMMAND tests_timeline_extended)
    add_executable(tests_timeline_snap_menu tests/TimelineSnapMenu.cpp)
    target_link_libraries(tests_timeline_snap_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.timeline_snap_menu COMMAND tests_timeline_snap_menu)
    add_executable(tests_tool_panel_catalog tests/ToolPanelCatalog.cpp)
    target_link_libraries(tests_tool_panel_catalog PRIVATE CongregationToolSettings)
    add_test(NAME Congregation.tool_panel_catalog COMMAND tests_tool_panel_catalog)
    add_test(NAME Congregation.tool_panel_declarative_boundary COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_tool_panel_declarative.py")
    add_test(NAME Congregation.lvui_native_boundary COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_lvui_boundary.py" "${CMAKE_SOURCE_DIR}")
    add_test(NAME Congregation.lvui_ipados_bindings COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_lvui_ipados_bindings.py")
    add_test(NAME Congregation.ipados_sdk_coherence COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_ipados_sdk_coherence.py")
    add_test(NAME Congregation.ipados_static_canvas COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_ipados_static_canvas.py")
    add_test(NAME Congregation.native_dependency_guard COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_native_dependency_guard.py")
    if(CONGREGATION_TEST_INDEPENDENT_PREFERENCES OR CONGREGATION_TEST_INDEPENDENT_TOOL_PANEL OR CONGREGATION_TEST_INDEPENDENT_COLOR OR CONGREGATION_TEST_INDEPENDENT_MAIN OR CONGREGATION_TEST_INDEPENDENT_WORKSPACE OR CONGREGATION_TEST_INDEPENDENT_SETUP OR CONGREGATION_TEST_INDEPENDENT_ASSETS OR CONGREGATION_TEST_DOCUMENT_NOTES_VIEW)
        if(NOT TARGET LVUI::Native)
            message(FATAL_ERROR "Independent UI tests require an LVUI package with the Native component")
        endif()
        set(CONGREGATION_INDEPENDENT_TEST_HEADERS "" CACHE PATH "Matching iiGUI private test header overlay")
        if(NOT EXISTS "${CONGREGATION_INDEPENDENT_TEST_HEADERS}/iiGUI/WidgetState.h")
            message(FATAL_ERROR "Set CONGREGATION_INDEPENDENT_TEST_HEADERS to the matching iiGUI test overlay")
        endif()
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_PREFERENCES)
        lvui_generate(NAME IndependentPreferencesView SOURCE App/Congregation/Preferences/Preferences.lvui
            OUTPUT_VARIABLE _independent_preferences STYLE_FILE "${_style_profile}" INCLUDES Workspace/EditorBackend.h)
        add_executable(tests_independent_preferences tests/IndependentPreferences.cpp App/Congregation/Workspace/EditorBackend.cpp
            "${_independent_preferences}")
        target_include_directories(tests_independent_preferences PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
            "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_link_libraries(tests_independent_preferences PRIVATE CongregationToolSettings CongregationPresentation CongregationEditorColor
            LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.independent_preferences COMMAND tests_independent_preferences)
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_TOOL_PANEL)
        add_executable(tests_independent_tool_panel tests/IndependentToolPanel.cpp App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp
            App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
        add_dependencies(tests_independent_tool_panel CongregationToolPanelGenerated)
        target_include_directories(tests_independent_tool_panel PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
            "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_link_libraries(tests_independent_tool_panel PRIVATE CongregationToolSettings CongregationPresentation CongregationEditorColor
            CongregationStyle LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.independent_tool_panel COMMAND tests_independent_tool_panel)
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_COLOR)
        find_package(LVUI 0.1 CONFIG REQUIRED COMPONENTS Color)
        add_executable(tests_independent_color tests/IndependentColor.cpp)
        target_include_directories(tests_independent_color PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_link_libraries(tests_independent_color PRIVATE CongregationEditorColor)
        add_test(NAME Congregation.independent_color COMMAND tests_independent_color)
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_MAIN)
        lvui_generate(NAME IndependentMainView SOURCE App/Congregation/Workspace/Main.lvui
            OUTPUT_VARIABLE _independent_main STYLE_FILE "${_style_profile}" INCLUDES Workspace/EditorBackend.h Shared/NativeViewBackend.h)
        add_executable(tests_independent_main tests/IndependentMain.cpp App/Congregation/Workspace/EditorBackend.cpp "${_independent_main}")
        target_include_directories(tests_independent_main PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
            "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_link_libraries(tests_independent_main PRIVATE CongregationToolSettings CongregationPresentation
            CongregationEditorColor LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.independent_main COMMAND tests_independent_main)
        # Exercise rendered overlays in the same headless iiGUI tree as the main view.
        add_executable(tests_canvas_extras tests/CanvasExtrasIntegration.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_canvas_extras PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_compile_features(tests_canvas_extras PRIVATE cxx_std_23)
        target_link_libraries(tests_canvas_extras PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_test(NAME Congregation.canvas_extras COMMAND tests_canvas_extras)
        set_tests_properties(Congregation.canvas_extras PROPERTIES TIMEOUT 600)
        if(TARGET CongregationTimelineGap)
            add_executable(tests_canvas_slice_overlay tests/CanvasSliceOverlayIntegration.cpp
                App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
            target_include_directories(tests_canvas_slice_overlay PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_compile_features(tests_canvas_slice_overlay PRIVATE cxx_std_23)
            target_link_libraries(tests_canvas_slice_overlay PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
            add_test(NAME Congregation.canvas_slice_overlay COMMAND tests_canvas_slice_overlay)
            set_tests_properties(Congregation.canvas_slice_overlay PROPERTIES TIMEOUT 600)
        endif()
        add_executable(tests_video_cache_integration tests/VideoCacheIntegration.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_video_cache_integration PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_compile_features(tests_video_cache_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_video_cache_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_executable(tests_view_flip_integration tests/ViewFlipIntegration.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_view_flip_integration PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_compile_features(tests_view_flip_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_view_flip_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_executable(tests_pixel_aspect_integration tests/PixelAspectIntegration.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Canvas/CanvasViewFitLayer.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_pixel_aspect_integration PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_compile_features(tests_pixel_aspect_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_pixel_aspect_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_executable(tests_linked_layers_canvas tests/LinkedLayersCanvasIntegration.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_linked_layers_canvas PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_compile_features(tests_linked_layers_canvas PRIVATE cxx_std_23)
        target_link_libraries(tests_linked_layers_canvas PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_executable(tests_scoped_widget_mount tests/ScopedWidgetMount.cpp)
        target_include_directories(tests_scoped_widget_mount PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_link_libraries(tests_scoped_widget_mount PRIVATE iiGUI::iiGUI)
        add_test(NAME Congregation.scoped_widget_mount COMMAND tests_scoped_widget_mount)
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_WORKSPACE)
        add_executable(tests_generation_choice_view tests/GenerationChoiceView.cpp)
        add_dependencies(tests_generation_choice_view CongregationToolPanelGenerated)
        target_include_directories(tests_generation_choice_view PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}" "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        # Production shared iiGUI hides WidgetState. A matching test-enabled
        # shared build can export it, or a caller may supply its ABI-matched
        # static archive for this headless test only.
        set(CONGREGATION_INDEPENDENT_TEST_IIGUI_ARCHIVE "" CACHE FILEPATH "ABI-matched iiGUI archive for headless widget tests")
        if(CONGREGATION_INDEPENDENT_TEST_IIGUI_ARCHIVE)
            set(CONGREGATION_INDEPENDENT_TEST_IIGUI_DEPENDENCIES "" CACHE STRING "Dependencies of the headless iiGUI archive")
            target_link_libraries(tests_generation_choice_view PRIVATE "${CONGREGATION_INDEPENDENT_TEST_IIGUI_ARCHIVE}"
                ${CONGREGATION_INDEPENDENT_TEST_IIGUI_DEPENDENCIES})
            if(APPLE)
                target_link_libraries(tests_generation_choice_view PRIVATE "-framework AppKit" "-framework CoreText"
                    "-framework CoreGraphics" "-framework Foundation")
            endif()
        endif()
        target_link_libraries(tests_generation_choice_view PRIVATE CongregationArtwork CongregationToolSettings
            CongregationEditorColor CongregationStyle LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.generation_choice_view COMMAND tests_generation_choice_view)
        add_executable(tests_independent_workspace tests/IndependentWorkspace.cpp App/Congregation/Workspace/WorkspaceView.cpp
            App/Congregation/Timeline/TimelineView.cpp App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp App/Congregation/Shared/OwnedWidgetStyle.cpp
            App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
        add_dependencies(tests_independent_workspace CongregationToolPanelGenerated)
        target_include_directories(tests_independent_workspace PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
            "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_link_libraries(tests_independent_workspace PRIVATE CongregationToolSettings CongregationPresentation
            CongregationEditorColor CongregationStyle CongregationLayerPreview LVUI::Native iiGUI::iiGUI iiFileProvider::Native)
        add_test(NAME Congregation.independent_workspace COMMAND tests_independent_workspace "${CMAKE_SOURCE_DIR}/resources/figma")
        if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
            add_executable(tests_sequence_move_view tests/SequenceMoveView.cpp App/Congregation/Timeline/TimelineView.cpp
                App/Congregation/Workspace/EditorBackend.cpp App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp)
            target_include_directories(tests_sequence_move_view PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
                "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_compile_features(tests_sequence_move_view PRIVATE cxx_std_23)
            target_link_libraries(tests_sequence_move_view PRIVATE CongregationArtwork CongregationToolSettings
                CongregationPresentation CongregationEditorColor CongregationStyle CongregationLayerPreview
                LVUI::Native iiGUI::iiGUI iiFileProvider::Native)
            add_test(NAME Congregation.sequence_move_view COMMAND tests_sequence_move_view "${CMAKE_SOURCE_DIR}/resources/figma")
        endif()
        if(CONGREGATION_BUILD_GUI)
            add_executable(tests_independent_main_window tests/IndependentMainWindow.cpp
                App/Congregation/Application/MainWindow.cpp App/Congregation/Workspace/WorkspaceView.cpp App/Congregation/Timeline/TimelineView.cpp
                App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp
                App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
            add_dependencies(tests_independent_main_window CongregationGeneratedViews)
            target_include_directories(tests_independent_main_window PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
                "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_link_libraries(tests_independent_main_window PRIVATE CongregationArtwork CongregationToolSettings
                CongregationPresentation CongregationEditorColor CongregationStyle CongregationLayerPreview LVUI::Native iiGUI::iiGUI)
            add_test(NAME Congregation.independent_main_window COMMAND tests_independent_main_window "${CMAKE_SOURCE_DIR}/resources/figma")
            add_test(NAME Congregation.license_actions COMMAND tests_independent_main_window "${CMAKE_SOURCE_DIR}/resources/figma" --license-actions)
            add_test(NAME Congregation.tool_button_focus COMMAND tests_independent_main_window "${CMAKE_SOURCE_DIR}/resources/figma" --tool-button-focus)
            add_executable(tests_document_confirm_view tests/DocumentConfirmView.cpp
                App/Congregation/Application/MainWindow.cpp App/Congregation/Workspace/WorkspaceView.cpp App/Congregation/Timeline/TimelineView.cpp
                App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp
                App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
            add_dependencies(tests_document_confirm_view CongregationGeneratedViews)
            target_include_directories(tests_document_confirm_view PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
                "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_link_libraries(tests_document_confirm_view PRIVATE CongregationArtwork CongregationToolSettings
                CongregationPresentation CongregationEditorColor CongregationStyle CongregationLayerPreview LVUI::Native iiGUI::iiGUI)
            add_test(NAME Congregation.document_confirm_view COMMAND tests_document_confirm_view "${CMAKE_SOURCE_DIR}/resources/figma")
            add_executable(tests_equalize_decision_view tests/EqualizeDecisionView.cpp
                App/Congregation/Application/MainWindow.cpp App/Congregation/Workspace/WorkspaceView.cpp App/Congregation/Timeline/TimelineView.cpp
                App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp
                App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
            add_dependencies(tests_equalize_decision_view CongregationGeneratedViews)
            target_include_directories(tests_equalize_decision_view PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
                "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_link_libraries(tests_equalize_decision_view PRIVATE CongregationArtwork CongregationToolSettings
                CongregationPresentation CongregationEditorColor CongregationStyle CongregationLayerPreview LVUI::Native iiGUI::iiGUI)
            add_test(NAME Congregation.equalize_decision_view COMMAND tests_equalize_decision_view "${CMAKE_SOURCE_DIR}/resources/figma")
            add_executable(tests_native_canvas_stroke_integration tests/NativeCanvasStrokeIntegration.cpp
                App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Application/CanvasToolBindings.cpp App/Congregation/Application/MainWindow.cpp App/Congregation/Workspace/WorkspaceView.cpp
                App/Congregation/Timeline/TimelineView.cpp App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp App/Congregation/Shared/OwnedWidgetStyle.cpp
                App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
            add_dependencies(tests_native_canvas_stroke_integration CongregationGeneratedViews)
            target_include_directories(tests_native_canvas_stroke_integration PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
                "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_link_libraries(tests_native_canvas_stroke_integration PRIVATE CongregationArtwork CongregationToolSettings
                CongregationPresentation CongregationEditorColor CongregationStyle CongregationLayerPreview LVUI::Native iiGUI::iiGUI)
            add_test(NAME Congregation.native_canvas_stroke_integration COMMAND tests_native_canvas_stroke_integration "${CMAKE_SOURCE_DIR}/resources/figma")
        endif()
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_SETUP)
        if(NOT CONGREGATION_BUILD_GUI)
            lvui_generate(NAME CanvasSetupView SOURCE App/Congregation/Canvas/CanvasSetup.lvui
                OUTPUT_VARIABLE _setup_view STYLE_FILE "${_style_profile}" INCLUDES Canvas/CanvasSetupModel.h Shared/NativeViewBackend.h)
            set(_setup_test_generated "${_setup_view}")
        endif()
        add_executable(tests_independent_setup tests/IndependentCanvasSetup.cpp App/Congregation/Canvas/CanvasSetupWindow.cpp
            App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp ${_setup_test_generated})
        if(CONGREGATION_BUILD_GUI)
            add_dependencies(tests_independent_setup CongregationGeneratedViews)
        endif()
        target_include_directories(tests_independent_setup PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
            "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_include_directories(tests_independent_setup BEFORE PRIVATE ${_lvui_native_include})
        target_link_libraries(tests_independent_setup PRIVATE CongregationCanvasSetup CongregationArtwork
            CongregationStyle LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.independent_setup COMMAND tests_independent_setup)
    endif()
    if(CONGREGATION_TEST_INDEPENDENT_ASSETS)
        add_executable(tests_independent_assets tests/IndependentAssetLibrary.cpp App/Congregation/Assets/AssetLibraryView.cpp
            App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
        target_include_directories(tests_independent_assets PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}"
            "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
        target_include_directories(tests_independent_assets BEFORE PRIVATE ${_lvui_native_include})
        target_link_libraries(tests_independent_assets PRIVATE CongregationArtwork CongregationToolSettings CongregationPresentation
            CongregationEditorColor CongregationStyle LVUI::Native iiGUI::iiGUI iiImageCodec::iiImageCodec)
        add_test(NAME Congregation.independent_assets COMMAND tests_independent_assets "${CMAKE_SOURCE_DIR}/resources/figma")
    endif()
    add_executable(tests_presentation_list tests/tst_presentation_list.cpp)
    target_link_libraries(tests_presentation_list PRIVATE CongregationPresentation)
    add_test(NAME Congregation.presentation_list COMMAND tests_presentation_list)
    add_executable(tests_editor_viewmodel tests/tst_editor_viewmodel.cpp App/Congregation/Workspace/EditorBackend.cpp)
    target_link_libraries(tests_editor_viewmodel PRIVATE CongregationPresentation CongregationToolSettings CongregationEditorColor iiGUI::iiGUI)
    add_test(NAME Congregation.editor_viewmodel COMMAND tests_editor_viewmodel)
    add_executable(tests_generation_panel tests/GenerationPanel.cpp)
    target_link_libraries(tests_generation_panel PRIVATE CongregationArtwork CongregationToolSettings CongregationEditorColor iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.generation_panel COMMAND tests_generation_panel)
    add_executable(tests_generation_model_menu tests/GenerationModelMenu.cpp)
    target_include_directories(tests_generation_model_menu PRIVATE App/Congregation)
    target_compile_features(tests_generation_model_menu PRIVATE cxx_std_23)
    target_link_libraries(tests_generation_model_menu PRIVATE iiGUI::iiGUI)
    add_test(NAME Congregation.generation_model_menu COMMAND tests_generation_model_menu)
    add_test(NAME Congregation.generation_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/GenerationAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_executable(tests_workspace_agent_client tests/tst_workspace_agent_client.cpp)
    target_link_libraries(tests_workspace_agent_client PRIVATE Congregation::Engine)
    add_test(NAME Congregation.workspace_agent_client COMMAND tests_workspace_agent_client)
    add_test(NAME Congregation.app_domain_layout COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_app_domain_layout.py")
    add_test(NAME Congregation.ipados_builder COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_ipados_builder.py")
    add_test(NAME Congregation.native_package_directories COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_native_package_dirs.py")
    add_test(NAME Congregation.native_video_bundle_selection COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_video_bundle_selection.py")
    add_test(NAME Congregation.standard_canvas_builder_manifest COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/SharedCanvasBuilderManifest.py" "${CMAKE_SOURCE_DIR}/iiSDKBuilder.json")
    # Keep test data in the canonical resources tree, even when the build has a link.
    file(REAL_PATH "${CMAKE_SOURCE_DIR}/resources" _congregation_resource_root)
    string(SHA256 _congregation_build_id "${CMAKE_BINARY_DIR}")
    string(SUBSTRING "${_congregation_build_id}" 0 12 _congregation_build_id)
    set(CONGREGATION_TEST_RESOURCES "${_congregation_resource_root}/.congregation-tests-${_congregation_build_id}" CACHE PATH "Owned native test resources")
    include(cmake/NativeTestResources.cmake)
    congregation_test_resource_directory("${_congregation_resource_root}" "${CONGREGATION_TEST_RESOURCES}"
        "${CMAKE_SOURCE_DIR}" _congregation_test_path)
    congregation_optional_resource_link("${_congregation_test_path}" "${CMAKE_BINARY_DIR}/native-tests")
    add_executable(tests_society_recovery tests/SocietyRecoveryTest.cpp
        App/Congregation/Storage/SocietyRecovery.cpp App/Congregation/Storage/SocietyRecovery.h)
    target_include_directories(tests_society_recovery PRIVATE App/Congregation)
    target_compile_features(tests_society_recovery PRIVATE cxx_std_23)
    target_link_libraries(tests_society_recovery PRIVATE Congregation::Engine iiFileProvider::Native)
    add_test(NAME Congregation.society_recovery COMMAND tests_society_recovery "${CMAKE_SOURCE_DIR}/resources/.state")
    set_tests_properties(Congregation.society_recovery PROPERTIES TIMEOUT 30)
    add_executable(tests_society_container_dialog tests/SocietyContainerDialog.cpp)
    target_include_directories(tests_society_container_dialog PRIVATE App/Congregation)
    target_compile_features(tests_society_container_dialog PRIVATE cxx_std_23)
    target_link_libraries(tests_society_container_dialog PRIVATE iiGUI::iiGUI)
    add_test(NAME Congregation.society_container_dialog COMMAND tests_society_container_dialog)
    if(TARGET CongregationGeneration)
        add_executable(tests_society_generation_catalog tests/SocietyGenerationModelCatalog.cpp)
        target_link_libraries(tests_society_generation_catalog PRIVATE CongregationGeneration iiFileProvider::Native)
        add_test(NAME Congregation.society_generation_catalog COMMAND tests_society_generation_catalog "${_congregation_test_path}")
        add_executable(tests_society_generation_job tests/SocietyGenerationJob.cpp)
        target_link_libraries(tests_society_generation_job PRIVATE CongregationGeneration)
        add_test(NAME Congregation.society_generation_job COMMAND tests_society_generation_job)
        add_executable(tests_generation_selection tests/GenerationSelection.cpp)
        target_link_libraries(tests_generation_selection PRIVATE CongregationGeneration)
        add_test(NAME Congregation.generation_selection COMMAND tests_generation_selection)
        add_executable(tests_generated_video_artwork tests/GeneratedVideoArtwork.cpp)
        target_link_libraries(tests_generated_video_artwork PRIVATE CongregationArtwork)
        add_test(NAME Congregation.generated_video_artwork COMMAND tests_generated_video_artwork "${_congregation_test_path}")
    endif()
    add_executable(tests_canvas_snap_integration tests/CanvasSnapIntegration.cpp
        App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_canvas_snap_integration PRIVATE App/Congregation)
    target_compile_features(tests_canvas_snap_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_snap_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.canvas_snap_integration COMMAND tests_canvas_snap_integration "${_congregation_test_path}")
    add_executable(tests_canvas_snap_artboard tests/CanvasSnapArtboard.cpp
        App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_canvas_snap_artboard PRIVATE App/Congregation)
    target_compile_features(tests_canvas_snap_artboard PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_snap_artboard PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI iiFileProvider::Native)
    add_test(NAME Congregation.canvas_snap_artboard COMMAND tests_canvas_snap_artboard "${_congregation_test_path}")
    add_test(NAME Congregation.canvas_snap_artboard_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/CanvasSnapArtboardAgent.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_canvas_snap_artboard>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_executable(tests_document_notes_import tests/DocumentNotesImport.cpp)
        target_include_directories(tests_document_notes_import PRIVATE App/Congregation)
        target_compile_features(tests_document_notes_import PRIVATE cxx_std_23)
        target_link_libraries(tests_document_notes_import PRIVATE CongregationArtwork CongregationStyle CongregationCommandRoutes
            CongregationToolSettings iiGUI::iiGUI LVUI::Native iiFileProvider::Native)
        add_test(NAME Congregation.document_notes_import COMMAND tests_document_notes_import "${_congregation_test_path}")
        add_test(NAME Congregation.document_notes_import_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/DocumentNotesImportAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_document_notes_import>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        add_executable(tests_view_extras_menu tests/ViewExtras.cpp)
        target_include_directories(tests_view_extras_menu PRIVATE App/Congregation)
        target_compile_features(tests_view_extras_menu PRIVATE cxx_std_23)
        target_link_libraries(tests_view_extras_menu PRIVATE CongregationArtwork CongregationStyle CongregationCommandRoutes
            CongregationToolSettings iiGUI::iiGUI LVUI::Native iiFileProvider::Native)
        add_test(NAME Congregation.view_extras_menu COMMAND tests_view_extras_menu)
        add_test(NAME Congregation.view_extras_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/ViewExtrasAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_document_notes_import>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        add_executable(tests_measurement_data_points tests/MeasurementDataPoints.cpp
            App/Congregation/Application/PixelRatioMenu.cpp App/Congregation/Application/DocumentMenu.cpp)
        target_include_directories(tests_measurement_data_points PRIVATE App/Congregation)
        target_compile_features(tests_measurement_data_points PRIVATE cxx_std_23)
        target_link_libraries(tests_measurement_data_points PRIVATE CongregationPixelRatio CongregationCommandRoutes
            CongregationToolSettings iiGUI::iiGUI LVUI::Native iiFileProvider::Native)
        add_test(NAME Congregation.measurement_data_points COMMAND tests_measurement_data_points "${_congregation_test_path}")
        add_test(NAME Congregation.measurement_data_points_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MeasurementDataPointsAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        if(CONGREGATION_TEST_DOCUMENT_NOTES_VIEW)
            add_executable(tests_view_extras tests/ViewExtras.cpp
                App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
            target_include_directories(tests_view_extras PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_compile_definitions(tests_view_extras PRIVATE CONGREGATION_EXTRAS_VIEW_TEST=1)
            target_compile_features(tests_view_extras PRIVATE cxx_std_23)
            target_link_libraries(tests_view_extras PRIVATE CongregationArtwork CongregationStyle
                CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native iiFileProvider::Native)
            add_test(NAME Congregation.view_extras COMMAND tests_view_extras "${_congregation_test_path}")
            add_executable(tests_document_notes_view tests/DocumentNotesImport.cpp
                App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
            target_include_directories(tests_document_notes_view PRIVATE App/Congregation "${CONGREGATION_INDEPENDENT_TEST_HEADERS}")
            target_compile_definitions(tests_document_notes_view PRIVATE CONGREGATION_NOTE_VIEW_TEST=1)
            target_compile_features(tests_document_notes_view PRIVATE cxx_std_23)
            target_link_libraries(tests_document_notes_view PRIVATE CongregationArtwork CongregationStyle
                CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native iiFileProvider::Native)
            add_test(NAME Congregation.document_notes_view COMMAND tests_document_notes_view "${_congregation_test_path}")
        endif()
    endif()
    if(TARGET CongregationTimelineGap)
        add_executable(tests_canvas_slice_snap tests/CanvasSliceSnapIntegration.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_canvas_slice_snap PRIVATE App/Congregation)
        target_compile_features(tests_canvas_slice_snap PRIVATE cxx_std_23)
        target_link_libraries(tests_canvas_slice_snap PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_test(NAME Congregation.canvas_slice_snap COMMAND tests_canvas_slice_snap "${_congregation_test_path}")
        set_tests_properties(Congregation.canvas_slice_snap PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_video_rasterization_artwork tests/VideoRasterizationArtwork.cpp)
    target_link_libraries(tests_video_rasterization_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_rasterization_artwork COMMAND tests_video_rasterization_artwork "${_congregation_test_path}")
    set_tests_properties(Congregation.video_rasterization_artwork PROPERTIES TIMEOUT 600)
    if(TARGET tests_video_cache_integration)
        add_test(NAME Congregation.video_cache_integration COMMAND tests_video_cache_integration "${_congregation_test_path}")
        set_tests_properties(Congregation.video_cache_integration PROPERTIES TIMEOUT 600)
    endif()
    if(TARGET tests_view_flip_integration)
        add_test(NAME Congregation.view_flip_integration COMMAND tests_view_flip_integration "${_congregation_test_path}")
        set_tests_properties(Congregation.view_flip_integration PROPERTIES TIMEOUT 600)
    endif()
    if(TARGET tests_pixel_aspect_integration)
        add_test(NAME Congregation.pixel_aspect_integration COMMAND tests_pixel_aspect_integration "${_congregation_test_path}")
        set_tests_properties(Congregation.pixel_aspect_integration PROPERTIES TIMEOUT 600)
    endif()
    if(TARGET tests_linked_layers_canvas)
        add_test(NAME Congregation.linked_layers_canvas COMMAND tests_linked_layers_canvas "${_congregation_test_path}")
        set_tests_properties(Congregation.linked_layers_canvas PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_tool_preferences tests/ToolPreferencesTest.cpp App/Congregation/Workspace/EditorBackend.cpp App/Congregation/Workspace/ToolPreferences.cpp)
    target_link_libraries(tests_tool_preferences PRIVATE CongregationToolSettings CongregationPresentation CongregationEditorColor iiGUI::iiGUI iiFileProvider::Native)
    add_test(NAME Congregation.tool_preferences COMMAND tests_tool_preferences "${_congregation_test_path}")
    if(CONGREGATION_BUILD_GUI)
        add_executable(tests_canvas_tool_bindings tests/CanvasToolBindingsTest.cpp
            App/Congregation/Application/CanvasToolBindings.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp
            App/Congregation/Workspace/EditorBackend.cpp)
        target_link_libraries(tests_canvas_tool_bindings PRIVATE CongregationArtwork CongregationToolSettings
            CongregationPresentation CongregationEditorColor CongregationStyle LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.canvas_tool_bindings COMMAND tests_canvas_tool_bindings "${_congregation_test_path}")
    endif()
    add_test(NAME Congregation.tool_preferences_restart COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_tool_preferences_restart.py" "$<TARGET_FILE:tests_tool_preferences>" "${_congregation_test_path}")
    add_test(NAME Congregation.test_resource_root COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_test_resource_root.py" "${_congregation_resource_root}"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}" "${CMAKE_COMMAND}")
    add_test(NAME Congregation.runtime_resource_links COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_link_runtime_resources.py"
        "${CMAKE_SOURCE_DIR}/cmake/link_runtime_resource.py" "${_congregation_test_path}")
    add_test(NAME Congregation.native_build_surface COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/verify_native_build_surface.py" "${CMAKE_SOURCE_DIR}")
    add_test(NAME Congregation.native_build_surface_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_native_build_surface.py" "${_congregation_test_path}")
    add_test(NAME Congregation.ui_style_tokens COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_ui_style_tokens.py")
    add_test(NAME Congregation.canvas_reference COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_canvas_reference.py")
    add_test(NAME Congregation.figma_resources COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_figma_resources.py")
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_test(NAME Congregation.quickjs_license COMMAND "${CMAKE_COMMAND}"
            "-DINPUT=${CMAKE_SOURCE_DIR}/third_party/quickjs/LICENSE"
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/licenses/QuickJS-NG-MIT.txt"
            -P "${CMAKE_SOURCE_DIR}/tests/quickjs_license.cmake")
    endif()
    add_test(NAME Congregation.app_icon COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_app_icon.py")
    add_test(NAME Congregation.beta_app_icon COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_beta_app_icons.py")
    add_executable(tests_applicationengine tests/tst_applicationengine.cpp)
    target_link_libraries(tests_applicationengine PRIVATE Congregation::Engine)
    add_test(NAME Congregation.engine COMMAND tests_applicationengine)
    add_executable(tests_license_presentation tests/LicensePresentation.cpp)
    target_include_directories(tests_license_presentation PRIVATE App/Congregation App/Congregation)
    target_compile_features(tests_license_presentation PRIVATE cxx_std_23)
    add_test(NAME Congregation.license_presentation COMMAND tests_license_presentation)
    add_test(NAME Congregation.version_documentation COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_version_documentation.py")
    add_executable(tests_async_license tests/AsyncLicenseServiceTest.cpp)
    target_link_libraries(tests_async_license PRIVATE Congregation::Engine)
    add_test(NAME Congregation.async_license COMMAND tests_async_license)
    set_tests_properties(Congregation.async_license PROPERTIES TIMEOUT 20)
    add_executable(tests_nativebackends tests/tst_nativebackends.cpp)
    target_link_libraries(tests_nativebackends PRIVATE Congregation::Engine OpenSSL::Crypto)
    add_test(NAME Congregation.services COMMAND tests_nativebackends "${_congregation_test_path}")
    if(WIN32 AND TARGET iiSharedCanvas::Native)
        get_target_property(_native_canvas_type iiSharedCanvas::Native TYPE)
        if(_native_canvas_type STREQUAL "SHARED_LIBRARY")
            add_executable(tests_windows_canvas_runtime tests/WindowsCanvasRuntime.cpp)
            target_compile_features(tests_windows_canvas_runtime PRIVATE cxx_std_23)
            if(MINGW)
                target_link_options(tests_windows_canvas_runtime PRIVATE -municode)
            endif()
            add_test(NAME Congregation.windows_canvas_runtime COMMAND tests_windows_canvas_runtime
                "$<TARGET_FILE:iiSharedCanvas::Native>")
        endif()
    endif()
    add_executable(tests_canvasbackpressure tests/tst_canvasbackpressure.cpp)
    target_link_libraries(tests_canvasbackpressure PRIVATE Congregation::Engine)
    add_executable(tests_collaborative_delta_session tests/CollaborativeDeltaSession.cpp)
    target_link_libraries(tests_collaborative_delta_session PRIVATE Congregation::Engine)
    add_test(NAME Congregation.collaborative_delta_session COMMAND tests_collaborative_delta_session)
    set_tests_properties(Congregation.collaborative_delta_session PROPERTIES TIMEOUT 45)
    add_executable(tests_collaborative_raster_edit tests/CollaborativeRasterEdit.cpp)
    target_link_libraries(tests_collaborative_raster_edit PRIVATE CongregationArtwork)
    add_test(NAME Congregation.collaborative_raster_edit COMMAND tests_collaborative_raster_edit)
    add_executable(tests_collaborative_session_integration tests/CollaborativeSessionIntegration.cpp)
    target_link_libraries(tests_collaborative_session_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.collaborative_session_integration COMMAND tests_collaborative_session_integration)
    set_tests_properties(Congregation.collaborative_session_integration PROPERTIES TIMEOUT 600)
    foreach(_case IN ITEMS latest multiple reconnect oversized invalid_limits)
        add_test(NAME Congregation.backpressure_${_case} COMMAND tests_canvasbackpressure ${_case})
        set_tests_properties(Congregation.backpressure_${_case} PROPERTIES TIMEOUT 45)
    endforeach()
    add_executable(tests_empty_queue_retry tests/tst_empty_queue_retry.cpp)
    target_link_libraries(tests_empty_queue_retry PRIVATE Congregation::Engine)
    foreach(_case IN ITEMS once repeated coalesce stop throw scheduler_full reentrant_stop revision_stop revision_rehost)
        add_test(NAME Congregation.empty_queue_retry_${_case} COMMAND tests_empty_queue_retry ${_case})
        set_tests_properties(Congregation.empty_queue_retry_${_case} PROPERTIES TIMEOUT 45)
    endforeach()
    add_executable(tests_writer_reentry tests/tst_writer_reentry.cpp)
    target_link_libraries(tests_writer_reentry PRIVATE Congregation::Engine)
    foreach(_case IN ITEMS stop_true stop_false stop_throw publish throw_runtime rehost)
        add_test(NAME Congregation.writer_reentry_${_case} COMMAND tests_writer_reentry ${_case})
        set_tests_properties(Congregation.writer_reentry_${_case} PROPERTIES TIMEOUT 120)
    endforeach()
    add_executable(tests_nativeopenerror tests/tst_nativeopenerror.cpp)
    target_link_libraries(tests_nativeopenerror PRIVATE CongregationArtwork)
    add_test(NAME Congregation.native_open_error COMMAND tests_nativeopenerror "${_congregation_test_path}")
    set_tests_properties(Congregation.native_open_error PROPERTIES TIMEOUT 180)
    add_executable(tests_selectionrollback tests/tst_selectionrollback.cpp)
    target_link_libraries(tests_selectionrollback PRIVATE CongregationArtwork iiFileProvider::Native)
    foreach(_case IN ITEMS receive_same receive_undo add_lock receive_lock undo_lock redo_lock)
        add_test(NAME Congregation.selection_${_case} COMMAND tests_selectionrollback "${_congregation_test_path}" ${_case})
        set_tests_properties(Congregation.selection_${_case} PROPERTIES TIMEOUT 180)
    endforeach()
    add_executable(tests_selected_content tests/SelectedContentTest.cpp)
    target_link_libraries(tests_selected_content PRIVATE CongregationArtwork iiFileProvider::Native)
    add_test(NAME Congregation.selected_content COMMAND tests_selected_content "${_congregation_test_path}")
    set_tests_properties(Congregation.selected_content PROPERTIES TIMEOUT 180)
    add_executable(tests_nativeartwork tests/tst_nativeartwork.cpp)
    target_link_libraries(tests_nativeartwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.artwork COMMAND tests_nativeartwork "${_congregation_test_path}")
    add_executable(tests_multi_canvas tests/MultiCanvasIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_multi_canvas PRIVATE App/Congregation)
    target_compile_features(tests_multi_canvas PRIVATE cxx_std_23)
    target_link_libraries(tests_multi_canvas PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.multi_canvas COMMAND tests_multi_canvas "${_congregation_test_path}")
    set_tests_properties(Congregation.multi_canvas PROPERTIES TIMEOUT 600)
    add_executable(tests_canvas_document_switch tests/CanvasDocumentSwitch.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_canvas_document_switch PRIVATE App/Congregation)
    target_compile_features(tests_canvas_document_switch PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_document_switch PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.canvas_document_switch COMMAND tests_canvas_document_switch "${_congregation_test_path}")
    add_executable(tests_canvas_fit_layer tests/CanvasFitLayerIntegration.cpp
        App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Canvas/CanvasViewFitLayer.cpp App/Congregation/Canvas/LayerContentBounds.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_canvas_fit_layer PRIVATE App/Congregation)
    target_compile_features(tests_canvas_fit_layer PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_fit_layer PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.canvas_fit_layer COMMAND tests_canvas_fit_layer "${_congregation_test_path}")
    set_tests_properties(Congregation.canvas_fit_layer PROPERTIES TIMEOUT 600)
    add_executable(tests_selection_color_expansion tests/SelectionColorExpansionIntegration.cpp)
    target_link_libraries(tests_selection_color_expansion PRIVATE CongregationArtwork)
    add_test(NAME Congregation.selection_color_expansion COMMAND tests_selection_color_expansion "${_congregation_test_path}")
    set_tests_properties(Congregation.selection_color_expansion PROPERTIES TIMEOUT 600)
    if(CONGREGATION_VIDEO_IMPORT)
        add_executable(tests_canvas_media_drop tests/CanvasMediaDrop.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_canvas_media_drop PRIVATE App/Congregation)
        target_compile_features(tests_canvas_media_drop PRIVATE cxx_std_23)
        target_link_libraries(tests_canvas_media_drop PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI iiVisualCodec::Video)
        add_test(NAME Congregation.canvas_media_drop COMMAND tests_canvas_media_drop "${_congregation_test_path}")
        set_tests_properties(Congregation.canvas_media_drop PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_new_layer_integration tests/NewLayerIntegration.cpp)
    target_include_directories(tests_new_layer_integration PRIVATE App/Congregation)
    target_compile_features(tests_new_layer_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_new_layer_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.new_layer_integration COMMAND tests_new_layer_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.new_layer_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_mask_workflow tests/MaskWorkflow.cpp)
    target_include_directories(tests_mask_workflow PRIVATE App/Congregation)
    target_compile_features(tests_mask_workflow PRIVATE cxx_std_23)
    target_link_libraries(tests_mask_workflow PRIVATE CongregationArtwork)
    add_test(NAME Congregation.mask_workflow COMMAND tests_mask_workflow "${_congregation_test_path}")
    set_tests_properties(Congregation.mask_workflow PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_mask_apply_integration tests/LayerMaskApplyIntegration.cpp)
    target_include_directories(tests_layer_mask_apply_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_mask_apply_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_mask_apply_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_mask_apply_integration COMMAND tests_layer_mask_apply_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.layer_mask_apply_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_mask_from_transparency tests/LayerMaskFromTransparencyIntegration.cpp)
    target_include_directories(tests_layer_mask_from_transparency PRIVATE App/Congregation)
    target_compile_features(tests_layer_mask_from_transparency PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_mask_from_transparency PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_mask_from_transparency COMMAND tests_layer_mask_from_transparency "${_congregation_test_path}")
    set_tests_properties(Congregation.layer_mask_from_transparency PROPERTIES TIMEOUT 600)
    add_executable(tests_pixel_aspect_metadata tests/PixelAspectMetadataIntegration.cpp)
    target_include_directories(tests_pixel_aspect_metadata PRIVATE App/Congregation)
    target_compile_features(tests_pixel_aspect_metadata PRIVATE cxx_std_23)
    target_link_libraries(tests_pixel_aspect_metadata PRIVATE CongregationArtwork)
    add_test(NAME Congregation.pixel_aspect_metadata COMMAND tests_pixel_aspect_metadata "${_congregation_test_path}")
    set_tests_properties(Congregation.pixel_aspect_metadata PROPERTIES TIMEOUT 600)
    if(TARGET CongregationAgent)
        add_test(NAME Congregation.edit_command_cli_mcp COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/EditCommandAgentPython.py" "$<TARGET_FILE:CongregationAgent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.edit_command_cli_mcp PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_mask_agent tests/MaskAgentTest.cpp App/Congregation/Agent/MaskAgent.cpp App/Congregation/Agent/MaskAgent.h)
    target_include_directories(tests_mask_agent PRIVATE App/Congregation)
    target_compile_features(tests_mask_agent PRIVATE cxx_std_23)
    target_link_libraries(tests_mask_agent PRIVATE CongregationArtwork iiJson::iiJson)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        find_package(iiDocumentSession 0.1.1 CONFIG REQUIRED)
        target_sources(tests_mask_agent PRIVATE App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_link_libraries(tests_mask_agent PRIVATE iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        target_link_libraries(tests_mask_agent PRIVATE CongregationSemanticSelection CongregationProofResources CongregationSequenceRender)
        target_compile_definitions(tests_mask_agent PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1 CONGREGATION_DESKTOP_SEMANTIC=1)
        add_test(NAME Congregation.mask_agent_document_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentDocumentPythonTest.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        add_test(NAME Congregation.mask_agent_scanned_photos_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentScannedPhotosPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_scanned_photos_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_semantic_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentSemanticPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py"
            "${CMAKE_SOURCE_DIR}/resources/models/semantic-selection")
        set_tests_properties(Congregation.mask_agent_semantic_python PROPERTIES TIMEOUT 600)
    endif()
    add_test(NAME Congregation.mask_agent COMMAND tests_mask_agent "${_congregation_test_path}")
    add_test(NAME Congregation.mask_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/MaskAgentPythonTest.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${_congregation_layer_name_filter}")
    add_test(NAME Congregation.mask_agent_snap_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/MaskAgentSnapPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.mask_agent_snap_animated_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/MaskAgentSnapAnimatedPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    if(TARGET CongregationTimelineGap)
        add_test(NAME Congregation.mask_agent_layer_slices_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentLayerSlicesPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_layer_slices_python PROPERTIES TIMEOUT 600)
    endif()
    add_test(NAME Congregation.timeline_snap_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/TimelineSnapAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.timeline_snap_agent_python PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.mask_agent_snap_all_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/MaskAgentSnapAllPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.mask_agent Congregation.mask_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_mask_canvas tests/MaskCanvasIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_mask_canvas PRIVATE App/Congregation)
    target_compile_features(tests_mask_canvas PRIVATE cxx_std_23)
    target_link_libraries(tests_mask_canvas PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.mask_canvas COMMAND tests_mask_canvas "${_congregation_test_path}")
    set_tests_properties(Congregation.mask_canvas PROPERTIES TIMEOUT 600)
    add_executable(tests_society_canvas_storage tests/SocietyCanvasStorageTest.cpp)
    target_link_libraries(tests_society_canvas_storage PRIVATE CongregationArtwork)
    add_test(NAME Congregation.society_canvas_storage COMMAND tests_society_canvas_storage)
    set_tests_properties(Congregation.society_canvas_storage PROPERTIES TIMEOUT 600)
    add_executable(tests_startup_canvas_size tests/StartupCanvasSize.cpp)
    target_include_directories(tests_startup_canvas_size PRIVATE App/Congregation)
    target_link_libraries(tests_startup_canvas_size PRIVATE iiGUI::iiGUI)
    add_test(NAME Congregation.startup_canvas_size COMMAND tests_startup_canvas_size)
    add_executable(tests_shared_asset_deletion tests/tst_shared_asset_deletion.cpp)
    target_link_libraries(tests_shared_asset_deletion PRIVATE CongregationArtwork)
    add_test(NAME Congregation.shared_asset_deletion COMMAND tests_shared_asset_deletion "${_congregation_test_path}")
    set_tests_properties(Congregation.shared_asset_deletion PROPERTIES TIMEOUT 180)
    add_executable(tests_canvassetup tests/tst_canvassetup.cpp)
    target_link_libraries(tests_canvassetup PRIVATE CongregationCanvasSetup)
    add_test(NAME Congregation.canvas_setup COMMAND tests_canvassetup)
    add_executable(tests_brush_tools_integration tests/BrushToolsIntegration.cpp)
    target_include_directories(tests_brush_tools_integration PRIVATE App/Congregation)
    target_compile_features(tests_brush_tools_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_brush_tools_integration PRIVATE CongregationArtwork CongregationToolSettings)
    add_test(NAME Congregation.brush_tools_integration COMMAND tests_brush_tools_integration)
    set_tests_properties(Congregation.brush_tools_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_brush_stroke_integration tests/BrushStrokeIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_brush_stroke_integration PRIVATE App/Congregation)
    target_compile_features(tests_brush_stroke_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_brush_stroke_integration PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.brush_stroke_integration COMMAND tests_brush_stroke_integration)
    set_tests_properties(Congregation.brush_stroke_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_interactive_canvas_stroke tests/InteractiveCanvasStroke.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_interactive_canvas_stroke PRIVATE App/Congregation)
    target_compile_features(tests_interactive_canvas_stroke PRIVATE cxx_std_23)
    target_link_libraries(tests_interactive_canvas_stroke PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.interactive_canvas_stroke COMMAND tests_interactive_canvas_stroke)
    set_tests_properties(Congregation.interactive_canvas_stroke PROPERTIES TIMEOUT 600)
    add_executable(tests_interactive_chunk_stroke tests/InteractiveChunkStroke.cpp)
    target_include_directories(tests_interactive_chunk_stroke PRIVATE App/Congregation)
    target_compile_features(tests_interactive_chunk_stroke PRIVATE cxx_std_23)
    target_link_libraries(tests_interactive_chunk_stroke PRIVATE CongregationArtwork)
    add_test(NAME Congregation.interactive_chunk_stroke COMMAND tests_interactive_chunk_stroke)
    set_tests_properties(Congregation.interactive_chunk_stroke PROPERTIES TIMEOUT 600)
    add_executable(tests_interactive_raster_history tests/InteractiveRasterHistory.cpp)
    target_include_directories(tests_interactive_raster_history PRIVATE App/Congregation)
    target_compile_features(tests_interactive_raster_history PRIVATE cxx_std_23)
    target_link_libraries(tests_interactive_raster_history PRIVATE CongregationArtwork)
    add_test(NAME Congregation.interactive_raster_history COMMAND tests_interactive_raster_history)
    set_tests_properties(Congregation.interactive_raster_history PROPERTIES TIMEOUT 600
        ENVIRONMENT "TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/resources"
        ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=unset:;DYLD_FRAMEWORK_PATH=unset:;DYLD_FALLBACK_LIBRARY_PATH=unset:;DYLD_FALLBACK_FRAMEWORK_PATH=unset:;DYLD_VERSIONED_LIBRARY_PATH=unset:;DYLD_VERSIONED_FRAMEWORK_PATH=unset:")
    add_executable(tests_selection_pixel_edit tests/SelectionPixelEditIntegration.cpp)
    target_include_directories(tests_selection_pixel_edit PRIVATE App/Congregation)
    target_compile_features(tests_selection_pixel_edit PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_pixel_edit PRIVATE CongregationArtwork)
    add_test(NAME Congregation.selection_pixel_edit COMMAND tests_selection_pixel_edit "${_congregation_test_path}")
    set_tests_properties(Congregation.selection_pixel_edit PROPERTIES TIMEOUT 600
        ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=unset:;DYLD_FRAMEWORK_PATH=unset:;DYLD_FALLBACK_LIBRARY_PATH=unset:;DYLD_FALLBACK_FRAMEWORK_PATH=unset:;DYLD_VERSIONED_LIBRARY_PATH=unset:;DYLD_VERSIONED_FRAMEWORK_PATH=unset:")
    add_executable(tests_stroke_profile tests/StrokeProfileTest.cpp)
    target_compile_features(tests_stroke_profile PRIVATE cxx_std_23)
    add_test(NAME Congregation.stroke_profile COMMAND tests_stroke_profile)
    add_executable(tests_streaming_brush_buffer tests/StreamingBrushBufferTest.cpp)
    target_include_directories(tests_streaming_brush_buffer PRIVATE App/Congregation)
    target_compile_features(tests_streaming_brush_buffer PRIVATE cxx_std_23)
    target_link_libraries(tests_streaming_brush_buffer PRIVATE iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.streaming_brush_buffer COMMAND tests_streaming_brush_buffer)
    add_executable(tests_stroke_streaming_integration tests/StrokeStreamingIntegration.cpp)
    target_include_directories(tests_stroke_streaming_integration PRIVATE App/Congregation)
    target_compile_features(tests_stroke_streaming_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_stroke_streaming_integration PRIVATE CongregationArtwork CongregationToolSettings)
    add_test(NAME Congregation.stroke_streaming_integration COMMAND tests_stroke_streaming_integration)
    set_tests_properties(Congregation.stroke_streaming_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_stroke_performance tests/StrokePerformanceIntegration.cpp)
    target_include_directories(tests_stroke_performance PRIVATE App/Congregation)
    target_compile_features(tests_stroke_performance PRIVATE cxx_std_23)
    target_link_libraries(tests_stroke_performance PRIVATE CongregationArtwork)
    add_test(NAME Congregation.stroke_performance COMMAND tests_stroke_performance)
    set_tests_properties(Congregation.stroke_performance PROPERTIES TIMEOUT 900
        ENVIRONMENT "TMPDIR=${CMAKE_CURRENT_SOURCE_DIR}/resources"
        ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=unset:;DYLD_FRAMEWORK_PATH=unset:;DYLD_FALLBACK_LIBRARY_PATH=unset:;DYLD_FALLBACK_FRAMEWORK_PATH=unset:;DYLD_VERSIONED_LIBRARY_PATH=unset:;DYLD_VERSIONED_FRAMEWORK_PATH=unset:")
    add_executable(tests_tile_composition_performance tests/TileCompositionPerformance.cpp)
    target_compile_features(tests_tile_composition_performance PRIVATE cxx_std_23)
    target_link_libraries(tests_tile_composition_performance PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.tile_composition_performance COMMAND tests_tile_composition_performance)
    set_tests_properties(Congregation.tile_composition_performance PROPERTIES TIMEOUT 600
        ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=unset:;DYLD_FRAMEWORK_PATH=unset:;DYLD_FALLBACK_LIBRARY_PATH=unset:;DYLD_FALLBACK_FRAMEWORK_PATH=unset:;DYLD_VERSIONED_LIBRARY_PATH=unset:;DYLD_VERSIONED_FRAMEWORK_PATH=unset:")
    add_executable(tests_wand_feather_integration tests/WandFeatherIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_wand_feather_integration PRIVATE App/Congregation)
    target_link_libraries(tests_wand_feather_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.wand_feather_integration COMMAND tests_wand_feather_integration)
    set_tests_properties(Congregation.wand_feather_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_clone_stamp_integration tests/CloneStampIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_clone_stamp_integration PRIVATE App/Congregation)
    target_link_libraries(tests_clone_stamp_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.clone_stamp_integration COMMAND tests_clone_stamp_integration)
    set_tests_properties(Congregation.clone_stamp_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_styled_shape_integration tests/StyledShapeIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_styled_shape_integration PRIVATE App/Congregation)
    target_link_libraries(tests_styled_shape_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.styled_shape_integration COMMAND tests_styled_shape_integration)
    set_tests_properties(Congregation.styled_shape_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_sparse_direct_fill_integration tests/SparseDirectFillIntegration.cpp)
    target_include_directories(tests_sparse_direct_fill_integration PRIVATE App/Congregation)
    target_link_libraries(tests_sparse_direct_fill_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.sparse_direct_fill_integration COMMAND tests_sparse_direct_fill_integration)
    set_tests_properties(Congregation.sparse_direct_fill_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_sparse_fill_integration tests/SparseFillIntegration.cpp)
    target_include_directories(tests_sparse_fill_integration PRIVATE App/Congregation)
    target_link_libraries(tests_sparse_fill_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.sparse_fill_integration COMMAND tests_sparse_fill_integration)
    set_tests_properties(Congregation.sparse_fill_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_sparse_gradient_integration tests/SparseGradientIntegration.cpp)
    target_include_directories(tests_sparse_gradient_integration PRIVATE App/Congregation)
    target_link_libraries(tests_sparse_gradient_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.sparse_gradient_integration COMMAND tests_sparse_gradient_integration)
    set_tests_properties(Congregation.sparse_gradient_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_finite_chunk_frame_integration tests/FiniteChunkFrameIntegration.cpp)
    target_include_directories(tests_finite_chunk_frame_integration PRIVATE App/Congregation)
    target_link_libraries(tests_finite_chunk_frame_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.finite_chunk_frame_integration COMMAND tests_finite_chunk_frame_integration)
    add_executable(tests_finite_chunk_background_integration tests/FiniteChunkBackgroundIntegration.cpp)
    target_include_directories(tests_finite_chunk_background_integration PRIVATE App/Congregation)
    target_link_libraries(tests_finite_chunk_background_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.finite_chunk_background_integration COMMAND tests_finite_chunk_background_integration)
    add_executable(tests_finite_chunk_integration tests/FiniteChunkIntegration.cpp)
    target_include_directories(tests_finite_chunk_integration PRIVATE App/Congregation)
    target_link_libraries(tests_finite_chunk_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.finite_chunk_integration COMMAND tests_finite_chunk_integration)
    add_executable(tests_finite_canvas_retirement tests/FiniteCanvasRetirement.cpp)
    target_include_directories(tests_finite_canvas_retirement PRIVATE App/Congregation)
    target_link_libraries(tests_finite_canvas_retirement PRIVATE CongregationArtwork)
    add_test(NAME Congregation.finite_canvas_retirement COMMAND tests_finite_canvas_retirement)
    add_executable(tests_polygon_integration tests/PolygonIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_polygon_integration PRIVATE App/Congregation)
    target_link_libraries(tests_polygon_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.polygon_integration COMMAND tests_polygon_integration)
    set_tests_properties(Congregation.polygon_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_tiled_shape_integration tests/TiledShapeIntegration.cpp)
    target_include_directories(tests_tiled_shape_integration PRIVATE App/Congregation)
    target_link_libraries(tests_tiled_shape_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.tiled_shape_integration COMMAND tests_tiled_shape_integration)
    set_tests_properties(Congregation.tiled_shape_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_tiled_selection_integration tests/TiledSelectionIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_tiled_selection_integration PRIVATE App/Congregation)
    target_link_libraries(tests_tiled_selection_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.tiled_selection_integration COMMAND tests_tiled_selection_integration)
    set_tests_properties(Congregation.tiled_selection_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_chunk_reference_integration tests/ChunkReferenceIntegration.cpp)
    target_include_directories(tests_chunk_reference_integration PRIVATE App/Congregation)
    target_link_libraries(tests_chunk_reference_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.chunk_reference_integration COMMAND tests_chunk_reference_integration)
    set_tests_properties(Congregation.chunk_reference_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_chunk_cow_integration tests/ChunkCowIntegration.cpp)
    target_include_directories(tests_chunk_cow_integration PRIVATE App/Congregation)
    target_link_libraries(tests_chunk_cow_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.chunk_cow_integration COMMAND tests_chunk_cow_integration)
    set_tests_properties(Congregation.chunk_cow_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_infinite_gradient_integration tests/InfiniteGradientIntegration.cpp)
    target_include_directories(tests_infinite_gradient_integration PRIVATE App/Congregation)
    target_link_libraries(tests_infinite_gradient_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.infinite_gradient_integration COMMAND tests_infinite_gradient_integration)
    set_tests_properties(Congregation.infinite_gradient_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_transformed_chunk_fill_integration tests/TransformedChunkFillIntegration.cpp)
    target_include_directories(tests_transformed_chunk_fill_integration PRIVATE App/Congregation)
    target_link_libraries(tests_transformed_chunk_fill_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.transformed_chunk_fill_integration COMMAND tests_transformed_chunk_fill_integration)
    set_tests_properties(Congregation.transformed_chunk_fill_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_transformed_chunk_stroke_integration tests/TransformedChunkStrokeIntegration.cpp)
    target_include_directories(tests_transformed_chunk_stroke_integration PRIVATE App/Congregation)
    target_link_libraries(tests_transformed_chunk_stroke_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.transformed_chunk_stroke_integration COMMAND tests_transformed_chunk_stroke_integration)
    set_tests_properties(Congregation.transformed_chunk_stroke_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_compact_chunk_stroke_integration tests/CompactChunkStrokeIntegration.cpp)
    target_include_directories(tests_compact_chunk_stroke_integration PRIVATE App/Congregation)
    target_link_libraries(tests_compact_chunk_stroke_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.compact_chunk_stroke_integration COMMAND tests_compact_chunk_stroke_integration)
    set_tests_properties(Congregation.compact_chunk_stroke_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_compact_raster_insertion_integration tests/CompactRasterInsertionIntegration.cpp)
    target_include_directories(tests_compact_raster_insertion_integration PRIVATE App/Congregation)
    target_link_libraries(tests_compact_raster_insertion_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.compact_raster_insertion_integration COMMAND tests_compact_raster_insertion_integration)
    set_tests_properties(Congregation.compact_raster_insertion_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_compact_chunk_frame_integration tests/CompactChunkFrameIntegration.cpp)
    target_include_directories(tests_compact_chunk_frame_integration PRIVATE App/Congregation)
    target_link_libraries(tests_compact_chunk_frame_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.compact_chunk_frame_integration COMMAND tests_compact_chunk_frame_integration)
    set_tests_properties(Congregation.compact_chunk_frame_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_compact_chunk_fill_integration tests/CompactChunkFillIntegration.cpp)
    target_include_directories(tests_compact_chunk_fill_integration PRIVATE App/Congregation)
    target_link_libraries(tests_compact_chunk_fill_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.compact_chunk_fill_integration COMMAND tests_compact_chunk_fill_integration)
    set_tests_properties(Congregation.compact_chunk_fill_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_history_budget_integration tests/HistoryBudgetIntegration.cpp)
    target_include_directories(tests_history_budget_integration PRIVATE App/Congregation)
    target_link_libraries(tests_history_budget_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.history_budget_integration COMMAND tests_history_budget_integration)
    set_tests_properties(Congregation.history_budget_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_airbrush_timer_integration tests/AirbrushTimerIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_airbrush_timer_integration PRIVATE App/Congregation)
    target_link_libraries(tests_airbrush_timer_integration PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.airbrush_timer_integration COMMAND tests_airbrush_timer_integration)
    set_tests_properties(Congregation.airbrush_timer_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_perspective_crop_integration tests/PerspectiveCropIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_perspective_crop_integration PRIVATE App/Congregation)
    target_link_libraries(tests_perspective_crop_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.perspective_crop_integration COMMAND tests_perspective_crop_integration)
    set_tests_properties(Congregation.perspective_crop_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_frame_paint_integration tests/FramePaintIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_frame_paint_integration PRIVATE App/Congregation)
    target_link_libraries(tests_frame_paint_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.frame_paint_integration COMMAND tests_frame_paint_integration)
    set_tests_properties(Congregation.frame_paint_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_taper_integration tests/TaperIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_taper_integration PRIVATE App/Congregation)
    target_link_libraries(tests_taper_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.taper_integration COMMAND tests_taper_integration)
    set_tests_properties(Congregation.taper_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_toolsettings tests/tst_toolsettings.cpp)
    target_link_libraries(tests_toolsettings PRIVATE CongregationToolSettings)
    add_test(NAME Congregation.tool_settings COMMAND tests_toolsettings)
    add_executable(tests_society_assets tests/SocietyAssetsTest.cpp)
    target_include_directories(tests_society_assets PRIVATE App/Congregation)
    target_link_libraries(tests_society_assets PRIVATE CongregationEngine)
    add_test(NAME Congregation.society_assets COMMAND tests_society_assets "${CMAKE_SOURCE_DIR}/resources/tests")
    add_executable(tests_inspector_segments tests/InspectorSegmentsTest.cpp)
    target_include_directories(tests_inspector_segments PRIVATE App/Congregation)
    target_link_libraries(tests_inspector_segments PRIVATE CongregationToolSettings LVUI::Native iiGUI::iiGUI)
    add_test(NAME Congregation.inspector_segments COMMAND tests_inspector_segments)
    add_executable(tests_app_menu tests/AppMenuTest.cpp)
    target_link_libraries(tests_app_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.app_menu COMMAND tests_app_menu)
    add_executable(tests_custom_shape_menu tests/CustomShapeMenu.cpp)
    target_link_libraries(tests_custom_shape_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.custom_shape_menu COMMAND tests_custom_shape_menu)
    add_executable(tests_video_rasterization tests/VideoRasterization.cpp)
    target_link_libraries(tests_video_rasterization PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_rasterization COMMAND tests_video_rasterization)
    add_executable(tests_video_rasterization_menu tests/VideoRasterizationMenu.cpp)
    target_link_libraries(tests_video_rasterization_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.video_rasterization_menu COMMAND tests_video_rasterization_menu)
    add_executable(tests_vector_mask_rasterization tests/VectorMaskRasterization.cpp)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_executable(tests_group_vector_mask_rasterization tests/GroupVectorMaskRasterization.cpp)
        target_include_directories(tests_group_vector_mask_rasterization PRIVATE App/Congregation)
        target_compile_features(tests_group_vector_mask_rasterization PRIVATE cxx_std_23)
        if(WIN32)
            target_compile_definitions(tests_group_vector_mask_rasterization PRIVATE NOGDI)
        endif()
        target_link_libraries(tests_group_vector_mask_rasterization PRIVATE CongregationArtwork)
        add_test(NAME Congregation.group_vector_mask_rasterization COMMAND tests_group_vector_mask_rasterization "${_congregation_test_path}")
        add_test(NAME Congregation.group_vector_mask_rasterization_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/GroupVectorMaskRasterizationAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_group_vector_mask_rasterization>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.group_vector_mask_rasterization_agent_python PROPERTIES TIMEOUT 600)
    endif()
    target_link_libraries(tests_vector_mask_rasterization PRIVATE CongregationArtwork)
    add_test(NAME Congregation.vector_mask_rasterization COMMAND tests_vector_mask_rasterization)
    add_executable(tests_vector_mask_rasterization_menu tests/VectorMaskRasterizationMenu.cpp)
    target_link_libraries(tests_vector_mask_rasterization_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.vector_mask_rasterization_menu COMMAND tests_vector_mask_rasterization_menu)
    add_executable(tests_video_cache_policy tests/VideoCachePolicy.cpp)
    target_link_libraries(tests_video_cache_policy PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_cache_policy COMMAND tests_video_cache_policy)
    add_executable(tests_video_cache_menu tests/VideoCacheMenu.cpp)
    target_link_libraries(tests_video_cache_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.video_cache_menu COMMAND tests_video_cache_menu)
    add_executable(tests_clipboard_image_cache tests/ClipboardImageCache.cpp)
    target_link_libraries(tests_clipboard_image_cache PRIVATE CongregationClipboard)
    add_test(NAME Congregation.clipboard_image_cache COMMAND tests_clipboard_image_cache)
    add_executable(tests_paste_special_position tests/PasteSpecialPosition.cpp)
    target_link_libraries(tests_paste_special_position PRIVATE CongregationClipboard)
    add_test(NAME Congregation.paste_special_position COMMAND tests_paste_special_position)
    add_executable(tests_paste_special_menu tests/PasteSpecialMenu.cpp)
    target_link_libraries(tests_paste_special_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.paste_special_menu COMMAND tests_paste_special_menu)
    add_executable(tests_clipboard_image_cache_integration tests/ClipboardImageCacheIntegration.cpp)
    target_link_libraries(tests_clipboard_image_cache_integration PRIVATE CongregationClipboard iiFileProvider::Native)
    add_test(NAME Congregation.clipboard_image_cache_integration COMMAND tests_clipboard_image_cache_integration)
    add_executable(tests_purge_clipboard_menu tests/PurgeClipboardMenu.cpp)
    target_link_libraries(tests_purge_clipboard_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.purge_clipboard_menu COMMAND tests_purge_clipboard_menu)
    add_executable(tests_purge_all_menu tests/PurgeAllMenu.cpp)
    target_link_libraries(tests_purge_all_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.purge_all_menu COMMAND tests_purge_all_menu)
    add_executable(tests_remove_matte_menu tests/MatteRemovalMenu.cpp)
    target_link_libraries(tests_remove_matte_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.remove_matte_menu COMMAND tests_remove_matte_menu)
    add_executable(tests_defringe_menu tests/DefringeMenu.cpp)
    target_link_libraries(tests_defringe_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.defringe_menu COMMAND tests_defringe_menu)
    add_executable(tests_shape_rasterization_menu tests/ShapeRasterizationMenu.cpp)
    target_link_libraries(tests_shape_rasterization_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.shape_rasterization_menu COMMAND tests_shape_rasterization_menu)
    add_executable(tests_layer_rasterization_menu tests/LayerRasterizationMenu.cpp)
    target_link_libraries(tests_layer_rasterization_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.layer_rasterization_menu COMMAND tests_layer_rasterization_menu)
    add_executable(tests_canvas_snap_menu tests/CanvasSnapMenu.cpp)
    target_link_libraries(tests_canvas_snap_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.canvas_snap_menu COMMAND tests_canvas_snap_menu)
    add_executable(tests_canvas_snap_all_menu tests/CanvasSnapAllMenu.cpp App/Congregation/Canvas/SnapSettings.cpp)
    target_link_libraries(tests_canvas_snap_all_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.canvas_snap_all_menu COMMAND tests_canvas_snap_all_menu)
    if(TARGET CongregationTimelineGap)
        add_executable(tests_layer_slice_menu tests/LayerSliceMenu.cpp App/Congregation/Canvas/SnapSettings.cpp)
        target_link_libraries(tests_layer_slice_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.layer_slice_menu COMMAND tests_layer_slice_menu)
        add_executable(tests_scanned_photo_menu tests/ScannedPhotoMenu.cpp)
        target_link_libraries(tests_scanned_photo_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.scanned_photo_menu COMMAND tests_scanned_photo_menu)
        add_executable(tests_scanned_photo_policy tests/ScannedPhotoPolicy.cpp App/Congregation/Application/ScannedPhotoPolicy.cpp)
        target_include_directories(tests_scanned_photo_policy PRIVATE App/Congregation)
        target_link_libraries(tests_scanned_photo_policy PRIVATE CongregationArtwork iiJson::iiJson)
        add_test(NAME Congregation.scanned_photo_policy COMMAND tests_scanned_photo_policy "${CMAKE_CURRENT_SOURCE_DIR}/resources/scanned-photo-policy.json")
    endif()
    add_executable(tests_brush_preset_menu tests/BrushPresetMenu.cpp)
    target_link_libraries(tests_brush_preset_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.brush_preset_menu COMMAND tests_brush_preset_menu)
    add_executable(tests_pattern_preset_menu tests/PatternPresetMenu.cpp)
    target_link_libraries(tests_pattern_preset_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.pattern_preset_menu COMMAND tests_pattern_preset_menu)
    add_executable(tests_semantic_selection_menu tests/SemanticSelectionMenu.cpp)
    target_link_libraries(tests_semantic_selection_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.semantic_selection_menu COMMAND tests_semantic_selection_menu)
    add_executable(tests_object_mask_menu tests/ObjectMaskMenu.cpp)
    target_link_libraries(tests_object_mask_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.object_mask_menu COMMAND tests_object_mask_menu)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    add_executable(tests_semantic_selection_ticket tests/SemanticSelectionTicket.cpp)
    target_include_directories(tests_semantic_selection_ticket PRIVATE App/Congregation)
    target_compile_features(tests_semantic_selection_ticket PRIVATE cxx_std_23)
    target_link_libraries(tests_semantic_selection_ticket PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.semantic_selection_ticket COMMAND tests_semantic_selection_ticket)
    add_executable(tests_semantic_selection_storage tests/SemanticSelectionStorage.cpp)
    target_include_directories(tests_semantic_selection_storage PRIVATE App/Congregation)
    target_compile_features(tests_semantic_selection_storage PRIVATE cxx_std_23)
    target_link_libraries(tests_semantic_selection_storage PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.semantic_selection_storage COMMAND tests_semantic_selection_storage)
    add_executable(tests_semantic_selection_workflow tests/SemanticSelectionWorkflow.cpp
        App/Congregation/Application/SemanticSelectionSnapshot.cpp App/Congregation/Canvas/SemanticSelection.cpp)
    target_include_directories(tests_semantic_selection_workflow PRIVATE App/Congregation)
    target_compile_features(tests_semantic_selection_workflow PRIVATE cxx_std_23)
    target_link_libraries(tests_semantic_selection_workflow PRIVATE CongregationArtwork iiVisualCodec::Image
        iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_test(NAME Congregation.semantic_selection_workflow COMMAND tests_semantic_selection_workflow "${_congregation_test_path}")
    endif()
    add_executable(tests_brush_embedded_budget tests/BrushEmbeddedBudget.cpp App/Congregation/Canvas/SelectionCropBounds.cpp App/Congregation/Canvas/SampledBrush.cpp)
    target_include_directories(tests_brush_embedded_budget PRIVATE App/Congregation)
    target_compile_features(tests_brush_embedded_budget PRIVATE cxx_std_23)
    target_link_libraries(tests_brush_embedded_budget PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.brush_embedded_budget COMMAND tests_brush_embedded_budget)
    add_executable(tests_brush_sample_capture tests/BrushSampleCapture.cpp App/Congregation/Canvas/SelectionCropBounds.cpp App/Congregation/Canvas/SampledBrush.cpp)
    target_include_directories(tests_brush_sample_capture PRIVATE App/Congregation)
    target_compile_features(tests_brush_sample_capture PRIVATE cxx_std_23)
    target_link_libraries(tests_brush_sample_capture PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.brush_sample_capture COMMAND tests_brush_sample_capture)
    add_executable(tests_pattern_capture tests/PatternCapture.cpp App/Congregation/Canvas/PatternCapture.cpp App/Congregation/Canvas/SelectionCropBounds.cpp)
    target_include_directories(tests_pattern_capture PRIVATE App/Congregation)
    target_compile_features(tests_pattern_capture PRIVATE cxx_std_23)
    target_link_libraries(tests_pattern_capture PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.pattern_capture COMMAND tests_pattern_capture)
    add_executable(tests_custom_shape_capture tests/CustomShapeCapture.cpp App/Congregation/Canvas/CustomShapeCapture.cpp)
    target_include_directories(tests_custom_shape_capture PRIVATE App/Congregation)
    target_compile_features(tests_custom_shape_capture PRIVATE cxx_std_23)
    target_link_libraries(tests_custom_shape_capture PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.custom_shape_capture COMMAND tests_custom_shape_capture)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
    add_executable(tests_semantic_selection tests/SemanticSelection.cpp App/Congregation/Canvas/SemanticSelection.cpp)
    target_include_directories(tests_semantic_selection PRIVATE App/Congregation)
    target_compile_features(tests_semantic_selection PRIVATE cxx_std_23)
    target_link_libraries(tests_semantic_selection PRIVATE iiSharedCanvas::Native iiVisualCodec::Image)
    add_test(NAME Congregation.semantic_selection COMMAND tests_semantic_selection)
    add_executable(tests_semantic_model_resources tests/SemanticModelResources.cpp App/Congregation/Application/SemanticModelResources.cpp)
    target_include_directories(tests_semantic_model_resources PRIVATE App/Congregation)
    target_compile_features(tests_semantic_model_resources PRIVATE cxx_std_23)
    target_link_libraries(tests_semantic_model_resources PRIVATE iiJson::iiJson iiFileProvider::Native
        iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_test(NAME Congregation.semantic_model_resources COMMAND tests_semantic_model_resources
        "${CMAKE_SOURCE_DIR}/resources/models/semantic-selection" "${_congregation_test_path}")
        add_executable(tests_semantic_inference tests/SemanticInference.cpp App/Congregation/Application/SemanticInference.cpp
            App/Congregation/Application/SemanticModelResources.cpp App/Congregation/Canvas/SemanticSelection.cpp)
        target_include_directories(tests_semantic_inference PRIVATE App/Congregation)
        target_compile_features(tests_semantic_inference PRIVATE cxx_std_23)
        target_link_libraries(tests_semantic_inference PRIVATE iiSharedCanvas::Native iiVisualCodec::NeuralSegmentation
            iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.semantic_inference COMMAND tests_semantic_inference
            "${CMAKE_SOURCE_DIR}/resources/models/semantic-selection")
        add_executable(tests_semantic_selection_job tests/SemanticSelectionJob.cpp)
        target_link_libraries(tests_semantic_selection_job PRIVATE CongregationSemanticSelection)
        add_test(NAME Congregation.semantic_selection_job COMMAND tests_semantic_selection_job
            "${CMAKE_SOURCE_DIR}/resources/models/semantic-selection")
        if(TARGET Congregation)
            add_test(NAME Congregation.semantic_model_resource_links COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_SOURCE_DIR}/tests/SemanticModelResourceLinks.py"
                "${CMAKE_SOURCE_DIR}/resources/models/semantic-selection"
                "${_congregation_print_resource_dir}/models/semantic-selection")
        endif()
    endif()
    add_executable(tests_pattern_tiling tests/PatternTiling.cpp App/Congregation/Canvas/PatternTiling.cpp App/Congregation/Canvas/SelectionCropBounds.cpp)
    target_include_directories(tests_pattern_tiling PRIVATE App/Congregation)
    target_compile_features(tests_pattern_tiling PRIVATE cxx_std_23)
    target_link_libraries(tests_pattern_tiling PRIVATE iiSharedCanvas::Native)
    add_test(NAME Congregation.pattern_tiling COMMAND tests_pattern_tiling)
    add_executable(tests_saved_pattern_list tests/SavedPatternList.cpp)
    target_include_directories(tests_saved_pattern_list PRIVATE App/Congregation)
    target_compile_features(tests_saved_pattern_list PRIVATE cxx_std_23)
    target_link_libraries(tests_saved_pattern_list PRIVATE iiSDKCore::Runtime)
    add_test(NAME Congregation.saved_pattern_list COMMAND tests_saved_pattern_list)
    add_executable(tests_text_cut_routing tests/TextCutRoutingTest.cpp)
    target_link_libraries(tests_text_cut_routing PRIVATE CongregationCommandRoutes)
    add_test(NAME Congregation.text_cut_routing COMMAND tests_text_cut_routing)
    add_executable(tests_ruler_commands tests/RulerCommands.cpp)
    target_link_libraries(tests_ruler_commands PRIVATE CongregationCommandRoutes)
    add_test(NAME Congregation.ruler_commands COMMAND tests_ruler_commands)
    add_executable(tests_tool_shortcuts tests/ToolShortcuts.cpp App/Congregation/Tools/ToolShortcuts.cpp)
    target_include_directories(tests_tool_shortcuts PRIVATE App/Congregation)
    target_link_libraries(tests_tool_shortcuts PRIVATE iiGUI::iiGUI)
    target_compile_features(tests_tool_shortcuts PRIVATE cxx_std_23)
    add_test(NAME Congregation.tool_shortcuts COMMAND tests_tool_shortcuts "${CMAKE_SOURCE_DIR}/App/Congregation/Workspace/Main.lvui")
    add_executable(tests_editorlayout tests/tst_editorlayout.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp)
    target_include_directories(tests_editorlayout PRIVATE App/Congregation)
    target_link_libraries(tests_editorlayout PRIVATE iiGUI::iiGUI CongregationStyle)
    add_test(NAME Congregation.editor_layout COMMAND tests_editorlayout)
    add_executable(tests_canvasframe tests/tst_canvasframe.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_canvasframe PRIVATE App/Congregation)
    target_compile_features(tests_canvasframe PRIVATE cxx_std_23)
    target_link_libraries(tests_canvasframe PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    foreach(_case IN ITEMS paint eyedropper selection cancel fill wand ruler absolute-zoom)
        add_test(NAME Congregation.canvas_frame_${_case} COMMAND tests_canvasframe ${_case})
        set_tests_properties(Congregation.canvas_frame_${_case} PROPERTIES TIMEOUT 600)
    endforeach()
    add_executable(tests_selection_integration tests/SelectionIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_selection_integration PRIVATE App/Congregation)
    target_compile_features(tests_selection_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.selection_integration COMMAND tests_selection_integration)
    add_executable(tests_pen_input_integration tests/PenInputIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_pen_input_integration PRIVATE App/Congregation)
    target_compile_features(tests_pen_input_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_pen_input_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    set(CONGREGATION_IIGUI_TEST_HEADERS "" CACHE PATH "iiGUI test header root matching the linked iiGUI library")
    if(CONGREGATION_IIGUI_TEST_HEADERS AND EXISTS "${CONGREGATION_IIGUI_TEST_HEADERS}/iiGUI/WidgetState.h")
        add_executable(tests_painting_damage_integration tests/PaintingDamageIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_painting_damage_integration PRIVATE App/Congregation "${CONGREGATION_IIGUI_TEST_HEADERS}")
        target_compile_features(tests_painting_damage_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_painting_damage_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
        add_test(NAME Congregation.painting_damage_integration COMMAND tests_painting_damage_integration)
        set_tests_properties(Congregation.painting_damage_integration PROPERTIES TIMEOUT 600)
        add_executable(tests_long_stroke_presentation tests/LongStrokePresentation.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_long_stroke_presentation PRIVATE App/Congregation "${CONGREGATION_IIGUI_TEST_HEADERS}")
        target_compile_features(tests_long_stroke_presentation PRIVATE cxx_std_23)
        target_link_libraries(tests_long_stroke_presentation PRIVATE CongregationArtwork CongregationToolSettings CongregationStyle iiGUI::iiGUI iiFileProvider::Native)
        add_test(NAME Congregation.long_stroke_presentation COMMAND tests_long_stroke_presentation)
        set_tests_properties(Congregation.long_stroke_presentation PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_wand_options_integration tests/WandOptionsIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_wand_options_integration PRIVATE App/Congregation)
    target_compile_features(tests_wand_options_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_wand_options_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_executable(tests_gradient_integration tests/GradientIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_gradient_integration PRIVATE App/Congregation)
    target_compile_features(tests_gradient_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_gradient_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_executable(tests_gradient_settings tests/GradientSettingsTest.cpp)
    target_include_directories(tests_gradient_settings PRIVATE App/Congregation)
    target_compile_features(tests_gradient_settings PRIVATE cxx_std_23)
    target_link_libraries(tests_gradient_settings PRIVATE CongregationToolSettings)
    add_executable(tests_fill_options_integration tests/FillOptionsIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_fill_options_integration PRIVATE App/Congregation)
    target_compile_features(tests_fill_options_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_fill_options_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_executable(tests_canvas_crop_integration tests/CanvasCropIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_canvas_crop_integration PRIVATE App/Congregation)
    target_compile_features(tests_canvas_crop_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_canvas_crop_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.canvas_crop_integration COMMAND tests_canvas_crop_integration)
    set_tests_properties(Congregation.canvas_crop_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_flatten_integration tests/LayerFlattenIntegration.cpp)
    target_include_directories(tests_layer_flatten_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_flatten_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_flatten_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_flatten_integration COMMAND tests_layer_flatten_integration)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_executable(tests_scene_3d_jobs tests/Scene3DJobs.cpp)
        target_include_directories(tests_scene_3d_jobs PRIVATE App/Congregation)
        target_compile_features(tests_scene_3d_jobs PRIVATE cxx_std_23)
        target_link_libraries(tests_scene_3d_jobs PRIVATE CongregationScene3D)
        add_test(NAME Congregation.scene_3d_jobs COMMAND tests_scene_3d_jobs
            "${CMAKE_SOURCE_DIR}/resources/scene-3d-policy.json")
        add_executable(tests_scene_3d_panorama tests/Scene3DPanorama.cpp)
        target_include_directories(tests_scene_3d_panorama PRIVATE App/Congregation)
        target_compile_features(tests_scene_3d_panorama PRIVATE cxx_std_23)
        target_link_libraries(tests_scene_3d_panorama PRIVATE CongregationScene3D)
        add_test(NAME Congregation.scene_3d_panorama COMMAND tests_scene_3d_panorama
            "${CMAKE_SOURCE_DIR}/resources/scene-3d-policy.json" "${CMAKE_SOURCE_DIR}/resources/scene-3d-mesh-presets.json")
        add_executable(tests_sequence_composite tests/SequenceComposite.cpp)
        target_include_directories(tests_sequence_composite PRIVATE App/Congregation)
        target_compile_features(tests_sequence_composite PRIVATE cxx_std_23)
        target_link_libraries(tests_sequence_composite PRIVATE CongregationArtwork)
        add_test(NAME Congregation.sequence_composite COMMAND tests_sequence_composite)
        add_executable(tests_sequence_nested_video tests/SequenceNestedVideo.cpp)
        target_include_directories(tests_sequence_nested_video PRIVATE App/Congregation)
        target_compile_features(tests_sequence_nested_video PRIVATE cxx_std_23)
        if(WIN32)
            target_compile_definitions(tests_sequence_nested_video PRIVATE NOGDI)
        endif()
        target_link_libraries(tests_sequence_nested_video PRIVATE CongregationSequenceRender iiFileProvider::Native)
        add_test(NAME Congregation.sequence_nested_video COMMAND tests_sequence_nested_video
            "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json")
        add_test(NAME Congregation.sequence_nested_video_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceNestedVideoAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_nested_video>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.sequence_nested_video Congregation.sequence_nested_video_agent_python PROPERTIES TIMEOUT 600)
        add_executable(tests_sequence_optical_flow tests/SequenceOpticalFlow.cpp)
        target_include_directories(tests_sequence_optical_flow PRIVATE App/Congregation)
        target_compile_features(tests_sequence_optical_flow PRIVATE cxx_std_23)
        if(WIN32)
            target_compile_definitions(tests_sequence_optical_flow PRIVATE NOGDI)
        endif()
        target_link_libraries(tests_sequence_optical_flow PRIVATE CongregationSequenceRender iiFileProvider::Native)
        add_test(NAME Congregation.sequence_optical_flow COMMAND tests_sequence_optical_flow
            "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json")
        add_test(NAME Congregation.sequence_optical_flow_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceOpticalFlowAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_optical_flow>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.sequence_optical_flow Congregation.sequence_optical_flow_agent_python PROPERTIES TIMEOUT 600)
        add_executable(tests_sequence_effects_render tests/SequenceEffectsRender.cpp)
        target_include_directories(tests_sequence_effects_render PRIVATE App/Congregation)
        target_compile_features(tests_sequence_effects_render PRIVATE cxx_std_23)
        if(WIN32)
            target_compile_definitions(tests_sequence_effects_render PRIVATE NOGDI)
        endif()
        target_link_libraries(tests_sequence_effects_render PRIVATE CongregationSequenceRender iiFileProvider::Native)
        add_test(NAME Congregation.sequence_effects_render COMMAND tests_sequence_effects_render
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json")
        add_test(NAME Congregation.sequence_effects_render_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceEffectsRenderAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_effects_render>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.sequence_effects_render_agent_python PROPERTIES TIMEOUT 600)
        add_executable(tests_sequence_timed_effects tests/SequenceTimedEffects.cpp)
        target_include_directories(tests_sequence_timed_effects PRIVATE App/Congregation)
        target_compile_features(tests_sequence_timed_effects PRIVATE cxx_std_23)
        if(WIN32)
            target_compile_definitions(tests_sequence_timed_effects PRIVATE NOGDI)
        endif()
        target_link_libraries(tests_sequence_timed_effects PRIVATE CongregationSequenceRender iiFileProvider::Native)
        add_test(NAME Congregation.sequence_timed_effects COMMAND tests_sequence_timed_effects
            "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json")
        add_test(NAME Congregation.sequence_timed_effects_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceTimedEffectsAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_timed_effects>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.sequence_timed_effects Congregation.sequence_timed_effects_agent_python PROPERTIES TIMEOUT 600)
        if(CONGREGATION_VIDEO_IMPORT)
            add_executable(tests_sequence_render_boundaries tests/SequenceRenderBoundaries.cpp)
            target_include_directories(tests_sequence_render_boundaries PRIVATE App/Congregation)
            target_compile_features(tests_sequence_render_boundaries PRIVATE cxx_std_23)
            if(WIN32)
                target_compile_definitions(tests_sequence_render_boundaries PRIVATE NOGDI)
            endif()
            target_link_libraries(tests_sequence_render_boundaries PRIVATE CongregationSequenceRender iiFileProvider::Native)
            add_test(NAME Congregation.sequence_render_boundaries COMMAND tests_sequence_render_boundaries
                "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json"
                "${CMAKE_SOURCE_DIR}/resources/fixtures/sequence/timestamp-gap.mka")
            add_executable(tests_sequence_nested_audio tests/SequenceNestedAudio.cpp)
            target_include_directories(tests_sequence_nested_audio PRIVATE App/Congregation)
            target_compile_features(tests_sequence_nested_audio PRIVATE cxx_std_23)
            if(WIN32)
                target_compile_definitions(tests_sequence_nested_audio PRIVATE NOGDI)
            endif()
            target_link_libraries(tests_sequence_nested_audio PRIVATE CongregationSequenceRender iiFileProvider::Native)
            add_test(NAME Congregation.sequence_nested_audio COMMAND tests_sequence_nested_audio
                "${CMAKE_SOURCE_DIR}/resources/sequence-render-policy.json")
            add_test(NAME Congregation.sequence_nested_audio_agent_python COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_SOURCE_DIR}/tests/SequenceNestedAudioAgent.py" "$<TARGET_FILE:tests_mask_agent>"
                "$<TARGET_FILE:tests_sequence_nested_audio>" "${_congregation_test_path}"
                "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
            set_tests_properties(Congregation.sequence_nested_audio Congregation.sequence_nested_audio_agent_python PROPERTIES TIMEOUT 600)
        endif()
        add_executable(tests_sequence_move_navigation tests/SequenceMoveNavigation.cpp)
        target_include_directories(tests_sequence_move_navigation PRIVATE App/Congregation)
        target_compile_features(tests_sequence_move_navigation PRIVATE cxx_std_23)
        target_link_libraries(tests_sequence_move_navigation PRIVATE CongregationArtwork)
        add_test(NAME Congregation.sequence_move_navigation COMMAND tests_sequence_move_navigation "${_congregation_test_path}")
        add_test(NAME Congregation.sequence_move_navigation_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceMoveNavigationAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_move_navigation>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.sequence_move_navigation Congregation.sequence_move_navigation_agent_python PROPERTIES TIMEOUT 600)
        add_executable(tests_sequence_captions tests/SequenceCaptions.cpp App/Congregation/Application/SequenceCaptionPolicy.cpp)
        target_include_directories(tests_sequence_captions PRIVATE App/Congregation)
        target_compile_features(tests_sequence_captions PRIVATE cxx_std_23)
        target_link_libraries(tests_sequence_captions PRIVATE CongregationArtwork CongregationCommandRoutes
            CongregationToolSettings iiGUI::iiGUI LVUI::Native iiJson::iiJson)
        add_test(NAME Congregation.sequence_captions COMMAND tests_sequence_captions "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/resources/sequence-caption-policy.json")
        add_executable(tests_sequence_caption_render tests/SequenceCaptionRender.cpp)
        target_compile_features(tests_sequence_caption_render PRIVATE cxx_std_23)
        target_include_directories(tests_sequence_caption_render PRIVATE App/Congregation)
        target_link_libraries(tests_sequence_caption_render PRIVATE CongregationSequenceRender iiGUI::iiGUI)
        add_test(NAME Congregation.sequence_caption_render COMMAND tests_sequence_caption_render)
        add_test(NAME Congregation.mask_agent_sequence_caption_render_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceCaptionRenderAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_captions>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.sequence_caption_render Congregation.mask_agent_sequence_caption_render_python PROPERTIES TIMEOUT 600)
        add_executable(tests_sequence_multiple_caption_render tests/SequenceMultipleCaptionRender.cpp)
        target_compile_features(tests_sequence_multiple_caption_render PRIVATE cxx_std_23)
        target_include_directories(tests_sequence_multiple_caption_render PRIVATE App/Congregation)
        target_link_libraries(tests_sequence_multiple_caption_render PRIVATE CongregationSequenceRender iiGUI::iiGUI)
        add_test(NAME Congregation.sequence_multiple_caption_render COMMAND tests_sequence_multiple_caption_render)
        add_test(NAME Congregation.mask_agent_sequence_multiple_caption_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceMultipleCaptionAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_multiple_caption_render>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.sequence_multiple_caption_render Congregation.mask_agent_sequence_multiple_caption_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_sequence_captions_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/SequenceCaptionsAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_sequence_captions>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.sequence_captions Congregation.mask_agent_sequence_captions_python PROPERTIES TIMEOUT 600)
        add_executable(tests_preset_migration tests/PresetMigration.cpp)
        target_include_directories(tests_preset_migration PRIVATE App/Congregation)
        target_compile_features(tests_preset_migration PRIVATE cxx_std_23)
        target_link_libraries(tests_preset_migration PRIVATE CongregationPresetMigration CongregationArtwork
            CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.preset_migration COMMAND tests_preset_migration "${_congregation_test_path}")
        add_test(NAME Congregation.mask_agent_preset_migration_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/PresetMigrationAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.preset_migration Congregation.mask_agent_preset_migration_python PROPERTIES TIMEOUT 600)
        add_executable(tests_measurement_menu_capacity tests/MeasurementMenuCapacity.cpp)
        target_include_directories(tests_measurement_menu_capacity PRIVATE App/Congregation)
        target_compile_features(tests_measurement_menu_capacity PRIVATE cxx_std_23)
        target_link_libraries(tests_measurement_menu_capacity PRIVATE iiGUI::iiGUI iiSharedCanvas::Native)
        add_test(NAME Congregation.measurement_menu_capacity COMMAND tests_measurement_menu_capacity)
        add_executable(tests_native_color_merge tests/NativeColorMergeIntegration.cpp)
        target_include_directories(tests_native_color_merge PRIVATE App/Congregation)
        target_compile_features(tests_native_color_merge PRIVATE cxx_std_23)
        target_link_libraries(tests_native_color_merge PRIVATE CongregationArtwork iiColorManager::iiColorManager)
        add_test(NAME Congregation.native_color_merge COMMAND tests_native_color_merge "${_congregation_test_path}")
        set_tests_properties(Congregation.native_color_merge PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_fixed_layer_transform tests/FixedLayerTransformIntegration.cpp)
    target_include_directories(tests_fixed_layer_transform PRIVATE App/Congregation)
    target_compile_features(tests_fixed_layer_transform PRIVATE cxx_std_23)
    target_link_libraries(tests_fixed_layer_transform PRIVATE CongregationArtwork)
    add_test(NAME Congregation.fixed_layer_transform COMMAND tests_fixed_layer_transform "${_congregation_test_path}")
    add_executable(tests_fixed_mask_transform tests/FixedMaskTransform.cpp)
    target_include_directories(tests_fixed_mask_transform PRIVATE App/Congregation)
    target_compile_features(tests_fixed_mask_transform PRIVATE cxx_std_23)
    target_link_libraries(tests_fixed_mask_transform PRIVATE CongregationArtwork)
    add_test(NAME Congregation.fixed_mask_transform COMMAND tests_fixed_mask_transform "${_congregation_test_path}")
    add_executable(tests_linked_layers tests/LinkedLayersIntegration.cpp)
    target_include_directories(tests_linked_layers PRIVATE App/Congregation)
    target_compile_features(tests_linked_layers PRIVATE cxx_std_23)
    target_link_libraries(tests_linked_layers PRIVATE CongregationArtwork)
    add_test(NAME Congregation.linked_layers COMMAND tests_linked_layers "${_congregation_test_path}")
    set_tests_properties(Congregation.linked_layers PROPERTIES TIMEOUT 600)
    set_tests_properties(Congregation.fixed_layer_transform PROPERTIES TIMEOUT 600)
    add_executable(tests_save_copy_formats_api tests/SaveCopyFormatsApiTest.cpp)
    target_include_directories(tests_save_copy_formats_api PRIVATE App/Congregation)
    target_compile_features(tests_save_copy_formats_api PRIVATE cxx_std_23)
    target_link_libraries(tests_save_copy_formats_api PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine iiFileProvider::Native)
    add_test(NAME Congregation.save_copy_formats_api COMMAND tests_save_copy_formats_api)
    add_executable(tests_save_copy_formats_integration tests/SaveCopyFormatsIntegration.cpp)
    target_include_directories(tests_save_copy_formats_integration PRIVATE App/Congregation)
    target_compile_features(tests_save_copy_formats_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_save_copy_formats_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.save_copy_formats_integration COMMAND tests_save_copy_formats_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.save_copy_formats_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_save_copy_integration tests/SaveCopyIntegration.cpp)
    target_include_directories(tests_save_copy_integration PRIVATE App/Congregation)
    target_compile_features(tests_save_copy_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_save_copy_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.save_copy_integration COMMAND tests_save_copy_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.save_copy_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_grouping_api tests/LayerGroupingApiTest.cpp)
    target_include_directories(tests_layer_grouping_api PRIVATE App/Congregation)
    target_compile_features(tests_layer_grouping_api PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_grouping_api PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine iiFileProvider::Native)
    add_test(NAME Congregation.layer_grouping_api COMMAND tests_layer_grouping_api)
    add_executable(tests_layer_grouping_integration tests/LayerGroupingIntegration.cpp)
    target_include_directories(tests_layer_grouping_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_grouping_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_grouping_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_grouping_integration COMMAND tests_layer_grouping_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.layer_grouping_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_group_mask_integration tests/LayerGroupMaskIntegration.cpp)
    target_include_directories(tests_layer_group_mask_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_group_mask_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_group_mask_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_group_mask_integration COMMAND tests_layer_group_mask_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.layer_group_mask_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_group_mask_operations tests/GroupMaskOperations.cpp)
    target_include_directories(tests_group_mask_operations PRIVATE App/Congregation)
    target_compile_features(tests_group_mask_operations PRIVATE cxx_std_23)
    target_link_libraries(tests_group_mask_operations PRIVATE CongregationArtwork)
    add_test(NAME Congregation.group_mask_operations COMMAND tests_group_mask_operations "${_congregation_test_path}")
    set_tests_properties(Congregation.group_mask_operations PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.group_mask_operations_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/GroupMaskOperationsAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.group_mask_operations_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_group_mask_filters tests/GroupMaskFilters.cpp)
    target_include_directories(tests_group_mask_filters PRIVATE App/Congregation)
    target_compile_features(tests_group_mask_filters PRIVATE cxx_std_23)
    target_link_libraries(tests_group_mask_filters PRIVATE CongregationArtwork)
    add_test(NAME Congregation.group_mask_filters COMMAND tests_group_mask_filters "${_congregation_test_path}")
    set_tests_properties(Congregation.group_mask_filters PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.group_mask_filters_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/GroupMaskFiltersAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.group_mask_filters_agent_python PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.layer_group_mask_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/LayerGroupMaskAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.layer_group_mask_agent_python PROPERTIES TIMEOUT 600)
    if(TARGET CongregationTimelineGap)
        add_executable(tests_layer_slice_integration tests/LayerSliceIntegration.cpp)
        target_link_libraries(tests_layer_slice_integration PRIVATE CongregationArtwork)
        add_test(NAME Congregation.layer_slice_integration COMMAND tests_layer_slice_integration "${_congregation_test_path}")
        set_tests_properties(Congregation.layer_slice_integration PROPERTIES TIMEOUT 600)
        add_executable(tests_layer_slice_plan tests/LayerSlicePlan.cpp
            App/Congregation/Canvas/LayerSlicePlan.cpp App/Congregation/Canvas/LayerContentGeometry.cpp)
        target_include_directories(tests_layer_slice_plan PRIVATE App/Congregation)
        target_compile_features(tests_layer_slice_plan PRIVATE cxx_std_23)
        target_link_libraries(tests_layer_slice_plan PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
        add_test(NAME Congregation.layer_slice_plan COMMAND tests_layer_slice_plan)
        foreach(_slice_test IN ITEMS LayerSliceOverlay CanvasSnapSliceTargets LayerSliceCommands LayerSliceGroupMask)
            string(TOLOWER "${_slice_test}" _slice_test_suffix)
            add_executable(tests_${_slice_test_suffix} "tests/${_slice_test}.cpp")
            target_link_libraries(tests_${_slice_test_suffix} PRIVATE CongregationArtwork)
            add_test(NAME Congregation.${_slice_test_suffix} COMMAND tests_${_slice_test_suffix})
        endforeach()
    endif()
    add_executable(tests_layer_grouping_plan tests/LayerGroupingPlanTest.cpp App/Congregation/Canvas/LayerGrouping.cpp)
    target_include_directories(tests_layer_grouping_plan PRIVATE App/Congregation)
    target_compile_features(tests_layer_grouping_plan PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_grouping_plan PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.layer_grouping_plan COMMAND tests_layer_grouping_plan)
    add_executable(tests_layer_group_projection tests/LayerGroupProjectionTest.cpp App/Congregation/Timeline/LayerGroupProjection.cpp)
    target_include_directories(tests_layer_group_projection PRIVATE App/Congregation)
    target_compile_features(tests_layer_group_projection PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_group_projection PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    if(TARGET CongregationObjectMask)
        add_executable(tests_object_mask_plan tests/ObjectMaskPlan.cpp)
        target_link_libraries(tests_object_mask_plan PRIVATE CongregationObjectMask)
        add_test(NAME Congregation.object_mask_plan COMMAND tests_object_mask_plan)
        add_executable(tests_object_mask_capture tests/ObjectMaskCapture.cpp)
        target_link_libraries(tests_object_mask_capture PRIVATE CongregationObjectMask)
        add_test(NAME Congregation.object_mask_capture COMMAND tests_object_mask_capture)
        add_executable(tests_object_mask_artwork tests/ObjectMaskArtwork.cpp)
        target_link_libraries(tests_object_mask_artwork PRIVATE CongregationArtwork CongregationObjectMask)
        add_test(NAME Congregation.object_mask_artwork COMMAND tests_object_mask_artwork "${_congregation_test_path}")
        if(TARGET CongregationTimelineGap)
            add_executable(tests_object_mask_slice_isolation tests/ObjectMaskSliceIsolation.cpp)
            target_link_libraries(tests_object_mask_slice_isolation PRIVATE CongregationArtwork CongregationObjectMask)
            add_test(NAME Congregation.object_mask_slice_isolation COMMAND tests_object_mask_slice_isolation "${_congregation_test_path}")
        endif()
        add_executable(tests_object_mask_ticket tests/ObjectMaskTicket.cpp)
        target_include_directories(tests_object_mask_ticket PRIVATE App/Congregation)
        target_link_libraries(tests_object_mask_ticket PRIVATE iiSharedCanvas::Native)
        add_test(NAME Congregation.object_mask_ticket COMMAND tests_object_mask_ticket)
        add_executable(tests_object_instance_resources tests/ObjectInstanceResources.cpp)
        target_link_libraries(tests_object_instance_resources PRIVATE CongregationSemanticSelection iiFileProvider::Native)
        if(EXISTS "${CMAKE_SOURCE_DIR}/resources/models/instance-segmentation/model.json")
            add_test(NAME Congregation.object_instance_resources COMMAND tests_object_instance_resources
                "${CMAKE_SOURCE_DIR}/resources/models/instance-segmentation" "${_congregation_test_path}")
            if(EXISTS "${CMAKE_SOURCE_DIR}/resources/fixtures/instance-objects/two-cats-384.rgb")
                add_executable(tests_object_mask_job tests/ObjectMaskJob.cpp)
                target_link_libraries(tests_object_mask_job PRIVATE CongregationSemanticSelection)
                add_test(NAME Congregation.object_mask_job COMMAND tests_object_mask_job
                    "${CMAKE_SOURCE_DIR}/resources/models/instance-segmentation"
                    "${CMAKE_SOURCE_DIR}/resources/fixtures/instance-objects/two-cats-384.rgb")
                set_tests_properties(Congregation.object_mask_job PROPERTIES TIMEOUT 900)
                add_executable(tests_object_mask_agent_fixture tests/ObjectMaskAgentFixture.cpp)
                target_compile_features(tests_object_mask_agent_fixture PRIVATE cxx_std_23)
                target_link_libraries(tests_object_mask_agent_fixture PRIVATE iiSharedCanvas::Native iiFileProvider::Native)
                add_test(NAME Congregation.mask_agent_object_mask_python COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_SOURCE_DIR}/tests/MaskAgentObjectMaskPython.py" "$<TARGET_FILE:tests_mask_agent>"
                    "$<TARGET_FILE:tests_object_mask_agent_fixture>" "${_congregation_test_path}"
                    "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py"
                    "${CMAKE_SOURCE_DIR}/resources/models/instance-segmentation"
                    "${CMAKE_SOURCE_DIR}/resources/fixtures/instance-objects/two-cats-384.rgb")
                set_tests_properties(Congregation.mask_agent_object_mask_python PROPERTIES TIMEOUT 900)
            endif()
            if(TARGET Congregation)
                add_test(NAME Congregation.object_instance_resource_links COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_SOURCE_DIR}/tests/ObjectInstanceResourceLinks.py"
                    "${CMAKE_SOURCE_DIR}/resources/models/instance-segmentation"
                    "${_congregation_print_resource_dir}/models/instance-segmentation")
            endif()
        endif()
    endif()
    add_test(NAME Congregation.layer_group_projection COMMAND tests_layer_group_projection)
    add_executable(tests_arbitrary_rotation_api tests/ArbitraryRotationApiTest.cpp)
    target_include_directories(tests_arbitrary_rotation_api PRIVATE App/Congregation)
    target_compile_features(tests_arbitrary_rotation_api PRIVATE cxx_std_23)
    target_link_libraries(tests_arbitrary_rotation_api PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine iiFileProvider::Native)
    add_test(NAME Congregation.arbitrary_rotation_api COMMAND tests_arbitrary_rotation_api)
    add_executable(tests_selection_feather_api tests/SelectionFeatherApiTest.cpp)
    target_include_directories(tests_selection_feather_api PRIVATE App/Congregation)
    target_compile_features(tests_selection_feather_api PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_feather_api PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine iiFileProvider::Native)
    add_test(NAME Congregation.selection_feather_api COMMAND tests_selection_feather_api)
    add_executable(tests_selection_feather_integration tests/SelectionFeatherIntegration.cpp)
    target_include_directories(tests_selection_feather_integration PRIVATE App/Congregation)
    target_compile_features(tests_selection_feather_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_feather_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.selection_feather_integration COMMAND tests_selection_feather_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.selection_feather_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_selection_resize_api tests/SelectionResizeApiTest.cpp)
    target_include_directories(tests_selection_resize_api PRIVATE App/Congregation)
    target_compile_features(tests_selection_resize_api PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_resize_api PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine iiFileProvider::Native)
    add_test(NAME Congregation.selection_resize_api COMMAND tests_selection_resize_api)
    add_executable(tests_selection_resize_integration tests/SelectionResizeIntegration.cpp)
    target_include_directories(tests_selection_resize_integration PRIVATE App/Congregation)
    target_compile_features(tests_selection_resize_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_resize_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.selection_resize_integration COMMAND tests_selection_resize_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.selection_resize_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_selection_refinement_api tests/SelectionRefinementApiTest.cpp)
    target_include_directories(tests_selection_refinement_api PRIVATE App/Congregation)
    target_compile_features(tests_selection_refinement_api PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_refinement_api PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine iiFileProvider::Native)
    add_test(NAME Congregation.selection_refinement_api COMMAND tests_selection_refinement_api)
    add_executable(tests_selection_refinement_integration tests/SelectionRefinementIntegration.cpp)
    target_include_directories(tests_selection_refinement_integration PRIVATE App/Congregation)
    target_compile_features(tests_selection_refinement_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_refinement_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.selection_refinement_integration COMMAND tests_selection_refinement_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.selection_refinement_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_alignment_plan tests/LayerAlignmentPlanTest.cpp App/Congregation/Canvas/LayerAlignment.cpp App/Congregation/Canvas/LayerContentGeometry.cpp)
    target_include_directories(tests_layer_alignment_plan PRIVATE App/Congregation)
    target_compile_features(tests_layer_alignment_plan PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_alignment_plan PRIVATE iiSharedCanvas::Native iiPaintEngine::iiPaintEngine)
    add_test(NAME Congregation.layer_alignment_plan COMMAND tests_layer_alignment_plan)
    add_executable(tests_layer_alignment_integration tests/LayerAlignmentIntegration.cpp)
    target_include_directories(tests_layer_alignment_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_alignment_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_alignment_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_alignment_integration COMMAND tests_layer_alignment_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.layer_alignment_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_merge_integration tests/LayerMergeIntegration.cpp)
    target_include_directories(tests_layer_merge_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_merge_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_merge_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_merge_integration COMMAND tests_layer_merge_integration)
    add_executable(tests_layer_merge_visible_integration tests/LayerMergeVisibleIntegration.cpp)
    target_include_directories(tests_layer_merge_visible_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_merge_visible_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_merge_visible_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_merge_visible_integration COMMAND tests_layer_merge_visible_integration)
    add_executable(tests_layer_merge_visible_order tests/LayerMergeVisibleOrder.cpp)
    target_include_directories(tests_layer_merge_visible_order PRIVATE App/Congregation)
    target_compile_features(tests_layer_merge_visible_order PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_merge_visible_order PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_merge_visible_order COMMAND tests_layer_merge_visible_order "${_congregation_test_path}")
    add_executable(tests_image_auto_adjust_integration tests/ImageAutoAdjustIntegration.cpp)
    target_include_directories(tests_image_auto_adjust_integration PRIVATE App/Congregation)
    target_compile_features(tests_image_auto_adjust_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_image_auto_adjust_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.image_auto_adjust_integration COMMAND tests_image_auto_adjust_integration)
    add_executable(tests_immediate_sharpen_integration tests/ImmediateSharpenIntegration.cpp)
    target_include_directories(tests_immediate_sharpen_integration PRIVATE App/Congregation)
    target_compile_features(tests_immediate_sharpen_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_immediate_sharpen_integration PRIVATE CongregationArtwork iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.immediate_sharpen_integration COMMAND tests_immediate_sharpen_integration)
    add_executable(tests_immediate_raster_filter_integration tests/ImmediateRasterFilterIntegration.cpp)
    target_include_directories(tests_immediate_raster_filter_integration PRIVATE App/Congregation)
    target_compile_features(tests_immediate_raster_filter_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_immediate_raster_filter_integration PRIVATE CongregationArtwork iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.immediate_raster_filter_integration COMMAND tests_immediate_raster_filter_integration "${_congregation_test_path}")
    add_executable(tests_cloud_render_integration tests/CloudRenderIntegration.cpp)
    target_include_directories(tests_cloud_render_integration PRIVATE App/Congregation)
    target_compile_features(tests_cloud_render_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_cloud_render_integration PRIVATE CongregationArtwork iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.cloud_render_integration COMMAND tests_cloud_render_integration "${_congregation_test_path}")
    add_executable(tests_pattern_artwork_integration tests/PatternArtworkIntegration.cpp)
    target_include_directories(tests_pattern_artwork_integration PRIVATE App/Congregation)
    target_compile_features(tests_pattern_artwork_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_pattern_artwork_integration PRIVATE CongregationArtwork
        iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_test(NAME Congregation.pattern_artwork_integration COMMAND tests_pattern_artwork_integration "${_congregation_test_path}")
    add_executable(tests_custom_shape_artwork_integration tests/CustomShapeArtworkIntegration.cpp)
    target_include_directories(tests_custom_shape_artwork_integration PRIVATE App/Congregation)
    target_compile_features(tests_custom_shape_artwork_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_custom_shape_artwork_integration PRIVATE CongregationArtwork
        iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
    add_test(NAME Congregation.custom_shape_artwork_integration COMMAND tests_custom_shape_artwork_integration "${_congregation_test_path}")
    add_executable(tests_shape_rasterization tests/ShapeRasterization.cpp)
    target_include_directories(tests_shape_rasterization PRIVATE App/Congregation)
    target_compile_features(tests_shape_rasterization PRIVATE cxx_std_23)
    target_link_libraries(tests_shape_rasterization PRIVATE CongregationArtwork)
    add_test(NAME Congregation.shape_rasterization COMMAND tests_shape_rasterization)
    add_executable(tests_layer_rasterization_integration tests/LayerRasterizationIntegration.cpp)
    target_include_directories(tests_layer_rasterization_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_rasterization_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_rasterization_integration PRIVATE CongregationArtwork iiFileProvider::Native)
    add_test(NAME Congregation.layer_rasterization_integration COMMAND tests_layer_rasterization_integration "${_congregation_test_path}")
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_executable(tests_text_layer_integration tests/TextLayerIntegration.cpp)
        target_include_directories(tests_text_layer_integration PRIVATE App/Congregation)
        target_compile_features(tests_text_layer_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_text_layer_integration PRIVATE CongregationArtwork CongregationCommandRoutes
            CongregationToolSettings iiGUI::iiGUI LVUI::Native iiFileProvider::Native)
        add_test(NAME Congregation.text_layer_integration COMMAND tests_text_layer_integration "${_congregation_test_path}")
        add_executable(tests_proof_presets tests/ProofPresets.cpp)
        target_compile_features(tests_proof_presets PRIVATE cxx_std_23)
        target_link_libraries(tests_proof_presets PRIVATE CongregationProofResources CongregationCommandRoutes
            CongregationToolSettings iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.proof_presets COMMAND tests_proof_presets "${CMAKE_SOURCE_DIR}/resources")
        add_test(NAME Congregation.text_layer_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/TextLayerAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.text_layer_agent_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.proof_presets_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/ProofPresetsAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.proof_presets_agent_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.layer_rasterization_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/LayerRasterizationAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_layer_rasterization_integration>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py" "${CMAKE_SOURCE_DIR}/resources")
        set_tests_properties(Congregation.layer_rasterization_agent_python PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_shape_rasterization_artwork tests/ShapeRasterizationArtwork.cpp)
    target_include_directories(tests_shape_rasterization_artwork PRIVATE App/Congregation)
    target_compile_features(tests_shape_rasterization_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_shape_rasterization_artwork PRIVATE CongregationArtwork iiFileProvider::Native)
    add_test(NAME Congregation.shape_rasterization_artwork COMMAND tests_shape_rasterization_artwork "${_congregation_test_path}")
    add_executable(tests_shape_rasterization_styles tests/ShapeRasterizationStyles.cpp)
    target_include_directories(tests_shape_rasterization_styles PRIVATE App/Congregation)
    target_compile_features(tests_shape_rasterization_styles PRIVATE cxx_std_23)
    if(WIN32)
        target_compile_definitions(tests_shape_rasterization_styles PRIVATE NOGDI)
    endif()
    target_link_libraries(tests_shape_rasterization_styles PRIVATE CongregationArtwork iiFileProvider::Native)
    add_test(NAME Congregation.shape_rasterization_styles COMMAND tests_shape_rasterization_styles "${_congregation_test_path}")
    add_executable(tests_vector_mask_rasterization_artwork tests/VectorMaskRasterizationArtwork.cpp)
    target_include_directories(tests_vector_mask_rasterization_artwork PRIVATE App/Congregation)
    target_compile_features(tests_vector_mask_rasterization_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_vector_mask_rasterization_artwork PRIVATE CongregationArtwork iiFileProvider::Native)
    add_test(NAME Congregation.vector_mask_rasterization_artwork COMMAND tests_vector_mask_rasterization_artwork "${_congregation_test_path}")
    add_executable(tests_average_filter_integration tests/AverageFilterIntegration.cpp)
    target_include_directories(tests_average_filter_integration PRIVATE App/Congregation)
    target_compile_features(tests_average_filter_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_average_filter_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.average_filter_integration COMMAND tests_average_filter_integration "${_congregation_test_path}")
    add_executable(tests_immediate_filter_tiling tests/ImmediateFilterTiling.cpp)
    target_include_directories(tests_immediate_filter_tiling PRIVATE App/Congregation)
    target_compile_features(tests_immediate_filter_tiling PRIVATE cxx_std_23)
    target_link_libraries(tests_immediate_filter_tiling PRIVATE CongregationArtwork iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.immediate_filter_tiling COMMAND tests_immediate_filter_tiling "${_congregation_test_path}")
    set_tests_properties(Congregation.immediate_filter_tiling PROPERTIES TIMEOUT 900)
    add_executable(tests_remove_matte_integration tests/MatteRemovalIntegration.cpp)
    target_include_directories(tests_remove_matte_integration PRIVATE App/Congregation)
    target_compile_features(tests_remove_matte_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_remove_matte_integration PRIVATE CongregationArtwork iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.remove_matte_integration COMMAND tests_remove_matte_integration "${_congregation_test_path}")
    add_executable(tests_defringe_artwork tests/DefringeArtworkIntegration.cpp)
    target_include_directories(tests_defringe_artwork PRIVATE App/Congregation)
    target_compile_features(tests_defringe_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_defringe_artwork PRIVATE CongregationArtwork iiGraphicAdjust::iiGraphicAdjust)
    add_test(NAME Congregation.defringe_artwork COMMAND tests_defringe_artwork "${_congregation_test_path}")
    add_executable(tests_paste_special_artwork tests/PasteSpecialArtwork.cpp)
    target_include_directories(tests_paste_special_artwork PRIVATE App/Congregation)
    target_compile_features(tests_paste_special_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_paste_special_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.paste_special_artwork COMMAND tests_paste_special_artwork "${_congregation_test_path}")
    add_executable(tests_paste_special_copy tests/PasteSpecialCopy.cpp)
    target_include_directories(tests_paste_special_copy PRIVATE App/Congregation)
    target_compile_features(tests_paste_special_copy PRIVATE cxx_std_23)
    target_link_libraries(tests_paste_special_copy PRIVATE CongregationArtwork)
    add_test(NAME Congregation.paste_special_copy COMMAND tests_paste_special_copy "${_congregation_test_path}")
    add_test(NAME Congregation.paste_special_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/PasteSpecialAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.mask_agent_paste_special_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/MaskAgentPasteSpecialPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.mask_agent_paste_special_python PROPERTIES TIMEOUT 600)
    add_executable(tests_immediate_adjustments_artwork tests/ImmediateAdjustmentsArtwork.cpp)
    target_include_directories(tests_immediate_adjustments_artwork PRIVATE App/Congregation)
    target_compile_features(tests_immediate_adjustments_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_immediate_adjustments_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.immediate_adjustments_artwork COMMAND tests_immediate_adjustments_artwork "${_congregation_test_path}")
    # These tests exercise selection, detached file decoding, the picker
    # description and the agent without opening an operating-system window.
    add_executable(tests_image_sequence_plan tests/ImageSequencePlan.cpp)
    target_include_directories(tests_image_sequence_plan PRIVATE App/Congregation)
    target_compile_features(tests_image_sequence_plan PRIVATE cxx_std_23)
    add_test(NAME Congregation.image_sequence_plan COMMAND tests_image_sequence_plan)
    add_executable(tests_image_sequence_dialog tests/ImageSequenceDialog.cpp)
    target_include_directories(tests_image_sequence_dialog PRIVATE App/Congregation)
    target_compile_features(tests_image_sequence_dialog PRIVATE cxx_std_23)
    target_link_libraries(tests_image_sequence_dialog PRIVATE iiGUI::iiGUI)
    add_test(NAME Congregation.image_sequence_dialog COMMAND tests_image_sequence_dialog)
    add_executable(tests_image_sequence_artwork tests/ImageSequenceArtwork.cpp)
    target_link_libraries(tests_image_sequence_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.image_sequence_artwork COMMAND tests_image_sequence_artwork "${_congregation_test_path}")
    add_test(NAME Congregation.image_sequence_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/ImageSequenceAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.image_sequence_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/ImageSequenceAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_image_sequence_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.image_sequence_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_video_import_menu tests/VideoImportMenu.cpp)
    target_link_libraries(tests_video_import_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.video_import_menu COMMAND tests_video_import_menu)
    add_executable(tests_video_import_guard tests/VideoImportGuard.cpp)
    target_link_libraries(tests_video_import_guard PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_import_guard COMMAND tests_video_import_guard)
    add_test(NAME Congregation.video_import_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/VideoImportAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    if(CONGREGATION_VIDEO_IMPORT)
        add_executable(tests_video_import_artwork tests/VideoImportArtwork.cpp)
        target_include_directories(tests_video_import_artwork PRIVATE App/Congregation)
        target_compile_features(tests_video_import_artwork PRIVATE cxx_std_23)
        target_link_libraries(tests_video_import_artwork PRIVATE CongregationArtwork iiVisualCodec::Video)
        add_test(NAME Congregation.video_import_artwork COMMAND tests_video_import_artwork "${_congregation_test_path}")
        add_test(NAME Congregation.video_import_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/VideoImportAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_video_import_artwork>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.video_import_agent_python PROPERTIES TIMEOUT 600)
    else()
        add_executable(tests_video_import_unavailable tests/VideoImportUnavailable.cpp)
        target_link_libraries(tests_video_import_unavailable PRIVATE CongregationArtwork)
        add_test(NAME Congregation.video_import_unavailable COMMAND tests_video_import_unavailable "${_congregation_test_path}")
    endif()
    add_executable(tests_video_frames_artwork tests/VideoFramesArtwork.cpp)
    target_include_directories(tests_video_frames_artwork PRIVATE App/Congregation)
    target_compile_features(tests_video_frames_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_video_frames_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_frames_artwork COMMAND tests_video_frames_artwork "${_congregation_test_path}")
    add_executable(tests_video_frames_menu tests/VideoFramesMenu.cpp)
    target_link_libraries(tests_video_frames_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.video_frames_menu COMMAND tests_video_frames_menu)
    add_test(NAME Congregation.video_frames_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/VideoFramesAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.video_frames_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/VideoFramesAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_video_frames_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.video_frames_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_video_chunk_frames_artwork tests/VideoChunkFramesArtwork.cpp)
    target_include_directories(tests_video_chunk_frames_artwork PRIVATE App/Congregation)
    target_compile_features(tests_video_chunk_frames_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_video_chunk_frames_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_chunk_frames_artwork COMMAND tests_video_chunk_frames_artwork "${_congregation_test_path}")
    add_executable(tests_video_chunk_frames_menu tests/VideoChunkFramesMenu.cpp)
    target_include_directories(tests_video_chunk_frames_menu PRIVATE App/Congregation)
    target_compile_features(tests_video_chunk_frames_menu PRIVATE cxx_std_23)
    target_link_libraries(tests_video_chunk_frames_menu PRIVATE CongregationArtwork)
    add_test(NAME Congregation.video_chunk_frames_menu COMMAND tests_video_chunk_frames_menu)
    add_test(NAME Congregation.video_chunk_frames_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/VideoFramesAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_video_chunk_frames_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.video_chunk_frames_agent_python PROPERTIES TIMEOUT 600)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_executable(tests_original_video_frames_artwork tests/OriginalVideoFramesArtwork.cpp)
        target_include_directories(tests_original_video_frames_artwork PRIVATE App/Congregation)
        target_compile_features(tests_original_video_frames_artwork PRIVATE cxx_std_23)
        target_link_libraries(tests_original_video_frames_artwork PRIVATE CongregationArtwork)
        add_test(NAME Congregation.original_video_frames_artwork COMMAND tests_original_video_frames_artwork "${_congregation_test_path}")
        add_test(NAME Congregation.original_video_frames_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/OriginalVideoFramesAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_original_video_frames_artwork>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.original_video_frames_agent_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.timeline_gap_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/TimelineGapAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_original_video_frames_artwork>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.timeline_gap_agent_python PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_blank_video_artwork tests/BlankVideoArtwork.cpp)
    target_include_directories(tests_blank_video_artwork PRIVATE App/Congregation)
    target_compile_features(tests_blank_video_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_blank_video_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.blank_video_artwork COMMAND tests_blank_video_artwork "${_congregation_test_path}")
    add_executable(tests_blank_video_menu tests/BlankVideoMenu.cpp)
    target_link_libraries(tests_blank_video_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.blank_video_menu COMMAND tests_blank_video_menu)
    add_test(NAME Congregation.blank_video_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/BlankVideoAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.blank_video_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/BlankVideoAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_blank_video_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.blank_video_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_combine_shapes_artwork tests/CombineShapesArtwork.cpp)
    target_include_directories(tests_combine_shapes_artwork PRIVATE App/Congregation)
    target_compile_features(tests_combine_shapes_artwork PRIVATE cxx_std_23)
    # This headless geometry test does not use GDI. Avoid importing the global
    # Windows LineTo declaration, which collides with iiSharedCanvas::LineTo.
    if(WIN32)
        target_compile_definitions(tests_combine_shapes_artwork PRIVATE NOGDI)
    endif()
    target_link_libraries(tests_combine_shapes_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.combine_shapes_artwork COMMAND tests_combine_shapes_artwork "${_congregation_test_path}")
    add_executable(tests_combine_shapes_scope tests/CombineShapesScope.cpp)
    target_include_directories(tests_combine_shapes_scope PRIVATE App/Congregation)
    target_compile_features(tests_combine_shapes_scope PRIVATE cxx_std_23)
    if(WIN32)
        target_compile_definitions(tests_combine_shapes_scope PRIVATE NOGDI)
    endif()
    target_link_libraries(tests_combine_shapes_scope PRIVATE CongregationArtwork)
    add_test(NAME Congregation.combine_shapes_scope COMMAND tests_combine_shapes_scope "${_congregation_test_path}")
    add_test(NAME Congregation.combine_shapes_scope_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/CombineShapesScopeAgent.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_combine_shapes_scope>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.combine_shapes_scope_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_combine_shapes_menu tests/CombineShapesMenu.cpp)
    target_link_libraries(tests_combine_shapes_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.combine_shapes_menu COMMAND tests_combine_shapes_menu)
    add_test(NAME Congregation.combine_shapes_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/CombineShapesAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.combine_shapes_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/CombineShapesAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_combine_shapes_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.combine_shapes_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_style_artwork tests/LayerStyleArtwork.cpp)
    target_include_directories(tests_layer_style_artwork PRIVATE App/Congregation)
    target_compile_features(tests_layer_style_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_style_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_style_artwork COMMAND tests_layer_style_artwork "${_congregation_test_path}")
    add_executable(tests_layer_style_menu tests/LayerStyleMenu.cpp)
    target_link_libraries(tests_layer_style_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.layer_style_menu COMMAND tests_layer_style_menu)
    add_test(NAME Congregation.layer_style_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/LayerStyleAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.layer_style_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/LayerStyleAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_layer_style_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.layer_style_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_equalize_artwork tests/EqualizeArtwork.cpp)
    target_include_directories(tests_equalize_artwork PRIVATE App/Congregation)
    target_compile_features(tests_equalize_artwork PRIVATE cxx_std_23)
    target_link_libraries(tests_equalize_artwork PRIVATE CongregationArtwork)
    add_test(NAME Congregation.equalize_artwork COMMAND tests_equalize_artwork "${_congregation_test_path}")
    add_executable(tests_equalize_menu tests/EqualizeMenu.cpp)
    target_link_libraries(tests_equalize_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.equalize_menu COMMAND tests_equalize_menu)
    add_test(NAME Congregation.equalize_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/EqualizeAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_test(NAME Congregation.equalize_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/EqualizeAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_equalize_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.equalize_agent_python PROPERTIES TIMEOUT 600)
    add_executable(tests_immediate_adjustments_menu tests/ImmediateAdjustmentsMenu.cpp)
    target_link_libraries(tests_immediate_adjustments_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.immediate_adjustments_menu COMMAND tests_immediate_adjustments_menu)
    add_test(NAME Congregation.immediate_adjustments_agent_contract COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/ImmediateAdjustmentsAgentContract.py" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    add_executable(tests_displayed_document_frame tests/DocumentFrameSelection.cpp)
    target_include_directories(tests_displayed_document_frame PRIVATE App/Congregation)
    target_compile_features(tests_displayed_document_frame PRIVATE cxx_std_23)
    add_test(NAME Congregation.displayed_document_frame COMMAND tests_displayed_document_frame)
    add_executable(tests_menu_initialization tests/MenuInitialization.cpp)
    target_link_libraries(tests_menu_initialization PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
    add_test(NAME Congregation.menu_initialization COMMAND tests_menu_initialization)
    add_test(NAME Congregation.immediate_adjustments_agent_python COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/ImmediateAdjustmentsAgentPython.py" "$<TARGET_FILE:tests_mask_agent>"
        "$<TARGET_FILE:tests_immediate_adjustments_artwork>" "${_congregation_test_path}"
        "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
    set_tests_properties(Congregation.immediate_adjustments_agent_python PROPERTIES TIMEOUT 600)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        add_test(NAME Congregation.mask_agent_defringe_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentDefringePython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_defringe_artwork>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_defringe_python PROPERTIES TIMEOUT 600)
    endif()
    add_executable(tests_image_reveal_all_integration tests/ImageRevealAllIntegration.cpp)
    target_include_directories(tests_image_reveal_all_integration PRIVATE App/Congregation)
    target_compile_features(tests_image_reveal_all_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_image_reveal_all_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.image_reveal_all_integration COMMAND tests_image_reveal_all_integration "${_congregation_test_path}")
    add_executable(tests_vector_mask_integration tests/VectorMaskIntegration.cpp)
    target_include_directories(tests_vector_mask_integration PRIVATE App/Congregation)
    target_compile_features(tests_vector_mask_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_vector_mask_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.vector_mask_integration COMMAND tests_vector_mask_integration "${_congregation_test_path}")
    add_executable(tests_purge_histories_integration tests/PurgeHistoriesIntegration.cpp)
    target_include_directories(tests_purge_histories_integration PRIVATE App/Congregation)
    target_compile_features(tests_purge_histories_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_purge_histories_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.purge_histories_integration COMMAND tests_purge_histories_integration "${_congregation_test_path}")
    add_executable(tests_deselect_layers_integration tests/DeselectLayersIntegration.cpp)
    target_include_directories(tests_deselect_layers_integration PRIVATE App/Congregation)
    target_compile_features(tests_deselect_layers_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_deselect_layers_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.deselect_layers_integration COMMAND tests_deselect_layers_integration "${_congregation_test_path}")
    set_tests_properties(Congregation.deselect_layers_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_layer_isolation_filter tests/LayerIsolationFilter.cpp)
    target_include_directories(tests_layer_isolation_filter PRIVATE App/Congregation)
    target_compile_features(tests_layer_isolation_filter PRIVATE cxx_std_23)
    add_test(NAME Congregation.layer_isolation_filter COMMAND tests_layer_isolation_filter)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$")
        add_executable(tests_layer_name_filter tests/LayerNameFilter.cpp)
        target_include_directories(tests_layer_name_filter PRIVATE App/Congregation)
        target_compile_features(tests_layer_name_filter PRIVATE cxx_std_23)
        target_link_libraries(tests_layer_name_filter PRIVATE CongregationLayerNameSearch)
        add_test(NAME Congregation.layer_name_filter COMMAND tests_layer_name_filter)
    endif()
    add_executable(tests_layer_css_integration tests/LayerCssIntegration.cpp)
    target_include_directories(tests_layer_css_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_css_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_css_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_css_integration COMMAND tests_layer_css_integration)
    add_executable(tests_layer_svg_integration tests/LayerSvgIntegration.cpp)
    target_include_directories(tests_layer_svg_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_svg_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_svg_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_svg_integration COMMAND tests_layer_svg_integration)

    add_executable(tests_layer_quick_export_integration tests/LayerQuickExportIntegration.cpp)
    target_include_directories(tests_layer_quick_export_integration PRIVATE App/Congregation)
    target_compile_features(tests_layer_quick_export_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_quick_export_integration PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_quick_export_integration COMMAND tests_layer_quick_export_integration)

    add_executable(tests_layer_quick_export_files tests/LayerQuickExportFiles.cpp)
    target_include_directories(tests_layer_quick_export_files PRIVATE App/Congregation)
    target_compile_features(tests_layer_quick_export_files PRIVATE cxx_std_23)
    target_link_libraries(tests_layer_quick_export_files PRIVATE CongregationArtwork)
    add_test(NAME Congregation.layer_quick_export_files COMMAND tests_layer_quick_export_files "${_congregation_test_path}")

    add_executable(tests_quick_export_preferences tests/QuickExportPreferences.cpp)
    target_compile_features(tests_quick_export_preferences PRIVATE cxx_std_23)
    target_link_libraries(tests_quick_export_preferences PRIVATE Congregation::Engine)
    add_test(NAME Congregation.quick_export_preferences COMMAND tests_quick_export_preferences "${_congregation_test_path}")

    add_executable(tests_quick_export_guard tests/QuickExportGuard.cpp)
    target_include_directories(tests_quick_export_guard PRIVATE App/Congregation)
    target_compile_features(tests_quick_export_guard PRIVATE cxx_std_23)
    add_test(NAME Congregation.quick_export_guard COMMAND tests_quick_export_guard)

    if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
        find_package(iiDocumentSession 0.1.1 CONFIG REQUIRED)
        add_executable(tests_offline_canvas_workflow tests/OfflineCanvasWorkflow.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_link_libraries(tests_offline_canvas_workflow PRIVATE CongregationArtwork CongregationGeneration iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.offline_canvas_workflow COMMAND tests_offline_canvas_workflow "${_congregation_test_path}")
        add_executable(tests_document_workspace_integration tests/DocumentWorkspaceIntegration.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_document_workspace_integration PRIVATE App/Congregation)
        target_compile_features(tests_document_workspace_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_document_workspace_integration PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.document_workspace_integration COMMAND tests_document_workspace_integration "${_congregation_test_path}")
        add_executable(tests_document_window_integration tests/DocumentWindowIntegration.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/DocumentWindow.cpp
            App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
        target_include_directories(tests_document_window_integration PRIVATE App/Congregation)
        target_compile_features(tests_document_window_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_document_window_integration PRIVATE CongregationArtwork CongregationToolSettings
            CongregationStyle iiGUI::iiGUI iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.document_window_integration COMMAND tests_document_window_integration "${_congregation_test_path}")
        add_executable(tests_recent_document_store tests/RecentDocumentStore.cpp App/Congregation/Application/RecentDocumentStore.cpp)
        target_include_directories(tests_recent_document_store PRIVATE App/Congregation)
        target_compile_features(tests_recent_document_store PRIVATE cxx_std_23)
        target_link_libraries(tests_recent_document_store PRIVATE iiFileProvider::Native iiFileProvider::CoreIO
            iiFileProvider::Compatibility iiJson::iiJson)
        add_test(NAME Congregation.recent_document_store COMMAND tests_recent_document_store "${_congregation_test_path}")
        add_executable(tests_document_menu tests/DocumentMenu.cpp App/Congregation/Application/DocumentMenu.cpp)
        target_include_directories(tests_document_menu PRIVATE App/Congregation)
        target_compile_features(tests_document_menu PRIVATE cxx_std_23)
        target_link_libraries(tests_document_menu PRIVATE CongregationCommandRoutes CongregationToolSettings iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.document_menu COMMAND tests_document_menu)
        add_executable(tests_checked_save_integration tests/CheckedSaveIntegration.cpp)
        target_include_directories(tests_checked_save_integration PRIVATE App/Congregation)
        target_compile_features(tests_checked_save_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_checked_save_integration PRIVATE CongregationArtwork)
        add_test(NAME Congregation.checked_save_integration COMMAND tests_checked_save_integration "${_congregation_test_path}")
        add_executable(tests_workspace_save_integration tests/WorkspaceSaveIntegration.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_workspace_save_integration PRIVATE App/Congregation)
        target_compile_features(tests_workspace_save_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_workspace_save_integration PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.workspace_save_integration COMMAND tests_workspace_save_integration "${_congregation_test_path}")
        add_executable(tests_mask_agent_documents tests/MaskAgentDocumentTest.cpp App/Congregation/Agent/MaskAgent.cpp App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_documents PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_documents PRIVATE cxx_std_23)
        target_link_libraries(tests_mask_agent_documents PRIVATE CongregationArtwork iiJson::iiJson iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        target_compile_definitions(tests_mask_agent_documents PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        add_test(NAME Congregation.mask_agent_documents COMMAND tests_mask_agent_documents "${_congregation_test_path}")
        add_executable(tests_mask_agent_print tests/MaskAgentPrint.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp
            App/Congregation/Print/PrintResources.cpp App/Congregation/Print/PrintDefaults.cpp App/Congregation/Print/PrintSnapshot.cpp)
        target_include_directories(tests_mask_agent_print PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_print PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_print PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1 CONGREGATION_DESKTOP_PRINT=1)
        target_link_libraries(tests_mask_agent_print PRIVATE CongregationArtwork iiJson::iiJson iiPrint::iiPrint
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_print COMMAND tests_mask_agent_print
            "${_congregation_test_path}" "${CMAKE_CURRENT_SOURCE_DIR}/resources")
        add_test(NAME Congregation.mask_agent_print_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/MaskAgentPrintPython.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        add_executable(tests_open_as_integration tests/OpenAsIntegration.cpp)
        target_include_directories(tests_open_as_integration PRIVATE App/Congregation)
        target_compile_features(tests_open_as_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_open_as_integration PRIVATE CongregationArtwork)
        add_test(NAME Congregation.open_as_integration COMMAND tests_open_as_integration "${_congregation_test_path}")
        add_executable(tests_workspace_open_as_integration tests/WorkspaceOpenAsIntegration.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_workspace_open_as_integration PRIVATE App/Congregation)
        target_compile_features(tests_workspace_open_as_integration PRIVATE cxx_std_23)
        target_link_libraries(tests_workspace_open_as_integration PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.workspace_open_as_integration COMMAND tests_workspace_open_as_integration "${_congregation_test_path}")
        add_executable(tests_document_close_guard tests/DocumentCloseGuard.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_document_close_guard PRIVATE App/Congregation)
        target_compile_features(tests_document_close_guard PRIVATE cxx_std_23)
        target_link_libraries(tests_document_close_guard PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.document_close_guard COMMAND tests_document_close_guard "${_congregation_test_path}")
        add_executable(tests_workspace_duplicate tests/WorkspaceDuplicateIntegration.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_workspace_duplicate PRIVATE App/Congregation)
        target_compile_features(tests_workspace_duplicate PRIVATE cxx_std_23)
        target_link_libraries(tests_workspace_duplicate PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.workspace_duplicate COMMAND tests_workspace_duplicate "${_congregation_test_path}")
        add_executable(tests_workspace_scanned_photos tests/WorkspaceScannedPhotos.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_workspace_scanned_photos PRIVATE App/Congregation)
        target_compile_features(tests_workspace_scanned_photos PRIVATE cxx_std_23)
        target_link_libraries(tests_workspace_scanned_photos PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.workspace_scanned_photos COMMAND tests_workspace_scanned_photos "${_congregation_test_path}")
        add_executable(tests_workspace_history_purge tests/WorkspaceHistoryPurge.cpp
            App/Congregation/Application/WorkspaceHistoryPurge.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_workspace_history_purge PRIVATE App/Congregation)
        target_compile_features(tests_workspace_history_purge PRIVATE cxx_std_23)
        target_link_libraries(tests_workspace_history_purge PRIVATE CongregationArtwork iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.workspace_history_purge COMMAND tests_workspace_history_purge "${_congregation_test_path}")
        add_executable(tests_workspace_purge_all tests/WorkspacePurgeAll.cpp App/Congregation/Application/PurgeAll.cpp
            App/Congregation/Application/WorkspaceHistoryPurge.cpp App/Congregation/Application/DocumentWorkspace.cpp)
        target_include_directories(tests_workspace_purge_all PRIVATE App/Congregation)
        target_compile_features(tests_workspace_purge_all PRIVATE cxx_std_23)
        target_link_libraries(tests_workspace_purge_all PRIVATE CongregationArtwork CongregationClipboard iiDocumentSession::iiDocumentSession)
        add_test(NAME Congregation.workspace_purge_all COMMAND tests_workspace_purge_all "${_congregation_test_path}")
        add_executable(tests_pixel_ratio_catalog tests/PixelRatioCatalog.cpp)
        target_include_directories(tests_pixel_ratio_catalog PRIVATE App/Congregation)
        target_compile_features(tests_pixel_ratio_catalog PRIVATE cxx_std_23)
        target_link_libraries(tests_pixel_ratio_catalog PRIVATE CongregationPixelRatio)
        add_test(NAME Congregation.pixel_ratio_catalog COMMAND tests_pixel_ratio_catalog)
        add_executable(tests_brush_preset_size tests/BrushPresetSize.cpp)
        target_link_libraries(tests_brush_preset_size PRIVATE CongregationToolSettings)
        add_test(NAME Congregation.brush_preset_size COMMAND tests_brush_preset_size)
        add_executable(tests_brush_preset_workflow tests/BrushPresetWorkflow.cpp
            App/Congregation/Canvas/SelectionCropBounds.cpp App/Congregation/Canvas/SampledBrush.cpp)
        # These tests consume the iiFileProvider umbrella header. Some host
        # builds enable its CoreIO and Compatibility components globally, so
        # give the tests those components' exported header paths explicitly.
        target_link_libraries(tests_brush_preset_workflow PRIVATE CongregationBrushPresets iiSharedCanvas::Native
            iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.brush_preset_workflow COMMAND tests_brush_preset_workflow "${_congregation_test_path}")
        add_executable(tests_brush_preset_runtime tests/BrushPresetRuntime.cpp)
        target_link_libraries(tests_brush_preset_runtime PRIVATE CongregationBrushPresets iiSharedCanvas::Native)
        add_test(NAME Congregation.brush_preset_runtime COMMAND tests_brush_preset_runtime)
        add_executable(tests_brush_preset_session tests/BrushPresetSession.cpp)
        target_link_libraries(tests_brush_preset_session PRIVATE CongregationBrushPresets
            iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.brush_preset_session COMMAND tests_brush_preset_session "${_congregation_test_path}")
        add_executable(tests_brush_preset_store tests/BrushPresetStore.cpp)
        target_link_libraries(tests_brush_preset_store PRIVATE CongregationBrushPresets
            iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.brush_preset_store COMMAND tests_brush_preset_store "${_congregation_test_path}")
        add_executable(tests_pattern_preset_workflow tests/PatternPresetWorkflow.cpp)
        target_link_libraries(tests_pattern_preset_workflow PRIVATE CongregationPatternPresets CongregationArtwork
            iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.pattern_preset_workflow COMMAND tests_pattern_preset_workflow "${_congregation_test_path}")
        add_executable(tests_pattern_preset_store tests/PatternPresetStore.cpp App/Congregation/Application/PatternPresetStore.cpp)
        target_include_directories(tests_pattern_preset_store PRIVATE App/Congregation)
        target_compile_features(tests_pattern_preset_store PRIVATE cxx_std_23)
        target_link_libraries(tests_pattern_preset_store PRIVATE iiSharedCanvas::Native iiPresetManager::iiPresetManager
            iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.pattern_preset_store COMMAND tests_pattern_preset_store "${_congregation_test_path}")
        add_executable(tests_custom_shape_preset_store tests/CustomShapePresetStore.cpp
            App/Congregation/Application/CustomShapePresetStore.cpp App/Congregation/Canvas/CustomShapeCapture.cpp)
        target_include_directories(tests_custom_shape_preset_store PRIVATE App/Congregation)
        target_compile_features(tests_custom_shape_preset_store PRIVATE cxx_std_23)
        target_link_libraries(tests_custom_shape_preset_store PRIVATE iiSharedCanvas::Native iiPresetManager::iiPresetManager
            iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.custom_shape_preset_store COMMAND tests_custom_shape_preset_store "${_congregation_test_path}")
        add_executable(tests_custom_shape_preset_session tests/CustomShapePresetSession.cpp
            App/Congregation/Application/CustomShapePresetSession.cpp App/Congregation/Application/CustomShapePresetStore.cpp App/Congregation/Canvas/CustomShapeCapture.cpp)
        target_include_directories(tests_custom_shape_preset_session PRIVATE App/Congregation)
        target_compile_features(tests_custom_shape_preset_session PRIVATE cxx_std_23)
        target_link_libraries(tests_custom_shape_preset_session PRIVATE iiSharedCanvas::Native iiPresetManager::iiPresetManager
            iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.custom_shape_preset_session COMMAND tests_custom_shape_preset_session "${_congregation_test_path}")
        add_executable(tests_pattern_preset_session tests/PatternPresetSession.cpp App/Congregation/Application/PatternPresetSession.cpp
            App/Congregation/Application/PatternPresetStore.cpp)
        target_include_directories(tests_pattern_preset_session PRIVATE App/Congregation)
        target_compile_features(tests_pattern_preset_session PRIVATE cxx_std_23)
        target_link_libraries(tests_pattern_preset_session PRIVATE iiSharedCanvas::Native iiPresetManager::iiPresetManager
            iiJson::iiJson iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility)
        add_test(NAME Congregation.pattern_preset_session COMMAND tests_pattern_preset_session "${_congregation_test_path}")
        add_executable(tests_pixel_ratio_store tests/PixelRatioStore.cpp)
        target_include_directories(tests_pixel_ratio_store PRIVATE App/Congregation)
        target_compile_features(tests_pixel_ratio_store PRIVATE cxx_std_23)
        target_link_libraries(tests_pixel_ratio_store PRIVATE CongregationPixelRatio)
        add_test(NAME Congregation.pixel_ratio_store COMMAND tests_pixel_ratio_store "${_congregation_test_path}")
        add_executable(tests_pixel_ratio_session tests/PixelRatioSession.cpp)
        target_include_directories(tests_pixel_ratio_session PRIVATE App/Congregation)
        target_compile_features(tests_pixel_ratio_session PRIVATE cxx_std_23)
        target_link_libraries(tests_pixel_ratio_session PRIVATE CongregationPixelRatio)
        add_test(NAME Congregation.pixel_ratio_session COMMAND tests_pixel_ratio_session "${_congregation_test_path}")
        add_executable(tests_pixel_ratio_menu tests/PixelRatioMenu.cpp App/Congregation/Application/PixelRatioMenu.cpp App/Congregation/Application/DocumentMenu.cpp)
        target_include_directories(tests_pixel_ratio_menu PRIVATE App/Congregation)
        target_compile_features(tests_pixel_ratio_menu PRIVATE cxx_std_23)
        target_link_libraries(tests_pixel_ratio_menu PRIVATE CongregationCommandRoutes CongregationToolSettings CongregationPixelRatio iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.pixel_ratio_menu COMMAND tests_pixel_ratio_menu)
        add_executable(tests_mask_agent_pixel_ratio tests/MaskAgentPixelRatio.cpp App/Congregation/Agent/MaskAgent.cpp App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_pixel_ratio PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_pixel_ratio PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_pixel_ratio PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_pixel_ratio PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_pixel_ratio COMMAND tests_mask_agent_pixel_ratio "${_congregation_test_path}")
        add_executable(tests_mask_agent_brush_preset tests/MaskAgentBrushPreset.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_brush_preset PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_brush_preset PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_brush_preset PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_brush_preset PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_brush_preset COMMAND tests_mask_agent_brush_preset "${_congregation_test_path}")
        add_executable(tests_mask_agent_pattern tests/MaskAgentPattern.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_pattern PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_pattern PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_pattern PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_pattern PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_pattern COMMAND tests_mask_agent_pattern "${_congregation_test_path}")
        add_executable(tests_mask_agent_custom_shape tests/MaskAgentCustomShape.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_custom_shape PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_custom_shape PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_custom_shape PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_custom_shape PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_custom_shape COMMAND tests_mask_agent_custom_shape "${_congregation_test_path}")
        add_test(NAME Congregation.mask_agent_custom_shape_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentCustomShapePython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_mask_agent_custom_shape>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_custom_shape_python PROPERTIES TIMEOUT 600)
        add_executable(tests_mask_agent_rasterize_video tests/MaskAgentRasterizeVideo.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_rasterize_video PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_rasterize_video PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_rasterize_video PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_rasterize_video PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_rasterize_video COMMAND tests_mask_agent_rasterize_video "${_congregation_test_path}")
        add_test(NAME Congregation.mask_agent_rasterize_video_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentRasterizeVideoPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_mask_agent_rasterize_video>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_rasterize_video_python PROPERTIES TIMEOUT 600)
        add_executable(tests_mask_agent_rasterize_vector_mask tests/MaskAgentRasterizeVectorMask.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_rasterize_vector_mask PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_rasterize_vector_mask PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_rasterize_vector_mask PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_rasterize_vector_mask PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_rasterize_vector_mask COMMAND tests_mask_agent_rasterize_vector_mask "${_congregation_test_path}")
        add_test(NAME Congregation.mask_agent_rasterize_vector_mask_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentRasterizeVectorMaskPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_mask_agent_rasterize_vector_mask>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_rasterize_vector_mask_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_video_cache_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentVideoCachePython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_video_cache_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_purge_clipboard_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentPurgeClipboardPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_purge_clipboard_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_purge_all_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentPurgeAllPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_purge_all_python PROPERTIES TIMEOUT 600)
        add_executable(tests_mask_agent_remove_matte tests/MaskAgentRemoveMatte.cpp App/Congregation/Agent/MaskAgent.cpp
            App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_remove_matte PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_remove_matte PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_remove_matte PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_remove_matte PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_remove_matte COMMAND tests_mask_agent_remove_matte "${_congregation_test_path}")
        add_test(NAME Congregation.mask_agent_remove_matte_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentRemoveMattePython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_mask_agent_remove_matte>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_remove_matte_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_rasterize_shape_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentRasterizePython.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_mask_agent_custom_shape>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.mask_agent_rasterize_shape_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.shape_rasterization_styles_agent_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/ShapeRasterizationStylesAgent.py" "$<TARGET_FILE:tests_mask_agent>"
            "$<TARGET_FILE:tests_shape_rasterization_styles>" "${_congregation_test_path}"
            "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        set_tests_properties(Congregation.shape_rasterization_styles_agent_python PROPERTIES TIMEOUT 600)
        add_test(NAME Congregation.mask_agent_pattern_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentPatternPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        add_test(NAME Congregation.mask_agent_brush_preset_python COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/MaskAgentBrushPresetPython.py" "$<TARGET_FILE:tests_mask_agent>"
            "${_congregation_test_path}" "${CMAKE_SOURCE_DIR}/App/Congregation/Agent/congregation_mask.py")
        add_executable(tests_mask_agent_snap tests/MaskAgentSnap.cpp App/Congregation/Agent/MaskAgent.cpp App/Congregation/Application/DocumentWorkspace.cpp App/Congregation/Application/WorkspaceHistoryPurge.cpp)
        target_include_directories(tests_mask_agent_snap PRIVATE App/Congregation)
        target_compile_features(tests_mask_agent_snap PRIVATE cxx_std_23)
        target_compile_definitions(tests_mask_agent_snap PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1)
        target_link_libraries(tests_mask_agent_snap PRIVATE CongregationArtwork iiJson::iiJson
            iiDocumentSession::iiDocumentSession CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets)
        add_test(NAME Congregation.mask_agent_snap COMMAND tests_mask_agent_snap "${_congregation_test_path}")
        # Every desktop MaskAgent.cpp compilation exposes proof_preview, so
        # each independent harness needs the same explicitly linked loader.
        foreach(_mask_agent_target IN ITEMS tests_mask_agent_documents tests_mask_agent_print
                tests_mask_agent_pixel_ratio tests_mask_agent_brush_preset tests_mask_agent_pattern
                tests_mask_agent_custom_shape tests_mask_agent_rasterize_video
                tests_mask_agent_rasterize_vector_mask tests_mask_agent_remove_matte tests_mask_agent_snap)
            target_link_libraries(${_mask_agent_target} PRIVATE CongregationProofResources CongregationSequenceRender)
        endforeach()
    endif()
    add_executable(tests_magnetic_lasso_integration tests/MagneticLassoIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_magnetic_lasso_integration PRIVATE App/Congregation)
    target_compile_features(tests_magnetic_lasso_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_magnetic_lasso_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.magnetic_lasso_integration COMMAND tests_magnetic_lasso_integration)
    set_tests_properties(Congregation.magnetic_lasso_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_selection_options_integration tests/SelectionOptionsIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_selection_options_integration PRIVATE App/Congregation)
    target_compile_features(tests_selection_options_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_selection_options_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.selection_options_integration COMMAND tests_selection_options_integration)
    set_tests_properties(Congregation.selection_options_integration PROPERTIES TIMEOUT 600)
    add_executable(tests_quick_mask_integration tests/QuickMaskIntegration.cpp App/Congregation/Canvas/CanvasView.cpp App/Congregation/Canvas/CanvasMirror.cpp App/Congregation/Shared/EditorLayout.cpp)
    target_include_directories(tests_quick_mask_integration PRIVATE App/Congregation)
    target_compile_features(tests_quick_mask_integration PRIVATE cxx_std_23)
    target_link_libraries(tests_quick_mask_integration PRIVATE CongregationArtwork CongregationStyle iiGUI::iiGUI)
    add_test(NAME Congregation.quick_mask_integration COMMAND tests_quick_mask_integration)
    set_tests_properties(Congregation.quick_mask_integration PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.fill_options_integration COMMAND tests_fill_options_integration)
    set_tests_properties(Congregation.fill_options_integration PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.gradient_settings COMMAND tests_gradient_settings)
    add_test(NAME Congregation.gradient_integration COMMAND tests_gradient_integration)
    set_tests_properties(Congregation.gradient_integration PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.wand_options_integration COMMAND tests_wand_options_integration)
    # Headless widget-tree contract test. Production code only depends on iiGUI's public API.
    set(CONGREGATION_IIGUI_TEST_HEADERS "" CACHE PATH "iiGUI test header root matching the linked iiGUI library")
    if(CONGREGATION_IIGUI_TEST_HEADERS AND EXISTS "${CONGREGATION_IIGUI_TEST_HEADERS}/iiGUI/WidgetState.h")
        add_executable(tests_tool_panel_headless tests/ToolPanelHeadless.cpp App/Congregation/Tools/ToolPanel.cpp App/Congregation/Tools/ToolPanelBackend.cpp App/Congregation/Tools/ToolPanelDesignRow.cpp App/Congregation/Shared/OwnedWidgetStyle.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Workspace/EditorBackend.cpp)
        add_dependencies(tests_tool_panel_headless CongregationToolPanelGenerated)
        target_include_directories(tests_tool_panel_headless PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}" "${CONGREGATION_IIGUI_TEST_HEADERS}")
        target_compile_features(tests_tool_panel_headless PRIVATE cxx_std_23)
        target_link_libraries(tests_tool_panel_headless PRIVATE CongregationToolSettings CongregationPresentation CongregationStyle CongregationEditorColor iiGUI::iiGUI LVUI::Native)
        add_test(NAME Congregation.tool_panel_headless COMMAND tests_tool_panel_headless)
        set_tests_properties(Congregation.tool_panel_headless PROPERTIES TIMEOUT 600)
    endif()
    set_tests_properties(Congregation.wand_options_integration PROPERTIES TIMEOUT 600)
    add_test(NAME Congregation.pen_input_integration COMMAND tests_pen_input_integration)
    set_tests_properties(Congregation.pen_input_integration PROPERTIES TIMEOUT 600)
    set_tests_properties(Congregation.selection_integration PROPERTIES TIMEOUT 600)
    if(APPLE)
        add_test(NAME Congregation.native_installer_contract COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_SOURCE_DIR}/tests/test_native_installer.py" "${_congregation_test_path}")
    endif()
    if(CONGREGATION_BUILD_GUI)
        # Compile the integration without replacing the canonical application bundle.
        add_library(tests_application_source OBJECT App/Congregation/Application/Application.cpp)
        add_dependencies(tests_application_source CongregationGeneratedViews)
        target_include_directories(tests_application_source PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}")
        target_include_directories(tests_application_source BEFORE PRIVATE ${_lvui_native_include})
        target_include_directories(tests_application_source BEFORE PRIVATE "${_congregation_update_include}" "${_congregation_account_include}")
        target_compile_features(tests_application_source PRIVATE cxx_std_23)
        target_compile_definitions(tests_application_source PRIVATE CONGREGATION_VERSION="${PROJECT_VERSION}")
        target_link_libraries(tests_application_source PRIVATE CongregationCommandRoutes CongregationArtwork CongregationToolSettings CongregationCanvasSetup CongregationStyle CongregationPresentation CongregationEditorColor CongregationLayerPreview LVUI::Native iiGUI::iiGUI iiVisualCodec::Image)
        if(CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows|Linux)$" AND NOT ANDROID)
            target_compile_definitions(tests_application_source PRIVATE CONGREGATION_DESKTOP_DOCUMENTS=1 CONGREGATION_DESKTOP_PRINT=1 CONGREGATION_DESKTOP_SEMANTIC=1)
            target_link_libraries(tests_application_source PRIVATE iiDocumentSession::iiDocumentSession
                CongregationPixelRatio CongregationBrushPresets CongregationPatternPresets CongregationPrint CongregationSemanticSelection CongregationGeneration CongregationProofResources CongregationSequenceRender)
        endif()
        add_executable(tests_nativewindow tests/tst_nativewindow.cpp ${_workspace_sources} App/Congregation/Workspace/EditorBackend.cpp App/Congregation/Shared/EditorLayout.cpp)
        add_executable(tests_canvaswindow tests/tst_canvaswindow.cpp App/Congregation/Canvas/CanvasSetupWindow.cpp App/Congregation/Shared/EditorLayout.cpp App/Congregation/Shared/EditorPalette.cpp App/Congregation/Shared/OwnedWidgetStyle.cpp)
        add_dependencies(tests_nativewindow CongregationGeneratedViews)
        add_dependencies(tests_canvaswindow CongregationGeneratedViews)
        target_include_directories(tests_canvaswindow PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}")
        target_include_directories(tests_canvaswindow BEFORE PRIVATE ${_lvui_native_include})
        target_link_libraries(tests_canvaswindow PRIVATE CongregationCanvasSetup CongregationStyle LVUI::Native iiGUI::iiGUI CongregationArtwork iiVisualCodec::Image)
        foreach(_renderer IN ITEMS native vulkan)
            add_test(NAME Congregation.canvas_window_${_renderer} COMMAND tests_canvaswindow "${CMAKE_BINARY_DIR}/new-canvas" ${_renderer})
            set_tests_properties(Congregation.canvas_window_${_renderer} PROPERTIES RUN_SERIAL TRUE TIMEOUT 180)
        endforeach()
        target_include_directories(tests_nativewindow PRIVATE App/Congregation "${CMAKE_CURRENT_BINARY_DIR}")
        target_include_directories(tests_nativewindow BEFORE PRIVATE ${_lvui_native_include})
        target_link_libraries(tests_nativewindow PRIVATE CongregationArtwork CongregationToolSettings CongregationCanvasSetup CongregationStyle CongregationPresentation CongregationEditorColor CongregationLayerPreview LVUI::Native iiGUI::iiGUI)
        add_test(NAME Congregation.native_window_contract COMMAND tests_nativewindow "${CMAKE_SOURCE_DIR}/resources/figma")
        add_test(NAME Congregation.native_window_colors_vulkan COMMAND tests_nativewindow "${CMAKE_SOURCE_DIR}/resources/figma" vulkan)
        set_tests_properties(Congregation.native_window_contract Congregation.native_window_colors_vulkan PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
        foreach(renderer native vulkan)
            set(_renderer_argument "${renderer}")
            if(renderer STREQUAL "native" AND NOT APPLE AND NOT WIN32)
                set(_renderer_argument auto)
            endif()
            add_test(NAME Congregation.standalone_${renderer} COMMAND Congregation --self-test "${_congregation_test_path}" --renderer ${_renderer_argument})
            add_test(NAME Congregation.figma_ui_${renderer} COMMAND Congregation --self-test "${_congregation_test_path}" --renderer ${_renderer_argument} --ui-reference "${CMAKE_SOURCE_DIR}/resources/figma/mountain-study.png")
            set_tests_properties(Congregation.figma_ui_${renderer} PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
            set_tests_properties(Congregation.standalone_${renderer} PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
        endforeach()
        if(APPLE)
            add_test(NAME Congregation.bundle_version COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_SOURCE_DIR}/tests/verify_bundle_version.py"
                "$<TARGET_BUNDLE_DIR:Congregation>" "${PROJECT_VERSION}" "${CONGREGATION_BUNDLE_VERSION}"
                "${_congregation_release_contract}")
            add_test(NAME Congregation.bundle_relocation COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_SOURCE_DIR}/tests/verify_standalone_bundle.py"
                --bundle "$<TARGET_BUNDLE_DIR:Congregation>" --build "${CMAKE_BINARY_DIR}")
            set_tests_properties(Congregation.bundle_relocation PROPERTIES TIMEOUT 750 RUN_SERIAL TRUE)
        endif()
    endif()
    get_property(_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${_tests} PROPERTIES ENVIRONMENT "TMPDIR=${_congregation_test_path};TMP=${_congregation_test_path};TEMP=${_congregation_test_path}")
    set_tests_properties(${_tests} PROPERTIES ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=unset:;DYLD_FALLBACK_LIBRARY_PATH=unset:;DYLD_FRAMEWORK_PATH=unset:;DYLD_FALLBACK_FRAMEWORK_PATH=unset:;DYLD_INSERT_LIBRARIES=unset:;LD_LIBRARY_PATH=unset:")
    if(WIN32 AND TEST Congregation.windows_canvas_runtime)
        # The linked package must precede unrelated same-named DLLs inherited
        # through PATH. The separate runtime test verifies the loaded file.
        set_property(TEST Congregation.services Congregation.windows_canvas_runtime APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:iiSharedCanvas::Native>")
    endif()
    if(APPLE AND TARGET ICU::uc)
        # Some explicitly staged ICU builds publish a bare install name. Keep
        # inherited loader paths cleared and grant only the selected ICU dir to
        # test executables. Transitive canvas dependencies can load ICU even
        # when the test does not mention text or agents. Bundle and standalone
        # checks must still prove that the packaged application is self-contained.
        get_target_property(_test_icu ICU::uc IMPORTED_LOCATION_RELEASE)
        if(NOT _test_icu)
            get_target_property(_test_icu ICU::uc IMPORTED_LOCATION)
        endif()
        if(_test_icu AND _test_icu MATCHES "\\.dylib$")
            get_filename_component(_test_icu_dir "${_test_icu}" DIRECTORY)
            foreach(_test IN LISTS _tests)
                if(NOT _test MATCHES "^Congregation\\.(standalone_.*|figma_ui_.*|bundle_relocation)$")
                    set_property(TEST "${_test}" APPEND PROPERTY ENVIRONMENT_MODIFICATION
                        "DYLD_LIBRARY_PATH=path_list_prepend:${_test_icu_dir}")
                endif()
            endforeach()
        endif()
    endif()
    if(APPLE AND TARGET iiGUI::iiGUI)
        # The headless consumer needs the explicitly selected test-enabled
        # iiGUI before any production copy in its transitive rpaths.
        get_target_property(_sequence_test_gui iiGUI::iiGUI IMPORTED_LOCATION_RELEASE)
        if(NOT _sequence_test_gui)
            get_target_property(_sequence_test_gui iiGUI::iiGUI IMPORTED_LOCATION)
        endif()
        if(_sequence_test_gui AND _sequence_test_gui MATCHES "\\.dylib$")
            get_filename_component(_sequence_test_gui_dir "${_sequence_test_gui}" DIRECTORY)
            foreach(_headless_gui_test IN ITEMS Congregation.sequence_move_view Congregation.document_notes_view Congregation.view_extras)
                if(TEST "${_headless_gui_test}")
                    set_property(TEST "${_headless_gui_test}" APPEND PROPERTY ENVIRONMENT_MODIFICATION
                        "DYLD_LIBRARY_PATH=path_list_prepend:${_sequence_test_gui_dir}")
                endif()
            endforeach()
        endif()
    endif()
endif()

# Each desktop agent host owns its shape catalog independently. Keep this
# dependency explicit for the app and every test that compiles MaskAgent.cpp.
if(TARGET CongregationCustomShapePresets)
    foreach(_shape_agent_target IN ITEMS Congregation CongregationAgent tests_mask_agent tests_mask_agent_documents
            tests_mask_agent_print tests_mask_agent_pixel_ratio tests_mask_agent_brush_preset
            tests_mask_agent_pattern tests_mask_agent_snap tests_mask_agent_custom_shape tests_mask_agent_rasterize_video
            tests_mask_agent_rasterize_vector_mask tests_mask_agent_remove_matte)
        if(TARGET ${_shape_agent_target})
            target_link_libraries(${_shape_agent_target} PRIVATE CongregationCustomShapePresets CongregationPresetMigration)
        endif()
    endforeach()
endif()
