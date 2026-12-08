# SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>
#
# SPDX-License-Identifier: LGPL-3.0-or-later

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (BUILD_SHARED_LIBS)
    add_compile_definitions(elisaLib_EXPORTS)
endif()

# Core track abstractions and resolver: must remain isolated from database/ and file/ backends.
add_library(elisaTrackCore OBJECT
    trackrestoredata.cpp
    trackutils.cpp
    tracknotifier.cpp
    track.cpp
    unresolvedtrack.cpp
    pendingcontainertrack.cpp
    trackprovider.cpp
    abstracttrackresolver.cpp
    trackresolver.cpp
)
target_include_directories(elisaTrackCore
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${elisa_SOURCE_DIR}/src
        ${elisa_BINARY_DIR}/src
        ${elisa_BINARY_DIR}
)
target_link_libraries(elisaTrackCore
    PUBLIC
        Qt::Core
        Qt::Qml
        QCoro6::Core
    PRIVATE
        KF6::I18n
)

# Database and radio track providers: depends on elisaTrackCore and DatabaseInterface, never file/.
add_library(elisaTrackDatabase OBJECT
    database/databasetrack.cpp
    database/radiotrack.cpp
    database/databasetrackbridge.cpp
    database/databasetrackprovider.cpp
    database/radiotrackprovider.cpp
)
target_link_libraries(elisaTrackDatabase
    PUBLIC
        elisaTrackCore
    PRIVATE
        Qt::Sql
        KF6::I18n
)

# File-backed tracks and scanning provider: depends on elisaTrackCore and FileScanner, never database/.
add_library(elisaTrackFile OBJECT
    file/filetrack.cpp
    file/filetrackprovider.cpp
)
target_link_libraries(elisaTrackFile
    PUBLIC
        elisaTrackCore
    PRIVATE
        Qt::Concurrent
        KF6::I18n
)
