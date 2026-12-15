cmake_minimum_required(VERSION 3.20)
project(Tests LANGUAGES CXX)

# EngineTests: built only on demand (cmake --build Intermediate --config Debug --target EngineTests), run by ctest.
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "*.cpp")
add_executable(EngineTests EXCLUDE_FROM_ALL ${TEST_SOURCES})
# Editor code that only needs the engine (no ImGui): tested here too.
target_sources(EngineTests PRIVATE "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/OutlinerTree.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/OutlinerSearch.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/OutlinerRename.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/ConsoleSearch.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/BuildDiagnostics.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/ConsoleExport.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/AssetRegistry.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/ContentSearch.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/ContentOrganize.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/AssetUsage.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/McpProtocol.cpp" "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools/McpTransport.cpp")
target_include_directories(EngineTests PRIVATE "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools" "${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/nlohmann/include")

target_link_libraries(EngineTests PRIVATE
    Engine
    $<$<CONFIG:Debug>:sfml-graphics-d>
    $<$<CONFIG:Debug>:sfml-window-d>
    $<$<CONFIG:Debug>:sfml-system-d>
    $<$<CONFIG:Debug>:sfml-audio-d>
    $<$<CONFIG:Debug>:sfml-network-d>
    $<$<NOT:$<CONFIG:Debug>>:sfml-graphics>
    $<$<NOT:$<CONFIG:Debug>>:sfml-window>
    $<$<NOT:$<CONFIG:Debug>>:sfml-system>
    $<$<NOT:$<CONFIG:Debug>>:sfml-audio>
    $<$<NOT:$<CONFIG:Debug>>:sfml-network>
    $<$<CONFIG:Debug>:box2dd>
    $<$<NOT:$<CONFIG:Debug>>:box2d>
    opengl32
)

target_compile_definitions(EngineTests PRIVATE $<$<CONFIG:Debug>:DEBUG> WINDOWS)
target_link_options(EngineTests PRIVATE $<$<CONFIG:Debug>:/ignore:4099>)	# box2dd.lib comes without its pdb

set(TESTS_BIN_DIR "${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/Tests")
set_target_properties(EngineTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${TESTS_BIN_DIR}" PDB_OUTPUT_DIRECTORY "${TESTS_BIN_DIR}")

# The SFML and Steam DLLs are copied next to the editor: found through PATH.
add_test(NAME EngineTests COMMAND EngineTests)
set_tests_properties(EngineTests PROPERTIES ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/Editor")
