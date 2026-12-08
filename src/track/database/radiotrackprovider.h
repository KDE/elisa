/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "radiotrack.h"
#include "trackprovider.h"

#include <QHash>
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

    [[nodiscard]] TrackPtr tryResolveEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] TrackPtr tryResolveRestore(const TrackRestoreData &data) override;
    [[nodiscard]] std::optional<TrackLookupKey> deferredKeyForEntry(const DataTypes::EntryData &entry) const override;
    [[nodiscard]] std::optional<TrackLookupKey> deferredKeyForRestore(const TrackRestoreData &data) const override;

    [[nodiscard]] QCoro::Task<TrackPtr> lookupTrack(TrackLookupKey key) override;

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

private:
    [[nodiscard]] std::shared_ptr<RadioTrack> findCachedById(qulonglong id);
    [[nodiscard]] std::shared_ptr<RadioTrack> findCachedByUrl(const QUrl &url);
    [[nodiscard]] std::shared_ptr<RadioTrack> cachedOrNewAdHoc(const QUrl &url, DataTypes::TrackDataType metadata, bool lookupSavedIdentity);
    [[nodiscard]] std::shared_ptr<RadioTrack> makeManagedRadio(DataTypes::TrackDataType metadata, std::optional<qulonglong> databaseId);
    QCoro::Task<void> tryAdoptSavedRadioAsync(QUrl url, std::weak_ptr<RadioTrack> weakTrack);

    QPointer<DatabaseTrackBridge> mBridge;
    QHash<qulonglong, std::weak_ptr<RadioTrack>> mCacheById;
    QHash<QUrl, std::weak_ptr<RadioTrack>> mCacheByUrl;
    std::weak_ptr<RadioTrack> mActiveTrack;
    std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
};
