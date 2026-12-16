/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "databasetrack.h"

#include <QString>

#include <utility>

DatabaseTrack::DatabaseTrack(qulonglong databaseId, DataTypes::TrackDataType metadata, TrackNotifier *notifier)
    : Track(std::move(metadata), notifier, true)
    , mDatabaseId(databaseId)
{
}

DatabaseTrack::~DatabaseTrack() = default;

ElisaUtils::PlayListEntryType DatabaseTrack::entryType() const
{
    return ElisaUtils::Track;
}

std::optional<qulonglong> DatabaseTrack::databaseId() const
{
    if (mDatabaseId == 0) {
        return std::nullopt;
    }
    return mDatabaseId;
}

bool DatabaseTrack::canModifyMetadata() const
{
    return metadata().resourceURI().isLocalFile();
}

TrackRestoreData DatabaseTrack::toRestoreData() const
{
    auto data = Track::toRestoreData();
    if (mDatabaseId != 0) {
        data.providerRestoreId = QString::number(mDatabaseId);
    }
    return data;
}
