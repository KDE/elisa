/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "trackutils.h"

#include <QTime>

#include <ranges>
#include <utility>

namespace
{
void appendUniqueRole(ChangedRoles &roles, DataTypes::ColumnsRoles role)
{
    const int rawRole = static_cast<int>(role);
    if (!roles.contains(rawRole)) {
        roles.append(rawRole);
    }
}
} // namespace

DataTypes::TrackDataType normalizeTrackData(DataTypes::TrackDataType data)
{
    data.remove(DataTypes::DatabaseIdRole);
    data.remove(DataTypes::ElementTypeRole);

    if (const auto it = data.find(DataTypes::DurationRole); it != data.end()) {
        const QTime time = it->toTime();
        if (!time.isValid() || time.msecsSinceStartOfDay() <= 1) {
            data.erase(it);
        }
    }

    return data;
}

DataTypes::TrackDataType trackDataFromEntry(const DataTypes::EntryData &entry)
{
    DataTypes::TrackDataType data;
    static_cast<DataTypes::MusicDataType &>(data) = entry.musicData;
    if (data.title().isEmpty() && !entry.title.isEmpty()) {
        data[DataTypes::TitleRole] = entry.title;
    }
    if (!data.resourceURI().isValid() && entry.url.isValid()) {
        data[DataTypes::ResourceRole] = entry.url;
    }
    return normalizeTrackData(std::move(data));
}

ElisaUtils::PlayListEntryType entryTypeOf(const DataTypes::EntryData &entry)
{
    if (entry.musicData.hasElementType()) {
        return entry.musicData.elementType();
    }

    QUrl url = entry.musicData[DataTypes::ResourceRole].toUrl();
    if (entry.url.isValid()) {
        url = entry.url;
    }

    if (entry.musicData.databaseId() == 0 && url.isValid()) {
        return ElisaUtils::FileName;
    }

    return ElisaUtils::Unknown;
}

ChangedRoles diffTrackDataRoles(const DataTypes::TrackDataType &before, const DataTypes::TrackDataType &after)
{
    ChangedRoles roles;

    for (const auto &[role, value] : before.asKeyValueRange()) {
        if (const auto it = after.constFind(role); it == after.constEnd() || *it != value) {
            roles.append(static_cast<int>(role));
        }
    }
    for (const auto role : after.asKeyValueRange() | std::views::keys) {
        if (!before.contains(role)) {
            roles.append(static_cast<int>(role));
        }
    }

    if (roles.contains(static_cast<int>(DataTypes::DurationRole))) {
        appendUniqueRole(roles, DataTypes::StringDurationRole);
    }
    if (roles.contains(static_cast<int>(DataTypes::AlbumArtistRole)) && before.albumArtist().isEmpty() != after.albumArtist().isEmpty()) {
        appendUniqueRole(roles, DataTypes::IsValidAlbumArtistRole);
    }

    return roles;
}
