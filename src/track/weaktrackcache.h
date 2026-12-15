/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "track.h"

#include <QHash>

#include <memory>

// This class is used to keep track of all tracks of the given type by various resolvers
// it is "weak" since it contains weak_ptr's but also it legitimately doesn't manage the lifetime
// itself of the tracks, like a QCache would.

// It's used for deduplication and for pushing updates to the tracks being used in the playlist etc.

template<typename Key, typename TrackT>
class WeakTrackCache
{
public:
    [[nodiscard]] std::shared_ptr<TrackT> find(const Key &key)
    {
        const auto it = mEntries.constFind(key);
        if (it == mEntries.cend()) {
            return nullptr;
        }
        if (auto existing = it->lock()) {
            return existing;
        }
        mEntries.erase(it);
        return nullptr;
    }

    void insert(const Key &key, const std::shared_ptr<TrackT> &track)
    {
        mEntries.insert(key, track);
    }

    void eraseIfMatches(const Key &key, const std::shared_ptr<TrackT> &track)
    {
        if (const auto it = mEntries.constFind(key); it != mEntries.cend() && it->lock() == track) {
            mEntries.erase(it);
        }
    }

    template<typename Fn>
    void forEachLive(Fn &&fn)
    {
        for (auto it = mEntries.begin(); it != mEntries.end();) {
            if (auto live = it->lock()) {
                fn(live);
                ++it;
            } else {
                it = mEntries.erase(it);
            }
        }
    }

    [[nodiscard]] int liveCount() const
    {
        int count = 0;
        for (const auto &weakTrack : mEntries) {
            if (!weakTrack.expired()) {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] bool isEmpty() const
    {
        return mEntries.isEmpty();
    }

private:
    QHash<Key, std::weak_ptr<TrackT>> mEntries;
};
