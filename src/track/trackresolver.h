/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "abstracttrackresolver.h"
#include "elisaLib_export.h"
#include "tracknotifier.h"
#include "trackprovider.h"

#include <QHash>
#include <QList>

#include <memory>

class UnresolvedTrack;

class ELISALIB_EXPORT TrackResolver : public AbstractTrackResolver
{
    Q_OBJECT

public:
    explicit TrackResolver(QObject *parent = nullptr);
    ~TrackResolver() override;

    [[nodiscard]] TrackNotifier *notifier() const override;

    [[nodiscard]] TrackPtr trackForEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] TrackPtr trackForRestore(const TrackRestoreData &data) override;

    [[nodiscard]] bool isContainerType(ElisaUtils::PlayListEntryType type) const override;
    [[nodiscard]] QCoro::Task<QList<TrackPtr>> expandContainer(TrackRestoreData container) override;
    void setActiveTrack(const TrackPtr &track) override;

    void registerProvider(TrackProvider *provider);
    void prunePending();

    [[nodiscard]] TrackPtr activeTrack() const;
    [[nodiscard]] int pendingKeyCount() const;

private:
    struct PendingEntry {
        QList<std::weak_ptr<UnresolvedTrack>> waiting;
        bool inFlight = false;
    };

    void enqueuePending(const TrackLookupKey &key, const std::shared_ptr<UnresolvedTrack> &unresolved);
    void startResolvePending(const TrackLookupKey &key);
    QCoro::Task<void> resolvePendingAsync(TrackLookupKey key);
    QCoro::Task<void> recheckPendingWithProvider(TrackProvider *provider);
    void replaceWaitingTracks(const QList<std::weak_ptr<UnresolvedTrack>> &waiting, const TrackPtr &resolved);

    mutable TrackNotifier mNotifier;
    QList<TrackProvider *> mProviders;
    QHash<TrackLookupKey, PendingEntry> mPendingByKey;
    WeakTrackPtr mActiveTrack;
};
