cmake_minimum_required(VERSION 3.20)
project(Ship LANGUAGES CXX)

# KrampusGame: the engine and the game, without the editor.
#
# Ship configuration, like the packaged build of an Unreal game: the Package target makes a FOLDER that can be copied to any
# Windows PC and run, nothing to install:
#
#       cmake --build Intermediate --config Ship --target Package        (or Ship.bat, or File > Package Game in the editor)
#       -> <Settings > Ship > packageFolder, by default Binaries/windows-x64/Ship/Package>/<gameName>/
#              <gameName>.exe           the launcher (KrampusLauncher), with the icon of Settings > Ship > icon
#              Binaries/<gameName>.exe  the game (SFML is linked statically: no sfml-*.dll)
#              Binaries/*.dll           the Visual C++ and Universal C runtimes, so that the PC needs no Redistributable
#              Content/<gameName>.pak   everything of Content/ in one file (see KEngine/Engine/Source/Core/AssetPack.h)
#
# Debug and Release: the dynamic libraries and the files of Content on the disk, to run the game from Visual Studio.
set(SHIP_BIN_DIR "${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/Game")

# The runtime part of the plugins that are on (KEngine/CMake/Plugins.cmake); their editor part never goes in the game.
set(PLUGIN_OBJECTS "")
foreach(PLUGIN_TARGET IN LISTS KRAMPUS_PLUGIN_RUNTIME_TARGETS)
    list(APPEND PLUGIN_OBJECTS $<TARGET_OBJECTS:${PLUGIN_TARGET}>)
endforeach()

add_executable(KrampusGame Source/Main.cpp $<TARGET_OBJECTS:Game> ${PLUGIN_OBJECTS})

target_include_directories(KrampusGame PRIVATE
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/include
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/box2d-3.1.1/include
)

target_link_directories(KrampusGame PRIVATE
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/lib
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/box2d-3.1.1/lib
)

target_link_libraries(KrampusGame PRIVATE
    Engine
    Game
    ${KRAMPUS_PLUGIN_RUNTIME_TARGETS}

    # SFML Debug libraries (dynamic)
    $<$<CONFIG:Debug>:sfml-graphics-d>
    $<$<CONFIG:Debug>:sfml-window-d>
    $<$<CONFIG:Debug>:sfml-system-d>
    $<$<CONFIG:Debug>:sfml-audio-d>
    $<$<CONFIG:Debug>:sfml-network-d>

    # SFML Release libraries (dynamic)
    $<$<CONFIG:Release>:sfml-graphics>
    $<$<CONFIG:Release>:sfml-window>
    $<$<CONFIG:Release>:sfml-system>
    $<$<CONFIG:Release>:sfml-audio>
    $<$<CONFIG:Release>:sfml-network>

    # SFML Ship libraries (static, with what they are made of)
    $<$<CONFIG:Ship>:sfml-graphics-s>
    $<$<CONFIG:Ship>:sfml-window-s>
    $<$<CONFIG:Ship>:sfml-audio-s>
    $<$<CONFIG:Ship>:sfml-network-s>
    $<$<CONFIG:Ship>:sfml-system-s>
    $<$<CONFIG:Ship>:freetype>
    $<$<CONFIG:Ship>:vorbisfile>
    $<$<CONFIG:Ship>:vorbisenc>
    $<$<CONFIG:Ship>:vorbis>
    $<$<CONFIG:Ship>:ogg>
    $<$<CONFIG:Ship>:FLAC>
    $<$<CONFIG:Ship>:winmm>
    $<$<CONFIG:Ship>:gdi32>
    $<$<CONFIG:Ship>:ws2_32>
    $<$<CONFIG:Ship>:ole32>
    $<$<CONFIG:Ship>:uuid>
    $<$<CONFIG:Ship>:advapi32>
    $<$<CONFIG:Ship>:user32>

    # box2d
    $<$<CONFIG:Debug>:box2dd>
    $<$<CONFIG:Release>:box2d>
    $<$<CONFIG:Ship>:box2d>

    opengl32
)

target_compile_definitions(KrampusGame PRIVATE
    $<$<CONFIG:Debug>:DEBUG>
    $<$<CONFIG:Release>:RELEASE>
    $<$<CONFIG:Ship>:RELEASE>
    $<$<CONFIG:Ship>:SHIP>
)

if(WIN32)
    target_compile_definitions(KrampusGame PRIVATE WINDOWS)
endif()

# A shipped game has no console window (main() stays the entry point).
target_link_options(KrampusGame PRIVATE
    $<$<CONFIG:Ship>:/SUBSYSTEM:WINDOWS>
    $<$<CONFIG:Ship>:/ENTRY:mainCRTStartup>
    $<$<CONFIG:Debug>:/ignore:4099>    # box2dd.lib comes without its box2dd.pdb
)

set_target_properties(KrampusGame PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${SHIP_BIN_DIR}"
    PDB_OUTPUT_DIRECTORY "${SHIP_BIN_DIR}"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)

# ---------------------------------------------------------------------------------------------------------------
# PackTool: puts the files of Content in a pak (what the game mounts at start, see AssetPack.h).
# ---------------------------------------------------------------------------------------------------------------
add_executable(PackTool Tools/PackTool.cpp ${CMAKE_SOURCE_DIR}/KEngine/Engine/Source/Core/AssetPack.cpp)

target_include_directories(PackTool PRIVATE
    ${CMAKE_SOURCE_DIR}/KEngine/Engine/Source
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/include
)
# --icon reads pictures with sf::Image (SFML static: the tool runs alone).
target_compile_definitions(PackTool PRIVATE SFML_STATIC)
target_link_directories(PackTool PRIVATE ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/lib)
target_link_libraries(PackTool PRIVATE
    $<IF:$<CONFIG:Debug>,sfml-graphics-s-d,sfml-graphics-s>
    $<IF:$<CONFIG:Debug>,sfml-system-s-d,sfml-system-s>
)

set_target_properties(PackTool PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/Tools"
    PDB_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/Tools"
)

# ---------------------------------------------------------------------------------------------------------------
# KrampusLauncher: the <Game>.exe at the root of the package, which starts Binaries/<Game>.exe (KEngine/Ship/Launcher/Launcher.cpp).
# The C runtime is linked in (/MT): it must run before the DLLs of Binaries are found. It uses no other library.
# ---------------------------------------------------------------------------------------------------------------
add_executable(KrampusLauncher WIN32 Launcher/Launcher.cpp)
target_compile_definitions(KrampusLauncher PRIVATE UNICODE _UNICODE)
set_target_properties(KrampusLauncher PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    RUNTIME_OUTPUT_DIRECTORY "${SHIP_BIN_DIR}"
    PDB_OUTPUT_DIRECTORY "${SHIP_BIN_DIR}"
)

# ---------------------------------------------------------------------------------------------------------------
# Package: the folder to copy to another PC: <packageFolder of Settings > Ship>/<gameName>, by default
# Binaries/<platform>/Ship/Package/<gameName> (KEngine/CMake/Package.cmake reads Settings/EngineSettings.cfg).
# ---------------------------------------------------------------------------------------------------------------
set(PACKAGE_DIR "${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/Package")

# Visual Studio's VC folder (the compiler is VC/Tools/MSVC/<version>/bin/Hostx64/x64/cl.exe): its Redist folder holds the C++
# runtime DLLs that the package carries.
get_filename_component(VC_ROOT "${CMAKE_CXX_COMPILER}/../../../../../../.." ABSOLUTE)

add_custom_target(Package
    COMMAND "${CMAKE_COMMAND}"
        -D "CONFIG=$<CONFIG>"
        -D "SOURCE_DIR=${CMAKE_SOURCE_DIR}"
        -D "EXE=$<TARGET_FILE:KrampusGame>"
        -D "PACK_TOOL=$<TARGET_FILE:PackTool>"
        -D "LAUNCHER=$<TARGET_FILE:KrampusLauncher>"
        -D "VC_ROOT=${VC_ROOT}"
        -D "DEFAULT_ROOT=${PACKAGE_DIR}"
        -D "PLUGINS=${KRAMPUS_PLUGINS_COMMA}"
        -P "${CMAKE_SOURCE_DIR}/KEngine/CMake/Package.cmake"
    DEPENDS KrampusGame PackTool KrampusLauncher
    COMMENT "Packaging the game ($<CONFIG>)..."
    VERBATIM
)
