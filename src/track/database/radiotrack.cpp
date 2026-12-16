/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "radiotrack.h"

#include <utility>

RadioTrack::RadioTrack(DataTypes::TrackDataType metadata, std::optional<qulonglong> databaseId, TrackNotifier *notifier)
    : Track(std::move(metadata), notifier, true)
    , mDatabaseId(databaseId)
{
}

RadioTrack::~RadioTrack() = default;

ElisaUtils::PlayListEntryType RadioTrack::entryType() const
{
    return ElisaUtils::Radio;
}

bool RadioTrack::isLiveStream() const
{
    return true;
}

bool RadioTrack::canModifyMetadata() const
{
    return true;
}

bool RadioTrack::canDelete() const
{
    return databaseId().has_value();
}

QList<DataTypes::ColumnsRoles> RadioTrack::metadataFields() const
{
    return {
        DataTypes::TitleRole,
        DataTypes::ResourceRole,
        DataTypes::CommentRole,
        DataTypes::ImageUrlRole,
    };
}

bool RadioTrack::isMetadataFieldReadOnly(DataTypes::ColumnsRoles role) const
{
    switch (role) {
    case DataTypes::TitleRole:
    case DataTypes::ResourceRole:
    case DataTypes::CommentRole:
    case DataTypes::ImageUrlRole:
        return false;
    default:
        return true;
    }
}

bool RadioTrack::isMetadataFieldRemovable(DataTypes::ColumnsRoles role) const
{
    Q_UNUSED(role)
    return false;
}

QString RadioTrack::effectiveTitle() const
{
    if (mLiveMetadata.has_value() && !mLiveMetadata->title.isEmpty()) {
        return mLiveMetadata->title;
    }
    return metadata().title();
}

QString RadioTrack::effectiveArtist() const
{
    if (mLiveMetadata.has_value() && !mLiveMetadata->artist.isEmpty()) {
        return mLiveMetadata->artist;
    }
    return metadata().artist();
}

std::optional<std::chrono::milliseconds> RadioTrack::effectiveDuration() const
{
    return std::nullopt;
}

void RadioTrack::setLiveStreamMetadata(const QString &streamTitle, const QString &streamArtist)
{
    if (streamTitle.isEmpty() && streamArtist.isEmpty()) {
        clearLiveStreamMetadata();
        return;
    }

    const QString oldDisplayTitle = displayTitle();
    const QString oldEffectiveArtist = effectiveArtist();

    mLiveMetadata = LiveStreamMetadata{.title = streamTitle, .artist = streamArtist};

    ChangedRoles roles;
    if (oldDisplayTitle != displayTitle()) {
        roles.append(DataTypes::TitleRole);
    }
    if (oldEffectiveArtist != effectiveArtist()) {
        roles.append(DataTypes::ArtistRole);
    }
    if (!roles.isEmpty()) {
        emitChanged(std::move(roles));
    }
}

void RadioTrack::clearLiveStreamMetadata()
{
    if (!mLiveMetadata.has_value()) {
        return;
    }

    const QString oldDisplayTitle = displayTitle();
    const QString oldEffectiveArtist = effectiveArtist();

    mLiveMetadata.reset();

    ChangedRoles roles;
    if (oldDisplayTitle != displayTitle()) {
        roles.append(DataTypes::TitleRole);
    }
    if (oldEffectiveArtist != effectiveArtist()) {
        roles.append(DataTypes::ArtistRole);
    }
    if (!roles.isEmpty()) {
        emitChanged(std::move(roles));
    }
}

void RadioTrack::setRuntimeDuration(std::chrono::milliseconds runtimeDuration)
{
    Q_UNUSED(runtimeDuration)
}

TrackRestoreData RadioTrack::toRestoreData() const
{
    auto data = Track::toRestoreData();
    if (const auto id = databaseId(); id.has_value()) {
        data.providerRestoreId = QString::number(*id);
    }
    return data;
}

std::optional<RadioTrack::LiveStreamMetadata> RadioTrack::liveStreamMetadata() const
{
    return mLiveMetadata;
}

void RadioTrack::adoptDatabaseIdentity(qulonglong databaseId, DataTypes::TrackDataType metadata)
{
    mDatabaseId = databaseId != 0 ? std::optional<qulonglong>{databaseId} : std::nullopt;
    setMetadata(std::move(metadata));
}

void RadioTrack::adoptFallbackMetadata(const DataTypes::TrackDataType &fallback)
{
    if (databaseId().has_value()) {
        return;
    }

    DataTypes::TrackDataType updatedMeta = metadata();
    bool metaUpdated = false;
    if (updatedMeta.title().isEmpty() && !fallback.title().isEmpty()) {
        updatedMeta[DataTypes::TitleRole] = fallback.title();
        metaUpdated = true;
    }
    if (updatedMeta.artist().isEmpty() && !fallback.artist().isEmpty()) {
        updatedMeta[DataTypes::ArtistRole] = fallback.artist();
        metaUpdated = true;
    }
    if (metaUpdated) {
        setMetadata(std::move(updatedMeta));
    }
}

std::optional<qulonglong> RadioTrack::databaseId() const
{
    if (!mDatabaseId.has_value() || *mDatabaseId == 0) {
        return std::nullopt;
    }
    return mDatabaseId;
}
