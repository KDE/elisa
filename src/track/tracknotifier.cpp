/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "tracknotifier.h"

#include "track.h"

#include <algorithm>
#include <utility>

TrackNotifier::TrackNotifier(QObject *parent)
    : QObject(parent)
{
}

void TrackNotifier::notify(TrackPtr track, ChangedRoles roles)
{
    if (!track) {
        return;
    }

    if (mBatchDepth > 0) {
        const auto it = std::ranges::find(mBatchedChanges, track, &TrackChange::track);
        if (it == mBatchedChanges.end()) {
            mBatchedChanges.append(TrackChange{.track = std::move(track), .roles = std::move(roles)});
            return;
        }
        if (it->roles.isEmpty()) {
            return;
        }
        if (roles.isEmpty()) {
            it->roles.clear();
            return;
        }
        for (const int role : roles) {
            if (!it->roles.contains(role)) {
                it->roles.append(role);
            }
        }
        return;
    }

    Q_EMIT tracksChanged({TrackChange{.track = std::move(track), .roles = std::move(roles)}});
}

void TrackNotifier::notifyReplaced(TrackPtr oldTrack, TrackPtr newTrack)
{
    if (!oldTrack || !newTrack || oldTrack == newTrack) {
        return;
    }

    if (mBatchDepth > 0) {
        mBatchedReplacements.append(TrackReplacement{.oldTrack = std::move(oldTrack), .newTrack = std::move(newTrack)});
        return;
    }

    Q_EMIT tracksReplaced({TrackReplacement{.oldTrack = std::move(oldTrack), .newTrack = std::move(newTrack)}});
}

void TrackNotifier::beginBatch()
{
    ++mBatchDepth;
}

void TrackNotifier::endBatch()
{
    Q_ASSERT(mBatchDepth > 0);
    if (mBatchDepth <= 0) {
        return;
    }
    if (--mBatchDepth > 0) {
        return;
    }

    auto replacements = std::exchange(mBatchedReplacements, {});
    auto changes = std::exchange(mBatchedChanges, {});

    if (!replacements.isEmpty()) {
        Q_EMIT tracksReplaced(replacements);
    }
    if (!changes.isEmpty()) {
        Q_EMIT tracksChanged(changes);
    }
}

#include "moc_tracknotifier.cpp"
