cmake_minimum_required(VERSION 3.20)
project(blackout VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "")
endif()

add_library(bo_core STATIC src/core/bo_fade.c)
target_include_directories(bo_core PUBLIC src)
set_target_properties(bo_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_options(bo_core PRIVATE /W3 /we4013)
  target_compile_definitions(bo_core PUBLIC _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
else()
  target_compile_options(bo_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_link_libraries(bo_core PUBLIC m)
endif()

enable_testing()
add_executable(bo_fade_tests tests/test_fade.c)
target_link_libraries(bo_fade_tests PRIVATE bo_core)
add_test(NAME fade COMMAND bo_fade_tests)

# ---- OBS plugin (macOS: links OBS.app's libobs; Windows: -DOBS_LIB=<obs.lib>) ----
option(BO_BUILD_PLUGIN "Build the OBS plugin (needs deps/obs-studio headers + OBS)" ON)
set(BO_OBS_OK OFF)
set(OBS_SRC "${CMAKE_SOURCE_DIR}/deps/obs-studio" CACHE PATH "obs-studio source (headers)")
if(BO_BUILD_PLUGIN AND APPLE)
  set(OBS_APP "/Applications/OBS.app" CACHE PATH "OBS.app to link against")
  if(EXISTS "${OBS_SRC}/libobs/obs-module.h")
    set(GEN_INC "${CMAKE_BINARY_DIR}/generated")
    file(WRITE "${GEN_INC}/obsconfig.h"
      "#pragma once\n#define OBS_DATA_PATH \"../Resources\"\n#define OBS_PLUGIN_PATH \"../PlugIns\"\n#define OBS_PLUGIN_DESTINATION \"PlugIns\"\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n#define OBS_INSTALL_PREFIX \"\"\n")
    set(BO_OBS_OK ON)
  else()
    message(WARNING "deps/obs-studio not found — skipping OBS plugin. Run tools/fetch-deps.sh")
  endif()
endif()
if(BO_BUILD_PLUGIN AND WIN32)
  set(OBS_LIB "" CACHE FILEPATH "import library for obs.dll")
  if(EXISTS "${OBS_SRC}/libobs/obs-module.h" AND EXISTS "${OBS_LIB}")
    set(GEN_INC "${CMAKE_BINARY_DIR}/generated")
    file(WRITE "${GEN_INC}/obsconfig.h"
      "#pragma once\n#define OBS_DATA_PATH \"../../data\"\n#define OBS_PLUGIN_PATH \"../../obs-plugins/64bit\"\n#define OBS_PLUGIN_DESTINATION \"obs-plugins/64bit\"\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n#define OBS_INSTALL_PREFIX \"\"\n")
    set(BO_OBS_OK ON)
  else()
    message(WARNING "Windows plugin needs deps/obs-studio and -DOBS_LIB=<obs.lib> — skipping plugin")
  endif()
endif()

if(BO_OBS_OK)
  set(name blackout)
  add_library(${name} MODULE src/obs/bo_module.c src/obs/bo_filter.c)
  target_include_directories(${name} PRIVATE "${OBS_SRC}/libobs" "${GEN_INC}" "${CMAKE_SOURCE_DIR}/deps/simde" src)
  if(APPLE)
    target_link_libraries(${name} PRIVATE bo_core "-F${OBS_APP}/Contents/Frameworks" "-framework libobs")
    target_compile_options(${name} PRIVATE -Wall -Wno-unused-parameter -Wno-deprecated-declarations)
    set_target_properties(${name} PROPERTIES
      BUNDLE TRUE BUNDLE_EXTENSION plugin OUTPUT_NAME ${name}
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/src/obs/Info.plist.in"
      MACOSX_BUNDLE_GUI_IDENTIFIER "wtf.omigod.${name}"
      MACOSX_BUNDLE_BUNDLE_NAME ${name}
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      BUILD_WITH_INSTALL_RPATH TRUE
      INSTALL_RPATH "@executable_path/../Frameworks")
    file(GLOB_RECURSE DATA_FILES RELATIVE "${CMAKE_SOURCE_DIR}/data" "${CMAKE_SOURCE_DIR}/data/*")
    foreach(f ${DATA_FILES})
      get_filename_component(d "${f}" DIRECTORY)
      target_sources(${name} PRIVATE "data/${f}")
      set_source_files_properties("data/${f}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${d}")
    endforeach()
  else()
    target_link_libraries(${name} PRIVATE bo_core "${OBS_LIB}")
    target_compile_definitions(${name} PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${name} PRIVATE "$<$<COMPILE_LANGUAGE:C>:/W3>" "$<$<COMPILE_LANGUAGE:C>:/we4013>")
    set_target_properties(${name} PROPERTIES OUTPUT_NAME ${name} PREFIX "")
    set(STAGE "${CMAKE_BINARY_DIR}/stage/${name}")
    add_custom_command(TARGET ${name} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "${STAGE}"
      COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:${name}>" "${STAGE}/"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/data" "${STAGE}/data")
  endif()

  # headless OBS test: loads the filter into the real libobs and renders frames
  add_executable(bo_host_test tools/bo_host_test.c)
  target_include_directories(bo_host_test PRIVATE "${OBS_SRC}/libobs" "${GEN_INC}" "${CMAKE_SOURCE_DIR}/deps/simde")
  if(APPLE)
    target_link_libraries(bo_host_test PRIVATE "-F${OBS_APP}/Contents/Frameworks" "-framework libobs" "-Wl,-rpath,${OBS_APP}/Contents/Frameworks")
    target_compile_options(bo_host_test PRIVATE -Wno-deprecated-declarations)
  else()
    target_link_libraries(bo_host_test PRIVATE "${OBS_LIB}")
    target_compile_definitions(bo_host_test PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  add_dependencies(bo_host_test ${name})
endif()

if(APPLE AND TARGET bo_host_test)
  add_test(NAME host COMMAND bo_host_test "${CMAKE_BINARY_DIR}/blackout.plugin" "${CMAKE_BINARY_DIR}/host_out"
    "${CMAKE_SOURCE_DIR}/tests/data/test-pattern.png")
endif()
