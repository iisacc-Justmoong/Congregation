# Domain library is composed by the product root; it is not a standalone app.
add_library(CongregationEngine STATIC
        ${CMAKE_CURRENT_LIST_DIR}/Application/ApplicationEngine.cpp ${CMAKE_CURRENT_LIST_DIR}/Application/ApplicationEngine.h
        ${CMAKE_CURRENT_LIST_DIR}/Document/CanvasDocument.cpp ${CMAKE_CURRENT_LIST_DIR}/Document/CanvasDocument.h
        ${CMAKE_CURRENT_LIST_DIR}/Color/Color.h ${CMAKE_CURRENT_LIST_DIR}/Color/Palette.cpp ${CMAKE_CURRENT_LIST_DIR}/Color/Palette.h ${CMAKE_CURRENT_LIST_DIR}/Account/AsyncLicenseService.cpp ${CMAKE_CURRENT_LIST_DIR}/Account/AsyncLicenseService.h ${CMAKE_CURRENT_LIST_DIR}/Agent/WorkspaceAgentClient.cpp ${CMAKE_CURRENT_LIST_DIR}/Agent/WorkspaceAgentClient.h ${CMAKE_CURRENT_LIST_DIR}/Agent/SocietyAgentCommand.cpp
        ${CMAKE_CURRENT_LIST_DIR}/Shared/Data.h
        ${CMAKE_CURRENT_LIST_DIR}/Document/RecentCanvas.cpp ${CMAKE_CURRENT_LIST_DIR}/Document/RecentCanvas.h
        ${CMAKE_CURRENT_LIST_DIR}/Preferences/Preferences.cpp ${CMAKE_CURRENT_LIST_DIR}/Preferences/Preferences.h
        ${CMAKE_CURRENT_LIST_DIR}/Collaboration/NearbyDiscovery.cpp ${CMAKE_CURRENT_LIST_DIR}/Collaboration/NearbyDiscovery.h
        ${CMAKE_CURRENT_LIST_DIR}/Collaboration/CanvasSession.cpp ${CMAKE_CURRENT_LIST_DIR}/Collaboration/CanvasSession.h
        ${CMAKE_CURRENT_LIST_DIR}/Collaboration/CanvasCollaboration.cpp ${CMAKE_CURRENT_LIST_DIR}/Collaboration/CanvasCollaboration.h
        ${CMAKE_CURRENT_LIST_DIR}/Collaboration/CborWire.cpp ${CMAKE_CURRENT_LIST_DIR}/Collaboration/LocalChangeQueue.h
        ${CMAKE_CURRENT_LIST_DIR}/Document/EditCommand.cpp ${CMAKE_CURRENT_LIST_DIR}/Document/EditCommand.h
        ${CMAKE_CURRENT_LIST_DIR}/Account/LicenseService.cpp ${CMAKE_CURRENT_LIST_DIR}/Account/LicenseService.h
        ${CMAKE_CURRENT_LIST_DIR}/Account/WebLicenseService.cpp ${CMAKE_CURRENT_LIST_DIR}/Account/WebLicenseService.h
        ${CMAKE_CURRENT_LIST_DIR}/Update/SocietyUpdateFeed.cpp ${CMAKE_CURRENT_LIST_DIR}/Update/SocietyUpdateFeed.h
        ${CMAKE_CURRENT_LIST_DIR}/Document/DocumentMetadata.cpp ${CMAKE_CURRENT_LIST_DIR}/Document/DocumentMetadata.h)
add_library(Congregation::Engine ALIAS CongregationEngine)
target_compile_features(CongregationEngine PUBLIC cxx_std_23)
target_include_directories(CongregationEngine PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
get_filename_component(_congregation_update_prefix "${iiUpdateManagerNative_DIR}/../../.." ABSOLUTE)
get_filename_component(_congregation_account_prefix "${iiAccountManagerNative_DIR}/../../.." ABSOLUTE)
target_include_directories(CongregationEngine BEFORE PUBLIC
        "${_congregation_update_prefix}/include" "${_congregation_account_prefix}/include")
target_link_libraries(CongregationEngine PUBLIC iiSDKCore::Runtime iiJson::iiJson iiNetwork::iiNetwork iiAccountManager::Native iiUpdateManager::Native iiFileProvider::Native iiFileProvider::CoreIO iiFileProvider::Compatibility LibXml2::LibXml2 iiSharedCanvas::Native)
if(APPLE)
    target_link_libraries(CongregationEngine PRIVATE "-framework CoreFoundation")
endif()
set_target_properties(CongregationEngine PROPERTIES
        AUTOMOC OFF AUTORCC OFF AUTOUIC OFF POSITION_INDEPENDENT_CODE ON)
