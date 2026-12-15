/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "datatypes.h"
#include "elisaLib_export.h"

#include <QVarLengthArray>

using ChangedRoles = QVarLengthArray<int, 4>;

[[nodiscard]] ELISALIB_EXPORT DataTypes::TrackDataType normalizeTrackData(DataTypes::TrackDataType data);
[[nodiscard]] ELISALIB_EXPORT DataTypes::TrackDataType trackDataFromEntry(const DataTypes::EntryData &entry);
[[nodiscard]] ELISALIB_EXPORT ChangedRoles diffTrackDataRoles(const DataTypes::TrackDataType &before, const DataTypes::TrackDataType &after);
[[nodiscard]] ELISALIB_EXPORT ElisaUtils::PlayListEntryType entryTypeOf(const DataTypes::EntryData &entry);
