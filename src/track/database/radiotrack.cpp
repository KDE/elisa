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
    if (mDatabaseId.has_value() && *mDatabaseId != 0) {
        data.providerRestoreId = QString::number(*mDatabaseId);
    }
    return data;
}

std::optional<RadioTrack::LiveStreamMetadata> RadioTrack::liveStreamMetadata() const
{
    return mLiveMetadata;
}

void RadioTrack::adoptDatabaseIdentity(qulonglong databaseId, DataTypes::TrackDataType metadata)
{
    mDatabaseId = databaseId;
    setMetadata(std::move(metadata));
}

void RadioTrack::adoptFallbackMetadata(const DataTypes::TrackDataType &fallback)
{
    if (mDatabaseId.has_value() && *mDatabaseId != 0) {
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
    return mDatabaseId;
}
