set(DRENCHED_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND DRENCHED_FORMATS AU)
endif()

# Pro Tools is 64-bit only and runs on macOS and Windows only.
if(DRENCHED_BUILD_AAX)
    if((APPLE OR WIN32) AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        if(DRENCHED_AAX_SDK)
            juce_set_aax_sdk_path("${DRENCHED_AAX_SDK}")
        endif()

        list(APPEND DRENCHED_FORMATS AAX)
    else()
        message(STATUS "AAX is built for 64-bit macOS and Windows only; skipping it here.")
    endif()
endif()

# Windows and Linux carry everything Drenched plays and shows in the plugin's binary. A Mac's
# installer holds four formats for two processors each, and with a copy in all eight binaries
# nine tenths of its 549 MB were repeats. So there the large ones are files instead: the
# recorded spaces, the test sounds, the pictures and the scene model. Every bundle built here
# has them inside and works wherever it is put; the installer takes them out and installs them
# once for all four (packaging/macos/build-pkg.sh). Content.h finds them either way.
if(APPLE)
    set(drenchedContentInFiles ON)
else()
    set(drenchedContentInFiles OFF)
endif()
option(DRENCHED_CONTENT_IN_FILES "Recordings and pictures as files beside the plugin instead of in its binary" ${drenchedContentInFiles})

# The interface: one web page with twelve skins, embedded in the binary and served to the
# web view from memory. Every file under source/ui ships; names must stay unique across
# the tree because the editor looks resources up by file name.
file(GLOB_RECURSE DRENCHED_UI_FILES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/source/ui/index.html"
    "${CMAKE_SOURCE_DIR}/source/ui/css/*"
    "${CMAKE_SOURCE_DIR}/source/ui/js/*"
    "${CMAKE_SOURCE_DIR}/source/ui/fonts/*.woff2")
file(GLOB_RECURSE DRENCHED_PICTURES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/source/ui/spaces/*")

# On Linux a window gets its icon from the app itself (AppWindow.cpp), not from its file.
if(NOT APPLE AND NOT WIN32)
    list(APPEND DRENCHED_UI_FILES "${CMAKE_SOURCE_DIR}/packaging/icon/window-small.png")
endif()

# The recorded spaces: library/library.json and one FLAC file per space; and the dry sounds
# they can be heard with (see library/README.md).
file(GLOB DRENCHED_LISTS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/library/library.json"
    "${CMAKE_SOURCE_DIR}/library/spots.json"
    "${CMAKE_SOURCE_DIR}/library/spaces.json")
file(GLOB DRENCHED_RECORDINGS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/library/ir/*.flac"
    "${CMAKE_SOURCE_DIR}/library/sounds/*.flac")

# The scene recognition model Describe a room looks at photographs with (library/scene/README.md).
set(DRENCHED_SCENE_MODEL "${CMAKE_SOURCE_DIR}/library/scene/places365.drsn")

if(DRENCHED_CONTENT_IN_FILES)
    set(contentFiles ${DRENCHED_RECORDINGS} ${DRENCHED_PICTURES} "${DRENCHED_SCENE_MODEL}")

    # One folder for them all, so no two may have the same name.
    list(TRANSFORM contentFiles REPLACE "^.*/" "" OUTPUT_VARIABLE contentNames)
    set(differentNames ${contentNames})
    list(REMOVE_DUPLICATES differentNames)
    list(LENGTH contentNames howManyNames)
    list(LENGTH differentNames howManyDifferent)
    if(NOT howManyNames EQUAL howManyDifferent)
        message(FATAL_ERROR "Two recordings or pictures have the same file name.")
    endif()

    # The names, so that the plugin can tell when some are missing.
    list(TRANSFORM contentNames REPLACE "^(.+)$" "    \"\\1\",\n" OUTPUT_VARIABLE contentLines)
    list(JOIN contentLines "" contentLines)
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/content/ContentNames.h" @ONLY CONTENT
"// Made by source/plugin/CMakeLists.txt: the files in the folder Content.
#pragma once

inline constexpr const char* contentNames[] =
{
@contentLines@};
")

    # The folder itself, with a word for whoever comes across it.
    set(contentFolder "${CMAKE_CURRENT_BINARY_DIR}/content/Content")
    set(contentReady "${CMAKE_CURRENT_BINARY_DIR}/content/ready")
    list(APPEND contentFiles "${CMAKE_SOURCE_DIR}/packaging/macos/About this folder.txt")
    add_custom_command(OUTPUT "${contentReady}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${contentFolder}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${contentFolder}"
        COMMAND "${CMAKE_COMMAND}" -E copy ${contentFiles} "${contentFolder}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${contentReady}"
        DEPENDS ${contentFiles}
        VERBATIM)
    add_custom_target(drenched_content DEPENDS "${contentReady}")
else()
    list(APPEND DRENCHED_UI_FILES ${DRENCHED_PICTURES})
    list(APPEND DRENCHED_LISTS ${DRENCHED_RECORDINGS} "${DRENCHED_SCENE_MODEL}")
endif()

juce_add_binary_data(DrenchedUI
    NAMESPACE DrenchedUI
    HEADER_NAME DrenchedUI.h
    SOURCES ${DRENCHED_UI_FILES})

set_target_properties(DrenchedUI PROPERTIES POSITION_INDEPENDENT_CODE ON)

juce_add_binary_data(DrenchedLibrary
    NAMESPACE DrenchedLibrary
    HEADER_NAME DrenchedLibrary.h
    SOURCES ${DRENCHED_LISTS})

set_target_properties(DrenchedLibrary PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Which build this is, so testers' bug reports and installers can be told apart while
# the version stays the same between beta drops. CI numbers each run (GITHUB_RUN_NUMBER);
# a local build has no number. The commit is read when CMake configures.
set(DRENCHED_BUILD_NUMBER "$ENV{GITHUB_RUN_NUMBER}" CACHE STRING "Build number (CI run), empty for a local build")
if(NOT DRENCHED_BUILD_NUMBER MATCHES "^[0-9]*$")
    message(FATAL_ERROR "DRENCHED_BUILD_NUMBER must be a whole number, not ${DRENCHED_BUILD_NUMBER}")
endif()
set(DRENCHED_COMMIT "unknown")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE gitCommit OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE gitResult ERROR_QUIET)
    if(gitResult EQUAL 0 AND gitCommit MATCHES "^[0-9a-f]+$")
        set(DRENCHED_COMMIT "${gitCommit}")
    endif()
endif()
# CFBundleVersion on macOS is the build number when there is one.
if(DRENCHED_BUILD_NUMBER)
    set(drenchedBundleVersion BUILD_VERSION "${DRENCHED_BUILD_NUMBER}")
endif()

# The icon, drawn for each system by tools/draw_icon.mjs.
if(APPLE)
    set(drenchedIcon "${CMAKE_SOURCE_DIR}/packaging/icon/mac")
else()
    set(drenchedIcon "${CMAKE_SOURCE_DIR}/packaging/icon/window")
endif()

juce_add_plugin(Drenched
    PRODUCT_NAME "Drenched"
    COMPANY_NAME "Drenched"
    BUNDLE_ID "com.drenched.drenched"
    ICON_BIG "${drenchedIcon}.png"
    ICON_SMALL "${drenchedIcon}-small.png"
    PLUGIN_MANUFACTURER_CODE Drnc
    PLUGIN_CODE Drn1
    FORMATS ${DRENCHED_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    # macOS gives the standalone app no input without a reason to show the person
    # (and may quit it); plug-ins use their host's permission.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Drenched plays your input through the reverb, and records rooms when you capture one."
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE
    NEEDS_CURL TRUE
    VST3_CATEGORIES Fx Reverb
    AU_MAIN_TYPE kAudioUnitType_Effect
    AAX_CATEGORY AAX_ePlugInCategory_Reverb
    ${drenchedBundleVersion}
    COPY_PLUGIN_AFTER_BUILD FALSE)

# The icon file JUCE makes for a Mac holds just those two pictures, and the small one under a type
# (icp6) that macOS shows as coloured noise in the Dock. Ours, with every size, takes its place.
if(APPLE)
    get_target_property(macIcon Drenched JUCE_ICON_FILE)
    configure_file("${CMAKE_SOURCE_DIR}/packaging/icon/mac.icns" "${macIcon}" COPYONLY)
endif()

# Only the bug report needs these, so a new commit recompiles one file, not the plug-in.
set_source_files_properties(PluginProcessor.cpp PROPERTIES COMPILE_DEFINITIONS
    "DRENCHED_BUILD_NUMBER=\"${DRENCHED_BUILD_NUMBER}\";DRENCHED_COMMIT=\"${DRENCHED_COMMIT}\"")

target_sources(Drenched PRIVATE
    AppAudio.cpp
    AppDesk.cpp
    AppSession.cpp
    AppWindow.cpp
    Content.cpp
    CrashReports.cpp
    DisplayWindow.cpp
    DrySounds.cpp
    Library.cpp
    LicenceManager.cpp
    HostKeys.cpp
    PageMessages.cpp
    PluginProcessor.cpp
    PluginEditor.cpp
    ExportedIr.cpp
    OwnFiles.cpp
    OwnPicture.cpp
    Photo.cpp
    Presets.cpp
    RecordedCapture.cpp
    ReadyMade.cpp
    SettingsHistory.cpp
    SoundCheck.cpp
    RecordingCache.cpp
    ReportSender.cpp
    RigState.cpp
    SplitFiles.cpp
    NewerSpaces.cpp
    Spots.cpp
    WebView.cpp
    WindowShape.cpp)

if(APPLE)
    target_sources(Drenched PRIVATE InterfacePage.mm TitleBar.mm)
else()
    target_sources(Drenched PRIVATE InterfacePage.cpp TitleBar.cpp)
endif()

target_compile_definitions(Drenched PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(DRENCHED_CONTENT_IN_FILES)
    set_source_files_properties(Content.cpp PROPERTIES
        COMPILE_DEFINITIONS DRENCHED_CONTENT_IN_FILES=1
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/content")
    add_dependencies(Drenched drenched_content)
endif()

if(WIN32)
    # Chromium-based WebView2, linked statically (the loader), so the plugin needs no extra DLL.
    # Most Windows 10 and 11 PCs have the Evergreen runtime it talks to; without it the
    # window says how to get it (WebView.h), and so does the installer.
    target_compile_definitions(Drenched PUBLIC JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
endif()

# The activation server the plugin talks to. The local default suits development
# (npx wrangler dev in server/); release builds set the deployed address.
set(DRENCHED_LICENCE_SERVER "http://127.0.0.1:8787" CACHE STRING "Activation server address")
target_compile_definitions(Drenched PRIVATE DRENCHED_LICENCE_SERVER="${DRENCHED_LICENCE_SERVER}")

# Where Report a bug sends reports: the relay (server/reports/relay.mjs, or the activation
# server's /v1/report), which emails them on. The address they are emailed to is only on
# that server, never in the plugin.
set(DRENCHED_REPORT_SERVER "https://simonlowes.cloud" CACHE STRING "Bug report relay address")
if(NOT DRENCHED_REPORT_SERVER MATCHES "^https?://[^/]+$")
    message(FATAL_ERROR "DRENCHED_REPORT_SERVER must be an address like https://example.com, not ${DRENCHED_REPORT_SERVER}")
endif()
set_property(SOURCE ReportSender.cpp APPEND PROPERTY COMPILE_DEFINITIONS "DRENCHED_REPORT_SERVER=\"${DRENCHED_REPORT_SERVER}\"")

# Moving a mic group a little way from a recorded room's captured spot (its Across and
# Along there; see modelSpotTwin() in the engine). Off in every build, betas included,
# until a patent attorney has cleared it against a patent on moving the listener in a recorded room
# (EP4158911). Off, a group at a captured spot only turns, as it always has.
option(DRENCHED_LISTENER_MOVE "Let mic groups move at a recorded room's captured spot (held until a patent attorney clears it)" OFF)
target_compile_definitions(Drenched PRIVATE DRENCHED_LISTENER_MOVE=$<BOOL:${DRENCHED_LISTENER_MOVE}>)

# Beta builds, for testers before sales start, have no trial or licence check.
# Release builds turn this off.
option(DRENCHED_BETA "Beta build: no trial or licence check" ON)
target_compile_definitions(Drenched PRIVATE DRENCHED_BETA=$<BOOL:${DRENCHED_BETA}>)

# A release build checks licences, so it must not ship the development setup: the test
# signing key (its private seed is public in tests/ and server/test) would let anyone make
# licence codes, and the local server address would make activation fail everywhere.
# DRENCHED_ALLOW_TEST_LICENCE lets a developer try a release build against npx wrangler dev.
option(DRENCHED_ALLOW_TEST_LICENCE "Allow a release build with the test key and a local server" OFF)
if(NOT DRENCHED_BETA AND NOT DRENCHED_ALLOW_TEST_LICENCE)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../licence/src/Licence.cpp" licenceSource)
    # Whatever the spelling (testKey (), drenched::testKey()...): any mention of testKey
    # between the markers is the test key.
    string(FIND "${licenceSource}" "// BEGIN SERVER KEY" keyStart)
    string(FIND "${licenceSource}" "// END SERVER KEY" keyEnd)
    set(usesTestKey ON)
    if(keyStart GREATER -1 AND keyEnd GREATER keyStart)
        math(EXPR keyLength "${keyEnd} - ${keyStart}")
        string(SUBSTRING "${licenceSource}" ${keyStart} ${keyLength} serverKeyBlock)
        string(FIND "${serverKeyBlock}" "testKey" testKeyAt)
        if(testKeyAt EQUAL -1)
            set(usesTestKey OFF)
        endif()
    endif()
    if(usesTestKey)
        message(FATAL_ERROR "Release build (DRENCHED_BETA=OFF) still uses the test licence key: "
                            "run server/scripts/make-keys.mjs to write the production key into Licence.cpp.")
    endif()
    if(NOT DRENCHED_LICENCE_SERVER MATCHES "^https://")
        message(FATAL_ERROR "Release build (DRENCHED_BETA=OFF) needs DRENCHED_LICENCE_SERVER set to the "
                            "deployed https:// address, not ${DRENCHED_LICENCE_SERVER}.")
    endif()
elseif(NOT DRENCHED_BETA)
    message(WARNING "Release build allowed with the test licence key or a local server: never ship it.")
endif()

target_link_libraries(Drenched
    PRIVATE
        drenched_engine
        drenched_licence
        DrenchedLibrary
        DrenchedUI
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
        juce::juce_gui_extra
        ${CMAKE_DL_LIBS}
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The standalone app's own class, in place of the one JUCE makes (see StandaloneApp.cpp).
if(TARGET Drenched_Standalone)
    target_sources(Drenched_Standalone PRIVATE StandaloneApp.cpp)
    target_compile_definitions(Drenched_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    if(APPLE)
        target_sources(Drenched_Standalone PRIVATE MicrophonePermission.mm)
        target_link_libraries(Drenched_Standalone PRIVATE "-framework AVFoundation")
    endif()
endif()

if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    # The 32-bit standalone app gets 4 GB of address space on 64-bit Windows, not 2.
    # (A plug-in gets whatever its host was linked with.)
    target_link_options(Drenched_Standalone PRIVATE /LARGEADDRESSAWARE)
endif()

if(DRENCHED_BUILD_CLAP)
    clap_juce_extensions_plugin(TARGET Drenched
        CLAP_ID "com.drenched.drenched"
        CLAP_FEATURES audio-effect reverb stereo surround)
endif()

# The files each format finds inside itself, or beside itself where it isn't a bundle.
if(DRENCHED_CONTENT_IN_FILES)
    foreach(format IN ITEMS VST3 AU AAX CLAP Standalone)
        if(TARGET Drenched_${format})
            if(APPLE)
                set(contentOfFormat "$<TARGET_BUNDLE_CONTENT_DIR:Drenched_${format}>/Resources/Content")
            else()
                set(contentOfFormat "$<TARGET_FILE_DIR:Drenched_${format}>/Content")
            endif()
            add_custom_command(TARGET Drenched_${format} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E rm -rf "${contentOfFormat}"
                COMMAND "${CMAKE_COMMAND}" -E copy_directory "${contentFolder}" "${contentOfFormat}"
                VERBATIM)
            set_property(TARGET Drenched_${format} APPEND PROPERTY LINK_DEPENDS "${contentReady}")
        endif()
    endforeach()
endif()

# Every macOS bundle signed (ad hoc until there is a Developer ID). JUCE signs only the
# VST3, and before it writes the VST3's moduleinfo.json, which breaks that seal; the
# Audio Unit, CLAP and app it leaves unsigned. Signed again here, last, wherever the
# signature doesn't check out (.github/workflows/build.yml checks the installed bundles).
if(APPLE)
    foreach(format IN ITEMS VST3 AU CLAP Standalone)
        if(TARGET Drenched_${format})
            add_custom_command(TARGET Drenched_${format} POST_BUILD
                COMMAND sh -c "codesign --verify \"$0\" 2>/dev/null || codesign --force --sign - \"$0\"" "$<TARGET_BUNDLE_DIR:Drenched_${format}>"
                VERBATIM)
        endif()
    endforeach()
endif()
