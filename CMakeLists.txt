cmake_minimum_required(VERSION 3.22)

# macOS: universal binary (Apple Silicon + Intel), macOS 11+. Must be set before project().
if (APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
    if (NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures" FORCE)
    endif()
endif()

project(MOON_PHASE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE 9.x: a local checkout if present (override with -DMOONPHASE_JUCE_DIR=...),
# otherwise it is downloaded (used by the CI builds for macOS / Windows).
set(MOONPHASE_JUCE_DIR "C:/JUCE" CACHE PATH "Path to the JUCE source tree")
set(MOONPHASE_JUCE_TAG "9.0.4" CACHE STRING "JUCE version to download when no local checkout exists")
if (EXISTS "${MOONPHASE_JUCE_DIR}/CMakeLists.txt")
    add_subdirectory(${MOONPHASE_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${MOONPHASE_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if (APPLE)
    set(MOONPHASE_FORMATS VST3 AU Standalone)
else()
    set(MOONPHASE_FORMATS VST3 Standalone)
endif()

# Sources shared by the plugin and the console test runner
set(MOONPHASE_CORE_SOURCES
    source/PluginProcessor.cpp
    source/PluginEditor.cpp
    source/Parameters.cpp
    source/i18n/Localisation.cpp
    source/dsp/TrackAlignEngine.cpp
    source/dsp/StereoCorrectEngine.cpp
    source/dsp/StereoCorrector.cpp
    source/analysis/StereoOptimizer.cpp
    source/analysis/PhaseFit.cpp
    source/ai/BandAdvisor.cpp
    source/analysis/TrackAlignAnalyzer.cpp
    source/analysis/StereoAnalyzer.cpp)

set(MOONPHASE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

# ------------------------------------------------------------------ plugin
juce_add_plugin(MoonPhase
    COMPANY_NAME "MOON"
    PLUGIN_MANUFACTURER_CODE Mnph
    PLUGIN_CODE Mph1
    FORMATS ${MOONPHASE_FORMATS}
    PRODUCT_NAME "MOON PHASE"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Tools
    AU_MAIN_TYPE kAudioUnitType_Effect
    BUNDLE_ID com.moon.moonphase
    VERSION 1.0.0
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(MoonPhase PRIVATE ${MOONPHASE_CORE_SOURCES})
target_include_directories(MoonPhase PRIVATE source)
target_compile_definitions(MoonPhase PUBLIC ${MOONPHASE_DEFINITIONS})

target_link_libraries(MoonPhase
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------ tests
juce_add_console_app(MoonPhaseTests PRODUCT_NAME "MoonPhaseTests")

target_sources(MoonPhaseTests PRIVATE tests/TestMain.cpp ${MOONPHASE_CORE_SOURCES})
target_include_directories(MoonPhaseTests PRIVATE source)
target_compile_definitions(MoonPhaseTests PRIVATE ${MOONPHASE_DEFINITIONS} MOONPHASE_TESTS=1)

target_link_libraries(MoonPhaseTests
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------ AI-1 training tool (offline)
juce_add_console_app(MoonPhaseTrain PRODUCT_NAME "MoonPhaseTrain")
target_sources(MoonPhaseTrain PRIVATE tools/TrainAdvisor.cpp source/analysis/StereoAnalyzer.cpp)
target_include_directories(MoonPhaseTrain PRIVATE source)
target_compile_definitions(MoonPhaseTrain PRIVATE ${MOONPHASE_DEFINITIONS})
target_link_libraries(MoonPhaseTrain PRIVATE juce::juce_core juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags)

# ------------------------------------------------------------------ EXP-002 measurement bench (experiment branch only)
juce_add_console_app(MoonPhaseValidate PRODUCT_NAME "MoonPhaseValidate")
target_sources(MoonPhaseValidate PRIVATE AI_COLLABORATION/EXPERIMENTS/EXP-002_real-audio-validation/ValidateMain.cpp ${MOONPHASE_CORE_SOURCES})
target_include_directories(MoonPhaseValidate PRIVATE source AI_COLLABORATION/EXPERIMENTS/EXP-002_real-audio-validation)
target_compile_definitions(MoonPhaseValidate PRIVATE ${MOONPHASE_DEFINITIONS})
target_link_libraries(MoonPhaseValidate PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

if (MSVC)
    target_compile_options(MoonPhase PRIVATE /utf-8)
    target_compile_options(MoonPhaseTests PRIVATE /utf-8)
    target_compile_options(MoonPhaseTrain PRIVATE /utf-8)
    target_compile_options(MoonPhaseValidate PRIVATE /utf-8)
endif()

enable_testing()
add_test(NAME MoonPhaseTests COMMAND MoonPhaseTests)

# ------------------------------------------------------------------ EXP-003 S-2 study bench (experiment branch only)
juce_add_console_app(MoonPhaseS2 PRODUCT_NAME "MoonPhaseS2")
target_sources(MoonPhaseS2 PRIVATE AI_COLLABORATION/EXPERIMENTS/EXP-003_s2-candidate-selection/S2Main.cpp ${MOONPHASE_CORE_SOURCES})
target_include_directories(MoonPhaseS2 PRIVATE source AI_COLLABORATION/EXPERIMENTS/EXP-002_real-audio-validation AI_COLLABORATION/EXPERIMENTS/EXP-003_s2-candidate-selection)
target_compile_definitions(MoonPhaseS2 PRIVATE ${MOONPHASE_DEFINITIONS})
target_link_libraries(MoonPhaseS2 PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
if (MSVC)
    target_compile_options(MoonPhaseS2 PRIVATE /utf-8)
endif()
