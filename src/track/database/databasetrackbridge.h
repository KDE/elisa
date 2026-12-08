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

#include <optional>

class DatabaseInterface;

class ELISALIB_EXPORT DatabaseTrackBridge : public QObject
{
    Q_OBJECT

public:
    explicit DatabaseTrackBridge(DatabaseInterface *database, QObject *parent = nullptr);
    ~DatabaseTrackBridge() override;

    [[nodiscard]] QCoro::Task<std::optional<DataTypes::TrackDataType>> lookupTrackById(qulonglong id);
    [[nodiscard]] QCoro::Task<std::optional<DataTypes::TrackDataType>> lookupRadioById(qulonglong id);
    [[nodiscard]] QCoro::Task<std::optional<DataTypes::TrackDataType>> lookupTrackByUrl(const QUrl &url);
    [[nodiscard]] QCoro::Task<std::optional<DataTypes::TrackDataType>> lookupRadioByUrl(const QUrl &url);
    [[nodiscard]] QCoro::Task<std::optional<DataTypes::TrackDataType>> lookupTrackByTags(const TrackMatchCriteria &criteria);

    [[nodiscard]] QCoro::Task<DataTypes::ListTrackDataType> expandAlbum(qulonglong albumId);
    [[nodiscard]] QCoro::Task<DataTypes::ListTrackDataType> expandArtist(const QString &artist);
    [[nodiscard]] QCoro::Task<DataTypes::ListTrackDataType> expandGenre(const QString &genre);

Q_SIGNALS:
    void tracksAdded(const DataTypes::ListTrackDataType &allTracks);
    void trackModified(const DataTypes::TrackDataType &track);
    void trackRemoved(qulonglong id);
    void radioAdded(const DataTypes::TrackDataType &radio);
    void radioModified(const DataTypes::TrackDataType &radio);
    void radioRemoved(qulonglong id);

private:
    QPointer<DatabaseInterface> mDatabase;
};
