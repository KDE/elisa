/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "radiotrackprovider.h"

#include "databasetrackbridge.h"
#include "databasetrackutils.h"
#include "tracknotifier.h"
#include "trackutils.h"

#include <KLocalizedString>

#include <utility>

RadioTrackProvider::RadioTrackProvider(DatabaseTrackBridge *bridge, TrackNotifier *notifier, QObject *parent)
    : TrackProvider(notifier, parent)
    , mBridge(bridge)
{
    if (mBridge) {
        connect(mBridge, &DatabaseTrackBridge::radioAdded, this, &RadioTrackProvider::onRadioAdded);
        connect(mBridge, &DatabaseTrackBridge::radioModified, this, &RadioTrackProvider::onRadioModified);
        connect(mBridge, &DatabaseTrackBridge::radioRemoved, this, &RadioTrackProvider::onRadioRemoved);
        connect(mBridge, &DatabaseTrackBridge::cleanedDatabase, this, &RadioTrackProvider::onCleanedDatabase);
    }
}

RadioTrackProvider::~RadioTrackProvider() = default;

ResolveDecision RadioTrackProvider::resolveEntry(const DataTypes::EntryData &entry)
{
    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    const qulonglong id = entry.musicData.databaseId();
    const bool explicitRadio = entry.musicData.hasElementType() && entry.musicData.elementType() == ElisaUtils::Radio;
    const bool implicitStream = !entry.musicData.hasElementType() && id == 0 && url.isValid() && ElisaUtils::isStreamUrl(url);

    if (!explicitRadio && !implicitStream) {
        return NotHandled{};
    }

    if (id != 0) {
        if (url.isValid()) {
            return TrackPtr{cachedOrNewById(id, trackDataFromEntry(entry))};
        }
        if (const auto key = DatabaseTrackUtils::databaseIdKeyForEntry(entry, ElisaUtils::Radio); key.has_value()) {
            return DeferredLookup{.candidates = {*key}};
        }
        return NotHandled{};
    }

    if (!url.isValid()) {
        return NotHandled{};
    }

    return TrackPtr{cachedOrNewAdHoc(url, trackDataFromEntry(entry), true)};
}

ResolveDecision RadioTrackProvider::resolveRestore(const TrackRestoreData &data)
{
    QList<TrackLookupKey> candidates;
    if (data.entryType == ElisaUtils::Radio) {
        if (const auto idKey = DatabaseTrackUtils::numericProviderIdKey(ElisaUtils::Radio, data.providerRestoreId); idKey.has_value()) {
            candidates.append(*idKey);
        }
    }

    if (data.resourceUrl.isValid() && ElisaUtils::isStreamUrl(data.resourceUrl)) {
        candidates.append(TrackLookupKey{TrackUrlKey{.url = data.resourceUrl}});
    }

    if (!candidates.isEmpty()) {
        return DeferredLookup{.candidates = std::move(candidates)};
    }

    return NotHandled{};
}

QCoro::Task<LookupResult> RadioTrackProvider::lookupTrack(TrackLookupKey key)
{
    QPointer<RadioTrackProvider> self(this);

    if (const auto *idKey = std::get_if<TrackProviderIdKey>(&key)) {
        if (idKey->entryType != ElisaUtils::Radio) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        if (!mBridge) {
            co_return std::unexpected(ResolveError::TemporarilyUnavailable);
        }
        const qulonglong id = DatabaseTrackUtils::parseNumericRestoreId(idKey->providerRestoreId);
        if (id == 0) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        auto data = co_await mBridge->lookupRadioById(id);
        if (!self) {
            co_return std::unexpected(ResolveError::Cancelled);
        }
        if (!data.has_value()) {
            co_return std::unexpected(data.error());
        }
        const qulonglong resolvedId = data->databaseId() != 0 ? data->databaseId() : id;
        co_return TrackPtr{self->cachedOrNewById(resolvedId, std::move(*data))};
    }

    if (const auto *urlKey = std::get_if<TrackUrlKey>(&key)) {
        if (!urlKey->url.isValid() || !ElisaUtils::isStreamUrl(urlKey->url)) {
            co_return std::unexpected(ResolveError::NotFound);
        }
        if (mBridge) {
            auto data = co_await mBridge->lookupRadioByUrl(urlKey->url);
            if (!self) {
                co_return std::unexpected(ResolveError::Cancelled);
            }
            if (data.has_value() && data->databaseId() != 0) {
                co_return TrackPtr{self->cachedOrNewById(data->databaseId(), std::move(*data))};
            }
        }
        DataTypes::TrackDataType meta;
        meta[DataTypes::ResourceRole] = urlKey->url;
        co_return TrackPtr{self->cachedOrNewAdHoc(urlKey->url, std::move(meta), false)};
    }

    co_return std::unexpected(ResolveError::NotFound);
}

void RadioTrackProvider::onActiveTrackChanged(const TrackPtr &track)
{
    auto nextRadio = std::dynamic_pointer_cast<RadioTrack>(track);
    if (auto previousRadio = mActiveTrack.lock(); previousRadio && previousRadio != nextRadio) {
        previousRadio->clearLiveStreamMetadata();
    }
    mActiveTrack = nextRadio;
}

std::shared_ptr<RadioTrack> RadioTrackProvider::cachedOrNewById(qulonglong id, DataTypes::TrackDataType metadata)
{
    if (id == 0) {
        return nullptr;
    }

    if (auto existing = mCacheById.find(id)) {
        return existing;
    }

    const QUrl url = metadata.resourceURI();
    if (url.isValid()) {
        if (auto adhoc = mCacheByUrl.find(url); adhoc && !adhoc->databaseId().has_value()) {
            auto upgrade = [&]() {
                adhoc->adoptDatabaseIdentity(id, std::move(metadata));
                adhoc->setAvailable(true);
            };
            if (notifier()) {
                notifier()->runBatched(upgrade);
            } else {
                upgrade();
            }
            mCacheById.insert(id, adhoc);
            return adhoc;
        }
    }

    auto track = std::make_shared<RadioTrack>(std::move(metadata), id, notifier());
    mCacheById.insert(id, track);
    if (url.isValid()) {
        mCacheByUrl.insert(url, track);
    }
    return track;
}

int RadioTrackProvider::cachedRadioByIdCount() const
{
    return mCacheById.liveCount();
}

int RadioTrackProvider::cachedRadioByUrlCount() const
{
    return mCacheByUrl.liveCount();
}

void RadioTrackProvider::onLiveStreamMetadataChanged(const QString &title, const QString &artist)
{
    if (auto active = mActiveTrack.lock()) {
        active->setLiveStreamMetadata(title, artist);
    }
}

void RadioTrackProvider::onRadioAdded(const DataTypes::TrackDataType &radio)
{
    const qulonglong id = radio.databaseId();
    if (id == 0) {
        return;
    }

    if (auto existing = mCacheById.find(id)) {
        auto applyUpdate = [&]() {
            existing->setMetadata(radio);
            existing->setAvailable(true);
        };
        if (notifier()) {
            notifier()->runBatched(applyUpdate);
        } else {
            applyUpdate();
        }
        const QUrl url = existing->metadata().resourceURI();
        if (url.isValid()) {
            mCacheByUrl.insert(url, existing);
        }
    } else if (const QUrl url = radio.resourceURI(); url.isValid()) {
        if (auto adhoc = mCacheByUrl.find(url); adhoc && !adhoc->databaseId().has_value()) {
            auto adopt = [&]() {
                adhoc->adoptDatabaseIdentity(id, radio);
                adhoc->setAvailable(true);
            };
            if (notifier()) {
                notifier()->runBatched(adopt);
            } else {
                adopt();
            }
            mCacheById.insert(id, adhoc);
        }
    }

    Q_EMIT tracksAvailable();
}

void RadioTrackProvider::onRadioModified(const DataTypes::TrackDataType &radio)
{
    const qulonglong id = radio.databaseId();
    if (id == 0) {
        return;
    }

    if (auto existing = mCacheById.find(id)) {
        const QUrl oldUrl = existing->metadata().resourceURI();
        const QUrl newUrl = radio.resourceURI();
        if (oldUrl != newUrl && oldUrl.isValid()) {
            mCacheByUrl.eraseIfMatches(oldUrl, existing);
        }
        auto applyUpdate = [&]() {
            existing->setMetadata(radio);
            existing->setAvailable(true);
        };
        if (notifier()) {
            notifier()->runBatched(applyUpdate);
        } else {
            applyUpdate();
        }
        if (newUrl.isValid()) {
            mCacheByUrl.insert(newUrl, existing);
        }
    }
}

void RadioTrackProvider::onRadioRemoved(qulonglong id)
{
    if (auto existing = mCacheById.find(id)) {
        existing->setAvailable(false, i18nc("@info:status", "Radio station removed from library"));
    }
}

void RadioTrackProvider::onCleanedDatabase()
{
    if (mCacheById.isEmpty()) {
        return;
    }

    auto markAllUnavailable = [&]() {
        mCacheById.forEachLive([](const std::shared_ptr<RadioTrack> &radio) {
            radio->setAvailable(false, i18nc("@info:status", "Radio station removed from library"));
        });
    };

    if (notifier()) {
        notifier()->runBatched(markAllUnavailable);
    } else {
        markAllUnavailable();
    }
}

std::shared_ptr<RadioTrack> RadioTrackProvider::cachedOrNewAdHoc(const QUrl &url, DataTypes::TrackDataType metadata, bool lookupSavedIdentity)
{
    if (auto existing = mCacheByUrl.find(url)) {
        return existing;
    }

    if (!metadata.resourceURI().isValid()) {
        metadata[DataTypes::ResourceRole] = url;
    }

    auto track = std::make_shared<RadioTrack>(std::move(metadata), std::nullopt, notifier());
    mCacheByUrl.insert(url, track);

    if (lookupSavedIdentity && mBridge) {
        tryAdoptSavedRadioAsync(url, track);
    }

    return track;
}

QCoro::Task<void> RadioTrackProvider::tryAdoptSavedRadioAsync(QUrl url, std::weak_ptr<RadioTrack> weakTrack)
{
    if (!mBridge) {
        co_return;
    }

    QPointer<RadioTrackProvider> self(this);
    auto data = co_await mBridge->lookupRadioByUrl(url);
    if (!self || !data.has_value()) {
        co_return;
    }

    const qulonglong radioId = data->databaseId();
    if (radioId == 0) {
        co_return;
    }

    auto track = weakTrack.lock();
    if (!track) {
        co_return;
    }

    if (auto existingById = self->mCacheById.find(radioId); existingById && existingById != track) {
        self->mCacheByUrl.insert(url, existingById);
        if (self->notifier()) {
            self->notifier()->notifyReplaced(track, existingById);
        }
        co_return;
    }

    auto adopt = [&]() {
        track->adoptDatabaseIdentity(radioId, std::move(*data));
        track->setAvailable(true);
    };
    if (self->notifier()) {
        self->notifier()->runBatched(adopt);
    } else {
        adopt();
    }
    self->mCacheById.insert(radioId, track);
}

#include "moc_radiotrackprovider.cpp"
