/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "filetrack.h"
#include "trackprovider.h"
#include "weaktrackcache.h"

#include <QUrl>

#include <memory>

class ELISALIB_EXPORT FileTrackProvider : public TrackProvider
{
    Q_OBJECT

public:
    explicit FileTrackProvider(TrackNotifier *notifier, QObject *parent = nullptr);
    ~FileTrackProvider() override;

    [[nodiscard]] ResolveDecision resolveEntry(const DataTypes::EntryData &entry) override;
    [[nodiscard]] ResolveDecision resolveRestore(const TrackRestoreData &data) override;

    [[nodiscard]] QCoro::Task<LookupResult> lookupTrack(TrackLookupKey key) override;

    static QCoro::Task<void> scanAsync(QUrl url, std::weak_ptr<FileTrack> weakTrack, TrackNotifier *notifier = nullptr);

    [[nodiscard]] int cachedFileCount() const;

private:
    [[nodiscard]] std::shared_ptr<FileTrack> createAndCache(const QUrl &url, const QString &titleHint);

    WeakTrackCache<QUrl, FileTrack> mCache;
};
