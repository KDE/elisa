/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "trackresolver.h"

#include "audiowrapper.h"
#include "database/databasetrackbridge.h"
#include "database/databasetrackprovider.h"
#include "database/radiotrackprovider.h"
#include "file/filetrackprovider.h"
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
template<class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

QString providerRestoreIdForKey(const TrackLookupKey &key)
{
    const auto *idKey = std::get_if<TrackProviderIdKey>(&key);
    if (!idKey) {
        return {};
    }
    return std::visit(Overloaded{
                          [](qulonglong value) -> QString {
                              return value != 0 ? QString::number(value) : QString{};
                          },
                          [](const QString &value) -> QString {
                              return value;
                          },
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

void appendUniqueCandidates(QList<TrackLookupKey> &target, const QList<TrackLookupKey> &incoming)
{
    for (const auto &candidate : incoming) {
        if (!target.contains(candidate)) {
            target.append(candidate);
        }
    }
}
} // namespace

TrackResolver::TrackResolver(QObject *parent)
    : AbstractTrackResolver(parent)
{
    connect(&mNotifier, &TrackNotifier::tracksReplaced, this, &TrackResolver::onTracksReplaced);
}

TrackResolver *TrackResolver::create(DatabaseInterface &database, AudioWrapper &audioWrapper, QObject *parent)
{
    auto *resolver = new TrackResolver(parent);
    auto *bridge = new DatabaseTrackBridge(&database, resolver);
    auto *notifier = &resolver->notifier();
    auto *databaseProvider = new DatabaseTrackProvider(bridge, notifier, resolver);
    auto *radioProvider = new RadioTrackProvider(bridge, notifier, resolver);
    auto *fileProvider = new FileTrackProvider(notifier, resolver);

    resolver->registerProvider(databaseProvider);
    resolver->registerProvider(radioProvider);
    resolver->registerProvider(fileProvider);

    connect(&audioWrapper, &AudioWrapper::currentPlayingForRadiosChanged, radioProvider, &RadioTrackProvider::onLiveStreamMetadataChanged);

    return resolver;
}

TrackResolver::~TrackResolver() = default;

TrackNotifier &TrackResolver::notifier() const
{
    return mNotifier;
}

TrackPtr TrackResolver::trackForEntry(const DataTypes::EntryData &entry)
{
    if (!entry.isValid()) {
        return nullptr;
    }

    QList<TrackLookupKey> deferredCandidates;
    for (const auto &provider : std::as_const(mProviders)) {
        if (!provider) {
            continue;
        }
        TrackPtr immediate;
        std::visit(Overloaded{
                       [](NotHandled) { },
                       [&immediate](TrackPtr resolved) {
                           immediate = std::move(resolved);
                       },
                       [&deferredCandidates](const DeferredLookup &deferred) {
                           appendUniqueCandidates(deferredCandidates, deferred.candidates);
                       },
                   },
                   provider->resolveEntry(entry));
        if (immediate) {
            return immediate;
        }
    }

    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    const ElisaUtils::PlayListEntryType entryType =
        entry.musicData.hasElementType() ? entry.musicData.elementType() : (url.isValid() ? ElisaUtils::FileName : ElisaUtils::Unknown);

    if (!deferredCandidates.isEmpty()) {
        auto unresolved =
            std::make_shared<UnresolvedTrack>(trackDataFromEntry(entry), entryType, providerRestoreIdForKey(deferredCandidates.first()), &mNotifier);
        enqueuePending(std::move(deferredCandidates), unresolved);
        return unresolved;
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

    QList<TrackLookupKey> deferredCandidates;
    for (const auto &provider : std::as_const(mProviders)) {
        if (!provider) {
            continue;
        }
        TrackPtr immediate;
        std::visit(Overloaded{
                       [](NotHandled) { },
                       [&immediate](TrackPtr resolved) {
                           immediate = std::move(resolved);
                       },
                       [&deferredCandidates](const DeferredLookup &deferred) {
                           appendUniqueCandidates(deferredCandidates, deferred.candidates);
                       },
                   },
                   provider->resolveRestore(data));
        if (immediate) {
            return immediate;
        }
    }

    auto unresolved = std::make_shared<UnresolvedTrack>(fallbackMetadataFromRestore(data), data.entryType, data.providerRestoreId, &mNotifier);

    if (!deferredCandidates.isEmpty()) {
        enqueuePending(std::move(deferredCandidates), unresolved);
        return unresolved;
    }

    unresolved->setAvailable(false, i18nc("@info:status", "Track not found"));
    return unresolved;
}

bool TrackResolver::isContainerType(ElisaUtils::PlayListEntryType type) const
{
    return std::ranges::any_of(mProviders, [type](const QPointer<TrackProvider> &provider) {
        return provider && provider->isContainerType(type);
    });
}

QCoro::Task<ExpansionResult> TrackResolver::expandContainer(TrackRestoreData container)
{
    QPointer<TrackResolver> self(this);
    const auto providers = mProviders;

    for (const auto &provider : providers) {
        if (!provider || !provider->isContainerType(container.entryType)) {
            continue;
        }
        auto result = co_await provider->expandContainer(container);
        if (!self) {
            co_return std::unexpected(ResolveError::Cancelled);
        }
        co_return result;
    }

    co_return std::unexpected(ResolveError::NotFound);
}

void TrackResolver::setActiveTrack(const TrackPtr &track)
{
    mActiveTrack = track;
    for (const auto &provider : std::as_const(mProviders)) {
        if (provider) {
            provider->onActiveTrackChanged(track);
        }
    }
}

void TrackResolver::registerProvider(TrackProvider *provider)
{
    if (!provider) {
        return;
    }
    mProviders.removeIf([](const QPointer<TrackProvider> &entry) {
        return entry.isNull();
    });
    if (std::ranges::any_of(mProviders, [provider](const QPointer<TrackProvider> &entry) {
            return entry.data() == provider;
        })) {
        return;
    }
    QPointer<TrackProvider> guarded(provider);
    mProviders.append(guarded);
    connect(provider, &TrackProvider::tracksAvailable, this, [this, guarded]() {
        recheckPendingWithProvider(guarded);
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

void TrackResolver::enqueuePending(QList<TrackLookupKey> candidates, const std::shared_ptr<UnresolvedTrack> &unresolved)
{
    if (candidates.isEmpty()) {
        return;
    }
    const TrackLookupKey primaryKey = candidates.first();
    auto &entry = mPendingByKey[primaryKey];
    appendUniqueCandidates(entry.candidates, candidates);
    entry.waiting.removeIf([](const std::weak_ptr<UnresolvedTrack> &weakTrack) {
        return weakTrack.expired();
    });
    entry.waiting.append(unresolved);
    startResolvePending(primaryKey);
}

void TrackResolver::startResolvePending(const TrackLookupKey &primaryKey)
{
    const auto it = mPendingByKey.find(primaryKey);
    if (it == mPendingByKey.end() || it->inFlight || it->candidates.isEmpty()) {
        return;
    }
    it->inFlight = true;
    QMetaObject::invokeMethod(
        this,
        [this, primaryKey]() {
            const auto it = mPendingByKey.find(primaryKey);
            if (it == mPendingByKey.end() || it->candidates.isEmpty()) {
                return;
            }
            resolvePendingAsync(primaryKey, it->candidates);
        },
        Qt::QueuedConnection);
}

QCoro::Task<void> TrackResolver::resolvePendingAsync(TrackLookupKey primaryKey, QList<TrackLookupKey> candidates)
{
    QPointer self(this);
    const auto providers = mProviders;
    TrackPtr resolved;

    for (const auto &candidate : candidates) {
        for (const auto &provider : providers) {
            if (!provider) {
                continue;
            }
            auto result = co_await provider->lookupTrack(candidate);
            if (!self) {
                co_return;
            }
            if (result.has_value() && *result) {
                resolved = std::move(*result);
                break;
            }
        }
        if (resolved) {
            break;
        }
    }

    if (resolved) {
        const auto entry = self->mPendingByKey.take(primaryKey);
        if (hasAnyLiveTrack(entry.waiting)) {
            self->mNotifier.runBatched([&]() {
                self->replaceWaitingTracks(entry.waiting, resolved);
            });
        }
        co_return;
    }

    const auto it = self->mPendingByKey.find(primaryKey);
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

QCoro::Task<void> TrackResolver::recheckPendingWithProvider(QPointer<TrackProvider> provider)
{
    prunePending();
    if (mPendingByKey.isEmpty() || !provider) {
        co_return;
    }

    QPointer<TrackResolver> self(this);
    const auto keys = mPendingByKey.keys();

    QList<std::pair<TrackLookupKey, TrackPtr>> resolvedBatch;
    for (const auto &primaryKey : keys) {
        if (!self || !provider) {
            co_return;
        }
        const auto it = self->mPendingByKey.constFind(primaryKey);
        if (it == self->mPendingByKey.cend()) {
            continue;
        }
        const auto candidates = it->candidates;

        TrackPtr resolved;
        for (const auto &candidate : candidates) {
            if (!self || !provider) {
                co_return;
            }
            auto result = co_await provider->lookupTrack(candidate);
            if (!self || !provider) {
                co_return;
            }
            if (result.has_value() && *result) {
                resolved = std::move(*result);
                break;
            }
        }

        if (resolved) {
            resolvedBatch.append({primaryKey, std::move(resolved)});
        }
    }

    if (!self || resolvedBatch.isEmpty()) {
        co_return;
    }

    self->mNotifier.runBatched([&]() {
        for (const auto &[primaryKey, resolved] : resolvedBatch) {
            const auto entry = self->mPendingByKey.take(primaryKey);
            if (hasAnyLiveTrack(entry.waiting)) {
                self->replaceWaitingTracks(entry.waiting, resolved);
            }
        }
    });
}

void TrackResolver::replaceWaitingTracks(const QList<std::weak_ptr<UnresolvedTrack>> &waiting, const TrackPtr &resolved)
{
    for (const auto &weakUnresolved : waiting) {
        auto unresolved = weakUnresolved.lock();
        if (!unresolved) {
            continue;
        }

        unresolved->replayBufferedCalls(*resolved);
        mNotifier.notifyReplaced(std::move(unresolved), resolved);
    }
}

void TrackResolver::onTracksReplaced(const QList<TrackReplacement> &replacements)
{
    const auto currentActive = mActiveTrack.lock();
    if (!currentActive) {
        return;
    }
    for (const auto &replacement : replacements) {
        if (replacement.oldTrack == currentActive && replacement.newTrack) {
            setActiveTrack(replacement.newTrack);
            return;
        }
    }
}

#include "moc_trackresolver.cpp"
