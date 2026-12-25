cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbEnsemblePlayer VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

# modules/fh-reverb-4d: unveränderte Kopie der Raum-Engine von FH Reverb 4D (Stand: modules/fh-reverb-4d/HERKUNFT.md)
pb_add_plugin(PbEnsemblePlayer
    NAME        "FH Ensemble Player"
    CODE        Enpl
    SYNTH
    PRO
    CATEGORIES  Instrument Sampler
    SOURCES     modules/fh-reverb-4d/Scene.cpp modules/fh-reverb-4d/Reverb3DDsp.cpp
                Source/Engine/SlotMidi.cpp Source/Engine/SamplePlayer.cpp Source/Engine/Stage.cpp Source/Engine/EnsembleEngine.cpp Source/Engine/EnsembleLink.cpp
                Source/View3d/Raster.cpp Source/View3d/Light.cpp Source/View3d/Players.cpp Source/View3d/Halls.cpp Source/View3d/StageRenderer.cpp
                Source/PluginScanner.cpp Source/KeepLoaded.cpp Source/Processor.cpp Source/Ui/Theme.cpp Source/Ui/StageCanvas.cpp Source/Ui/Editor.cpp
    STRINGS     Source/Strings.cpp)

# Überschrift-Schrift (Marcellus, SIL Open Font License) und die kleinen Saal-Bilder (aus dem eigenen 3D-Zeichner)
juce_add_binary_data(PbEnsemblePlayerAssets HEADER_NAME PlayerAssets.h NAMESPACE PlayerAssets
    SOURCES Resources/fonts/Marcellus-Regular.ttf
            Resources/ui/thumb-concert.jpg Resources/ui/thumb-auditorium.jpg Resources/ui/thumb-church.jpg Resources/ui/thumb-scoring.jpg
            Resources/ui/thumb-chamber.jpg Resources/ui/thumb-club.jpg Resources/ui/thumb-openair.jpg)
target_link_libraries(PbEnsemblePlayer PRIVATE PbEnsemblePlayerAssets juce::juce_audio_processors juce::juce_audio_formats)
target_compile_definitions(PbEnsemblePlayer PRIVATE JUCE_PLUGINHOST_VST3=1)
if(MSVC)
    target_compile_options(PbEnsemblePlayer PRIVATE /bigobj)
    # Bild: der Compiler darf Rechnungen umstellen (der Klang nicht)
    set_source_files_properties(Source/View3d/Raster.cpp Source/View3d/Light.cpp Source/View3d/Players.cpp Source/View3d/Halls.cpp
        Source/View3d/StageRenderer.cpp PROPERTIES COMPILE_OPTIONS "/fp:fast")
endif()

# Prüfprogramm für fremde VST3: eigener Prozess, liegt im Bundle unter Contents/Resources
juce_add_console_app(FhPluginScan PRODUCT_NAME "FhPluginScan")
target_sources(FhPluginScan PRIVATE Tools/PluginScan.cpp)
target_compile_definitions(FhPluginScan PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(FhPluginScan PRIVATE juce::juce_audio_processors_headless
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(FhPluginScan PRIVATE /utf-8)
endif()

add_dependencies(PbEnsemblePlayer_VST3 FhPluginScan)
add_custom_command(TARGET PbEnsemblePlayer_VST3 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:PbEnsemblePlayer_VST3>/../Resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:FhPluginScan>" "$<TARGET_FILE_DIR:PbEnsemblePlayer_VST3>/../Resources/$<TARGET_FILE_NAME:FhPluginScan>"
    VERBATIM)
if(APPLE)
    # die Signatur umfasst alle Dateien im Bundle: nach dem Hineinkopieren neu (ad hoc) signieren
    add_custom_command(TARGET PbEnsemblePlayer_VST3 POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:PbEnsemblePlayer_VST3>"
        VERBATIM)
endif()

# Testprogramm: Kern, Processor und Zustand; mit Argumenten auch echte VST3 im Slot (Tests/EnsembleTest.cpp).
# HostCheck lädt das gebaute Bundle wie eine DAW.
add_executable(PbEnsemblePlayerTest Tests/EnsembleTest.cpp)
add_executable(PbEnsemblePlayerShots Tools/Shots.cpp)
add_executable(PbEnsemblePlayerStageBench Tools/StageBench.cpp)
foreach(tool PbEnsemblePlayerTest PbEnsemblePlayerShots PbEnsemblePlayerStageBench)
    target_link_libraries(${tool} PRIVATE PbEnsemblePlayer)
    target_compile_definitions(${tool} PRIVATE $<TARGET_PROPERTY:PbEnsemblePlayer,COMPILE_DEFINITIONS>)
    target_include_directories(${tool} PRIVATE $<TARGET_PROPERTY:PbEnsemblePlayer,INCLUDE_DIRECTORIES>)
    target_compile_features(${tool} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${tool} PRIVATE /utf-8 /bigobj)
    endif()
endforeach()
add_dependencies(PbEnsemblePlayerTest FhPluginScan)
add_test(NAME PbEnsemblePlayerTest COMMAND PbEnsemblePlayerTest)

juce_add_console_app(PbEnsemblePlayerHostCheck PRODUCT_NAME "PbEnsemblePlayerHostCheck")
target_sources(PbEnsemblePlayerHostCheck PRIVATE Tests/HostCheck.cpp)
target_include_directories(PbEnsemblePlayerHostCheck PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/kit)
target_compile_definitions(PbEnsemblePlayerHostCheck PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(PbEnsemblePlayerHostCheck PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(PbEnsemblePlayerHostCheck PRIVATE /utf-8)
endif()

design_system_add_test()
