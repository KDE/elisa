/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "abstracttrackresolver.h"
#include "elisaLib_export.h"
#include "tracknotifier.h"
#include "trackprovider.h"

#include <QList>
#include <QPointer>

#include <memory>

class UnresolvedTrack;
class AudioWrapper;
class DatabaseInterface;

// the main entrypoint & controller for the the entire Track subsystem
// As the providers are still all hardcoded, but just in the factory.
class ELISALIB_EXPORT TrackResolver : public AbstractTrackResolver
{
    Q_OBJECT

public:
    explicit TrackResolver(QObject *parent = nullptr);
    ~TrackResolver() override;

    [[nodiscard]] static TrackResolver *create(DatabaseInterface &database, AudioWrapper &audioWrapper, QObject *parent = nullptr);

    [[nodiscard]] TrackNotifier &notifier() const override;

    [[nodiscard]] TrackPtr trackForEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] TrackPtr trackForRestore(const TrackRestoreData &data) override;

    [[nodiscard]] bool isContainerType(ElisaUtils::PlayListEntryType type) const override;
    [[nodiscard]] QCoro::Task<ExpansionResult> expandContainer(TrackRestoreData container) override;
    void setActiveTrack(const TrackPtr &track) override;

    void registerProvider(TrackProvider *provider);
    void prunePending();

    [[nodiscard]] TrackPtr activeTrack() const;
    [[nodiscard]] int pendingKeyCount() const;

private:
    struct PendingEntry {
        QList<TrackLookupKey> candidates;
        std::weak_ptr<UnresolvedTrack> unresolved;
    };

    using PendingRecord = std::shared_ptr<PendingEntry>;

    struct ReadyResult {
        std::weak_ptr<PendingEntry> pending;
        TrackPtr resolved;
    };

    void enqueuePending(QList<TrackLookupKey> candidates, const std::shared_ptr<UnresolvedTrack> &unresolved);
    QCoro::Task<void> resolveInitialPendingAsync(std::weak_ptr<PendingEntry> pending, QList<QPointer<TrackProvider>> providers);
    QCoro::Task<TrackPtr> resolvePendingAsync(std::weak_ptr<PendingEntry> pending, QList<QPointer<TrackProvider>> providers);
    void queueReadyResult(std::weak_ptr<PendingEntry> pending, TrackPtr resolved);
    void drainReadyResults();
    void applyReadyResult(const ReadyResult &result);
    QCoro::Task<void> recheckPendingWithProvider(QPointer<TrackProvider> provider);
    void replacePendingTrack(const PendingRecord &pending, const TrackPtr &resolved);
    void onTracksReplaced(const QList<TrackReplacement> &replacements);

    mutable TrackNotifier mNotifier;
    QList<QPointer<TrackProvider>> mProviders;
    QList<PendingRecord> mPending;
    QList<ReadyResult> mReadyResults;
    WeakTrackPtr mActiveTrack;
};
