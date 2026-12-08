/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "track.h"

#include "tracknotifier.h"

#include <KLocalizedString>

#include <QTime>

#include <utility>

namespace
{
QString playbackErrorReason(Elisa::Error error)
{
    switch (error) {
    case Elisa::Error::NoError:
        return {};
    case Elisa::Error::ResourceError:
        return i18nc("@info:status", "Resource error");
    case Elisa::Error::FormatError:
        return i18nc("@info:status", "Format error");
    case Elisa::Error::NetworkError:
        return i18nc("@info:status", "Network error");
    case Elisa::Error::AccessDenied:
        return i18nc("@info:status", "Access denied");
    }
    return i18nc("@info:status", "Playback error");
}
} // namespace

Track::Track(DataTypes::TrackDataType metadata, TrackNotifier *notifier, bool available, QString unavailableReason)
    : mMetadata(normalizeTrackData(std::move(metadata)))
    , mNotifier(notifier)
    , mAvailable(available)
    , mUnavailableReason(available ? QString{} : std::move(unavailableReason))
{
}

Track::~Track() = default;

const DataTypes::TrackDataType &Track::metadata() const
{
    return mMetadata;
}

bool Track::isAvailable() const
{
    return mAvailable;
}

const QString &Track::unavailableReason() const
{
    return mUnavailableReason;
}

QString Track::displayTitle() const
{
    const QString title = effectiveTitle();
    if (!title.isEmpty()) {
        return title;
    }
    const QUrl resourceUrl = mMetadata.resourceURI();
    if (!resourceUrl.fileName().isEmpty()) {
        return resourceUrl.fileName();
    }
    return resourceUrl.toDisplayString();
}

QString Track::displayUrl() const
{
    return mMetadata.resourceURI().toDisplayString(QUrl::PreferLocalFile);
}

QString Track::effectiveAlbumArtist() const
{
    const QString albumArtist = mMetadata.albumArtist();
    return albumArtist.isEmpty() ? mMetadata.artist() : albumArtist;
}

QString Track::effectiveTitle() const
{
    return mMetadata.title();
}

QString Track::effectiveArtist() const
{
    return mMetadata.artist();
}

std::optional<std::chrono::milliseconds> Track::effectiveDuration() const
{
    const QTime duration = mMetadata.duration();
    if (!duration.isValid() || duration.msecsSinceStartOfDay() <= 1) {
        return std::nullopt;
    }
    return std::chrono::milliseconds{duration.msecsSinceStartOfDay()};
}

bool Track::isLiveStream() const
{
    return false;
}

bool Track::canModifyMetadata() const
{
    return false;
}

TrackRestoreData Track::toRestoreData() const
{
    TrackRestoreData data;
    data.title = mMetadata.title();
    data.artist = mMetadata.artist();
    data.album = mMetadata.album();
    if (mMetadata.hasTrackNumber() && mMetadata.trackNumber() >= 0) {
        data.trackNumber = mMetadata.trackNumber();
    }
    if (mMetadata.hasDiscNumber() && mMetadata.discNumber() >= 0) {
        data.discNumber = mMetadata.discNumber();
    }
    data.entryType = entryType();
    data.resourceUrl = mMetadata.resourceURI();
    return data;
}

ChangedRoles Track::setMetadata(DataTypes::TrackDataType metadata)
{
    auto normalized = normalizeTrackData(std::move(metadata));
    const QString oldDisplayTitle = displayTitle();
    const QString oldEffectiveAlbumArtist = effectiveAlbumArtist();
    auto roles = diffTrackDataRoles(mMetadata, normalized);
    mMetadata = std::move(normalized);
    if (oldDisplayTitle != displayTitle() && !roles.contains(DataTypes::TitleRole)) {
        roles.append(DataTypes::TitleRole);
    }
    if (oldEffectiveAlbumArtist != effectiveAlbumArtist() && !roles.contains(DataTypes::AlbumArtistRole)) {
        roles.append(DataTypes::AlbumArtistRole);
    }
    if (!roles.isEmpty()) {
        emitChanged(roles);
    }
    return roles;
}

void Track::setAvailable(bool available, QString reason)
{
    if (available) {
        reason.clear();
    }
    if (mAvailable == available && mUnavailableReason == reason) {
        return;
    }
    mAvailable = available;
    mUnavailableReason = std::move(reason);
    emitChanged({});
}

void Track::setRuntimeDuration(std::chrono::milliseconds runtimeDuration)
{
    if (runtimeDuration <= std::chrono::milliseconds{1} || runtimeDuration >= std::chrono::hours{24} || effectiveDuration().has_value()) {
        return;
    }
    mMetadata[DataTypes::DurationRole] = QTime::fromMSecsSinceStartOfDay(static_cast<int>(runtimeDuration.count()));
    emitChanged({DataTypes::DurationRole, DataTypes::StringDurationRole});
}

void Track::notifyPlaybackError(Elisa::Error error)
{
    if (error == Elisa::Error::NoError) {
        return;
    }
    setAvailable(false, playbackErrorReason(error));
}

void Track::adoptFallbackMetadata(const DataTypes::TrackDataType &fallback)
{
    Q_UNUSED(fallback)
}

void Track::emitChanged(ChangedRoles roles)
{
    if (!mNotifier) {
        return;
    }
    if (auto self = weak_from_this().lock()) {
        mNotifier->notify(std::move(self), std::move(roles));
    }
}
