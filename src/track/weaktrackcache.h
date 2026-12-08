/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "track.h"

#include <QHash>

#include <memory>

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

    void erase(const Key &key)
    {
        mEntries.remove(key);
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

    void prune()
    {
        for (auto it = mEntries.begin(); it != mEntries.end();) {
            if (it->expired()) {
                it = mEntries.erase(it);
            } else {
                ++it;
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
