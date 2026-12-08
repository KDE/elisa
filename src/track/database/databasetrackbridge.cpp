/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "databasetrackbridge.h"

#include "databaseinterface.h"

#include <QCoroFuture>
#include <QFuture>
#include <QMetaObject>
#include <QPromise>

#include <memory>
#include <type_traits>
#include <utility>

namespace
{
template<typename Fn>
auto runOnDbThread(QPointer<DatabaseInterface> database, Fn &&fn) -> QCoro::Task<std::invoke_result_t<Fn, DatabaseInterface &>>
{
    using R = std::invoke_result_t<Fn, DatabaseInterface &>;
    DatabaseInterface *db = database.data();
    if (!db) {
        if constexpr (std::is_void_v<R>) {
            co_return;
        } else {
            co_return R{};
        }
    }

    QPromise<void> promise;
    auto future = promise.future();
    promise.start();

    if constexpr (std::is_void_v<R>) {
        QMetaObject::invokeMethod(
            db,
            [p = std::move(promise), f = std::forward<Fn>(fn), db]() mutable {
                f(*db);
                p.finish();
            },
            Qt::QueuedConnection);
        co_await future;
        co_return;
    } else {
        auto result = std::make_shared<R>();
        QMetaObject::invokeMethod(
            db,
            [p = std::move(promise), f = std::forward<Fn>(fn), result, db]() mutable {
                *result = f(*db);
                p.finish();
            },
            Qt::QueuedConnection);
        co_await future;
        co_return std::move(*result);
    }
}
} // namespace

DatabaseTrackBridge::DatabaseTrackBridge(DatabaseInterface *database, QObject *parent)
    : QObject(parent)
    , mDatabase(database)
{
    qRegisterMetaType<DataTypes::TrackDataType>();
    qRegisterMetaType<DataTypes::ListTrackDataType>();

    if (mDatabase) {
        connect(mDatabase, &DatabaseInterface::tracksAdded, this, &DatabaseTrackBridge::tracksAdded);
        connect(mDatabase, &DatabaseInterface::trackModified, this, &DatabaseTrackBridge::trackModified);
        connect(mDatabase, &DatabaseInterface::trackRemoved, this, &DatabaseTrackBridge::trackRemoved);
        connect(mDatabase, &DatabaseInterface::radioAdded, this, &DatabaseTrackBridge::radioAdded);
        connect(mDatabase, &DatabaseInterface::radioModified, this, &DatabaseTrackBridge::radioModified);
        connect(mDatabase, &DatabaseInterface::radioRemoved, this, &DatabaseTrackBridge::radioRemoved);
    }
}

DatabaseTrackBridge::~DatabaseTrackBridge() = default;

QCoro::Task<std::optional<DataTypes::TrackDataType>> DatabaseTrackBridge::lookupTrackById(qulonglong id)
{
    if (id == 0) {
        co_return std::nullopt;
    }
    co_return co_await runOnDbThread(mDatabase, [id](DatabaseInterface &db) -> std::optional<DataTypes::TrackDataType> {
        auto data = db.trackDataFromDatabaseId(id);
        if (data.isEmpty()) {
            return std::nullopt;
        }
        return data;
    });
}

QCoro::Task<std::optional<DataTypes::TrackDataType>> DatabaseTrackBridge::lookupRadioById(qulonglong id)
{
    if (id == 0) {
        co_return std::nullopt;
    }
    co_return co_await runOnDbThread(mDatabase, [id](DatabaseInterface &db) -> std::optional<DataTypes::TrackDataType> {
        auto data = db.radioDataFromDatabaseId(id);
        if (data.isEmpty()) {
            return std::nullopt;
        }
        return data;
    });
}

QCoro::Task<std::optional<DataTypes::TrackDataType>> DatabaseTrackBridge::lookupTrackByUrl(const QUrl &url)
{
    if (!url.isValid()) {
        co_return std::nullopt;
    }
    co_return co_await runOnDbThread(mDatabase, [url](DatabaseInterface &db) -> std::optional<DataTypes::TrackDataType> {
        const auto id = db.trackIdFromFileName(url);
        if (id == 0) {
            return std::nullopt;
        }
        auto data = db.trackDataFromDatabaseIdAndUrl(id, url);
        if (data.isEmpty()) {
            return std::nullopt;
        }
        return data;
    });
}

QCoro::Task<std::optional<DataTypes::TrackDataType>> DatabaseTrackBridge::lookupRadioByUrl(const QUrl &url)
{
    if (!url.isValid()) {
        co_return std::nullopt;
    }
    co_return co_await runOnDbThread(mDatabase, [url](DatabaseInterface &db) -> std::optional<DataTypes::TrackDataType> {
        const auto id = db.radioIdFromFileName(url);
        if (id == 0) {
            return std::nullopt;
        }
        auto data = db.radioDataFromDatabaseId(id);
        if (data.isEmpty()) {
            return std::nullopt;
        }
        return data;
    });
}

QCoro::Task<std::optional<DataTypes::TrackDataType>> DatabaseTrackBridge::lookupTrackByTags(const TrackMatchCriteria &criteria)
{
    if (criteria.isEmpty()) {
        co_return std::nullopt;
    }
    co_return co_await runOnDbThread(mDatabase, [criteria](DatabaseInterface &db) -> std::optional<DataTypes::TrackDataType> {
        const auto id = db.trackIdFromTitleAlbumTrackDiscNumber(criteria.title, criteria.artist, criteria.album, criteria.trackNumber, criteria.discNumber);
        if (id == 0) {
            return std::nullopt;
        }
        auto data = db.trackDataFromDatabaseId(id);
        if (data.isEmpty()) {
            return std::nullopt;
        }
        return data;
    });
}

QCoro::Task<DataTypes::ListTrackDataType> DatabaseTrackBridge::expandAlbum(qulonglong albumId)
{
    if (albumId == 0) {
        co_return {};
    }
    co_return co_await runOnDbThread(mDatabase, [albumId](DatabaseInterface &db) {
        return db.albumData(albumId);
    });
}

QCoro::Task<DataTypes::ListTrackDataType> DatabaseTrackBridge::expandArtist(const QString &artist)
{
    if (artist.isEmpty()) {
        co_return {};
    }
    co_return co_await runOnDbThread(mDatabase, [artist](DatabaseInterface &db) {
        return db.tracksDataFromAuthor(artist);
    });
}

QCoro::Task<DataTypes::ListTrackDataType> DatabaseTrackBridge::expandGenre(const QString &genre)
{
    if (genre.isEmpty()) {
        co_return {};
    }
    co_return co_await runOnDbThread(mDatabase, [genre](DatabaseInterface &db) {
        return db.tracksDataFromGenre(genre);
    });
}

#include "moc_databasetrackbridge.cpp"
