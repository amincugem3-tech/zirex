# Linux x86_64 -> Windows 11 x64 (GNU UCRT, MSYS2 ucrt64 libraries).
include_guard(GLOBAL)
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(ZIREX_WINDOWS_CROSS ON)
if(NOT DEFINED ENV{WIN_HOME})
    message(FATAL_ERROR "Set WIN_HOME to the directory containing tc/ and ucrt64/")
endif()
set(_triplet "$ENV{WIN_HOME}/tc/usr/bin/x86_64-w64-mingw32ucrt")
set(CMAKE_C_COMPILER "${_triplet}-gcc")
set(CMAKE_CXX_COMPILER "${_triplet}-g++")
set(CMAKE_RC_COMPILER "${_triplet}-windres")
set(_ucrt "$ENV{WIN_HOME}/ucrt64")
set(CMAKE_FIND_ROOT_PATH "${_ucrt}" "$ENV{WIN_HOME}/tc/usr/x86_64-w64-mingw32ucrt")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(OpenCASCADE_INCLUDE_DIR "${_ucrt}/include/opencascade")
set(OpenCASCADE_LIBRARY_DIR "${_ucrt}/lib")
foreach(_m Core Gui Widgets)
    add_library(Qt6::${_m} UNKNOWN IMPORTED GLOBAL)
    set_target_properties(Qt6::${_m} PROPERTIES
        IMPORTED_LOCATION "${_ucrt}/lib/libQt6${_m}.dll.a"
        INTERFACE_INCLUDE_DIRECTORIES "${_ucrt}/include/qt6;${_ucrt}/include/qt6/Qt${_m}")
endforeach()
target_link_libraries(Qt6::Gui INTERFACE Qt6::Core)
target_link_libraries(Qt6::Widgets INTERFACE Qt6::Gui)
add_library(SQLite::SQLite3 UNKNOWN IMPORTED GLOBAL)
set_target_properties(SQLite::SQLite3 PROPERTIES
    IMPORTED_LOCATION "${_ucrt}/lib/libsqlite3.dll.a"
    INTERFACE_INCLUDE_DIRECTORIES "${_ucrt}/include")
# OCCT 7.9 header inlines use M_PI under strict C++20 as well.
add_compile_definitions(_USE_MATH_DEFINES)
