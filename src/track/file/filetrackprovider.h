/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "filetrack.h"
#include "trackprovider.h"

#include <QHash>
#include <QUrl>

#include <memory>

class ELISALIB_EXPORT FileTrackProvider : public TrackProvider
{
    Q_OBJECT

public:
    explicit FileTrackProvider(TrackNotifier *notifier, QObject *parent = nullptr);
    ~FileTrackProvider() override;

    [[nodiscard]] TrackPtr tryResolveEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] TrackPtr tryResolveRestore(const TrackRestoreData &data) override;
    [[nodiscard]] std::optional<TrackLookupKey> deferredKeyForEntry(const DataTypes::EntryData &entry) const override;
    [[nodiscard]] std::optional<TrackLookupKey> deferredKeyForRestore(const TrackRestoreData &data) const override;

    [[nodiscard]] QCoro::Task<TrackPtr> lookupTrack(TrackLookupKey key) override;

    static QCoro::Task<void> scanAsync(QUrl url, std::weak_ptr<FileTrack> weakTrack, TrackNotifier *notifier = nullptr);

    [[nodiscard]] int cachedFileCount() const;

private:
    [[nodiscard]] std::shared_ptr<FileTrack> findCached(const QUrl &url);
    [[nodiscard]] std::shared_ptr<FileTrack> createAndCache(const QUrl &url, const QString &titleHint);

    QHash<QUrl, std::weak_ptr<FileTrack>> mCache;
    std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
};
