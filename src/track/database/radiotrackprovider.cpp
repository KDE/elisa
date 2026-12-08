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
    }
}

RadioTrackProvider::~RadioTrackProvider()
{
    *mAlive = false;
}

TrackPtr RadioTrackProvider::tryResolveEntry(const DataTypes::EntryData &entry)
{
    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    const qulonglong id = entry.musicData.databaseId();
    const bool explicitRadio = entry.musicData.hasElementType() && entry.musicData.elementType() == ElisaUtils::Radio;
    const bool implicitStream = !entry.musicData.hasElementType() && id == 0 && url.isValid() && ElisaUtils::isStreamUrl(url);

    if (!explicitRadio && !implicitStream) {
        return nullptr;
    }

    if (id != 0) {
        if (!url.isValid()) {
            return nullptr;
        }
        return cachedOrNewById(id, trackDataFromEntry(entry));
    }

    if (!url.isValid()) {
        return nullptr;
    }

    return cachedOrNewAdHoc(url, trackDataFromEntry(entry), true);
}

TrackPtr RadioTrackProvider::tryResolveRestore(const TrackRestoreData &data)
{
    Q_UNUSED(data)
    return nullptr;
}

std::optional<TrackLookupKey> RadioTrackProvider::deferredKeyForEntry(const DataTypes::EntryData &entry) const
{
    return DatabaseTrackUtils::databaseIdKeyForEntry(entry, ElisaUtils::Radio);
}

std::optional<TrackLookupKey> RadioTrackProvider::deferredKeyForRestore(const TrackRestoreData &data) const
{
    if (data.entryType == ElisaUtils::Radio) {
        if (const auto idKey = DatabaseTrackUtils::numericProviderIdKey(ElisaUtils::Radio, data.providerRestoreId); idKey.has_value()) {
            return idKey;
        }
    }

    if (data.resourceUrl.isValid() && ElisaUtils::isStreamUrl(data.resourceUrl)) {
        return TrackLookupKey{TrackUrlKey{.url = data.resourceUrl}};
    }

    return std::nullopt;
}

QCoro::Task<TrackPtr> RadioTrackProvider::lookupTrack(TrackLookupKey key)
{
    QPointer<RadioTrackProvider> self(this);

    if (const auto *idKey = std::get_if<TrackProviderIdKey>(&key)) {
        if (idKey->entryType != ElisaUtils::Radio || !mBridge) {
            co_return nullptr;
        }
        const qulonglong id = DatabaseTrackUtils::parseNumericRestoreId(idKey->providerRestoreId);
        if (id == 0) {
            co_return nullptr;
        }
        auto data = co_await mBridge->lookupRadioById(id);
        if (!self || !data.has_value()) {
            co_return nullptr;
        }
        const qulonglong resolvedId = data->databaseId() != 0 ? data->databaseId() : id;
        co_return self->cachedOrNewById(resolvedId, std::move(*data));
    }

    if (const auto *urlKey = std::get_if<TrackUrlKey>(&key)) {
        if (!urlKey->url.isValid() || !ElisaUtils::isStreamUrl(urlKey->url)) {
            co_return nullptr;
        }
        if (mBridge) {
            auto data = co_await mBridge->lookupRadioByUrl(urlKey->url);
            if (!self) {
                co_return nullptr;
            }
            if (data.has_value() && data->databaseId() != 0) {
                co_return self->cachedOrNewById(data->databaseId(), std::move(*data));
            }
        }
        DataTypes::TrackDataType meta;
        meta[DataTypes::ResourceRole] = urlKey->url;
        co_return self->cachedOrNewAdHoc(urlKey->url, std::move(meta), false);
    }

    co_return nullptr;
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

    if (auto existing = findCachedById(id)) {
        return existing;
    }

    const QUrl url = metadata.resourceURI();
    if (url.isValid()) {
        if (auto adhoc = findCachedByUrl(url); adhoc && !adhoc->databaseId().has_value()) {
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

    auto track = makeManagedRadio(std::move(metadata), id);
    mCacheById.insert(id, track);
    if (url.isValid()) {
        mCacheByUrl.insert(url, track);
    }
    return track;
}

int RadioTrackProvider::cachedRadioByIdCount() const
{
    int count = 0;
    for (const auto &weakTrack : mCacheById) {
        if (!weakTrack.expired()) {
            ++count;
        }
    }
    return count;
}

int RadioTrackProvider::cachedRadioByUrlCount() const
{
    int count = 0;
    for (const auto &weakTrack : mCacheByUrl) {
        if (!weakTrack.expired()) {
            ++count;
        }
    }
    return count;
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

    if (auto existing = findCachedById(id)) {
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
        if (auto adhoc = findCachedByUrl(url); adhoc && !adhoc->databaseId().has_value()) {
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

    if (auto existing = findCachedById(id)) {
        const QUrl oldUrl = existing->metadata().resourceURI();
        const QUrl newUrl = radio.resourceURI();
        if (oldUrl != newUrl && oldUrl.isValid()) {
            if (const auto it = mCacheByUrl.constFind(oldUrl); it != mCacheByUrl.cend() && it->lock() == existing) {
                mCacheByUrl.erase(it);
            }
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
    if (auto existing = findCachedById(id)) {
        existing->setAvailable(false, i18nc("@info:status", "Radio station removed from library"));
    }
}

std::shared_ptr<RadioTrack> RadioTrackProvider::findCachedById(qulonglong id)
{
    const auto it = mCacheById.constFind(id);
    if (it == mCacheById.cend()) {
        return nullptr;
    }
    if (auto existing = it->lock()) {
        return existing;
    }
    mCacheById.erase(it);
    return nullptr;
}

std::shared_ptr<RadioTrack> RadioTrackProvider::findCachedByUrl(const QUrl &url)
{
    const auto it = mCacheByUrl.constFind(url);
    if (it == mCacheByUrl.cend()) {
        return nullptr;
    }
    if (auto existing = it->lock()) {
        return existing;
    }
    mCacheByUrl.erase(it);
    return nullptr;
}

std::shared_ptr<RadioTrack> RadioTrackProvider::cachedOrNewAdHoc(const QUrl &url, DataTypes::TrackDataType metadata, bool lookupSavedIdentity)
{
    if (auto existing = findCachedByUrl(url)) {
        return existing;
    }

    if (!metadata.resourceURI().isValid()) {
        metadata[DataTypes::ResourceRole] = url;
    }

    auto track = makeManagedRadio(std::move(metadata), std::nullopt);
    mCacheByUrl.insert(url, track);

    if (lookupSavedIdentity && mBridge) {
        tryAdoptSavedRadioAsync(url, track);
    }

    return track;
}

std::shared_ptr<RadioTrack> RadioTrackProvider::makeManagedRadio(DataTypes::TrackDataType metadata, std::optional<qulonglong> databaseId)
{
    return std::shared_ptr<RadioTrack>(new RadioTrack(std::move(metadata), databaseId, notifier()), [alive = mAlive, this](RadioTrack *ptr) {
        if (*alive) {
            if (const auto id = ptr->databaseId(); id.has_value()) {
                if (const auto it = mCacheById.constFind(*id); it != mCacheById.cend() && it->expired()) {
                    mCacheById.erase(it);
                }
            }
            const QUrl url = ptr->metadata().resourceURI();
            if (url.isValid()) {
                if (const auto it = mCacheByUrl.constFind(url); it != mCacheByUrl.cend() && it->expired()) {
                    mCacheByUrl.erase(it);
                }
            }
        }
        delete ptr;
    });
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

    if (auto existingById = self->findCachedById(radioId); existingById && existingById != track) {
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
