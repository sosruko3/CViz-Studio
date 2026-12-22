# Cross-platform CMake finder for QScintilla (Qt 6)
# Exposes imported target: QScintilla::Qt6

find_path(QSCINTILLA_QT6_INCLUDE_DIR
  NAMES Qsci/qsciscintilla.h
  HINTS /opt/homebrew/include /opt/homebrew/opt/qscintilla2/include /usr/local/include
  PATH_SUFFIXES qt6 qt6/Qsci
)

find_library(QSCINTILLA_QT6_LIBRARY
  NAMES qscintilla2_qt6 qscintilla2-qt6 qscintilla2_qt6d
  HINTS /opt/homebrew/lib /opt/homebrew/opt/qscintilla2/lib /usr/local/lib
)

set(_qsci_fail_msg
  "QScintilla (Qt6) development package not found. Install for your OS:\n  Fedora/RHEL: sudo dnf install qscintilla-qt6-devel\n  Ubuntu/Deb: sudo apt install libqscintilla2-qt6-dev\n  Arch Linux: sudo pacman -S qscintilla-qt6\n  macOS (Brew): brew install qscintilla2\n  Windows MSYS2: pacman -S mingw-w64-ucrt-x86_64-qscintilla-qt6"
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(QScintillaQt6
  REQUIRED_VARS QSCINTILLA_QT6_LIBRARY QSCINTILLA_QT6_INCLUDE_DIR
  FAIL_MESSAGE "${_qsci_fail_msg}"
)

if(QScintillaQt6_FOUND AND NOT TARGET QScintilla::Qt6)
  add_library(QScintilla::Qt6 UNKNOWN IMPORTED)
  set_target_properties(QScintilla::Qt6 PROPERTIES
    IMPORTED_LOCATION "${QSCINTILLA_QT6_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${QSCINTILLA_QT6_INCLUDE_DIR}"
  )
endif()

mark_as_advanced(QSCINTILLA_QT6_INCLUDE_DIR QSCINTILLA_QT6_LIBRARY)
