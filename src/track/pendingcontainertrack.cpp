/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "pendingcontainertrack.h"

#include <KLocalizedString>

#include <utility>

namespace
{
DataTypes::TrackDataType makeContainerMetadata(QString containerTitle, QUrl resourceUrl)
{
    DataTypes::TrackDataType meta;
    if (!containerTitle.isEmpty()) {
        meta[DataTypes::TitleRole] = std::move(containerTitle);
    }
    if (!resourceUrl.isEmpty()) {
        meta[DataTypes::ResourceRole] = std::move(resourceUrl);
    }
    return meta;
}
} // namespace

PendingContainerTrack::PendingContainerTrack(ElisaUtils::PlayListEntryType containerType,
                                             QString containerTitle,
                                             QString providerRestoreId,
                                             QUrl resourceUrl,
                                             TrackNotifier *notifier)
    : Track(makeContainerMetadata(std::move(containerTitle), std::move(resourceUrl)), notifier, false, i18nc("@info:status", "Loading…"))
    , mContainerType(containerType)
    , mProviderRestoreId(std::move(providerRestoreId))
{
}

PendingContainerTrack::~PendingContainerTrack() = default;

ElisaUtils::PlayListEntryType PendingContainerTrack::entryType() const
{
    return mContainerType;
}

TrackRestoreData PendingContainerTrack::toRestoreData() const
{
    auto data = Track::toRestoreData();
    data.providerRestoreId = mProviderRestoreId;
    return data;
}

PendingContainerTrack::State PendingContainerTrack::state() const
{
    return mState;
}

const QString &PendingContainerTrack::providerRestoreId() const
{
    return mProviderRestoreId;
}

void PendingContainerTrack::markEmpty()
{
    if (mState == State::Empty) {
        return;
    }
    const QString previousReason = unavailableReason();
    mState = State::Empty;
    const QString emptyReason = i18nc("@info:status", "No tracks found");
    setAvailable(false, emptyReason);
    if (previousReason == emptyReason) {
        emitChanged({});
    }
}

void PendingContainerTrack::markFailed(const QString &reason)
{
    const QString effectiveReason = reason.isEmpty() ? i18nc("@info:status", "Failed to load tracks") : reason;
    if (mState == State::Failed && unavailableReason() == effectiveReason) {
        return;
    }
    const QString previousReason = unavailableReason();
    mState = State::Failed;
    setAvailable(false, effectiveReason);
    if (previousReason == effectiveReason) {
        emitChanged({});
    }
}
