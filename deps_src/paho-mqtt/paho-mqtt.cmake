# Eclipse Paho MQTT, C and C++ (EPL-2.0 or EDL-1.0), as Snapmaker Orca ships it. Included by deps_src/CMakeLists.txt.
set(PAHO_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(PAHO_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(PAHO_WITH_SSL ON CACHE BOOL "" FORCE)
set(PAHO_WITH_MQTT_C ON CACHE BOOL "" FORCE)
add_subdirectory(paho-mqtt EXCLUDE_FROM_ALL)
