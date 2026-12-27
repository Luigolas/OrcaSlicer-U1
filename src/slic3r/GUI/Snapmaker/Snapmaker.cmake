# Snapmaker's pages for the U1. Included by src/slic3r/CMakeLists.txt, so that file differs from OrcaSlicer's by one line.

set(_snapmaker_dir ${CMAKE_CURRENT_LIST_DIR})

target_sources(libslic3r_gui PRIVATE
    ${_snapmaker_dir}/DownloadManager.cpp
    ${_snapmaker_dir}/DownloadManager.hpp
    ${_snapmaker_dir}/FileDecrypt.cpp
    ${_snapmaker_dir}/FileDecrypt.hpp
    ${_snapmaker_dir}/MqttClient.cpp
    ${_snapmaker_dir}/MqttClient.hpp
    ${_snapmaker_dir}/PageServer.cpp
    ${_snapmaker_dir}/PageServer.hpp
    ${_snapmaker_dir}/SSWCP.cpp
    ${_snapmaker_dir}/SSWCP.hpp
    ${_snapmaker_dir}/SSWCPProtocol.cpp
    ${_snapmaker_dir}/SSWCPProtocol.hpp
    ${_snapmaker_dir}/SnapmakerApp.cpp
    ${_snapmaker_dir}/SnapmakerApp.hpp
    ${_snapmaker_dir}/SnapmakerDevicePanel.cpp
    ${_snapmaker_dir}/SnapmakerDevicePanel.hpp
    ${_snapmaker_dir}/SnapmakerHost.hpp
    ${_snapmaker_dir}/SnapmakerMoonraker.cpp
    ${_snapmaker_dir}/SnapmakerMoonraker.hpp
    ${_snapmaker_dir}/TimeSyncManager.cpp
    ${_snapmaker_dir}/TimeSyncManager.hpp
    ${_snapmaker_dir}/TimelapseDownloadPopup.cpp
    ${_snapmaker_dir}/TimelapseDownloadPopup.hpp
    ${_snapmaker_dir}/TimeoutMap.hpp
    ${_snapmaker_dir}/WebDeviceDialog.cpp
    ${_snapmaker_dir}/WebDeviceDialog.hpp
    ${_snapmaker_dir}/WebPreprintDialog.cpp
    ${_snapmaker_dir}/WebPreprintDialog.hpp
    ${_snapmaker_dir}/WebSMUserLoginDialog.cpp
    ${_snapmaker_dir}/WebSMUserLoginDialog.hpp
)

# Ported from Snapmaker Orca, kept close to its original so later versions of it can be compared.
# OrcaSlicer builds with warnings as errors where the compiler is Clang or GCC, clang-cl on Windows included.
if (NOT MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set_source_files_properties(
        ${_snapmaker_dir}/DownloadManager.cpp
        ${_snapmaker_dir}/FileDecrypt.cpp
        ${_snapmaker_dir}/MqttClient.cpp
        ${_snapmaker_dir}/SSWCP.cpp
        ${_snapmaker_dir}/SSWCPProtocol.cpp
        ${_snapmaker_dir}/SnapmakerApp.cpp
        ${_snapmaker_dir}/SnapmakerDevicePanel.cpp
        ${_snapmaker_dir}/SnapmakerMoonraker.cpp
        ${_snapmaker_dir}/TimeSyncManager.cpp
        ${_snapmaker_dir}/TimelapseDownloadPopup.cpp
        ${_snapmaker_dir}/WebDeviceDialog.cpp
        ${_snapmaker_dir}/WebPreprintDialog.cpp
        ${_snapmaker_dir}/WebSMUserLoginDialog.cpp
        PROPERTIES COMPILE_OPTIONS "-Wno-error")
endif ()

# MQTT client of the printer connection
target_link_libraries(libslic3r_gui paho-mqttpp3-static)
