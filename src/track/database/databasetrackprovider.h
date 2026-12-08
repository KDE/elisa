/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "databasetrack.h"
#include "elisaLib_export.h"
#include "trackprovider.h"
#include "weaktrackcache.h"

#include <QCoro/QCoroTask>
#include <QPointer>

#include <memory>

class DatabaseTrackBridge;

class ELISALIB_EXPORT DatabaseTrackProvider : public TrackProvider
{
    Q_OBJECT

public:
    DatabaseTrackProvider(DatabaseTrackBridge *bridge, TrackNotifier *notifier, QObject *parent = nullptr);
    ~DatabaseTrackProvider() override;

    [[nodiscard]] ResolveDecision resolveEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] ResolveDecision resolveRestore(const TrackRestoreData &data) override;

    [[nodiscard]] QCoro::Task<LookupResult> lookupTrack(TrackLookupKey key) override;

    [[nodiscard]] bool isContainerType(ElisaUtils::PlayListEntryType type) const override;
    [[nodiscard]] QCoro::Task<ExpansionResult> expandContainer(TrackRestoreData container) override;

    [[nodiscard]] std::shared_ptr<DatabaseTrack> cachedOrNew(qulonglong id, DataTypes::TrackDataType metadata);
    [[nodiscard]] int cachedTrackCount() const;

private Q_SLOTS:
    void onTracksAdded(const DataTypes::ListTrackDataType &allTracks);
    void onTrackModified(const DataTypes::TrackDataType &track);
    void onTrackRemoved(qulonglong id);
    void onCleanedDatabase();

private:
    QPointer<DatabaseTrackBridge> mBridge;
    WeakTrackCache<qulonglong, DatabaseTrack> mCache;
};
