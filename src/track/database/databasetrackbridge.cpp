/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "databasetrackbridge.h"

#include "databaseinterface.h"

#include <QCoro/QCoroFuture>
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
        co_return std::unexpected(ResolveError::TemporarilyUnavailable);
    }

    QPromise<void> promise;
    auto future = promise.future();
    promise.start();

    auto result = std::make_shared<R>(std::unexpected(ResolveError::TemporarilyUnavailable));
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

template<typename Fn>
QCoro::Task<DatabaseTrackBridge::TrackQueryResult> lookupTrackData(QPointer<DatabaseInterface> database, bool isValid, Fn &&fn)
{
    if (!isValid) {
        co_return std::unexpected(ResolveError::NotFound);
    }

    co_return co_await runOnDbThread(database, [f = std::forward<Fn>(fn)](DatabaseInterface &db) mutable -> DatabaseTrackBridge::TrackQueryResult {
        auto data = f(db);
        if (data.isEmpty()) {
            return std::unexpected(ResolveError::NotFound);
        }
        return data;
    });
}

template<typename Fn>
QCoro::Task<DatabaseTrackBridge::TrackListQueryResult> expandTrackList(QPointer<DatabaseInterface> database, bool isValid, Fn &&fn)
{
    if (!isValid) {
        co_return std::unexpected(ResolveError::NotFound);
    }

    co_return co_await runOnDbThread(database, std::forward<Fn>(fn));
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
        connect(mDatabase, &DatabaseInterface::cleanedDatabase, this, &DatabaseTrackBridge::cleanedDatabase);
    }
}

DatabaseTrackBridge::~DatabaseTrackBridge() = default;

QCoro::Task<DatabaseTrackBridge::TrackQueryResult> DatabaseTrackBridge::lookupTrackById(qulonglong id)
{
    co_return co_await lookupTrackData(mDatabase, id != 0, [id](DatabaseInterface &db) {
        return db.trackDataFromDatabaseId(id);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackQueryResult> DatabaseTrackBridge::lookupRadioById(qulonglong id)
{
    co_return co_await lookupTrackData(mDatabase, id != 0, [id](DatabaseInterface &db) {
        return db.radioDataFromDatabaseId(id);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackQueryResult> DatabaseTrackBridge::lookupTrackByUrl(const QUrl &url)
{
    co_return co_await lookupTrackData(mDatabase, url.isValid(), [url](DatabaseInterface &db) {
        const auto id = db.trackIdFromFileName(url);
        if (id == 0) {
            return DataTypes::TrackDataType{};
        }
        return db.trackDataFromDatabaseIdAndUrl(id, url);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackQueryResult> DatabaseTrackBridge::lookupRadioByUrl(const QUrl &url)
{
    co_return co_await lookupTrackData(mDatabase, url.isValid(), [url](DatabaseInterface &db) {
        const auto id = db.radioIdFromFileName(url);
        if (id == 0) {
            return DataTypes::TrackDataType{};
        }
        return db.radioDataFromDatabaseId(id);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackQueryResult> DatabaseTrackBridge::lookupTrackByTags(const TrackMatchCriteria &criteria)
{
    co_return co_await lookupTrackData(mDatabase, !criteria.isEmpty(), [criteria](DatabaseInterface &db) {
        const auto id = db.trackIdFromTitleAlbumTrackDiscNumber(criteria.title, criteria.artist, criteria.album, criteria.trackNumber, criteria.discNumber);
        if (id == 0) {
            return DataTypes::TrackDataType{};
        }
        return db.trackDataFromDatabaseId(id);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackListQueryResult> DatabaseTrackBridge::expandAlbum(qulonglong albumId)
{
    co_return co_await expandTrackList(mDatabase, albumId != 0, [albumId](DatabaseInterface &db) -> TrackListQueryResult {
        return db.albumData(albumId);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackListQueryResult> DatabaseTrackBridge::expandArtist(const QString &artist)
{
    co_return co_await expandTrackList(mDatabase, !artist.isEmpty(), [artist](DatabaseInterface &db) -> TrackListQueryResult {
        return db.tracksDataFromAuthor(artist);
    });
}

QCoro::Task<DatabaseTrackBridge::TrackListQueryResult> DatabaseTrackBridge::expandGenre(const QString &genre)
{
    co_return co_await expandTrackList(mDatabase, !genre.isEmpty(), [genre](DatabaseInterface &db) -> TrackListQueryResult {
        return db.tracksDataFromGenre(genre);
    });
}

#include "moc_databasetrackbridge.cpp"
