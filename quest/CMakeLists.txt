cmake_minimum_required(VERSION 3.22)
project(dante_quest LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(DANTE_QUEST_HOST_TESTS "Build the host checks for the Quest VR math and pad map" OFF)

if(DANTE_QUEST_HOST_TESTS)
  add_executable(quest_vr_tests tests/test_vr.cpp src/vr_view.cpp)
  target_include_directories(quest_vr_tests PRIVATE src)
endif()

if(ANDROID)
  if(NOT DANTE_OPENXR_INCLUDE)
    message(FATAL_ERROR "DANTE_OPENXR_INCLUDE must point at the OpenXR headers")
  endif()
  add_library(native_app_glue STATIC
      ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
  target_include_directories(native_app_glue PUBLIC
      ${ANDROID_NDK}/sources/android/native_app_glue)

  if(DANTE_QUEST_GAME)
    add_library(dantequestgame SHARED
        src/quest_bridge.cpp
        src/quest_input.cpp
        src/quest_xr.cpp
        src/quest_vk.cpp
        src/vr_view.cpp)
    set_target_properties(dantequestgame PROPERTIES OUTPUT_NAME dantequest)
    target_include_directories(dantequestgame PRIVATE src ${DANTE_OPENXR_INCLUDE})
    target_link_libraries(dantequestgame PRIVATE android log vulkan dl)
  else()
    add_library(dantequest SHARED
        src/quest_probe.cpp
        src/quest_xr.cpp
        src/quest_vk.cpp
        src/vr_view.cpp)
    target_include_directories(dantequest PRIVATE src ${DANTE_OPENXR_INCLUDE})
    target_link_libraries(dantequest PRIVATE native_app_glue android log vulkan)
    target_link_options(dantequest PRIVATE -u ANativeActivity_onCreate)
  endif()
endif()
