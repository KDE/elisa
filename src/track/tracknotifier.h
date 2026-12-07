/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "trackutils.h"

#include <QList>
#include <QObject>

#include <memory>
#include <utility>

class Track;

using TrackPtr = std::shared_ptr<Track>;

struct ELISALIB_EXPORT TrackChange {
    const Track *track = nullptr;
    ChangedRoles roles;
};

struct ELISALIB_EXPORT TrackReplacement {
    TrackPtr oldTrack;
    TrackPtr newTrack;
};

class ELISALIB_EXPORT TrackNotifier : public QObject
{
    Q_OBJECT

public:
    explicit TrackNotifier(QObject *parent = nullptr);
    ~TrackNotifier() override = default;

    void notify(const Track *track, ChangedRoles roles);
    void notifyReplaced(TrackPtr oldTrack, TrackPtr newTrack);

    void beginBatch();
    void endBatch();

    template<typename Fn>
    void runBatched(Fn &&fn)
    {
        beginBatch();
        struct Guard {
            TrackNotifier *notifier;
            ~Guard()
            {
                notifier->endBatch();
            }
        } guard{this};
        std::forward<Fn>(fn)();
    }

Q_SIGNALS:
    void tracksChanged(const QList<TrackChange> &changes);
    void tracksReplaced(const QList<TrackReplacement> &replacements);

private:
    int mBatchDepth = 0;
    QList<TrackChange> mBatchedChanges;
    QList<TrackReplacement> mBatchedReplacements;
};
