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
        connect(mBridge, &DatabaseTrackBridge::cleanedDatabase, this, &DatabaseTrackProvider::onCleanedDatabase);
    }
}

DatabaseTrackProvider::~DatabaseTrackProvider() = default;

ResolveDecision DatabaseTrackProvider::resolveEntry(const DataTypes::EntryData &entry)
{
    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    const qulonglong id = entry.musicData.databaseId();
    const ElisaUtils::PlayListEntryType entryType =
        entry.musicData.hasElementType() ? entry.musicData.elementType() : (id == 0 && url.isValid() ? ElisaUtils::FileName : ElisaUtils::Unknown);

    if (isContainerType(entryType)) {
        const QString title = !entry.title.isEmpty() ? entry.title : entry.musicData[DataTypes::TitleRole].toString();
        const QString providerRestoreId = id != 0 ? QString::number(id) : QString{};
        return TrackPtr{std::make_shared<PendingContainerTrack>(entryType, title, providerRestoreId, url, notifier())};
    }

    if (entryType == ElisaUtils::Track && id != 0 && url.isValid()) {
        return TrackPtr{cachedOrNew(id, trackDataFromEntry(entry))};
    }

    if (const auto key = DatabaseTrackUtils::databaseIdKeyForEntry(entry, ElisaUtils::Track); key.has_value()) {
        return DeferredLookup{.candidates = {*key}};
    }

    return NotHandled{};
}

ResolveDecision DatabaseTrackProvider::resolveRestore(const TrackRestoreData &data)
{
    if (data.entryType != ElisaUtils::Track && data.entryType != ElisaUtils::Unknown) {
        return NotHandled{};
    }

    QList<TrackLookupKey> candidates;
    if (const auto idKey = DatabaseTrackUtils::numericProviderIdKey(data.entryType, data.providerRestoreId); idKey.has_value()) {
        candidates.append(*idKey);
    }

    if (data.resourceUrl.isValid() && !ElisaUtils::isStreamUrl(data.resourceUrl)) {
        candidates.append(TrackLookupKey{TrackUrlKey{.url = data.resourceUrl}});
    }

    TrackMatchCriteria criteria{
        .title = data.title,
        .artist = data.artist,
        .album = data.album.isEmpty() ? std::nullopt : std::optional<QString>{data.album},
        .trackNumber = data.trackNumber,
        .discNumber = data.discNumber,
    };
    if (!criteria.isEmpty()) {
        candidates.append(TrackLookupKey{std::move(criteria)});
    }

    if (!candidates.isEmpty()) {
        return DeferredLookup{.candidates = std::move(candidates)};
    }

    return NotHandled{};
}

QCoro::Task<LookupResult> DatabaseTrackProvider::lookupTrack(TrackLookupKey key)
{
    if (!mBridge) {
        co_return std::unexpected(ResolveError::TemporarilyUnavailable);
    }

    QPointer self(this);

    if (const auto *idKey = std::get_if<TrackProviderIdKey>(&key)) {
        if (idKey->entryType != ElisaUtils::Track && idKey->entryType != ElisaUtils::Unknown) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        const qulonglong id = DatabaseTrackUtils::parseNumericRestoreId(idKey->providerRestoreId);
        if (id == 0) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        auto data = co_await mBridge->lookupTrackById(id);
        if (!self) {
            co_return std::unexpected(ResolveError::Cancelled);
        }
        if (!data.has_value()) {
            co_return std::unexpected(data.error());
        }
        const qulonglong resolvedId = data->databaseId() != 0 ? data->databaseId() : id;
        co_return TrackPtr{self->cachedOrNew(resolvedId, std::move(*data))};
    }

    if (const auto *urlKey = std::get_if<TrackUrlKey>(&key)) {
        if (!urlKey->url.isValid() || ElisaUtils::isStreamUrl(urlKey->url)) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        auto data = co_await mBridge->lookupTrackByUrl(urlKey->url);
        if (!self) {
            co_return std::unexpected(ResolveError::Cancelled);
        }
        if (!data.has_value()) {
            co_return std::unexpected(data.error());
        }
        const qulonglong id = data->databaseId();
        if (id == 0) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        co_return TrackPtr{self->cachedOrNew(id, std::move(*data))};
    }

    if (const auto *criteria = std::get_if<TrackMatchCriteria>(&key)) {
        if (criteria->isEmpty()) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        auto data = co_await mBridge->lookupTrackByTags(*criteria);
        if (!self) {
            co_return std::unexpected(ResolveError::Cancelled);
        }
        if (!data.has_value()) {
            co_return std::unexpected(data.error());
        }
        const qulonglong id = data->databaseId();
        if (id == 0) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        co_return TrackPtr{self->cachedOrNew(id, std::move(*data))};
    }

    co_return std::unexpected(ResolveError::NotFound);
}

bool DatabaseTrackProvider::isContainerType(ElisaUtils::PlayListEntryType type) const
{
    return type == ElisaUtils::Album || type == ElisaUtils::Artist || type == ElisaUtils::Genre;
}

QCoro::Task<ExpansionResult> DatabaseTrackProvider::expandContainer(TrackRestoreData container)
{
    if (!mBridge) {
        co_return std::unexpected(ResolveError::TemporarilyUnavailable);
    }

    QPointer self(this);
    DatabaseTrackBridge::TrackListQueryResult rows = std::unexpected(ResolveError::NotFound);

    switch (container.entryType) {
    case ElisaUtils::Album: {
        bool ok = false;
        const qulonglong albumId = container.providerRestoreId.toULongLong(&ok);
        if (!ok || albumId == 0) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        rows = co_await mBridge->expandAlbum(albumId);
        break;
    }
    case ElisaUtils::Artist:
        if (container.title.isEmpty()) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        rows = co_await mBridge->expandArtist(container.title);
        break;
    case ElisaUtils::Genre:
        if (container.title.isEmpty()) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        rows = co_await mBridge->expandGenre(container.title);
        break;
    default:
        co_return std::unexpected(ResolveError::NotFound);
    }

    if (!self) {
        co_return std::unexpected(ResolveError::Cancelled);
    }
    if (!rows.has_value()) {
        co_return std::unexpected(rows.error());
    }

    QList<TrackPtr> result;
    result.reserve(rows->size());
    for (auto &row : *rows) {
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

    if (auto existing = mCache.find(id)) {
        return existing;
    }

    auto track = std::make_shared<DatabaseTrack>(id, std::move(metadata), notifier());
    mCache.insert(id, track);
    return track;
}

int DatabaseTrackProvider::cachedTrackCount() const
{
    return mCache.liveCount();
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
                if (auto existing = mCache.find(id)) {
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

    if (auto existing = mCache.find(id)) {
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
    if (auto existing = mCache.find(id)) {
        existing->setAvailable(false, i18nc("@info:status", "Track removed from library"));
    }
}

void DatabaseTrackProvider::onCleanedDatabase()
{
    if (mCache.isEmpty()) {
        return;
    }

    auto markAllUnavailable = [&]() {
        mCache.forEachLive([](const std::shared_ptr<DatabaseTrack> &track) {
            track->setAvailable(false, i18nc("@info:status", "Track removed from library"));
        });
    };

    if (notifier()) {
        notifier()->runBatched(markAllUnavailable);
    } else {
        markAllUnavailable();
    }
}

#include "moc_databasetrackprovider.cpp"
