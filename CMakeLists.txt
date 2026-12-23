cmake_minimum_required(VERSION 3.14)
project(ChessApp C CXX)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)

if(ANDROID)
    set(PLATFORM "Android" CACHE STRING "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
else()
    set(PLATFORM "Desktop" CACHE STRING "" FORCE)
endif()

FetchContent_Declare(
    raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(raylib)

FetchContent_Declare(
    raygui
    GIT_REPOSITORY https://github.com/raysan5/raygui.git
    GIT_TAG 4.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(raygui)

if(ANDROID)
    add_library(main SHARED main.cpp)
    target_include_directories(main PRIVATE ${raygui_SOURCE_DIR}/src)
    target_link_libraries(main PRIVATE raylib)
    target_link_options(main PRIVATE "-u" "ANativeActivity_onCreate")
else()
    add_executable(app main.cpp)
    target_include_directories(app PRIVATE ${raygui_SOURCE_DIR}/src)
    target_link_libraries(app PRIVATE raylib)
    if(WIN32)
        target_link_libraries(app PRIVATE winhttp)
        if(MSVC)
            target_link_options(app PRIVATE "/SUBSYSTEM:WINDOWS" "/ENTRY:mainCRTStartup")
        else()
            target_link_options(app PRIVATE -mwindows)
        endif()
    endif()
endif()
