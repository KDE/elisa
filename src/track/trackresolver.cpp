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
    mPending.removeIf([](const PendingRecord &pending) {
        return pending->unresolved.expired();
    });
}

TrackPtr TrackResolver::activeTrack() const
{
    return mActiveTrack.lock();
}

int TrackResolver::pendingKeyCount() const
{
    QList<TrackLookupKey> primaryKeys;
    for (const auto &pending : mPending) {
        if (!pending->candidates.isEmpty() && !primaryKeys.contains(pending->candidates.constFirst())) {
            primaryKeys.append(pending->candidates.constFirst());
        }
    }
    return primaryKeys.size();
}

void TrackResolver::enqueuePending(QList<TrackLookupKey> candidates, const std::shared_ptr<UnresolvedTrack> &unresolved)
{
    QList<TrackLookupKey> uniqueCandidates;
    appendUniqueCandidates(uniqueCandidates, candidates);
    if (uniqueCandidates.isEmpty()) {
        return;
    }
    auto pending = std::make_shared<PendingEntry>(PendingEntry{.candidates = std::move(uniqueCandidates), .unresolved = unresolved});
    mPending.append(pending);
    startResolvePending(pending);
}

void TrackResolver::startResolvePending(const std::weak_ptr<PendingEntry> &pending)
{
    const auto record = pending.lock();
    if (!record || !mPending.contains(record) || record->candidates.isEmpty()) {
        return;
    }
    QMetaObject::invokeMethod(
        this,
        [this, pending]() {
            const auto record = pending.lock();
            if (!record || !mPending.contains(record) || record->candidates.isEmpty()) {
                return;
            }
            resolveInitialPendingAsync(pending, mProviders);
        },
        Qt::QueuedConnection);
}

QCoro::Task<void> TrackResolver::resolveInitialPendingAsync(std::weak_ptr<PendingEntry> pending, QList<QPointer<TrackProvider>> providers)
{
    QPointer self(this);
    auto resolved = co_await resolvePendingAsync(pending, std::move(providers));
    if (!self) {
        co_return;
    }
    self->queueReadyResult(std::move(pending), std::move(resolved));
}

QCoro::Task<TrackPtr> TrackResolver::resolvePendingAsync(std::weak_ptr<PendingEntry> pending, QList<QPointer<TrackProvider>> providers)
{
    QPointer self(this);
    auto record = pending.lock();
    if (!record || !self->mPending.contains(record)) {
        co_return {};
    }
    if (record->unresolved.expired()) {
        self->mPending.removeOne(record);
        co_return {};
    }
    const auto candidates = record->candidates;
    record.reset();

    for (const auto &candidate : candidates) {
        for (const auto &provider : providers) {
            if (!self) {
                co_return {};
            }
            if (!provider) {
                continue;
            }
            auto result = co_await provider->lookupTrack(candidate);
            if (!self) {
                co_return {};
            }
            if (!provider) {
                continue;
            }
            record = pending.lock();
            if (!record || !self->mPending.contains(record)) {
                co_return {};
            }
            if (record->unresolved.expired()) {
                self->mPending.removeOne(record);
                co_return {};
            }
            if (result.has_value() && *result) {
                co_return std::move(*result);
            }
        }
    }

    co_return {};
}

void TrackResolver::queueReadyResult(std::weak_ptr<PendingEntry> pending, TrackPtr resolved)
{
    mReadyResults.append({std::move(pending), std::move(resolved)});
    if (mReadyResults.size() != 1) {
        return;
    }

    QMetaObject::invokeMethod(
        this,
        [this]() {
            drainReadyResults();
        },
        Qt::QueuedConnection);
}

void TrackResolver::drainReadyResults()
{
    const auto results = std::exchange(mReadyResults, {});
    if (results.isEmpty()) {
        return;
    }

    mNotifier.runBatched([&]() {
        for (const auto &result : results) {
            applyReadyResult(result);
        }
    });
}

void TrackResolver::applyReadyResult(const ReadyResult &result)
{
    const auto pending = result.pending.lock();
    if (!pending || !mPending.contains(pending)) {
        return;
    }

    auto unresolved = pending->unresolved.lock();
    if (!unresolved) {
        mPending.removeOne(pending);
        return;
    }

    if (result.resolved) {
        replacePendingTrack(pending, result.resolved);
    } else {
        unresolved->setAvailable(false, i18nc("@info:status", "Track not found"));
    }
}

QCoro::Task<void> TrackResolver::recheckPendingWithProvider(QPointer<TrackProvider> provider)
{
    prunePending();
    if (mPending.isEmpty() || !provider) {
        co_return;
    }

    QPointer<TrackResolver> self(this);
    QList<std::weak_ptr<PendingEntry>> pendingRecords;
    for (const auto &pending : std::as_const(mPending)) {
        pendingRecords.append(pending);
    }

    QList<ReadyResult> resolvedBatch;
    for (const auto &pending : pendingRecords) {
        if (!self || !provider) {
            co_return;
        }
        auto resolved = co_await self->resolvePendingAsync(pending, {provider});
        if (!self || !provider) {
            co_return;
        }
        if (resolved) {
            resolvedBatch.append({pending, std::move(resolved)});
        }
    }

    if (!self || resolvedBatch.isEmpty()) {
        co_return;
    }

    self->mNotifier.runBatched([&]() {
        for (const auto &result : resolvedBatch) {
            self->applyReadyResult(result);
        }
    });
}

void TrackResolver::replacePendingTrack(const PendingRecord &pending, const TrackPtr &resolved)
{
    if (!mPending.removeOne(pending)) {
        return;
    }

    auto unresolved = pending->unresolved.lock();
    if (!unresolved) {
        return;
    }

    unresolved->replayBufferedCalls(*resolved);
    mNotifier.notifyReplaced(std::move(unresolved), resolved);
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
