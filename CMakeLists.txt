cmake_minimum_required(VERSION 3.22)
project(FanfareQuadra VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE location
# ---------------------------------------------------------------------------
if(NOT DEFINED JUCE_ROOT)
    if(WIN32)
        set(JUCE_ROOT "C:/JUCE" CACHE PATH "Path to the JUCE checkout")
    elseif(EXISTS "$ENV{HOME}/JUCE")
        set(JUCE_ROOT "$ENV{HOME}/JUCE" CACHE PATH "Path to the JUCE checkout")
    elseif(EXISTS "/opt/homebrew/opt/juce")
        set(JUCE_ROOT "/opt/homebrew/opt/juce" CACHE PATH "Path to the JUCE checkout")
    else()
        set(JUCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/JUCE" CACHE PATH "Path to the JUCE checkout")
    endif()
endif()

if(NOT EXISTS "${JUCE_ROOT}/modules/juce_core/juce_core.h")
    message(FATAL_ERROR
        "JUCE not found at '${JUCE_ROOT}'.\n"
        "Pass -DJUCE_ROOT=<path-to-juce> or clone JUCE 8 into C:/JUCE.")
endif()

add_subdirectory("${JUCE_ROOT}" JUCE)

# ---------------------------------------------------------------------------
# Live Fanfare sources (READ-ONLY). Nothing is copied or forked: the plugin
# compiles the same headers and .cpp files the app builds, straight from the
# trunk checkout. Override with -DFANFARE_SOURCE_DIR=<fanfare>/Source.
# ---------------------------------------------------------------------------
get_filename_component(_fanfare_default_src "${CMAKE_CURRENT_SOURCE_DIR}/../fanfare/Source" ABSOLUTE)
set(FANFARE_SOURCE_DIR "${_fanfare_default_src}" CACHE PATH "Path to the live Fanfare Source directory (read-only)")

if(NOT EXISTS "${FANFARE_SOURCE_DIR}/Synth/SoundFont/SoundFontProcessor.h")
    message(FATAL_ERROR
        "Could not find the Fanfare sources at '${FANFARE_SOURCE_DIR}'.\n"
        "Pass -DFANFARE_SOURCE_DIR=<fanfare-checkout>/Source.")
endif()

# ---------------------------------------------------------------------------
# FetchContent dependencies. These blocks are reused from the Fanfare root
# CMakeLists.txt so the plugin builds the same engine stack as the app.
# ---------------------------------------------------------------------------
include(FetchContent)

# NeuralAmpModelerCore + Eigen header-only math. The live RackSlot (which the
# Quadra UI requires) owns pedalboard members whose NamEngine links against
# this, so the plugin links it too even though Quadra never renders a pedal.
FetchContent_Declare(
    nam_core
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG        d3189ed482ded880c128bf312941266c4fa5ceec
    GIT_SHALLOW    FALSE
    GIT_SUBMODULES "Dependencies/eigen"
)
FetchContent_GetProperties(nam_core)
if(NOT nam_core_POPULATED)
    FetchContent_Populate(nam_core)
endif()
file(GLOB_RECURSE NAM_CORE_SOURCES CONFIGURE_DEPENDS "${nam_core_SOURCE_DIR}/NAM/*.cpp")
add_library(nam_core STATIC ${NAM_CORE_SOURCES})
target_compile_features(nam_core PUBLIC cxx_std_20)
target_include_directories(nam_core PUBLIC
    "${nam_core_SOURCE_DIR}"
    "${nam_core_SOURCE_DIR}/Dependencies/eigen"
    "${nam_core_SOURCE_DIR}/Dependencies/nlohmann"
)
target_compile_definitions(nam_core PUBLIC NAM_ENABLE_A2_FAST)
if(MSVC)
    target_compile_definitions(nam_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Pure-C MP3 encoder (toots/shine, LGPL-2.0, compatible with GPL v3). The
# live Mp3PlayerProcessor header (pulled in by RackSlot) references it.
FetchContent_Declare(
    shine_src
    GIT_REPOSITORY https://github.com/toots/shine.git
    GIT_TAG        1fbbe00843feece1166cc06b6599b91c5401edfa
)
FetchContent_GetProperties(shine_src)
if(NOT shine_src_POPULATED)
    FetchContent_Populate(shine_src)
endif()
set(SHINE_LIB_SOURCES
    "${shine_src_SOURCE_DIR}/src/lib/bitstream.c"
    "${shine_src_SOURCE_DIR}/src/lib/huffman.c"
    "${shine_src_SOURCE_DIR}/src/lib/info.c"
    "${shine_src_SOURCE_DIR}/src/lib/kernels.c"
    "${shine_src_SOURCE_DIR}/src/lib/kernels_arm.c"
    "${shine_src_SOURCE_DIR}/src/lib/kernels_x86.c"
    "${shine_src_SOURCE_DIR}/src/lib/l3bitstream.c"
    "${shine_src_SOURCE_DIR}/src/lib/l3loop.c"
    "${shine_src_SOURCE_DIR}/src/lib/l3mdct.c"
    "${shine_src_SOURCE_DIR}/src/lib/l3subband.c"
    "${shine_src_SOURCE_DIR}/src/lib/layer3.c"
    "${shine_src_SOURCE_DIR}/src/lib/precomputed_tables.c"
    "${shine_src_SOURCE_DIR}/src/lib/psy.c"
    "${shine_src_SOURCE_DIR}/src/lib/resample.c"
    "${shine_src_SOURCE_DIR}/src/lib/reservoir.c"
    "${shine_src_SOURCE_DIR}/src/lib/tables.c"
)
add_library(shine_mp3 STATIC ${SHINE_LIB_SOURCES})
target_include_directories(shine_mp3 PUBLIC "${shine_src_SOURCE_DIR}/src/lib")
if(MSVC)
    target_compile_options(shine_mp3 PRIVATE /W0)
else()
    target_compile_options(shine_mp3 PRIVATE -fsigned-char -Wno-everything)
endif()

# Native SFZ streaming engine (sfizz, BSD-2-Clause). Hard dependency of the
# live SoundFontLayer.h even when only SF2 files are played.
set(SFIZZ_SHARED OFF CACHE BOOL "" FORCE)
set(SFIZZ_JACK OFF CACHE BOOL "" FORCE)
set(SFIZZ_RENDER OFF CACHE BOOL "" FORCE)
set(SFIZZ_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(SFIZZ_TESTS OFF CACHE BOOL "" FORCE)
set(SFIZZ_DEMOS OFF CACHE BOOL "" FORCE)
set(SFIZZ_DEVTOOLS OFF CACHE BOOL "" FORCE)
set(SFIZZ_USE_SNDFILE OFF CACHE BOOL "" FORCE)
set(SFIZZ_GIT_SUBMODULE_CHECK OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    sfizz
    GIT_REPOSITORY https://github.com/sfztools/sfizz.git
    GIT_TAG        1.2.3
    GIT_SHALLOW    TRUE
)
FetchContent_GetProperties(sfizz)
if(NOT sfizz_POPULATED)
    FetchContent_Populate(sfizz)
    set(_sfizz_cfg "${sfizz_SOURCE_DIR}/cmake/SfizzConfig.cmake")
    if(APPLE AND EXISTS "${_sfizz_cfg}")
        file(READ "${_sfizz_cfg}" _sfizz_cfg_src)
        string(REPLACE
            "elseif(PROJECT_SYSTEM_PROCESSOR MATCHES \"(arm.*)\")"
            "elseif(PROJECT_SYSTEM_PROCESSOR MATCHES \"(arm.*)\" AND NOT APPLE)"
            _sfizz_cfg_patched "${_sfizz_cfg_src}")
        if(NOT _sfizz_cfg_patched STREQUAL _sfizz_cfg_src)
            file(WRITE "${_sfizz_cfg}" "${_sfizz_cfg_patched}")
            message(STATUS "Fanfare: disabled 32-bit ARM NEON flags in sfizz SfizzConfig.cmake on macOS")
        endif()
    endif()
    add_subdirectory("${sfizz_SOURCE_DIR}" "${sfizz_BINARY_DIR}")
endif()
# sfizz 1.2.3 bundles an older atomic_queue.h with redundant `Base::template`
# before deduced calls (do_pop_any / do_push_any), which Clang 19+ / Apple
# Clang 17+ rejects under -Wmissing-template-arg-list-after-template-kw.
set(_sfizz_aq_hdr "${sfizz_SOURCE_DIR}/external/atomic_queue/include/atomic_queue/atomic_queue.h")
if(EXISTS "${_sfizz_aq_hdr}")
    file(READ "${_sfizz_aq_hdr}" _sfizz_aq_src)
    string(REPLACE "Base::template do_pop_any(" "Base::do_pop_any(" _sfizz_aq_patched "${_sfizz_aq_src}")
    string(REPLACE "Base::template do_push_any(" "Base::do_push_any(" _sfizz_aq_patched "${_sfizz_aq_patched}")
    if(NOT _sfizz_aq_patched STREQUAL _sfizz_aq_src)
        file(WRITE "${_sfizz_aq_hdr}" "${_sfizz_aq_patched}")
        message(STATUS "Fanfare: patched sfizz atomic_queue.h for Clang 19+ / Apple Clang 17+")
    endif()
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    function(_fanfare_fix_sfizz_crt dir)
        get_property(_tgts DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(_t IN LISTS _tgts)
            get_target_property(_type "${_t}" TYPE)
            if(NOT _type STREQUAL "INTERFACE_LIBRARY" AND NOT _type STREQUAL "UTILITY")
                set_property(TARGET "${_t}" PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
            endif()
        endforeach()
        get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
        foreach(_sd IN LISTS _subdirs)
            _fanfare_fix_sfizz_crt("${_sd}")
        endforeach()
    endfunction()
    _fanfare_fix_sfizz_crt("${sfizz_SOURCE_DIR}")
endif()

# ---------------------------------------------------------------------------
# Generated binary data the live UI sources expect (FanfareThumbsBinaryData.h,
# namespace FanfareThumbsData). Same assets the app embeds.
# ---------------------------------------------------------------------------
file(GLOB QUADRA_THUMB_SOURCES CONFIGURE_DEPENDS
    "${FANFARE_SOURCE_DIR}/Resources/thumbs/*.jpg"
    "${FANFARE_SOURCE_DIR}/Resources/thumbs/patches/*.jpg"
    "${FANFARE_SOURCE_DIR}/Resources/thumbs/packs/*.jpg"
)
juce_add_binary_data(FanfareThumbs
    HEADER_NAME "FanfareThumbsBinaryData.h"
    NAMESPACE FanfareThumbsData
    SOURCES
        ${QUADRA_THUMB_SOURCES}
        "${FANFARE_SOURCE_DIR}/SoundLibrary/bundled_user_patches.json"
)

# Live Fanfare i18n JSON catalogs (all languages, read-only from trunk).
# Gzipped at configure time into the build tree (~65-80% smaller binary) and
# decompressed once on first run into %APPDATA%\Fanfare\i18n.
file(GLOB QUADRA_I18N_SOURCES CONFIGURE_DEPENDS
    "${FANFARE_SOURCE_DIR}/../i18n/*.json"
)
if(NOT QUADRA_I18N_SOURCES)
    message(FATAL_ERROR
        "No i18n catalogs found at '${FANFARE_SOURCE_DIR}/../i18n/*.json'.")
endif()
set(QUADRA_I18N_GZ_DIR "${CMAKE_CURRENT_BINARY_DIR}/i18n_gz")
file(MAKE_DIRECTORY "${QUADRA_I18N_GZ_DIR}")
set(QUADRA_I18N_GZ_SOURCES "")
foreach(_i18n_src IN LISTS QUADRA_I18N_SOURCES)
    get_filename_component(_i18n_name "${_i18n_src}" NAME)
    set(_i18n_gz "${QUADRA_I18N_GZ_DIR}/${_i18n_name}.gz")
    if(NOT EXISTS "${_i18n_gz}" OR "${_i18n_src}" IS_NEWER_THAN "${_i18n_gz}")
        file(ARCHIVE_CREATE OUTPUT "${_i18n_gz}" PATHS "${_i18n_src}" FORMAT raw COMPRESSION GZip COMPRESSION_LEVEL 9)
    endif()
    list(APPEND QUADRA_I18N_GZ_SOURCES "${_i18n_gz}")
endforeach()
juce_add_binary_data(FanfareI18n
    HEADER_NAME "FanfareI18nBinaryData.h"
    NAMESPACE FanfareI18nData
    SOURCES
        ${QUADRA_I18N_GZ_SOURCES}
)

# Quadra-specific i18n overlay: translations for every quadra:* and plugin:*
# TR_ID key across the 23 non-English Fanfare locales, gzipped at configure
# time and decompressed on demand by quadra::i18n::applyQuadraLanguageOverlay().
set(QUADRA_OVERLAY_SRC "${CMAKE_CURRENT_SOURCE_DIR}/Resources/quadra_i18n.json")
set(QUADRA_OVERLAY_GZ "${QUADRA_I18N_GZ_DIR}/quadra_i18n.json.gz")
if(NOT EXISTS "${QUADRA_OVERLAY_GZ}" OR "${QUADRA_OVERLAY_SRC}" IS_NEWER_THAN "${QUADRA_OVERLAY_GZ}")
    file(ARCHIVE_CREATE OUTPUT "${QUADRA_OVERLAY_GZ}" PATHS "${QUADRA_OVERLAY_SRC}" FORMAT raw COMPRESSION GZip COMPRESSION_LEVEL 9)
endif()
juce_add_binary_data(QuadraI18nOverlay
    HEADER_NAME "QuadraI18nOverlayBinaryData.h"
    NAMESPACE QuadraI18nOverlayData
    SOURCES
        "${QUADRA_OVERLAY_GZ}"
)

# ---------------------------------------------------------------------------
# Live Fanfare compilation units. Headers come in through the include path;
# these are the .cpp files the closure needs at link time.
# ---------------------------------------------------------------------------
set(QUADRA_LIVE_SOURCES
    "${FANFARE_SOURCE_DIR}/Synth/SoundFont/SoundFontEngine.cpp"
    "${FANFARE_SOURCE_DIR}/NamEngine.cpp"
    # The live RackSlot owns dormant FM synth members whose engine is not
    # header-only; these are the exact units the app compiles for it
    # (root CMakeLists.txt FANFARE_SHARED_SOURCES).
    "${FANFARE_SOURCE_DIR}/Synth/Fm/FmSupport.cpp"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/sin.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/exp2.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/freqlut.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/env.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/pitchenv.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/lfo.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/fm_op_kernel.cc"
    "${FANFARE_SOURCE_DIR}/Synth/Fm/msfa/fm_core.cc"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/SoundLibraryCatalog.cpp"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/SoundLibraryDownloader.cpp"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/SoundLibraryStore.cpp"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/SoundLibraryBrowser.cpp"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/SoundLibraryArtwork.cpp"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/SoundLibrarySha256.cpp"
    "${FANFARE_SOURCE_DIR}/SoundLibrary/RolandDiskExtractor.cpp"
    "${FANFARE_SOURCE_DIR}/BoutiqueLookAndFeel.cpp"
    "${FANFARE_SOURCE_DIR}/AssetLoader.cpp"
    "${FANFARE_SOURCE_DIR}/Synth/SoundFont/ui/NowPlayingCard.cpp"
    "${FANFARE_SOURCE_DIR}/Synth/SoundFont/ui/NowPlayingThumbResolver.cpp"
)
# NamEngine.cpp is C++20 (NAM/Eigen); everything else stays C++17.
set_source_files_properties("${FANFARE_SOURCE_DIR}/NamEngine.cpp" PROPERTIES CXX_STANDARD 20)

function(quadra_configure_target tgt)
    target_include_directories(${tgt} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"   # our JuceHeader.h shim must win
        "${FANFARE_SOURCE_DIR}"
    )
    target_compile_definitions(${tgt} PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_MODAL_LOOPS_PERMITTED=0
        # Match the app's own build configuration (root CMakeLists.txt): without
        # this, ReferenceCountedObjectPtr keeps its implicit raw-pointer
        # conversion and live headers such as SamplerProcessor.h hit C2666
        # ambiguous operator== errors under MSVC.
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        DONT_SET_USING_JUCE_NAMESPACE=1
    )
    # Link the JUCE module targets explicitly and FIRST, mirroring the app's
    # FANFARE_LINK_LIBS (root CMakeLists.txt) so the link line stays
    # deterministic and identical in shape to the app's own.
    target_link_libraries(${tgt} PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_processors_headless
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        FanfareThumbs
        FanfareI18n
        QuadraI18nOverlay
        nam_core
        sfizz::static
        shine_mp3
        PUBLIC
        juce::juce_recommended_config_flags
    )
    if(WIN32 AND EXISTS "${JUCE_ROOT}/modules/juce_audio_devices/native/asio")
        target_compile_definitions(${tgt} PUBLIC JUCE_ASIO=1)
    endif()
    if(WIN32)
        target_link_libraries(${tgt} PRIVATE windowsapp)
    endif()
    if(NOT WIN32)
        # Windows uses winsqlite3 from the Windows SDK via #pragma comment in
        # the live LibraryDatabase.h; macOS/Linux need the system sqlite3.
        find_package(SQLite3 REQUIRED)
        if(TARGET SQLite3::SQLite3)
            target_link_libraries(${tgt} PRIVATE SQLite3::SQLite3)
        else()
            target_link_libraries(${tgt} PRIVATE SQLite::SQLite3)
        endif()
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Plugin target
# ---------------------------------------------------------------------------
set(QUADRA_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND QUADRA_FORMATS AU)
endif()

juce_add_plugin(FanfareQuadra
    PRODUCT_NAME                  "Quadra"
    COMPANY_NAME                  "Fanfare"
    BUNDLE_ID                     "com.fanfare.quadra"
    PLUGIN_MANUFACTURER_CODE      Fnfr
    PLUGIN_CODE                   Qdr4
    ICON_BIG                      "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Quadra_Icon.png"
    ICON_SMALL                    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Quadra_Icon.png"
    FORMATS                       ${QUADRA_FORMATS}
    IS_SYNTH                      TRUE
    NEEDS_MIDI_INPUT              TRUE
    NEEDS_MIDI_OUTPUT             FALSE
    IS_MIDI_EFFECT                FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS   FALSE
    COPY_PLUGIN_AFTER_BUILD       FALSE
    VST3_CATEGORIES               "Instrument"
)

target_sources(FanfareQuadra PRIVATE
    Source/InstrumentI18n.cpp
    Source/QuadraOnboardingOverlay.cpp
    Source/QuadraWalkthroughOverlay.cpp
    Source/QuadraMultiRack.cpp
    Source/QuadraMultiPreset.cpp
    Source/QuadraSoundCatalog.cpp
    Source/QuadraFxChainPreset.cpp
    Source/QuadraMultiView.cpp
    Source/QuadraMultiSoundsTab.cpp
    Source/QuadraMultiMixerTab.cpp
    Source/QuadraMultiFxTab.cpp
    Source/QuadraMultiStackTab.cpp
    Source/QuadraSlotBar.cpp
    Source/QuadraSlotRoutingPopover.cpp
    Source/QuadraEmptySlotView.cpp
    Source/QuadraPluginProcessor.cpp
    Source/QuadraPluginEditor.cpp
    ${QUADRA_LIVE_SOURCES}
)
quadra_configure_target(FanfareQuadra)

if(TARGET FanfareQuadra_Standalone)
    target_sources(FanfareQuadra_Standalone PRIVATE
        Source/StandaloneAudioBridge.cpp
    )
endif()

# ---------------------------------------------------------------------------
# Automated verification
# ---------------------------------------------------------------------------
enable_testing()

# Headless render test: instantiates QuadraPluginProcessor, prepares at
# 48 kHz / 256 samples, injects note on/off + sustain, verifies finite output
# and a clean getStateInformation -> setStateInformation round-trip.
juce_add_console_app(Quadra_render_test PRODUCT_NAME "Quadra_render_test")
target_sources(Quadra_render_test PRIVATE
    Tests/QuadraRenderTest.cpp
    Source/InstrumentI18n.cpp
    Source/QuadraOnboardingOverlay.cpp
    Source/QuadraWalkthroughOverlay.cpp
    Source/QuadraMultiRack.cpp
    Source/QuadraMultiPreset.cpp
    Source/QuadraSoundCatalog.cpp
    Source/QuadraFxChainPreset.cpp
    Source/QuadraMultiView.cpp
    Source/QuadraMultiSoundsTab.cpp
    Source/QuadraMultiMixerTab.cpp
    Source/QuadraMultiFxTab.cpp
    Source/QuadraMultiStackTab.cpp
    Source/QuadraSlotBar.cpp
    Source/QuadraSlotRoutingPopover.cpp
    Source/QuadraEmptySlotView.cpp
    Source/QuadraPluginProcessor.cpp
    Source/QuadraPluginEditor.cpp
    ${QUADRA_LIVE_SOURCES}
)
quadra_configure_target(Quadra_render_test)
add_test(NAME Quadra_render_test COMMAND Quadra_render_test)

# Loads the built .vst3 back through JUCE's VST3 host code, verifies it
# creates an instance, opens & closes its editor without crashing, and
# renders cleanly.
juce_add_console_app(Quadra_vst3_load_test PRODUCT_NAME "Quadra_vst3_load_test")
target_sources(Quadra_vst3_load_test PRIVATE Tests/QuadraVst3LoadTest.cpp)
target_include_directories(Quadra_vst3_load_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
)
target_compile_definitions(Quadra_vst3_load_test PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODAL_LOOPS_PERMITTED=0
)
target_link_libraries(Quadra_vst3_load_test PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
)
if(APPLE)
    set(QUADRA_VST3_TEST_ARG "$<TARGET_BUNDLE_DIR:FanfareQuadra_VST3>")
else()
    set(QUADRA_VST3_TEST_ARG "$<TARGET_FILE:FanfareQuadra_VST3>")
endif()
add_test(NAME Quadra_vst3_load_test
         COMMAND Quadra_vst3_load_test "${QUADRA_VST3_TEST_ARG}")
