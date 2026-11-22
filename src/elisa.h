/*
   SPDX-FileCopyrightText: 2026 (c) Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"

#include <QMetaType>
#include <QQmlEngine>

namespace Elisa
{

Q_NAMESPACE_EXPORT(ELISALIB_EXPORT)

QML_NAMED_ELEMENT(Elisa)

enum class PlaybackState {
    StoppedState = 0,
    PlayingState = 1,
    PausedState = 2,
};

Q_ENUM_NS(PlaybackState)

enum class MediaStatus {
    NoMedia = 0,
    LoadingMedia = 1,
    LoadedMedia = 2,
    BufferingMedia = 3,
    StalledMedia = 4,
    BufferedMedia = 5,
    EndOfMedia = 6,
    InvalidMedia = 7,
};

Q_ENUM_NS(MediaStatus)

enum class Error {
    NoError = 0,
    ResourceError = 1,
    FormatError = 2,
    NetworkError = 3,
    AccessDenied = 4,
};

Q_ENUM_NS(Error)

} // namespace Elisa
