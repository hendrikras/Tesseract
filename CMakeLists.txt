cmake_minimum_required(VERSION 3.17)
project(Tesseract)

# Force native architecture on macOS
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}" CACHE STRING "Build architectures for macOS")
    if(CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "arm64")
        set(CMAKE_PREFIX_PATH "/opt/homebrew")
        set(CMAKE_IGNORE_PATH "/usr/local/lib;/usr/local/include")
    else()
        set(CMAKE_PREFIX_PATH "/usr/local")
    endif()
endif()

set(CMAKE_CXX_STANDARD 17)

if(NOT MSVC)
    add_compile_definitions(TESSERACT_ENGINE_API=)
    add_compile_definitions(USE_PROFILER=0)
    add_compile_definitions(FMT_HEADER_ONLY=1)
endif()

# Define source directories
set(SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Project/Source")
set(LIBS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Project/Libs")

# Include directories
include_directories(${SOURCE_DIR})
include_directories(${LIBS_DIR})
# Add specific includes for libraries
# include_directories("${LIBS_DIR}/SDL/include")
include_directories("${LIBS_DIR}/glew-2.1.0/include")
include_directories("${LIBS_DIR}/MathGeoLib") # Fixed path
include_directories("${LIBS_DIR}/imgui")
include_directories("${LIBS_DIR}/DeviL/include")
include_directories("${LIBS_DIR}/assimp/include")
include_directories("${LIBS_DIR}/ImGuizmo")
include_directories("${LIBS_DIR}/rapidjson/include")
include_directories("${LIBS_DIR}/fmt-7.1.3/include")
include_directories("${LIBS_DIR}/libsndfile/include")
include_directories("${LIBS_DIR}/OpenAL-soft/include")
if(NOT APPLE)
    include_directories("${LIBS_DIR}/Bullet/include")
endif()
include_directories("${LIBS_DIR}/libav/include")
include_directories("${LIBS_DIR}/Compressonator/include")
include_directories("${LIBS_DIR}/recastnavigation-1.5.1/Recast")
include_directories("${LIBS_DIR}/recastnavigation-1.5.1/Detour")
include_directories("${LIBS_DIR}/brofiler/include")
include_directories("${LIBS_DIR}/DebugDraw")
include_directories("${LIBS_DIR}/recastnavigation-1.5.1")
include_directories("${LIBS_DIR}/recastnavigation-1.5.1/DetourTileCache")
include_directories("${LIBS_DIR}/PhysicsFS")

# Recursively find all source files in Project/Source
file(GLOB_RECURSE SOURCES "${SOURCE_DIR}/*.cpp" "${SOURCE_DIR}/*.h")

# PhysicsFS
file(GLOB PHYSFS_SOURCES "${LIBS_DIR}/PhysicsFS/*.c" "${LIBS_DIR}/PhysicsFS/*.h")
if (APPLE)
    file(GLOB PHYSFS_APPLE "${LIBS_DIR}/PhysicsFS/*.m")
    list(APPEND PHYSFS_SOURCES ${PHYSFS_APPLE})
endif()
list(APPEND SOURCES ${PHYSFS_SOURCES})

# Add sources from Libs that need to be compiled
# MathGeoLib (include .c files for grisu3)
file(GLOB_RECURSE MATHGEOLIB_SOURCES "${LIBS_DIR}/MathGeoLib/*.cpp" "${LIBS_DIR}/MathGeoLib/*.c" "${LIBS_DIR}/MathGeoLib/*.h")
list(APPEND SOURCES ${MATHGEOLIB_SOURCES})

# ImGui
file(GLOB IMGUI_SOURCES "${LIBS_DIR}/imgui/*.cpp" "${LIBS_DIR}/imgui/*.h")
list(APPEND SOURCES ${IMGUI_SOURCES})

# ImGuizmo
file(GLOB IMGUIZMO_SOURCES "${LIBS_DIR}/ImGuizmo/*.cpp" "${LIBS_DIR}/ImGuizmo/*.h")
list(APPEND SOURCES ${IMGUIZMO_SOURCES})

    # Recast & Detour
    # We explicitly select sources to avoid including Demo/Sample tools which cause build errors (missing Sample.h)
    file(GLOB RECAST_SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/Recast/*.cpp" "${LIBS_DIR}/recastnavigation-1.5.1/Recast/*.h")
file(GLOB DETOUR_SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/Detour/*.cpp" "${LIBS_DIR}/recastnavigation-1.5.1/Detour/*.h")
file(GLOB DETOUR_TILE_CACHE_SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/DetourTileCache/*.cpp" "${LIBS_DIR}/recastnavigation-1.5.1/DetourTileCache/*.h")
file(GLOB DETOUR_CROWD_SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/DetourCrowd/*.cpp" "${LIBS_DIR}/recastnavigation-1.5.1/DetourCrowd/*.h")
file(GLOB DEBUG_UTILS_SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/DebugUtils/*.cpp" "${LIBS_DIR}/recastnavigation-1.5.1/DebugUtils/*.h")

    # Filter out known tool/sample files that might be present in the source directories
    set(RECAST_TOOLS_REGEX ".*(ConvexVolumeTool|CrowdTool|NavMeshTesterTool|OffMeshConnectionTool|SampleInterfaces|Sample|InputGeom|MeshLoaderObj).*")

    list(FILTER RECAST_SOURCES EXCLUDE REGEX "${RECAST_TOOLS_REGEX}")
    list(FILTER DETOUR_SOURCES EXCLUDE REGEX "${RECAST_TOOLS_REGEX}")
    list(FILTER DETOUR_TILE_CACHE_SOURCES EXCLUDE REGEX "${RECAST_TOOLS_REGEX}")
    list(FILTER DETOUR_CROWD_SOURCES EXCLUDE REGEX "${RECAST_TOOLS_REGEX}")
    list(FILTER DEBUG_UTILS_SOURCES EXCLUDE REGEX "${RECAST_TOOLS_REGEX}")

    list(APPEND SOURCES ${RECAST_SOURCES} ${DETOUR_SOURCES} ${DETOUR_TILE_CACHE_SOURCES} ${DETOUR_CROWD_SOURCES} ${DEBUG_UTILS_SOURCES})

    # Add SampleInterfaces.cpp (needed for BuildContext and DebugDrawGL)
    list(APPEND SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/Recast/SampleInterfaces.cpp")
    
    # Add fastlz (needed for DetourTileCache compression)
    list(APPEND SOURCES "${LIBS_DIR}/recastnavigation-1.5.1/fastlz/fastlz.c")

    # Compressonator - Windows only (prebuilt DLL)
    if(MSVC)
        file(GLOB_RECURSE COMPRESSONATOR_SOURCES "${LIBS_DIR}/Compressonator/*.cpp" "${LIBS_DIR}/Compressonator/*.h" "${LIBS_DIR}/Compressonator/*.c")
        list(APPEND SOURCES ${COMPRESSONATOR_SOURCES})
    else()
        # Disable Compressonator on non-Windows platforms
        add_compile_definitions(NO_COMPRESSONATOR=1)
    endif()

    # Add executable
    add_executable(Tesseract ${SOURCES})

    if(APPLE)
        # macOS specific frameworks and libraries
        find_program(BREW_PROG brew)
        if(BREW_PROG)
            execute_process(COMMAND ${BREW_PROG} --prefix OUTPUT_VARIABLE HOMEBREW_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE)
            message(STATUS "Found Homebrew at: ${HOMEBREW_PREFIX}")
        else()
            # Fallback...
        endif()

        # EXPLICITLY set paths for Apple Silicon to avoid Intel libs in /usr/local
        if(CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "arm64")
            set(CMAKE_PREFIX_PATH "/opt/homebrew")
            set(CMAKE_FIND_ROOT_PATH "/opt/homebrew")

            # Also fix PkgConfig path
            set(ENV{PKG_CONFIG_PATH} "/opt/homebrew/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")

            # Disable searching in standard system paths if they include /usr/local by default
            set(CMAKE_FIND_FRAMEWORK LAST)
            set(CMAKE_FIND_APPBUNDLE LAST)

            # Force ignore /usr/local/lib to prevent linking x86_64 libs
            set(CMAKE_IGNORE_PATH "/usr/local/lib" "/usr/local/include")
        else()
            set(CMAKE_PREFIX_PATH "/usr/local")
        endif()

        find_package(OpenGL REQUIRED)
        find_package(ZLIB REQUIRED)
        include_directories(${ZLIB_INCLUDE_DIRS}) # Ensure we have the include dir

        # Hints for Homebrew on Apple Silicon and Intel
        set(CMAKE_PREFIX_PATH "/opt/homebrew;/usr/local")

        # GLEW
        find_package(GLEW REQUIRED)
        if(NOT GLEW_LIBRARIES)
             find_library(GLEW_LIBRARY NAMES GLEW glew32 glew PATHS "/opt/homebrew/lib" "/usr/local/lib")
             set(GLEW_LIBRARIES ${GLEW_LIBRARY})
        endif()
        include_directories(${GLEW_INCLUDE_DIRS})

        # Find SDL2
        find_package(SDL2 REQUIRED)

        # Link against system frameworks and found libraries
        target_link_libraries(Tesseract
            ${OPENGL_LIBRARIES}
            ${ZLIB_LIBRARIES}
            ${GLEW_LIBRARIES}
            ${SDL2_LIBRARIES}
            "-framework CoreAudio"
            "-framework AudioToolbox"
            "-framework IOKit"
            "-framework Cocoa"
            "-framework Carbon"
            "-framework CoreFoundation"
        )

        # Assimp
        # Use PkgConfig for Assimp to avoid broken absolute paths in system CMake config files
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(ASSIMP REQUIRED assimp)
        include_directories(${ASSIMP_INCLUDE_DIRS})
        target_link_directories(Tesseract PUBLIC ${ASSIMP_LIBRARY_DIRS})
        target_link_libraries(Tesseract ${ASSIMP_LINK_LIBRARIES})
    # Bullet Physics
    find_library(BULLET_DYNAMICS_LIBRARY NAMES BulletDynamics)
    find_library(BULLET_COLLISION_LIBRARY NAMES BulletCollision)
    find_library(BULLET_MATH_LIBRARY NAMES LinearMath)

    if(BULLET_DYNAMICS_LIBRARY AND BULLET_COLLISION_LIBRARY AND BULLET_MATH_LIBRARY)
        # Use system Bullet headers on macOS to match library ABI
        find_path(BULLET_INCLUDE_DIR btBulletDynamicsCommon.h PATHS /opt/homebrew/include/bullet /usr/local/include/bullet)
        if(BULLET_INCLUDE_DIR)
            include_directories(${BULLET_INCLUDE_DIR})
        endif()
        target_link_libraries(Tesseract ${BULLET_DYNAMICS_LIBRARY} ${BULLET_COLLISION_LIBRARY} ${BULLET_MATH_LIBRARY})
    else()
        message(WARNING "Bullet Physics not found. Please install via: brew install bullet")
    endif()

    # DevIL (Image Library)
    pkg_check_modules(DEVIL REQUIRED IL ILU)
    include_directories(${DEVIL_INCLUDE_DIRS})
    target_link_directories(Tesseract PUBLIC ${DEVIL_LIBRARY_DIRS})
    target_link_libraries(Tesseract ${DEVIL_LINK_LIBRARIES})

    # FFmpeg/libav
    pkg_check_modules(FFMPEG REQUIRED libavcodec libavformat libavutil libswscale)
    include_directories(${FFMPEG_INCLUDE_DIRS})
    target_link_directories(Tesseract PUBLIC ${FFMPEG_LIBRARY_DIRS})
    target_link_libraries(Tesseract ${FFMPEG_LINK_LIBRARIES})

    # fmt
    find_package(fmt REQUIRED)
    target_link_libraries(Tesseract fmt::fmt)

    find_package(OpenAL REQUIRED)
    target_link_libraries(Tesseract ${OPENAL_LIBRARY})

    # LibSndFile
    find_package(SndFile REQUIRED) # Standard cmake might not have FindSndFile, might need pkg-config or manual
    # If FindSndFile fails, we might need to rely on pkg-config
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SNDFILE REQUIRED sndfile)
    include_directories(${SNDFILE_INCLUDE_DIRS})
    target_link_directories(Tesseract PUBLIC ${SNDFILE_LIBRARY_DIRS})
    target_link_libraries(Tesseract ${SNDFILE_LINK_LIBRARIES})

    # Freetype (often needed by ImGui or text rendering)
    find_package(Freetype REQUIRED)
    target_link_libraries(Tesseract Freetype::Freetype)

endif()
