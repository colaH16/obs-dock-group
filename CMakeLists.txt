cmake_minimum_required(VERSION 3.28)
project(OBSDockWindow VERSION 0.1.0 LANGUAGES CXX)
set(ODG_BUILD "3" CACHE STRING "Independent numeric bundle build")
if(NOT ODG_BUILD MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "Invalid ODG_BUILD")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN YES)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(Qt6 6.11.1 EXACT REQUIRED COMPONENTS Widgets)
include(CTest)
option(ODW_PLUGIN "Build the macOS arm64 OBS module" ON)
add_library(dock-ui STATIC src/docks.cpp src/ui.cpp)
target_link_libraries(dock-ui PUBLIC Qt6::Widgets)
target_include_directories(dock-ui PUBLIC src)
target_compile_options(dock-ui PRIVATE -Wall -Wextra -Wpedantic)

if(ODW_PLUGIN)
  if(NOT APPLE OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
    message(FATAL_ERROR "The plug-in targets Apple Silicon")
  endif()
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 20)
  # Re-sign both bundles when the configured version or build changes.
  configure_file(src/Info.plist.in Info.plist @ONLY)
  add_executable(OBSDockGroupUpgrade MACOSX_BUNDLE src/upgrade.mm)
  target_compile_options(OBSDockGroupUpgrade PRIVATE -fobjc-arc -Wall -Wextra)
  target_link_libraries(OBSDockGroupUpgrade PRIVATE "-framework AppKit")
  set_target_properties(OBSDockGroupUpgrade PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER app.cola16.obs-dock-group.upgrade
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${ODG_BUILD}"
    LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    OSX_ARCHITECTURES arm64)
  add_custom_command(TARGET OBSDockGroupUpgrade POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:OBSDockGroupUpgrade>"
    VERBATIM)
  set(OBS_SOURCE "" CACHE PATH "OBS 33.1.0-beta1 source")
  set(OBS_DEPS "" CACHE PATH "Unpacked macOS obs-deps")
  set(OBS_APP "/Applications/OBS.app" CACHE PATH "OBS application bundle")
  set(fw "${OBS_APP}/Contents/Frameworks")
  set(OBS_BETA 1)
  set(OBS_RELEASE_CANDIDATE 0)
  configure_file("${OBS_SOURCE}/libobs/obsconfig.h.in" obsconfig.h)
  add_library(OBSDockWindow MODULE src/module.cpp)
  target_include_directories(OBSDockWindow SYSTEM PRIVATE
    "${OBS_SOURCE}/libobs" "${OBS_SOURCE}/frontend/api"
    "${OBS_DEPS}/include" "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(OBSDockWindow PRIVATE dock-ui
    "${fw}/obs-frontend-api.dylib")
  target_link_options(OBSDockWindow PRIVATE "LINKER:${fw}/libobs.framework/libobs")
  set_target_properties(OBSDockWindow PROPERTIES
    BUNDLE TRUE BUNDLE_EXTENSION plugin PREFIX ""
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/../Frameworks"
    LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    OSX_ARCHITECTURES arm64)
  add_custom_command(TARGET OBSDockWindow POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:OBSDockWindow>"
    VERBATIM)
endif()

if(BUILD_TESTING)
  add_executable(guard-tests tests/test_guard.cpp)
  target_include_directories(guard-tests PRIVATE src)
  add_test(NAME upgrade-guard COMMAND guard-tests)
  add_executable(fixture-helper tests/fixture.cpp)
  target_include_directories(fixture-helper PRIVATE src)
  add_executable(dock-tests tests/test.cpp)
  set_target_properties(dock-tests PROPERTIES AUTOMOC ON)
  target_link_libraries(dock-tests PRIVATE dock-ui)
  add_test(NAME dock-roundtrip COMMAND dock-tests -platform offscreen)
endif()

if(BUILD_TESTING AND ODW_PLUGIN)
  add_executable(frontend-tests tests/frontend.cpp src/module.cpp)
  set_target_properties(frontend-tests PROPERTIES AUTOMOC ON)
  target_include_directories(frontend-tests SYSTEM PRIVATE
    "${OBS_SOURCE}/libobs" "${OBS_SOURCE}/frontend/api"
    "${OBS_DEPS}/include" "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(frontend-tests PRIVATE dock-ui)
  add_test(NAME frontend-lifecycle COMMAND frontend-tests -platform offscreen)
endif()
