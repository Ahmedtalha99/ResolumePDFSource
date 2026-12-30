cmake_minimum_required(VERSION 3.20)
project(ResolumePDFSource LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "ResolumePDFSource uses Windows.Data.Pdf (C++/WinRT) and must be built on Windows 10/11 x64.")
endif()

include(FetchContent)

# 1. Fetch static GLEW (required by Resolume FFGL 2.2 SDK) so the output stays a single DLL.
set(glew-cmake_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(glew-cmake_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ONLY_LIBS ON CACHE BOOL "" FORCE)

message(STATUS "Fetching GLEW (static) from GitHub...")
FetchContent_Declare(
    glew
    GIT_REPOSITORY https://github.com/Perlmint/glew-cmake.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(glew)

# 2. Fetch the official Resolume FFGL 2.2 SDK automatically (no manual download needed).
#    You can also override this with -DFFGL_SDK_DIR=C:/path/to/ffgl
set(FFGL_SDK_DIR "" CACHE PATH "Optional local path to a clone of resolume/ffgl")

if(FFGL_SDK_DIR AND EXISTS "${FFGL_SDK_DIR}/source/lib/FFGLSDK.h")
    set(FFGL_ROOT "${FFGL_SDK_DIR}")
else()
    message(STATUS "Fetching official Resolume FFGL SDK from GitHub...")
    FetchContent_Declare(
        resolume_ffgl
        GIT_REPOSITORY https://github.com/resolume/ffgl.git
        GIT_TAG        master
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  _skip_ffgl_cmakelists
    )
    FetchContent_MakeAvailable(resolume_ffgl)
    set(FFGL_ROOT "${resolume_ffgl_SOURCE_DIR}")
endif()

# Compile FFGL SDK sources directly into the DLL target so __declspec(dllexport)
# on plugMain and static CFFGLPluginInfo registration are never stripped by MSVC.
file(GLOB FFGL_CORE_SOURCES
    "${FFGL_ROOT}/source/lib/ffgl/*.cpp"
    "${FFGL_ROOT}/source/lib/ffglex/*.cpp"
)

add_library(PDFSource SHARED
    src/PdfRenderer.h
    src/PdfRenderer.cpp
    src/PDFSourcePlugin.h
    src/PDFSourcePlugin.cpp
    ${FFGL_CORE_SOURCES}
)

target_include_directories(PDFSource PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${FFGL_ROOT}/source/lib"
    "${FFGL_ROOT}/source/lib/ffgl"
    "${FFGL_ROOT}/source/lib/ffglex"
    "${glew_SOURCE_DIR}/include"
)

target_compile_definitions(PDFSource PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    GLEW_STATIC
)

if(MSVC)
    target_compile_options(PDFSource PRIVATE
        /W3
        /MP
        /permissive-
        /Zc:__cplusplus
        /bigobj
        /utf-8
    )
    set_property(TARGET PDFSource PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

target_link_libraries(PDFSource PRIVATE
    libglew_static
    opengl32
    comdlg32
    shell32
    ole32
    windowsapp
)

# Output cleanly to build/bin/<Config>/PDFSource.dll
set_target_properties(PDFSource PROPERTIES
    OUTPUT_NAME "PDFSource"
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin/Release"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin/Debug"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/lib/Release"
    ARCHIVE_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/lib/Debug"
)
