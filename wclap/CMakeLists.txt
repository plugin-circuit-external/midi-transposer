# Midi Transposer as a WCLAP, see circuit-forge/cmake/circuit-forge.cmake for the two configurations. It needs no submodules.
cmake_minimum_required(VERSION 3.25)
project(midi-transposer-wclap VERSION 0.6 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CIRCUIT_FORGE "${CMAKE_CURRENT_LIST_DIR}/../../circuit-forge" CACHE PATH "circuit-forge checkout")

set(CIRCUIT_FORGE_JUCE_DEFINITIONS
    JucePlugin_Name="Midi Transposer" JucePlugin_Desc="Midi Transposer" JucePlugin_Manufacturer="Stfufane"
    JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=1 JucePlugin_IsMidiEffect=1 JucePlugin_EditorRequiresKeyboardFocus=0)
include("${CIRCUIT_FORGE}/cmake/circuit-forge-juce.cmake")

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(SRC "${ROOT}/src")
set(BUNDLE "${CMAKE_BINARY_DIR}/midi-transposer.wclap")

# The original's ProjectInfo.h
block()
    set(PROJECT_NAME "MidiTransposer")
    set(PROJECT_COMPANY "Stfufane")
    set(PROJECT_VERSION_STRING "${PROJECT_VERSION}")
    set(PROJECT_VERSION_NUMBER 0x00060000)
    configure_file("${ROOT}/ProjectInfo.h.in" "${CMAKE_CURRENT_BINARY_DIR}/generated/ProjectInfo.h")
endblock()

file(GLOB PARAMS "${SRC}/params/*.cpp")
add_library(miditransposer_processor OBJECT "${SRC}/processor/MidiProcessor.cpp" "${SRC}/processor/PluginProcessor.cpp"
    "${SRC}/presets/PresetManager.cpp" ${PARAMS})
target_include_directories(miditransposer_processor PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated" "${SRC}" "${CMAKE_CURRENT_LIST_DIR}")
target_compile_definitions(miditransposer_processor PUBLIC DONT_SET_USING_JUCE_NAMESPACE=1
    $<$<NOT:$<STREQUAL:${CIRCUIT_FORGE_VARIANT},editor>>:MIDITRANSPOSER_HEADLESS=1>)
target_compile_options(miditransposer_processor PRIVATE -w)
target_link_libraries(miditransposer_processor PUBLIC circuit_forge_juce)

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    file(GLOB GUI "${SRC}/gui/*.cpp" "${SRC}/gui/lookandfeel/*.cpp" "${SRC}/gui/panels/*.cpp" "${SRC}/gui/widgets/*.cpp")
    file(GLOB IMAGES "${ROOT}/data/img/*.svg")
    circuit_forge_binary_data(BINARY_DATA BinaryData "${ROOT}/data/fonts/iosevka-regular.ttf" "${ROOT}/data/config/colors.json"
        "${ROOT}/data/config/positions.json" ${IMAGES})
    set(FONTS "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans.ttf" "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans-Bold.ttf")
    circuit_forge_binary_data(WEB_FONTS WebFonts ${FONTS})
    target_include_directories(miditransposer_processor PUBLIC "${CMAKE_CURRENT_LIST_DIR}/shim")
    target_compile_definitions(miditransposer_processor PUBLIC CONFIG_FOLDER="/config")
    add_executable(miditransposer_editor editor.cpp ${GUI} ${BINARY_DATA} ${WEB_FONTS})
    add_dependencies(miditransposer_processor miditransposer_data)
    add_custom_target(miditransposer_data DEPENDS ${BINARY_DATA})
    target_compile_options(miditransposer_editor PRIVATE -w)
    target_link_libraries(miditransposer_editor PRIVATE miditransposer_processor)
    circuit_forge_editor(miditransposer_editor BUNDLE "${BUNDLE}" PAGE "${CMAKE_CURRENT_LIST_DIR}/index.html")
else()
    add_executable(miditransposer_module module.cpp "${CIRCUIT_FORGE}/modules/wclap_juce/plugin.cpp")
    target_link_libraries(miditransposer_module PRIVATE miditransposer_processor)
    circuit_forge_module(miditransposer_module BUNDLE "${BUNDLE}")
    add_custom_command(TARGET miditransposer_module POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${ROOT}/LICENSE" "${BUNDLE}/LICENSE" VERBATIM)
endif()
