cmake_minimum_required(VERSION 3.21)
project(CoverFlow VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Network Concurrent Multimedia Qml Quick QuickControls2 Test)
qt_standard_project_setup()

find_package(PkgConfig REQUIRED)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswresample libavutil)

# Everything except main() lives in a static library so tests can link it.
add_library(coverflow_core STATIC
    src/core/Model.h
    src/core/LibraryScanner.h src/core/LibraryScanner.cpp
    src/core/LibraryStore.h src/core/LibraryStore.cpp
    src/core/Artwork.h src/core/Artwork.cpp
    src/core/Lyrics.h src/core/Lyrics.cpp
    src/core/MusicLookupClient.h src/core/MusicLookupClient.cpp
    src/core/Paths.h src/core/Paths.cpp
    src/core/Palette.h src/core/Palette.cpp
    src/core/TagWriter.h src/core/TagWriter.cpp
    src/core/ExtraArtwork.h src/core/ExtraArtwork.cpp
    src/core/MediaArt.h src/core/MediaArt.cpp
    src/core/AlbumScene.h src/core/AlbumScene.cpp
    src/core/LastFm.h src/core/LastFm.cpp
    src/core/MediaOrganizer.h src/core/MediaOrganizer.cpp
    src/core/DemoLibrary.h src/core/DemoLibrary.cpp
    src/audio/Decoder.h src/audio/Decoder.cpp
    src/audio/PlaybackEngine.h src/audio/PlaybackEngine.cpp
    src/audio/Player.h src/audio/Player.cpp
    src/audio/VisualizerSignal.h src/audio/VisualizerSignal.cpp
    src/audio/AnalogFX.h src/audio/AnalogFX.cpp
    src/core/Karaoke.h src/core/Karaoke.cpp src/core/KaraokeOnnx.cpp
)
target_include_directories(coverflow_core PUBLIC src)
target_include_directories(coverflow_core PRIVATE third_party/pocketfft)
qt_add_resources(coverflow_core "karaoke_catalog" PREFIX "/karaoke" BASE resources/karaoke
    FILES resources/karaoke/mdx-model-data.json)

# Karaoke runs UVR MDX models with ONNX Runtime. Point ONNXRUNTIME_ROOT at an unpacked
# release (github.com/microsoft/onnxruntime/releases); without it karaoke is off.
set(ONNXRUNTIME_ROOT "" CACHE PATH "Unpacked ONNX Runtime release for karaoke")
set(CF_ONNX_DLLS "")
if(ONNXRUNTIME_ROOT)
    find_library(ONNXRUNTIME_LIBRARY NAMES onnxruntime PATHS "${ONNXRUNTIME_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)
    add_library(cf_onnxruntime UNKNOWN IMPORTED)
    set_target_properties(cf_onnxruntime PROPERTIES
        IMPORTED_LOCATION "${ONNXRUNTIME_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_ROOT}/include")
    target_link_libraries(coverflow_core PUBLIC cf_onnxruntime)
    target_compile_definitions(coverflow_core PRIVATE COVERFLOW_HAS_ONNX)
    if(WIN32)
        # Windows ships an older onnxruntime.dll in System32, which wins over PATH:
        # put ours next to every program that uses it.
        file(GLOB CF_ONNX_DLLS "${ONNXRUNTIME_ROOT}/lib/*.dll")
    endif()
    message(STATUS "Karaoke: ONNX Runtime from ${ONNXRUNTIME_ROOT}")
else()
    message(STATUS "Karaoke: off (set ONNXRUNTIME_ROOT)")
endif()
function(cf_copy_onnx_dlls target)
    if(CF_ONNX_DLLS)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CF_ONNX_DLLS} $<TARGET_FILE_DIR:${target}>)
    endif()
endfunction()
target_link_libraries(coverflow_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Concurrent Qt6::Multimedia
    PkgConfig::TAGLIB PkgConfig::FFMPEG)
if(WIN32)
    target_link_libraries(coverflow_core PUBLIC advapi32)
    # windows.h must not define min/max macros over std::min/std::max.
    target_compile_definitions(coverflow_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
target_compile_definitions(coverflow_core PUBLIC COVERFLOW_VERSION="${PROJECT_VERSION}")

qt_add_executable(CoverFlow WIN32
    src/main.cpp
    src/ui/AppController.h src/ui/AppController.cpp
    src/ui/AlbumModel.h src/ui/AlbumModel.cpp
    src/ui/ArtworkImageProvider.h src/ui/ArtworkImageProvider.cpp
    src/ui/VisualizerItem.h src/ui/VisualizerItem.cpp
    src/ui/MediaControls.h src/ui/MediaControls.cpp
    src/ui/KaraokeController.h src/ui/KaraokeController.cpp
)
if(WIN32)
    target_sources(CoverFlow PRIVATE packaging/coverflow.rc)
    # System Media Transport Controls through C++/WinRT.
    target_link_libraries(CoverFlow PRIVATE windowsapp)
endif()

set_source_files_properties(qml/Theme.qml qml/Glyphs.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# Serve QML files from the module root so they see the module's singletons.
file(GLOB CF_QML_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} qml/*.qml)
foreach(f ${CF_QML_FILES})
    get_filename_component(n ${f} NAME)
    set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${n})
endforeach()

# Qt 6.4's qmlcachegen miscompiles some inline-component lookups (the app hangs at load).
set(CF_QML_EXTRA)
if(Qt6_VERSION VERSION_LESS 6.5)
    set(CF_QML_EXTRA NO_CACHEGEN)
endif()
qt_add_qml_module(CoverFlow
    ${CF_QML_EXTRA}
    URI CoverFlow
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
        qml/Main.qml
        qml/CoverFlowView.qml
        qml/AlbumGridView.qml
        qml/AlbumDetail.qml
        qml/PlaybackBar.qml
        qml/AlbumViewWindow.qml
        qml/LyricsPanel.qml
        qml/FindLyricsDialog.qml
        qml/FindArtworkDialog.qml
        qml/QueuePanel.qml
        qml/EditAlbumDialog.qml
        qml/EditTrackDialog.qml
        qml/AlbumAppearanceDialog.qml
        qml/VisualizerWindow.qml
        qml/KaraokeWindow.qml
        qml/SettingsWindow.qml
        qml/SeekBar.qml
        qml/TransportControls.qml
        qml/NowPlayingBars.qml
        qml/MarqueeText.qml
        qml/Theme.qml
        qml/Glyphs.qml
    RESOURCES
        resources/icon-256.png
)

# MilkDrop presets through projectM 4 (vcpkg on Windows; optional elsewhere).
find_package(projectM4 CONFIG QUIET)
if(projectM4_FOUND)
    find_package(Qt6 REQUIRED COMPONENTS OpenGL)
    target_sources(CoverFlow PRIVATE src/ui/MilkDropWindow.h src/ui/MilkDropWindow.cpp)
    target_link_libraries(CoverFlow PRIVATE libprojectM::projectM Qt6::OpenGL)
    target_compile_definitions(CoverFlow PRIVATE COVERFLOW_HAS_PROJECTM)
    if(WIN32)
        find_package(GLEW REQUIRED)
        target_sources(CoverFlow PRIVATE src/ui/MilkDropGlew.cpp)
        target_link_libraries(CoverFlow PRIVATE GLEW::GLEW)
        target_compile_definitions(CoverFlow PRIVATE COVERFLOW_PROJECTM_GLEW)
    endif()
    file(GLOB CF_PRESETS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} resources/presets/*.milk)
    qt_add_resources(CoverFlow "milkdrop_presets" PREFIX "/presets" BASE resources/presets FILES ${CF_PRESETS})
    message(STATUS "MilkDrop visualizer: projectM ${projectM4_VERSION}")
else()
    message(STATUS "MilkDrop visualizer: off (projectM 4 not found)")
endif()

set_target_properties(CoverFlow PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
target_link_libraries(CoverFlow PRIVATE coverflow_core Qt6::Quick Qt6::QuickControls2 Qt6::Qml)
cf_copy_onnx_dlls(CoverFlow)

include(GNUInstallDirs)
install(TARGETS CoverFlow BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

enable_testing()
add_subdirectory(tests)
