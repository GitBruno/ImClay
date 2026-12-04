cmake_minimum_required(VERSION 3.20)
project(ImClay LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(IMCLAY_BUILD_DEMO "Build the GLFW + OpenGL3 demo" ON)

include(FetchContent)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG docking
)
FetchContent_MakeAvailable(imgui)

add_library(imgui_core STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
)
target_include_directories(imgui_core PUBLIC
    ${imgui_SOURCE_DIR}
)
target_compile_definitions(imgui_core PUBLIC IMGUI_DEFINE_MATH_OPERATORS)

add_library(ImClay STATIC src/ImClay.cpp)
target_include_directories(ImClay PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/libs/clay
)
target_link_libraries(ImClay PUBLIC imgui_core)

if(IMCLAY_BUILD_DEMO)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.4
    )
    FetchContent_MakeAvailable(glfw)

    find_package(OpenGL REQUIRED)

    FetchContent_Declare(sqlite_amalgamation
        URL https://www.sqlite.org/2026/sqlite-amalgamation-3530400.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR _imclay_no_cmake
    )
    FetchContent_MakeAvailable(sqlite_amalgamation)

    add_library(sqlite3 STATIC ${sqlite_amalgamation_SOURCE_DIR}/sqlite3.c)
    target_include_directories(sqlite3 PUBLIC ${sqlite_amalgamation_SOURCE_DIR})
    target_compile_definitions(sqlite3 PRIVATE
        SQLITE_OMIT_LOAD_EXTENSION
        SQLITE_THREADSAFE=1
        SQLITE_DQS=0
    )
    if(MSVC)
        target_compile_options(sqlite3 PRIVATE /W0)
    else()
        target_compile_options(sqlite3 PRIVATE -w)
    endif()

    add_library(imgui_glfw_gl3 STATIC
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    )
    target_include_directories(imgui_glfw_gl3 PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends
    )
    target_link_libraries(imgui_glfw_gl3 PUBLIC imgui_core glfw OpenGL::GL)

    add_executable(ImClayDemo
        examples/demo/main.cpp
        examples/demo/Sqlite.cpp
        examples/demo/Outline.cpp
    )
    target_include_directories(ImClayDemo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/examples/demo)
    target_link_libraries(ImClayDemo PRIVATE ImClay imgui_glfw_gl3 sqlite3)
    set_target_properties(ImClayDemo PROPERTIES OUTPUT_NAME Bizzbee)
    if(MSVC)
        target_compile_options(ImClayDemo PRIVATE /W4)
    endif()
endif()
