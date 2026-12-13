# SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>
#
# SPDX-License-Identifier: LGPL-3.0-or-later

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (BUILD_SHARED_LIBS)
    add_compile_definitions(elisaLib_EXPORTS)
endif()

add_library(elisaTrack OBJECT
    trackrestoredata.cpp
    trackutils.cpp
    tracknotifier.cpp
    track.cpp
    unresolvedtrack.cpp
    pendingcontainertrack.cpp
    trackprovider.cpp
    abstracttrackresolver.cpp
    trackresolver.cpp
    database/databasetrack.cpp
    database/radiotrack.cpp
    database/databasetrackbridge.cpp
    database/databasetrackprovider.cpp
    database/radiotrackprovider.cpp
    file/filetrack.cpp
    file/filetrackprovider.cpp
)
target_include_directories(elisaTrack
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${elisa_SOURCE_DIR}/src
        ${elisa_BINARY_DIR}/src
        ${elisa_BINARY_DIR}
)
target_link_libraries(elisaTrack
    PUBLIC
        Qt::Core
        Qt::Qml
        QCoro6::Core
    PRIVATE
        Qt::Sql
        Qt::Concurrent
        KF6::I18n
)
