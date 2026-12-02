# ---------------------------------------------------------------------------------------------------------------
# Plugins (like Unreal's): Plugins/<Name>/ at the project root.
#
#   Plugins/<Name>/<Name>.kplugin      text "key = value": name, friendlyName, version, author, description, enabledByDefault
#   Plugins/<Name>/Source/Runtime/**   code of the game (knows the engine only): linked in EditorModule.dll and KrampusGame
#   Plugins/<Name>/Source/Editor/**    code of the editor only (ImGui, editor windows): linked in EditorModule.dll only
#   Plugins/<Name>/Content/<Folder>/X  assets, named "Content/<Folder>/_plugin_<Name>/X" (AssetPack::DiskPath)
#
# Which plugins are on: the .kproject of the root, "enabledPlugins = A;B" and "disabledPlugins = C"; a plugin named in neither
# follows its enabledByDefault (the same rule as PluginFiles.cpp, used by the editor's Plugins window).
#
# Every plugin on gives an OBJECT library Plugin_<Name> (and Plugin_<Name>Editor), like Game: its objects are linked as they are,
# so the classes registered with KACTOR/KCOMPONENT are never dropped. A generated file registers the plugin (PluginManager.h).
#
# Out: KRAMPUS_PLUGINS (names), KRAMPUS_PLUGIN_RUNTIME_TARGETS, KRAMPUS_PLUGIN_EDITOR_TARGETS, KRAMPUS_PLUGIN_INCLUDE_DIRS.
# Included by the root CMakeLists.txt after the Engine and before Game, Ship and Editor, which use these variables.
# ---------------------------------------------------------------------------------------------------------------

set(KRAMPUS_PLUGINS "")
set(KRAMPUS_PLUGIN_RUNTIME_TARGETS "")
set(KRAMPUS_PLUGIN_EDITOR_TARGETS "")
set(KRAMPUS_PLUGIN_INCLUDE_DIRS "")

# "key = value" of a text file ("" when missing). Comments start with #.
function(krampus_read_key FILE KEY OUT)
    set(VALUE "")
    if(EXISTS "${FILE}")
        file(STRINGS "${FILE}" LINES)
        foreach(LINE IN LISTS LINES)
            if(LINE MATCHES "^[ \t]*${KEY}[ \t]*=[ \t]*(.*)$")
                string(STRIP "${CMAKE_MATCH_1}" VALUE)
                break()
            endif()
        endforeach()
    endif()
    set(${OUT} "${VALUE}" PARENT_SCOPE)
endfunction()

# The project file: the first .kproject of the root (ProjectFile.cpp makes one at the first start of the editor).
file(GLOB KRAMPUS_PROJECT_FILES "${CMAKE_SOURCE_DIR}/*.kproject")
set(KRAMPUS_PROJECT_FILE "")
if(KRAMPUS_PROJECT_FILES)
    list(SORT KRAMPUS_PROJECT_FILES)
    list(GET KRAMPUS_PROJECT_FILES 0 KRAMPUS_PROJECT_FILE)
endif()
krampus_read_key("${KRAMPUS_PROJECT_FILE}" "enabledPlugins" KRAMPUS_ENABLED_PLUGINS)
krampus_read_key("${KRAMPUS_PROJECT_FILE}" "disabledPlugins" KRAMPUS_DISABLED_PLUGINS)
if(KRAMPUS_PROJECT_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KRAMPUS_PROJECT_FILE}")	# a plugin turned on/off reconfigures
endif()

file(GLOB KRAMPUS_PLUGIN_DESCRIPTORS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/Plugins/*/*.kplugin")
list(SORT KRAMPUS_PLUGIN_DESCRIPTORS)

foreach(DESCRIPTOR IN LISTS KRAMPUS_PLUGIN_DESCRIPTORS)
    get_filename_component(PLUGIN_DIR "${DESCRIPTOR}" DIRECTORY)
    get_filename_component(PLUGIN_NAME "${PLUGIN_DIR}" NAME)
    get_filename_component(DESCRIPTOR_NAME "${DESCRIPTOR}" NAME_WE)
    if(NOT DESCRIPTOR_NAME STREQUAL PLUGIN_NAME)
        message(WARNING "Plugin: ${DESCRIPTOR} must be named ${PLUGIN_NAME}.kplugin (the name of its folder), skipped")
        continue()
    endif()
    if(NOT PLUGIN_NAME MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(WARNING "Plugin: '${PLUGIN_NAME}' is not a valid name (letters, digits, _), skipped")
        continue()
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DESCRIPTOR}")

    # On or off
    krampus_read_key("${DESCRIPTOR}" "enabledByDefault" BY_DEFAULT)
    string(TOLOWER "${BY_DEFAULT}" BY_DEFAULT)
    set(ENABLED OFF)
    if(BY_DEFAULT STREQUAL "true" OR BY_DEFAULT STREQUAL "1" OR BY_DEFAULT STREQUAL "yes" OR BY_DEFAULT STREQUAL "on")
        set(ENABLED ON)
    endif()
    if(PLUGIN_NAME IN_LIST KRAMPUS_ENABLED_PLUGINS)
        set(ENABLED ON)
    elseif(PLUGIN_NAME IN_LIST KRAMPUS_DISABLED_PLUGINS)
        set(ENABLED OFF)
    endif()
    if(NOT ENABLED)
        message(STATUS "Plugin: ${PLUGIN_NAME} (off)")
        continue()
    endif()

    krampus_read_key("${DESCRIPTOR}" "version" PLUGIN_VERSION)
    if(PLUGIN_VERSION STREQUAL "")
        set(PLUGIN_VERSION "1.0")
    endif()
    message(STATUS "Plugin: ${PLUGIN_NAME} ${PLUGIN_VERSION}")
    list(APPEND KRAMPUS_PLUGINS "${PLUGIN_NAME}")

    set(PLUGIN_DEFINITIONS
        KRAMPUS_PLUGIN_NAME="${PLUGIN_NAME}"
        $<$<CONFIG:Debug>:DEBUG>
        $<$<CONFIG:Release>:RELEASE>
        $<$<CONFIG:Ship>:RELEASE>
        $<$<CONFIG:Ship>:SHIP>
        $<$<BOOL:${WIN32}>:WINDOWS>
    )

    # Runtime part: always made (the generated registration is in it, even for a plugin with only content or editor code).
    set(GENERATED "${CMAKE_BINARY_DIR}/Plugins/${PLUGIN_NAME}/${PLUGIN_NAME}Registration.cpp")
    file(CONFIGURE OUTPUT "${GENERATED}" CONTENT
"// Generated by KEngine/CMake/Plugins.cmake from Plugins/@PLUGIN_NAME@/@PLUGIN_NAME@.kplugin: do not edit.
#include \"Plugins/PluginManager.h\"

static const ::Krampus::PluginRegistrar krampusPluginRegistrar_@PLUGIN_NAME@ { \"@PLUGIN_NAME@\", \"@PLUGIN_VERSION@\" };
" @ONLY)

    file(GLOB_RECURSE RUNTIME_FILES CONFIGURE_DEPENDS "${PLUGIN_DIR}/Source/Runtime/*.h" "${PLUGIN_DIR}/Source/Runtime/*.cpp")
    set(RUNTIME_TARGET "Plugin_${PLUGIN_NAME}")
    add_library(${RUNTIME_TARGET} OBJECT ${RUNTIME_FILES} "${GENERATED}" "${DESCRIPTOR}")
    source_group(TREE "${PLUGIN_DIR}" FILES ${RUNTIME_FILES} "${DESCRIPTOR}")
    source_group("Generated" FILES "${GENERATED}")
    target_include_directories(${RUNTIME_TARGET} PUBLIC "${PLUGIN_DIR}/Source/Runtime")
    target_link_libraries(${RUNTIME_TARGET} PUBLIC Engine)
    target_compile_definitions(${RUNTIME_TARGET} PRIVATE ${PLUGIN_DEFINITIONS})
    set_target_properties(${RUNTIME_TARGET} PROPERTIES FOLDER "Plugins")
    list(APPEND KRAMPUS_PLUGIN_RUNTIME_TARGETS ${RUNTIME_TARGET})
    list(APPEND KRAMPUS_PLUGIN_INCLUDE_DIRS "${PLUGIN_DIR}/Source/Runtime")

    # Editor part: only when the plugin has one.
    file(GLOB_RECURSE EDITOR_FILES CONFIGURE_DEPENDS "${PLUGIN_DIR}/Source/Editor/*.h" "${PLUGIN_DIR}/Source/Editor/*.cpp")
    if(EDITOR_FILES)
        set(EDITOR_TARGET "Plugin_${PLUGIN_NAME}Editor")
        add_library(${EDITOR_TARGET} OBJECT ${EDITOR_FILES})
        source_group(TREE "${PLUGIN_DIR}" FILES ${EDITOR_FILES})
        target_include_directories(${EDITOR_TARGET} PRIVATE
            "${PLUGIN_DIR}/Source/Editor"
            "${CMAKE_SOURCE_DIR}/KEngine/Editor/Source/Tools"
            "${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/ImGui/include"
        )
        target_link_libraries(${EDITOR_TARGET} PUBLIC ${RUNTIME_TARGET} Engine)
        target_compile_definitions(${EDITOR_TARGET} PRIVATE ${PLUGIN_DEFINITIONS} KRAMPUS_EDITOR)
        set_target_properties(${EDITOR_TARGET} PROPERTIES FOLDER "Plugins")
        list(APPEND KRAMPUS_PLUGIN_EDITOR_TARGETS ${EDITOR_TARGET})
    endif()
endforeach()

# Plugins may use each other's runtime headers.
foreach(TARGET IN LISTS KRAMPUS_PLUGIN_RUNTIME_TARGETS)
    target_include_directories(${TARGET} PUBLIC ${KRAMPUS_PLUGIN_INCLUDE_DIRS})
endforeach()

# "A,B": a ";" list would be cut in several arguments of a custom command (the Package target gives it to PackTool).
string(REPLACE ";" "," KRAMPUS_PLUGINS_COMMA "${KRAMPUS_PLUGINS}")

# What CMake made, for the editor: it compares it with the .kproject to know when the projects must be generated again.
string(REPLACE ";" "\n" KRAMPUS_PLUGINS_TEXT "${KRAMPUS_PLUGINS}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/Plugins/EnabledPlugins.txt" CONTENT "${KRAMPUS_PLUGINS_TEXT}\n")
