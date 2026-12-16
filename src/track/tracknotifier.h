/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "trackutils.h"

#include <QList>
#include <QObject>
#include <QScopeGuard>

#include <memory>
#include <utility>

class Track;

using TrackPtr = std::shared_ptr<Track>;

struct ELISALIB_EXPORT TrackChange {
    TrackPtr track;
    ChangedRoles roles;
};

// for the same logical track changing state, from UnresolvedTrack to DatabaseTrack etc
struct ELISALIB_EXPORT TrackReplacement {
    TrackPtr oldTrack;
    TrackPtr newTrack;
};

// allows Tracks and the TrackResolver to manage changes and the lifetime of Tracks
// a batching mechanism allows many changes to come in at once, which is better for
// the Model View framework.
// lifetime of tracks - loading, ejected - is typically done by replacing them outright
// TrackChange is for when attributes are changed
class ELISALIB_EXPORT TrackNotifier : public QObject
{
    Q_OBJECT

public:
    explicit TrackNotifier(QObject *parent = nullptr);
    ~TrackNotifier() override = default;

    void notify(TrackPtr track, ChangedRoles roles);
    void notifyReplaced(TrackPtr oldTrack, TrackPtr newTrack);

    void beginBatch();
    void endBatch();

    template<typename Fn>
    void runBatched(Fn &&fn)
    {
        beginBatch();
        const auto guard = qScopeGuard([this] {
            endBatch();
        });
        std::forward<Fn>(fn)();
    }

    template<typename Fn>
    static void runBatched(TrackNotifier *notifier, Fn &&fn)
    {
        if (notifier) {
            notifier->runBatched(std::forward<Fn>(fn));
        } else {
            std::forward<Fn>(fn)();
        }
    }

Q_SIGNALS:
    void tracksChanged(const QList<TrackChange> &changes);
    void tracksReplaced(const QList<TrackReplacement> &replacements);

private:
    int mBatchDepth = 0;
    QList<TrackChange> mBatchedChanges;
    QList<TrackReplacement> mBatchedReplacements;
};
