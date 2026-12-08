/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "databasetrackprovider.h"

#include "databasetrackbridge.h"
#include "databasetrackutils.h"
#include "pendingcontainertrack.h"
#include "tracknotifier.h"
#include "trackutils.h"

#include <KLocalizedString>

#include <utility>

DatabaseTrackProvider::DatabaseTrackProvider(DatabaseTrackBridge *bridge, TrackNotifier *notifier, QObject *parent)
    : TrackProvider(notifier, parent)
    , mBridge(bridge)
{
    if (mBridge) {
        connect(mBridge, &DatabaseTrackBridge::tracksAdded, this, &DatabaseTrackProvider::onTracksAdded);
        connect(mBridge, &DatabaseTrackBridge::trackModified, this, &DatabaseTrackProvider::onTrackModified);
        connect(mBridge, &DatabaseTrackBridge::trackRemoved, this, &DatabaseTrackProvider::onTrackRemoved);
    }
}

DatabaseTrackProvider::~DatabaseTrackProvider()
{
    *mAlive = false;
}

TrackPtr DatabaseTrackProvider::tryResolveEntry(const DataTypes::EntryData &entry)
{
    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    const qulonglong id = entry.musicData.databaseId();
    const ElisaUtils::PlayListEntryType entryType =
        entry.musicData.hasElementType() ? entry.musicData.elementType() : (id == 0 && url.isValid() ? ElisaUtils::FileName : entry.musicData.elementType());

    if (isContainerType(entryType)) {
        const QString title = !entry.title.isEmpty() ? entry.title : entry.musicData[DataTypes::TitleRole].toString();
        const QString providerRestoreId = id != 0 ? QString::number(id) : QString{};
        return std::make_shared<PendingContainerTrack>(entryType, title, providerRestoreId, url, notifier());
    }

    if (entryType != ElisaUtils::Track || id == 0 || !url.isValid()) {
        return nullptr;
    }

    return cachedOrNew(id, trackDataFromEntry(entry));
}

TrackPtr DatabaseTrackProvider::tryResolveRestore(const TrackRestoreData &data)
{
    Q_UNUSED(data)
    return nullptr;
}

std::optional<TrackLookupKey> DatabaseTrackProvider::deferredKeyForEntry(const DataTypes::EntryData &entry) const
{
    return DatabaseTrackUtils::databaseIdKeyForEntry(entry, ElisaUtils::Track);
}

std::optional<TrackLookupKey> DatabaseTrackProvider::deferredKeyForRestore(const TrackRestoreData &data) const
{
    if (data.entryType != ElisaUtils::Track && data.entryType != ElisaUtils::Unknown) {
        return std::nullopt;
    }

    if (const auto idKey = DatabaseTrackUtils::numericProviderIdKey(data.entryType, data.providerRestoreId); idKey.has_value()) {
        return idKey;
    }

    if (data.resourceUrl.isValid() && !ElisaUtils::isStreamUrl(data.resourceUrl)) {
        return TrackLookupKey{TrackUrlKey{.url = data.resourceUrl}};
    }

    TrackMatchCriteria criteria{
        .title = data.title,
        .artist = data.artist,
        .album = data.album.isEmpty() ? std::nullopt : std::optional<QString>{data.album},
        .trackNumber = data.trackNumber,
        .discNumber = data.discNumber,
    };
    if (!criteria.isEmpty()) {
        return TrackLookupKey{std::move(criteria)};
    }

    return std::nullopt;
}

QCoro::Task<TrackPtr> DatabaseTrackProvider::lookupTrack(TrackLookupKey key)
{
    if (!mBridge) {
        co_return nullptr;
    }

    QPointer<DatabaseTrackProvider> self(this);

    if (const auto *idKey = std::get_if<TrackProviderIdKey>(&key)) {
        if (idKey->entryType != ElisaUtils::Track && idKey->entryType != ElisaUtils::Unknown) {
            co_return nullptr;
        }
        const qulonglong id = DatabaseTrackUtils::parseNumericRestoreId(idKey->providerRestoreId);
        if (id == 0) {
            co_return nullptr;
        }
        auto data = co_await mBridge->lookupTrackById(id);
        if (!self || !data.has_value()) {
            co_return nullptr;
        }
        const qulonglong resolvedId = data->databaseId() != 0 ? data->databaseId() : id;
        co_return self->cachedOrNew(resolvedId, std::move(*data));
    }

    if (const auto *urlKey = std::get_if<TrackUrlKey>(&key)) {
        if (!urlKey->url.isValid() || ElisaUtils::isStreamUrl(urlKey->url)) {
            co_return nullptr;
        }
        auto data = co_await mBridge->lookupTrackByUrl(urlKey->url);
        if (!self || !data.has_value()) {
            co_return nullptr;
        }
        const qulonglong id = data->databaseId();
        if (id == 0) {
            co_return nullptr;
        }
        co_return self->cachedOrNew(id, std::move(*data));
    }

    if (const auto *criteria = std::get_if<TrackMatchCriteria>(&key)) {
        if (criteria->isEmpty()) {
            co_return nullptr;
        }
        auto data = co_await mBridge->lookupTrackByTags(*criteria);
        if (!self || !data.has_value()) {
            co_return nullptr;
        }
        const qulonglong id = data->databaseId();
        if (id == 0) {
            co_return nullptr;
        }
        co_return self->cachedOrNew(id, std::move(*data));
    }

    co_return nullptr;
}

bool DatabaseTrackProvider::isContainerType(ElisaUtils::PlayListEntryType type) const
{
    return type == ElisaUtils::Album || type == ElisaUtils::Artist || type == ElisaUtils::Genre;
}

QCoro::Task<QList<TrackPtr>> DatabaseTrackProvider::expandContainer(TrackRestoreData container)
{
    if (!mBridge) {
        co_return {};
    }

    QPointer<DatabaseTrackProvider> self(this);
    DataTypes::ListTrackDataType rows;

    switch (container.entryType) {
    case ElisaUtils::Album: {
        bool ok = false;
        const qulonglong albumId = container.providerRestoreId.toULongLong(&ok);
        if (!ok || albumId == 0) {
            co_return {};
        }
        rows = co_await mBridge->expandAlbum(albumId);
        break;
    }
    case ElisaUtils::Artist:
        if (container.title.isEmpty()) {
            co_return {};
        }
        rows = co_await mBridge->expandArtist(container.title);
        break;
    case ElisaUtils::Genre:
        if (container.title.isEmpty()) {
            co_return {};
        }
        rows = co_await mBridge->expandGenre(container.title);
        break;
    default:
        co_return {};
    }

    if (!self) {
        co_return {};
    }

    QList<TrackPtr> result;
    result.reserve(rows.size());
    for (auto &row : rows) {
        const qulonglong id = row.databaseId();
        if (id != 0) {
            result.append(self->cachedOrNew(id, std::move(row)));
        }
    }
    co_return result;
}

std::shared_ptr<DatabaseTrack> DatabaseTrackProvider::cachedOrNew(qulonglong id, DataTypes::TrackDataType metadata)
{
    if (id == 0) {
        return nullptr;
    }

    if (auto existing = findCached(id)) {
        return existing;
    }

    auto track = std::shared_ptr<DatabaseTrack>(new DatabaseTrack(id, std::move(metadata), notifier()), [alive = mAlive, this, id](DatabaseTrack *ptr) {
        if (*alive) {
            if (const auto it = mCache.constFind(id); it != mCache.cend() && it->expired()) {
                mCache.erase(it);
            }
        }
        delete ptr;
    });
    mCache.insert(id, track);
    return track;
}

int DatabaseTrackProvider::cachedTrackCount() const
{
    int count = 0;
    for (const auto &weakTrack : mCache) {
        if (!weakTrack.expired()) {
            ++count;
        }
    }
    return count;
}

void DatabaseTrackProvider::onTracksAdded(const DataTypes::ListTrackDataType &allTracks)
{
    if (!mCache.isEmpty()) {
        auto updateTracks = [&]() {
            for (const auto &trackData : allTracks) {
                const qulonglong id = trackData.databaseId();
                if (id == 0) {
                    continue;
                }
                if (auto existing = findCached(id)) {
                    existing->setMetadata(trackData);
                    existing->setAvailable(true);
                }
            }
        };

        if (notifier()) {
            notifier()->runBatched(updateTracks);
        } else {
            updateTracks();
        }
    }

    if (!allTracks.isEmpty()) {
        Q_EMIT tracksAvailable();
    }
}

void DatabaseTrackProvider::onTrackModified(const DataTypes::TrackDataType &track)
{
    const qulonglong id = track.databaseId();
    if (id == 0) {
        return;
    }

    if (auto existing = findCached(id)) {
        auto applyModify = [&]() {
            existing->setMetadata(track);
            existing->setAvailable(true);
        };
        if (notifier()) {
            notifier()->runBatched(applyModify);
        } else {
            applyModify();
        }
    }
}

void DatabaseTrackProvider::onTrackRemoved(qulonglong id)
{
    if (auto existing = findCached(id)) {
        existing->setAvailable(false, i18nc("@info:status", "Track removed from library"));
    }
}

std::shared_ptr<DatabaseTrack> DatabaseTrackProvider::findCached(qulonglong id)
{
    const auto it = mCache.constFind(id);
    if (it == mCache.cend()) {
        return nullptr;
    }
    if (auto existing = it->lock()) {
        return existing;
    }
    mCache.erase(it);
    return nullptr;
}

#include "moc_databasetrackprovider.cpp"
