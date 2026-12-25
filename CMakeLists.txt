#/****************************************************************************
# Copyright (c) 2013-2014 cocos2d-x.org
# Copyright (c) 2015-2017 Chukong Technologies Inc.
#
# http://www.cocos2d-x.org
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:

# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.

# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
# ****************************************************************************/

cmake_minimum_required(VERSION 3.6)

set(APP_NAME HollowTape)

project(${APP_NAME})

if(XCODE)
    if(NOT DEFINED CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET)
        SET (CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET 8.0)
    endif()
endif()

if(NOT DEFINED BUILD_ENGINE_DONE) # to test HelloCpp into root project
    # 引擎放在哪台机器上都不同，所以不写死路径：
    #   优先读环境变量 COCOS2DX_ROOT，其次读命令行传进来的同名缓存变量，
    #   最后才回落到开发机上的实际位置。
    # 这样别人 clone 下来只要把 COCOS2DX_ROOT 指向自己的 cocos2d-x-4.0 就能编，
    # 不需要改这个文件 —— 改配置文件换路径是 clone 之后最容易漏掉的一步。
    set(COCOS2DX_ROOT_PATH "$ENV{COCOS2DX_ROOT}")
    if(NOT COCOS2DX_ROOT_PATH)
        set(COCOS2DX_ROOT_PATH "C:/Users/a/Desktop/cocos2d-x-4.0")
    endif()
    if(NOT EXISTS "${COCOS2DX_ROOT_PATH}/cocos")
        message(FATAL_ERROR
            "找不到 cocos2d-x 引擎：${COCOS2DX_ROOT_PATH}\n"
            "请设置环境变量 COCOS2DX_ROOT 指向 cocos2d-x-4.0 的根目录。")
    endif()
    set(CMAKE_MODULE_PATH ${COCOS2DX_ROOT_PATH}/cmake/Modules/)

    include(CocosBuildSet)
    add_subdirectory(${COCOS2DX_ROOT_PATH}/cocos ${ENGINE_BINARY_PATH}/cocos/core)
endif()

# record sources, headers, resources...
set(GAME_SOURCE)
set(GAME_HEADER)

set(GAME_RES_FOLDER
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources"
    )
if(APPLE OR WINDOWS)
    cocos_mark_multi_resources(common_res_files RES_TO "Resources" FOLDERS ${GAME_RES_FOLDER})
endif()

# add cross-platforms source files and header files 
file(GLOB_RECURSE GAME_SOURCE CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/Classes/*.cpp")
file(GLOB_RECURSE GAME_HEADER CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/Classes/*.h")

if(ANDROID)
    # change APP_NAME to the share library name for Android, it's value depend on AndroidManifest.xml
    set(APP_NAME MyGame)
    list(APPEND GAME_SOURCE
         proj.android/app/jni/hellocpp/main.cpp
         )
elseif(LINUX)
    list(APPEND GAME_SOURCE
         proj.linux/main.cpp
         )
elseif(WINDOWS)
    list(APPEND GAME_HEADER
         proj.win32/main.h
         proj.win32/resource.h
         )
    list(APPEND GAME_SOURCE
         proj.win32/main.cpp
         proj.win32/game.rc
         ${common_res_files}
         )
elseif(APPLE)
    if(IOS)
        list(APPEND GAME_HEADER
             proj.ios_mac/ios/AppController.h
             proj.ios_mac/ios/RootViewController.h
             )
        set(APP_UI_RES
            proj.ios_mac/ios/LaunchScreen.storyboard
            proj.ios_mac/ios/LaunchScreenBackground.png
            proj.ios_mac/ios/Images.xcassets
            )
        list(APPEND GAME_SOURCE
             proj.ios_mac/ios/main.m
             proj.ios_mac/ios/AppController.mm
             proj.ios_mac/ios/RootViewController.mm
             proj.ios_mac/ios/Prefix.pch
             ${APP_UI_RES}
             )
    elseif(MACOSX)
        set(APP_UI_RES
            proj.ios_mac/mac/Icon.icns
            proj.ios_mac/mac/Info.plist
            )
        list(APPEND GAME_SOURCE
             proj.ios_mac/mac/main.cpp
             proj.ios_mac/mac/Prefix.pch
             ${APP_UI_RES}
             )
    endif()
    list(APPEND GAME_SOURCE ${common_res_files})
endif()

# mark app complie info and libs info
set(all_code_files
    ${GAME_HEADER}
    ${GAME_SOURCE}
    )
if(NOT ANDROID)
    add_executable(${APP_NAME} ${all_code_files})
else()
    add_library(${APP_NAME} SHARED ${all_code_files})
    add_subdirectory(${COCOS2DX_ROOT_PATH}/cocos/platform/android ${ENGINE_BINARY_PATH}/cocos/platform)
    target_link_libraries(${APP_NAME} -Wl,--whole-archive cpp_android_spec -Wl,--no-whole-archive)
endif()

target_link_libraries(${APP_NAME} cocos2d)

if(MSVC)
    target_compile_options(${APP_NAME} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

target_include_directories(${APP_NAME}
        PRIVATE Classes
        PRIVATE ${COCOS2DX_ROOT_PATH}/cocos/audio/include/
)

# mark app resources
setup_cocos_app_config(${APP_NAME})
if(APPLE)
    set_target_properties(${APP_NAME} PROPERTIES RESOURCE "${APP_UI_RES}")

    if(MACOSX)
        set_xcode_property(${APP_NAME} INFOPLIST_FILE "${CMAKE_CURRENT_SOURCE_DIR}/proj.ios_mac/mac/Info.plist")
    elseif(IOS)
        set_xcode_property(${APP_NAME} INFOPLIST_FILE "${CMAKE_CURRENT_SOURCE_DIR}/proj.ios_mac/ios/Info.plist")
        set_xcode_property(${APP_NAME} ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon")
    endif()

    # For code-signing, set the DEVELOPMENT_TEAM:
    #set_xcode_property(${APP_NAME} DEVELOPMENT_TEAM "GRLXXXX2K9")
elseif(WINDOWS)
    cocos_copy_target_dll(${APP_NAME})
endif()

if(WINDOWS)
    # 每次构建都同步，包括只改资源、无需重新链接 EXE 的情况。
    get_target_property(HT_BIN_ROOT ${APP_NAME} RUNTIME_OUTPUT_DIRECTORY)
    add_custom_command(TARGET SYNC_RESOURCE-${APP_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DHT_BIN=${HT_BIN_ROOT}/$<CONFIG>"
                "-DHT_SDK=${COCOS2DX_ROOT_PATH}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/DeployWin32.cmake"
        VERBATIM)
elseif(LINUX)
    cocos_get_resource_path(APP_RES_DIR ${APP_NAME})
    cocos_copy_target_res(${APP_NAME} LINK_TO ${APP_RES_DIR} FOLDERS ${GAME_RES_FOLDER})
endif()

# ---------------------------------------------------------------
# core_tests: 独立控制台程序，不链接引擎。
# 它能把 core/ 编译通过，就证明规则层真的和引擎解耦了。
file(GLOB_RECURSE CORE_SOURCE CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/Classes/core/*.cpp")

add_executable(core_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/main.cpp"
    ${CORE_SOURCE})

target_include_directories(core_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Classes")

if(MSVC)
    target_compile_options(core_tests PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

set_target_properties(core_tests PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON)

if(WINDOWS)
    file(GLOB NET_SOURCE CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Classes/net/*.cpp")
    add_executable(coop_session_tests EXCLUDE_FROM_ALL tests/coop_session_test.cpp
        Classes/coop/CoopSession.cpp ${NET_SOURCE} ${CORE_SOURCE})
    target_include_directories(coop_session_tests PRIVATE Classes)
    target_compile_features(coop_session_tests PRIVATE cxx_std_17)
    target_link_libraries(coop_session_tests ws2_32)
    if(MSVC)
        target_compile_options(coop_session_tests PRIVATE /utf-8)
    endif()
    add_custom_target(ht_package
        COMMAND "$<TARGET_FILE:core_tests>"
        COMMAND "$<TARGET_FILE:coop_session_tests>"
        COMMAND "${CMAKE_COMMAND}" "-DHT_BIN=$<TARGET_FILE_DIR:${APP_NAME}>"
                "-DHT_SDK=${COCOS2DX_ROOT_PATH}" "-DHT_CONFIG=$<CONFIG>"
                "-DHT_OUT=${CMAKE_BINARY_DIR}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/DeployWin32.cmake"
        DEPENDS ${APP_NAME} core_tests coop_session_tests
        VERBATIM)
endif()
