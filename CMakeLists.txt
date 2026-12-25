cmake_minimum_required(VERSION 3.22)
project(cviz-studio VERSION 1.1.0 LANGUAGES C CXX)

# Default to RelWithDebInfo for single-config generators (Ninja / Make) if unspecified
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "Build type (Debug, Release, RelWithDebInfo, MinSizeRel)" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "RelWithDebInfo" "MinSizeRel")
  message(STATUS "CMAKE_BUILD_TYPE not specified; defaulting to ${CMAKE_BUILD_TYPE}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

set(CVIZ_ENABLE_SANITIZERS "AUTO" CACHE STRING "Enable ASan + UBSan on Unix (GCC/Clang): AUTO (Debug only), ON, or OFF")
set_property(CACHE CVIZ_ENABLE_SANITIZERS PROPERTY STRINGS "AUTO" "ON" "OFF")
option(CVIZ_ENABLE_LTO "Enable Link-Time Optimization (IPO/LTO) in Release builds" ON)
option(CVIZ_NATIVE_OPT "Enable -march=native in Release builds (non-portable, local CPU only)" OFF)
option(CVIZ_PORTABLE_RPATH "Embed $ORIGIN/lib RPATH on Linux for portable .tar.gz bundles" OFF)

include(GNUInstallDirs)

if(CVIZ_ENABLE_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT _cviz_ipo_supported OUTPUT _cviz_ipo_err)
  if(_cviz_ipo_supported)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    message(STATUS "Release LTO (IPO): enabled")
  else()
    message(STATUS "Release LTO (IPO): unavailable (${_cviz_ipo_err})")
  endif()
endif()

# Shared compiler & linker flags across all cviz targets
add_library(cviz_build_options INTERFACE)

if(MSVC)
  target_compile_options(cviz_build_options INTERFACE
    /W4 /permissive- /utf-8
    $<$<CONFIG:Debug>:/Od /Zi /RTC1>
    $<$<CONFIG:Release>:/O2 /DNDEBUG>
    $<$<CONFIG:RelWithDebInfo>:/O2 /Zi /DNDEBUG>
  )
else()
  # Strict warnings across all configurations
  target_compile_options(cviz_build_options INTERFACE
    -Wall -Wextra -Wpedantic
    -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual -Wformat=2
  )

  # Debug: full DWARF-3/macro debug info, zero optimization, frame pointers, libstdc++ bounds checks
  target_compile_options(cviz_build_options INTERFACE
    $<$<CONFIG:Debug>:-O0 -g3 -fno-omit-frame-pointer -D_GLIBCXX_ASSERTIONS>
  )

  # RelWithDebInfo: fast optimized binary with debug symbols & frame pointers for profiling/backtraces
  target_compile_options(cviz_build_options INTERFACE
    $<$<CONFIG:RelWithDebInfo>:-O2 -g -DNDEBUG -fno-omit-frame-pointer>
  )

  # Release: maximum portable optimization, hidden symbol visibility, dead-code section pruning
  target_compile_options(cviz_build_options INTERFACE
    $<$<CONFIG:Release>:-O3 -DNDEBUG -fvisibility=hidden -ffunction-sections -fdata-sections>
  )
  if(CVIZ_NATIVE_OPT)
    target_compile_options(cviz_build_options INTERFACE $<$<CONFIG:Release>:-march=native>)
  endif()
  # MinGW GCC/Clang uses GNU ld, so enable --gc-sections alongside -ffunction-sections/-fdata-sections.
  if((UNIX AND NOT APPLE) OR MINGW)
    target_link_options(cviz_build_options INTERFACE $<$<CONFIG:Release>:-Wl,--gc-sections>)
  elseif(APPLE)
    target_link_options(cviz_build_options INTERFACE $<$<CONFIG:Release>:-Wl,-dead_strip>)
  endif()

  # Sanitizers (ASan + UBSan) on Unix GCC/Clang
  string(TOUPPER "${CVIZ_ENABLE_SANITIZERS}" _cviz_san_mode)
  if(UNIX AND _cviz_san_mode STREQUAL "AUTO")
    target_compile_options(cviz_build_options INTERFACE
      $<$<CONFIG:Debug>:-fsanitize=address,undefined -fno-sanitize-recover=all>
    )
    target_link_options(cviz_build_options INTERFACE
      $<$<CONFIG:Debug>:-fsanitize=address,undefined>
    )
    message(STATUS "Sanitizers (ASan + UBSan): AUTO (enabled in Debug)")
  elseif(UNIX AND CVIZ_ENABLE_SANITIZERS)
    target_compile_options(cviz_build_options INTERFACE
      -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
    )
    target_link_options(cviz_build_options INTERFACE
      -fsanitize=address,undefined
    )
    message(STATUS "Sanitizers (ASan + UBSan): ON (forced for ${CMAKE_BUILD_TYPE})")
  else()
    message(STATUS "Sanitizers (ASan + UBSan): OFF")
  endif()
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Svg)
find_package(QScintillaQt6 REQUIRED)

# Layer 1: Pure C++20 core (zero Qt headers)
add_library(cviz_core STATIC
  src/core/TraceModel.hpp
  src/core/ITracer.hpp
  src/core/ColorRules.hpp
  src/core/ColorRules.cpp
  src/core/DirectivesParser.hpp
  src/core/DirectivesParser.cpp
  src/core/LayoutHelpers.hpp
  src/core/LayoutEngine.hpp
  src/core/LayoutEngine.cpp
  src/core/VirtualSceneBuilder.hpp
  src/core/VirtualSceneBuilder.cpp
  src/core/AsmParser.hpp
  src/core/AsmParser.cpp
  src/core/StructXRay.hpp
  src/core/StructXRay.cpp
  src/core/CostAnalyzer.hpp
  src/core/CostAnalyzer.cpp
  src/core/TraceHistoryAnalyzer.hpp
  src/core/TraceHistoryAnalyzer.cpp
  src/core/TimelineChapterAnalyzer.hpp
  src/core/TimelineChapterAnalyzer.cpp
  src/core/IslandPlacementEngine.hpp
  src/core/IslandPlacementEngine.cpp
)
target_include_directories(cviz_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(cviz_core PUBLIC cxx_std_20)
target_link_libraries(cviz_core PRIVATE cviz_build_options)

# Layer 2: Qt6::Core backend services
add_library(cviz_backend STATIC
  src/backend/AppPaths.hpp
  src/backend/AppPaths.cpp
  src/backend/ColorContrast.hpp
  src/backend/ThemeManager.hpp
  src/backend/ThemeManager.cpp
  src/backend/CompilerRunner.hpp
  src/backend/CompilerRunner.cpp
  src/backend/TraceJsonParser.hpp
  src/backend/TraceJsonParser.cpp
  src/backend/GdbPythonTracer.hpp
  src/backend/GdbPythonTracer.cpp
  src/backend/LldbPythonTracer.hpp
  src/backend/LldbPythonTracer.cpp
  src/backend/TraceController.hpp
  src/backend/TraceController.cpp
  src/backend/StarterTemplates.hpp
  src/backend/StarterTemplates.cpp
  src/backend/WorkspaceManager.hpp
  src/backend/WorkspaceManager.cpp
  src/backend/WorldManager.hpp
  src/backend/WorldManager.cpp
)
target_include_directories(cviz_backend PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(cviz_backend PUBLIC cviz_core Qt6::Core PRIVATE cviz_build_options)

# Vendored Tree-sitter runtime + C/C++ grammars (pure C11, compiled warning-free without ASan/IPO)
add_library(cviz_treesitter STATIC
  third_party/tree-sitter/runtime/src/lib.c
  third_party/tree-sitter/c/src/parser.c
  third_party/tree-sitter/cpp/src/parser.c
  third_party/tree-sitter/cpp/src/scanner.c
)
target_include_directories(cviz_treesitter
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter/runtime/include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tree-sitter/runtime/src"
)
set_target_properties(cviz_treesitter PROPERTIES
  AUTOMOC OFF
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  INTERPROCEDURAL_OPTIMIZATION OFF
)
if(APPLE)
  target_compile_definitions(cviz_treesitter PRIVATE _DARWIN_C_SOURCE)
elseif(UNIX)
  target_compile_definitions(cviz_treesitter PRIVATE _POSIX_C_SOURCE=200112L _DEFAULT_SOURCE)
endif()
if(MSVC)
  target_compile_options(cviz_treesitter PRIVATE /w /O2)
else()
  target_compile_options(cviz_treesitter PRIVATE -w -O2)
endif()

# Layer 3: Qt6::Widgets + QScintilla UI library + Desktop App
add_library(cviz_ui STATIC
  src/ui/AppSettingsStore.hpp
  src/ui/AppSettingsStore.cpp
  src/ui/ShortcutManager.hpp
  src/ui/ShortcutManager.cpp
  src/ui/IconFactory.hpp
  src/ui/IconFactory.cpp
  src/ui/InlineNameEditor.hpp
  src/ui/InlineNameEditor.cpp
  src/ui/CodeHeaderBar.hpp
  src/ui/CodeHeaderBar.cpp
  src/ui/IslandActionStrip.hpp
  src/ui/IslandActionStrip.cpp
  src/ui/IslandMiniPlayer.hpp
  src/ui/IslandMiniPlayer.cpp
  src/ui/WingShellWidget.hpp
  src/ui/WingShellWidget.cpp
  src/ui/WingOverlayManager.hpp
  src/ui/WingOverlayManager.cpp
  src/ui/CanvasSelectionHud.hpp
  src/ui/CanvasSelectionHud.cpp
  src/ui/PerfOverlayWidget.hpp
  src/ui/PerfOverlayWidget.cpp
  src/ui/SmoothAnimator.hpp
  src/ui/WorldMinimapWidget.hpp
  src/ui/WorldMinimapWidget.cpp
  src/ui/WorldCanvasView.hpp
  src/ui/WorldCanvasView.cpp
  src/ui/DsIslandItem.hpp
  src/ui/DsIslandItem.cpp
  src/ui/GhostIslandItem.hpp
  src/ui/IslandEdgeRenderer.hpp
  src/ui/IslandEdgeRenderer.cpp
  src/ui/NodeCardItem.hpp
  src/ui/NodeCardItem.cpp
  src/ui/CxxCodeEditor.hpp
  src/ui/CxxCodeEditor.cpp
  src/ui/TreeSitterCppLexer.hpp
  src/ui/TreeSitterCppLexer.cpp
  src/ui/FindReplaceBar.hpp
  src/ui/FindReplaceBar.cpp
  src/ui/CodeEditorDock.hpp
  src/ui/CodeEditorDock.cpp
  src/ui/CallStackDock.hpp
  src/ui/CallStackDock.cpp
  src/ui/ConsoleVarsDock.hpp
  src/ui/ConsoleVarsDock.cpp
  src/ui/AsmFormatHelper.hpp
  src/ui/AsmDock.hpp
  src/ui/AsmDock.cpp
  src/ui/StructXRayDock.hpp
  src/ui/StructXRayDock.cpp
  src/ui/RegistersDock.hpp
  src/ui/RegistersDock.cpp
  src/ui/SettingsDialog.hpp
  src/ui/SettingsDialog.cpp
  src/ui/NewFileDialog.hpp
  src/ui/NewFileDialog.cpp
)
target_include_directories(cviz_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(cviz_ui PUBLIC cviz_backend Qt6::Widgets QScintilla::Qt6 PRIVATE Qt6::Svg cviz_treesitter cviz_build_options)

# Normalize to forward slashes so C++ string literals never get backslash escapes on Windows shells.
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}" _cviz_src_dir)

add_executable(cviz-studio
  src/main.cpp
  src/ui/MainWindow.hpp
  src/ui/MainWindow.cpp
  src/ui/MainWindowSelection.cpp
  src/ui/MainWindowWorld.cpp
)
target_link_libraries(cviz-studio PRIVATE cviz_ui cviz_build_options)
target_compile_definitions(cviz-studio PRIVATE
  CVIZ_SOURCE_DIR="${_cviz_src_dir}"
  CVIZ_VERSION="${PROJECT_VERSION}"
)
if(WIN32)
  target_sources(cviz-studio PRIVATE resources/cviz-studio.rc)
  # Suppress the console popup on double-click (-mwindows); CLI --help output requires redirection.
  set_target_properties(cviz-studio PROPERTIES WIN32_EXECUTABLE ON)
endif()
if(UNIX AND NOT APPLE AND CVIZ_PORTABLE_RPATH)
  set_target_properties(cviz-studio PROPERTIES
    INSTALL_RPATH "$ORIGIN/lib"
    BUILD_WITH_INSTALL_RPATH ON
  )
endif()

# Install rules (supports /usr, /usr/local, or custom --prefix staging)
install(TARGETS cviz-studio
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/themes"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/cviz-studio"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/style.qss.in"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/cviz-studio/resources"
)
install(DIRECTORY
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons"
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/templates"
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/tracer"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/cviz-studio/resources"
)
if(UNIX AND NOT APPLE)
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/cviz-studio.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
  )
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/cviz-studio.png"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
  )
endif()

# Unit tests for pure C++20 core (CTest)
enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE cviz_core cviz_build_options)
add_test(NAME core_tests COMMAND core_tests)

# UI wing layout geometry & regression tests (offscreen QPA)
add_executable(layout_tests tests/layout_tests.cpp)
target_link_libraries(layout_tests PRIVATE cviz_ui cviz_build_options)
target_compile_definitions(layout_tests PRIVATE
  CVIZ_SOURCE_DIR="${_cviz_src_dir}"
)
add_test(NAME layout_tests COMMAND layout_tests)
set_tests_properties(layout_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Stress & 120Hz frame-budget benchmark (manual run: ./build/stress_bench)
add_executable(stress_bench tests/stress_bench.cpp)
target_link_libraries(stress_bench PRIVATE cviz_ui cviz_build_options)
target_compile_definitions(stress_bench PRIVATE
  CVIZ_SOURCE_DIR="${_cviz_src_dir}"
)

# Offscreen visual theme snapshot generator (QT_QPA_PLATFORM=offscreen ./build/theme_snapshots <out_dir>)
add_executable(theme_snapshots tests/theme_snapshots.cpp)
target_link_libraries(theme_snapshots PRIVATE cviz_ui cviz_build_options)
target_compile_definitions(theme_snapshots PRIVATE
  CVIZ_SOURCE_DIR="${_cviz_src_dir}"
)
