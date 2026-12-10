cmake_minimum_required(VERSION 3.16)
project(AegisGuard VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# ---- SQLite3: public-domain header vendored, link against system runtime lib ----
find_path(SQLITE3_INCLUDE_DIR sqlite3.h
  HINTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite/include)
if(NOT SQLITE3_INCLUDE_DIR)
  message(FATAL_ERROR "sqlite3.h not found (expected under third_party/sqlite/include)")
endif()
find_file(SQLITE3_LIBRARY NAMES libsqlite3.so.0 libsqlite3.so
  PATHS /lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE} /lib /usr/lib)
if(NOT SQLITE3_LIBRARY)
  message(FATAL_ERROR "libsqlite3 runtime library not found")
endif()

# ---- X11 (GUI on Linux) ----
find_package(X11 REQUIRED)

# ---- Text rendering for the GUI: FreeType + HarfBuzz (headers vendored,
#      link against the system runtime libraries) ----
find_path(FREETYPE_INCLUDE_DIR ft2build.h
  HINTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/include)
find_path(HARFBUZZ_INCLUDE_DIR hb.h
  HINTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/harfbuzz/include)
find_file(FREETYPE_LIBRARY NAMES libfreetype.so.6
  PATHS /lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE} /lib /usr/lib)
find_file(HARFBUZZ_LIBRARY NAMES libharfbuzz.so.0
  PATHS /lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE} /lib /usr/lib)
if(NOT FREETYPE_INCLUDE_DIR OR NOT HARFBUZZ_INCLUDE_DIR OR NOT FREETYPE_LIBRARY OR NOT HARFBUZZ_LIBRARY)
  message(FATAL_ERROR "FreeType/HarfBuzz headers or runtime libraries not found")
endif()

add_library(aegis_core STATIC
  src/core/Common.cpp
  src/core/HostsManager.cpp
  src/core/TimerEngine.cpp
  src/core/Database.cpp
  src/core/Blocklist.cpp
  src/core/Ipc.cpp
  src/platform/linux/LinuxNetwork.cpp
)
target_include_directories(aegis_core PUBLIC src ${SQLITE3_INCLUDE_DIR})
target_link_libraries(aegis_core PUBLIC ${SQLITE3_LIBRARY} pthread)

add_executable(aegisguardd src/service/service_main.cpp)
target_link_libraries(aegisguardd PRIVATE aegis_core)

add_executable(aegisguard src/gui/gui_main.cpp src/gui/TextRenderer.cpp)
target_include_directories(aegisguard PRIVATE ${FREETYPE_INCLUDE_DIR} ${HARFBUZZ_INCLUDE_DIR})
target_link_libraries(aegisguard PRIVATE aegis_core X11::X11 ${FREETYPE_LIBRARY} ${HARFBUZZ_LIBRARY})

add_executable(aegisctl src/cli/aegisctl_main.cpp)
target_link_libraries(aegisctl PRIVATE aegis_core)

install(TARGETS aegisguardd RUNTIME DESTINATION sbin)
install(TARGETS aegisguard aegisctl RUNTIME DESTINATION bin)
install(DIRECTORY assets/blocklists/ DESTINATION share/aegisguard/blocklists)
install(FILES assets/icon.svg DESTINATION share/icons/hicolor/scalable/apps RENAME aegisguard.svg)
install(FILES assets/aegisguard.desktop DESTINATION share/applications)
install(FILES systemd/aegisguard.service DESTINATION lib/systemd/system)
install(FILES README.md DESTINATION share/doc/aegisguard)
