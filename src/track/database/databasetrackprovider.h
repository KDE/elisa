/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "databasetrack.h"
#include "elisaLib_export.h"
#include "trackprovider.h"

#include <QHash>
#include <QPointer>

#include <memory>

class DatabaseTrackBridge;

class ELISALIB_EXPORT DatabaseTrackProvider : public TrackProvider
{
    Q_OBJECT

public:
    DatabaseTrackProvider(DatabaseTrackBridge *bridge, TrackNotifier *notifier, QObject *parent = nullptr);
    ~DatabaseTrackProvider() override;

    [[nodiscard]] TrackPtr tryResolveEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] TrackPtr tryResolveRestore(const TrackRestoreData &data) override;
    [[nodiscard]] std::optional<TrackLookupKey> deferredKeyForEntry(const DataTypes::EntryData &entry) const override;
    [[nodiscard]] std::optional<TrackLookupKey> deferredKeyForRestore(const TrackRestoreData &data) const override;

    [[nodiscard]] QCoro::Task<TrackPtr> lookupTrack(TrackLookupKey key) override;

    [[nodiscard]] bool isContainerType(ElisaUtils::PlayListEntryType type) const override;
    [[nodiscard]] QCoro::Task<QList<TrackPtr>> expandContainer(TrackRestoreData container) override;

    [[nodiscard]] std::shared_ptr<DatabaseTrack> cachedOrNew(qulonglong id, DataTypes::TrackDataType metadata);
    [[nodiscard]] int cachedTrackCount() const;

private Q_SLOTS:
    void onTracksAdded(const DataTypes::ListTrackDataType &allTracks);
    void onTrackModified(const DataTypes::TrackDataType &track);
    void onTrackRemoved(qulonglong id);

private:
    [[nodiscard]] std::shared_ptr<DatabaseTrack> findCached(qulonglong id);

    QPointer<DatabaseTrackBridge> mBridge;
    QHash<qulonglong, std::weak_ptr<DatabaseTrack>> mCache;
    std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
};
