/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "unresolvedtrack.h"

#include <utility>

UnresolvedTrack::UnresolvedTrack(DataTypes::TrackDataType fallback, ElisaUtils::PlayListEntryType entryType, QString providerRestoreId, TrackNotifier *notifier)
    : Track(std::move(fallback), notifier, false)
    , mEntryType(entryType)
    , mProviderRestoreId(std::move(providerRestoreId))
{
}

UnresolvedTrack::~UnresolvedTrack() = default;

ElisaUtils::PlayListEntryType UnresolvedTrack::entryType() const
{
    return mEntryType;
}

bool UnresolvedTrack::isLiveStream() const
{
    return mEntryType == ElisaUtils::Radio;
}

QList<DataTypes::ColumnsRoles> UnresolvedTrack::metadataFields() const
{
    return {};
}

TrackRestoreData UnresolvedTrack::toRestoreData() const
{
    auto data = Track::toRestoreData();
    data.providerRestoreId = mProviderRestoreId;
    return data;
}

void UnresolvedTrack::setRuntimeDuration(std::chrono::milliseconds runtimeDuration)
{
    if (isLiveStream() || runtimeDuration <= std::chrono::milliseconds{1} || runtimeDuration >= std::chrono::hours{24}) {
        return;
    }
    if (!mBufferedRuntimeDuration.has_value()) {
        mBufferedRuntimeDuration = runtimeDuration;
    }
    Track::setRuntimeDuration(runtimeDuration);
}

void UnresolvedTrack::replayBufferedCalls(Track &target) const
{
    target.adoptFallbackMetadata(metadata());
    if (mBufferedRuntimeDuration.has_value()) {
        target.setRuntimeDuration(*mBufferedRuntimeDuration);
    }
}
