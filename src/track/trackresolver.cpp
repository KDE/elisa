/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "trackresolver.h"

#include "pendingcontainertrack.h"
#include "trackutils.h"
#include "unresolvedtrack.h"

#include <KLocalizedString>

#include <QMetaObject>
#include <QPointer>

#include <algorithm>
#include <optional>
#include <utility>

using namespace Qt::Literals::StringLiterals;

namespace
{
QString providerRestoreIdForKey(const TrackLookupKey &key)
{
    const auto *idKey = std::get_if<TrackProviderIdKey>(&key);
    if (!idKey) {
        return {};
    }
    return std::visit(
        [](const auto &value) -> QString {
            if constexpr (std::is_same_v<std::decay_t<decltype(value)>, qulonglong>) {
                return value != 0 ? QString::number(value) : QString{};
            } else {
                return value;
            }
        },
        idKey->providerRestoreId);
}

DataTypes::TrackDataType fallbackMetadataFromRestore(const TrackRestoreData &data)
{
    DataTypes::TrackDataType fallback;
    if (!data.title.isEmpty()) {
        fallback[DataTypes::TitleRole] = data.title;
    }
    if (!data.artist.isEmpty()) {
        fallback[DataTypes::ArtistRole] = data.artist;
    }
    if (!data.album.isEmpty()) {
        fallback[DataTypes::AlbumRole] = data.album;
    }
    if (data.trackNumber.has_value()) {
        fallback[DataTypes::TrackNumberRole] = *data.trackNumber;
    }
    if (data.discNumber.has_value()) {
        fallback[DataTypes::DiscNumberRole] = *data.discNumber;
    }
    if (data.resourceUrl.isValid()) {
        fallback[DataTypes::ResourceRole] = data.resourceUrl;
    }
    return fallback;
}

bool hasAnyLiveTrack(const QList<std::weak_ptr<UnresolvedTrack>> &list)
{
    return std::ranges::any_of(list, [](const std::weak_ptr<UnresolvedTrack> &weakTrack) {
        return !weakTrack.expired();
    });
}

QUrl firstLiveFallbackUrl(const QList<std::weak_ptr<UnresolvedTrack>> &list)
{
    for (const auto &weakTrack : list) {
        if (const auto live = weakTrack.lock(); live && live->metadata().resourceURI().isValid()) {
            return live->metadata().resourceURI();
        }
    }
    return {};
}
} // namespace

TrackResolver::TrackResolver(QObject *parent)
    : AbstractTrackResolver(parent)
{
}

TrackResolver::~TrackResolver() = default;

TrackNotifier *TrackResolver::notifier() const
{
    return &mNotifier;
}

TrackPtr TrackResolver::trackForEntry(const DataTypes::EntryData &entry)
{
    if (!entry.isValid()) {
        return nullptr;
    }

    for (TrackProvider *provider : std::as_const(mProviders)) {
        if (auto resolved = provider->tryResolveEntry(entry)) {
            return resolved;
        }
    }

    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    const ElisaUtils::PlayListEntryType entryType =
        entry.musicData.hasElementType() ? entry.musicData.elementType() : (url.isValid() ? ElisaUtils::FileName : ElisaUtils::Unknown);

    for (const TrackProvider *provider : std::as_const(mProviders)) {
        if (const auto key = provider->deferredKeyForEntry(entry); key.has_value()) {
            auto unresolved = std::make_shared<UnresolvedTrack>(trackDataFromEntry(entry), entryType, providerRestoreIdForKey(*key), &mNotifier);
            enqueuePending(*key, unresolved);
            return unresolved;
        }
    }

    auto unresolved = std::make_shared<UnresolvedTrack>(trackDataFromEntry(entry), entryType, QString{}, &mNotifier);
    unresolved->setAvailable(false, i18nc("@info:status", "Track not found"));
    return unresolved;
}

TrackPtr TrackResolver::trackForRestore(const TrackRestoreData &data)
{
    if (isContainerType(data.entryType)) {
        return std::make_shared<PendingContainerTrack>(data.entryType, data.title, data.providerRestoreId, data.resourceUrl, &mNotifier);
    }

    for (TrackProvider *provider : std::as_const(mProviders)) {
        if (auto resolved = provider->tryResolveRestore(data)) {
            return resolved;
        }
    }

    auto unresolved = std::make_shared<UnresolvedTrack>(fallbackMetadataFromRestore(data), data.entryType, data.providerRestoreId, &mNotifier);

    for (const TrackProvider *provider : std::as_const(mProviders)) {
        if (const auto key = provider->deferredKeyForRestore(data); key.has_value()) {
            enqueuePending(*key, unresolved);
            return unresolved;
        }
    }

    unresolved->setAvailable(false, i18nc("@info:status", "Track not found"));
    return unresolved;
}

bool TrackResolver::isContainerType(ElisaUtils::PlayListEntryType type) const
{
    return std::ranges::any_of(mProviders, [type](const TrackProvider *provider) {
        return provider->isContainerType(type);
    });
}

QCoro::Task<QList<TrackPtr>> TrackResolver::expandContainer(TrackRestoreData container)
{
    QPointer<TrackResolver> self(this);
    const auto providers = mProviders;

    for (TrackProvider *provider : providers) {
        QPointer<TrackProvider> guardedProvider(provider);
        if (!guardedProvider || !guardedProvider->isContainerType(container.entryType)) {
            continue;
        }
        auto tracks = co_await guardedProvider->expandContainer(container);
        if (!self) {
            co_return {};
        }
        if (!tracks.isEmpty()) {
            co_return tracks;
        }
    }

    co_return {};
}

void TrackResolver::setActiveTrack(const TrackPtr &track)
{
    mActiveTrack = track;
    for (TrackProvider *provider : std::as_const(mProviders)) {
        provider->onActiveTrackChanged(track);
    }
}

void TrackResolver::registerProvider(TrackProvider *provider)
{
    if (!provider || mProviders.contains(provider)) {
        return;
    }
    mProviders.append(provider);
    connect(provider, &TrackProvider::tracksAvailable, this, [this, provider]() {
        recheckPendingWithProvider(provider);
    });
}

void TrackResolver::prunePending()
{
    for (auto it = mPendingByKey.begin(); it != mPendingByKey.end();) {
        auto &waiting = it.value().waiting;
        waiting.removeIf([](const std::weak_ptr<UnresolvedTrack> &weakTrack) {
            return weakTrack.expired();
        });
        if (waiting.isEmpty()) {
            it = mPendingByKey.erase(it);
        } else {
            ++it;
        }
    }
}

TrackPtr TrackResolver::activeTrack() const
{
    return mActiveTrack.lock();
}

int TrackResolver::pendingKeyCount() const
{
    return mPendingByKey.size();
}

void TrackResolver::enqueuePending(const TrackLookupKey &key, const std::shared_ptr<UnresolvedTrack> &unresolved)
{
    auto &waiting = mPendingByKey[key].waiting;
    waiting.removeIf([](const std::weak_ptr<UnresolvedTrack> &weakTrack) {
        return weakTrack.expired();
    });
    waiting.append(unresolved);
    startResolvePending(key);
}

void TrackResolver::startResolvePending(const TrackLookupKey &key)
{
    const auto it = mPendingByKey.find(key);
    if (it == mPendingByKey.end() || it->inFlight) {
        return;
    }
    it->inFlight = true;
    QMetaObject::invokeMethod(
        this,
        [this, key]() {
            if (!mPendingByKey.contains(key)) {
                return;
            }
            resolvePendingAsync(key);
        },
        Qt::QueuedConnection);
}

QCoro::Task<void> TrackResolver::resolvePendingAsync(TrackLookupKey key)
{
    QPointer<TrackResolver> self(this);
    const auto providers = mProviders;
    TrackPtr resolved;

    for (TrackProvider *provider : providers) {
        QPointer<TrackProvider> guardedProvider(provider);
        if (!guardedProvider) {
            continue;
        }
        resolved = co_await guardedProvider->lookupTrack(key);
        if (!self) {
            co_return;
        }
        if (resolved) {
            break;
        }
    }

    if (resolved) {
        const auto entry = self->mPendingByKey.take(key);
        if (hasAnyLiveTrack(entry.waiting)) {
            self->mNotifier.runBatched([&]() {
                self->replaceWaitingTracks(entry.waiting, resolved);
            });
        }
        co_return;
    }

    const auto it = self->mPendingByKey.find(key);
    if (it == self->mPendingByKey.end()) {
        co_return;
    }
    it->inFlight = false;

    it->waiting.removeIf([](const std::weak_ptr<UnresolvedTrack> &weakTrack) {
        return weakTrack.expired();
    });
    if (it->waiting.isEmpty()) {
        self->mPendingByKey.erase(it);
        co_return;
    }

    const auto stillWaiting = it->waiting;
    self->mNotifier.runBatched([&]() {
        for (const auto &weakTrack : stillWaiting) {
            if (auto unresolved = weakTrack.lock()) {
                unresolved->setAvailable(false, i18nc("@info:status", "Track not found"));
            }
        }
    });
}

QCoro::Task<void> TrackResolver::recheckPendingWithProvider(TrackProvider *provider)
{
    prunePending();
    if (mPendingByKey.isEmpty() || !provider) {
        co_return;
    }

    QPointer<TrackResolver> self(this);
    QPointer<TrackProvider> guardedProvider(provider);
    const auto keys = mPendingByKey.keys();

    QList<std::pair<TrackLookupKey, TrackPtr>> resolvedBatch;
    for (const auto &key : keys) {
        if (!self || !guardedProvider) {
            co_return;
        }
        if (!self->mPendingByKey.contains(key)) {
            continue;
        }

        TrackPtr resolved = co_await guardedProvider->lookupTrack(key);
        if (!self || !guardedProvider) {
            co_return;
        }

        if (!resolved && std::holds_alternative<TrackProviderIdKey>(key)) {
            if (const auto it = self->mPendingByKey.constFind(key); it != self->mPendingByKey.cend()) {
                if (const QUrl fallbackUrl = firstLiveFallbackUrl(it->waiting); fallbackUrl.isValid()) {
                    resolved = co_await guardedProvider->lookupTrack(TrackUrlKey{.url = fallbackUrl});
                    if (!self || !guardedProvider) {
                        co_return;
                    }
                }
            }
        }

        if (resolved) {
            resolvedBatch.append({key, std::move(resolved)});
        }
    }

    if (!self || resolvedBatch.isEmpty()) {
        co_return;
    }

    self->mNotifier.runBatched([&]() {
        for (const auto &[key, resolved] : resolvedBatch) {
            const auto entry = self->mPendingByKey.take(key);
            if (hasAnyLiveTrack(entry.waiting)) {
                self->replaceWaitingTracks(entry.waiting, resolved);
            }
        }
    });
}

void TrackResolver::replaceWaitingTracks(const QList<std::weak_ptr<UnresolvedTrack>> &waiting, const TrackPtr &resolved)
{
    bool replaceActive = false;
    const auto currentActive = mActiveTrack.lock();

    for (const auto &weakUnresolved : waiting) {
        auto unresolved = weakUnresolved.lock();
        if (!unresolved) {
            continue;
        }

        unresolved->replayBufferedCalls(*resolved);
        if (currentActive && currentActive == unresolved) {
            replaceActive = true;
        }
        mNotifier.notifyReplaced(std::move(unresolved), resolved);
    }

    if (replaceActive) {
        setActiveTrack(resolved);
    }
}

#include "moc_trackresolver.cpp"
