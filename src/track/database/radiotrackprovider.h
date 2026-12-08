/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "radiotrack.h"
#include "trackprovider.h"
#include "weaktrackcache.h"

#include <QPointer>
#include <QString>
#include <QUrl>

#include <memory>

class DatabaseTrackBridge;

class ELISALIB_EXPORT RadioTrackProvider : public TrackProvider
{
    Q_OBJECT

public:
    RadioTrackProvider(DatabaseTrackBridge *bridge, TrackNotifier *notifier, QObject *parent = nullptr);
    ~RadioTrackProvider() override;

    [[nodiscard]] ResolveDecision resolveEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] ResolveDecision resolveRestore(const TrackRestoreData &data) override;

    [[nodiscard]] QCoro::Task<LookupResult> lookupTrack(TrackLookupKey key) override;

    void onActiveTrackChanged(const TrackPtr &track) override;

    [[nodiscard]] std::shared_ptr<RadioTrack> cachedOrNewById(qulonglong id, DataTypes::TrackDataType metadata);
    [[nodiscard]] int cachedRadioByIdCount() const;
    [[nodiscard]] int cachedRadioByUrlCount() const;

public Q_SLOTS:
    void onLiveStreamMetadataChanged(const QString &title, const QString &artist);

private Q_SLOTS:
    void onRadioAdded(const DataTypes::TrackDataType &radio);
    void onRadioModified(const DataTypes::TrackDataType &radio);
    void onRadioRemoved(qulonglong id);
    void onCleanedDatabase();

private:
    [[nodiscard]] std::shared_ptr<RadioTrack> cachedOrNewAdHoc(const QUrl &url, DataTypes::TrackDataType metadata, bool lookupSavedIdentity);
    QCoro::Task<void> tryAdoptSavedRadioAsync(QUrl url, std::weak_ptr<RadioTrack> weakTrack);

    QPointer<DatabaseTrackBridge> mBridge;
    WeakTrackCache<qulonglong, RadioTrack> mCacheById;
    WeakTrackCache<QUrl, RadioTrack> mCacheByUrl;
    std::weak_ptr<RadioTrack> mActiveTrack;
};
