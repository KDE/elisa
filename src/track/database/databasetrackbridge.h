/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "datatypes.h"
#include "elisaLib_export.h"
#include "trackprovider.h"

#include <QCoroTask>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <expected>

class DatabaseInterface;

class ELISALIB_EXPORT DatabaseTrackBridge : public QObject
{
    Q_OBJECT

public:
    using TrackQueryResult = std::expected<DataTypes::TrackDataType, ResolveError>;
    using TrackListQueryResult = std::expected<DataTypes::ListTrackDataType, ResolveError>;

    explicit DatabaseTrackBridge(DatabaseInterface *database, QObject *parent = nullptr);
    ~DatabaseTrackBridge() override;

    [[nodiscard]] QCoro::Task<TrackQueryResult> lookupTrackById(qulonglong id);
    [[nodiscard]] QCoro::Task<TrackQueryResult> lookupRadioById(qulonglong id);
    [[nodiscard]] QCoro::Task<TrackQueryResult> lookupTrackByUrl(const QUrl &url);
    [[nodiscard]] QCoro::Task<TrackQueryResult> lookupRadioByUrl(const QUrl &url);
    [[nodiscard]] QCoro::Task<TrackQueryResult> lookupTrackByTags(const TrackMatchCriteria &criteria);

    [[nodiscard]] QCoro::Task<TrackListQueryResult> expandAlbum(qulonglong albumId);
    [[nodiscard]] QCoro::Task<TrackListQueryResult> expandArtist(const QString &artist);
    [[nodiscard]] QCoro::Task<TrackListQueryResult> expandGenre(const QString &genre);

Q_SIGNALS:
    void tracksAdded(const DataTypes::ListTrackDataType &allTracks);
    void trackModified(const DataTypes::TrackDataType &track);
    void trackRemoved(qulonglong id);
    void radioAdded(const DataTypes::TrackDataType &radio);
    void radioModified(const DataTypes::TrackDataType &radio);
    void radioRemoved(qulonglong id);
    void cleanedDatabase();

private:
    QPointer<DatabaseInterface> mDatabase;
};
