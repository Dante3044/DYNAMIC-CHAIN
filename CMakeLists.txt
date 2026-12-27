cmake_minimum_required(VERSION 3.22)

# Runtime estático en MSVC: el .vst3 no depende del redistribuible de Visual C++.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(DymanicChain VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(DC_BUILD_TESTS "Compila las pruebas automáticas del procesador" ON)
set(DC_JUCE_TAG "9.0.7" CACHE STRING "Versión de JUCE")
set(DC_JUCE_PATH "" CACHE PATH "Copia local de JUCE (opcional)")

if(DC_JUCE_PATH)
    add_subdirectory("${DC_JUCE_PATH}" juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${DC_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(DymanicChain
    COMPANY_NAME "AUDIO RX LABS"
    PLUGIN_MANUFACTURER_CODE Arxl
    PLUGIN_CODE Dych
    BUNDLE_ID com.audiorxlabs.dymanicchain
    FORMATS VST3
    PRODUCT_NAME "DYMANIC_CHAIN"
    DESCRIPTION "Sidechain dynamic EQ"
    VST3_CATEGORIES Fx EQ Dynamics
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(DymanicChain PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/UI/LookAndFeel.cpp
    Source/UI/SpectrumComponent.cpp)

target_compile_definitions(DymanicChain PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(DymanicChain
    PRIVATE
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(DC_BUILD_TESTS)
    juce_add_console_app(DymanicChainTests PRODUCT_NAME "DymanicChainTests")
    target_sources(DymanicChainTests PRIVATE Tests/Tests.cpp)
    target_include_directories(DymanicChainTests PRIVATE
        Source $<TARGET_PROPERTY:DymanicChain,INCLUDE_DIRECTORIES>)
    target_compile_definitions(DymanicChainTests PRIVATE
        $<TARGET_PROPERTY:DymanicChain,COMPILE_DEFINITIONS>)
    target_link_libraries(DymanicChainTests PRIVATE DymanicChain)

    enable_testing()
    add_test(NAME dsp COMMAND DymanicChainTests)
endif()
