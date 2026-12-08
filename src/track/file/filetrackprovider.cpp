/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "filetrackprovider.h"

#include "filescanner.h"
#include "tracknotifier.h"

#include <KLocalizedString>

#include <QCoroFuture>
#include <QPointer>
#include <QtConcurrentRun>

#include <utility>

namespace
{
QFuture<DataTypes::TrackDataType> scanFileOnThreadPool(const QUrl &url)
{
    return QtConcurrent::run([url]() {
        thread_local FileScanner scanner;
        return scanner.scanOneFile(url);
    });
}
} // namespace

FileTrackProvider::FileTrackProvider(TrackNotifier *notifier, QObject *parent)
    : TrackProvider(notifier, parent)
{
}

FileTrackProvider::~FileTrackProvider() = default;

namespace
{
QUrl nonStreamFileUrl(const DataTypes::EntryData &entry)
{
    if (entry.musicData.databaseId() != 0) {
        return {};
    }
    const QUrl url = entry.url.isValid() ? entry.url : entry.musicData[DataTypes::ResourceRole].toUrl();
    if (!url.isValid() || ElisaUtils::isStreamUrl(url)) {
        return {};
    }
    return url;
}
} // namespace

ResolveDecision FileTrackProvider::resolveEntry(const DataTypes::EntryData &entry)
{
    const QUrl url = nonStreamFileUrl(entry);
    if (!url.isValid()) {
        return NotHandled{};
    }

    if (auto existing = mCache.find(url)) {
        return TrackPtr{std::move(existing)};
    }

    // Local/schemeless URLs defer through TrackResolver so DatabaseTrackProvider gets first crack at indexed files.
    if (url.isLocalFile() || url.scheme().isEmpty()) {
        return DeferredLookup{.candidates = {TrackLookupKey{TrackUrlKey{.url = url}}}};
    }

    const QString titleHint = !entry.title.isEmpty() ? entry.title : entry.musicData[DataTypes::TitleRole].toString();
    auto track = createAndCache(url, titleHint);
    scanAsync(url, track, notifier());
    return TrackPtr{std::move(track)};
}

ResolveDecision FileTrackProvider::resolveRestore(const TrackRestoreData &data)
{
    if (!data.resourceUrl.isValid() || ElisaUtils::isStreamUrl(data.resourceUrl)) {
        return NotHandled{};
    }

    return DeferredLookup{.candidates = {TrackLookupKey{TrackUrlKey{.url = data.resourceUrl}}}};
}

QCoro::Task<LookupResult> FileTrackProvider::lookupTrack(TrackLookupKey key)
{
    const auto *urlKey = std::get_if<TrackUrlKey>(&key);
    if (!urlKey || !urlKey->url.isValid() || ElisaUtils::isStreamUrl(urlKey->url)) {
        co_return std::unexpected(ResolveError::NotFound);
    }

    const QUrl url = urlKey->url;
    if (auto existing = mCache.find(url)) {
        co_return TrackPtr{std::move(existing)};
    }

    QPointer<FileTrackProvider> self(this);
    auto scanned = co_await scanFileOnThreadPool(url);
    if (!self) {
        co_return std::unexpected(ResolveError::Cancelled);
    }
    if (!scanned.isValid()) {
        co_return std::unexpected(ResolveError::NotFound);
    }

    if (auto existing = self->mCache.find(url)) {
        co_return TrackPtr{std::move(existing)};
    }

    auto track = self->createAndCache(url, scanned.title());
    track->setMetadata(std::move(scanned));
    co_return TrackPtr{std::move(track)};
}

QCoro::Task<void> FileTrackProvider::scanAsync(QUrl url, std::weak_ptr<FileTrack> weakTrack, TrackNotifier *notifier)
{
    QPointer<TrackNotifier> guardedNotifier(notifier);
    auto scanned = co_await scanFileOnThreadPool(url);

    auto track = weakTrack.lock();
    if (!track) {
        co_return;
    }

    auto applyScan = [&]() {
        if (scanned.isValid()) {
            track->setMetadata(std::move(scanned));
            track->setAvailable(true);
        } else {
            track->setAvailable(false, i18nc("@info:status", "File is unavailable"));
        }
    };

    if (guardedNotifier) {
        guardedNotifier->runBatched(applyScan);
    } else {
        applyScan();
    }
}

int FileTrackProvider::cachedFileCount() const
{
    return mCache.liveCount();
}

std::shared_ptr<FileTrack> FileTrackProvider::createAndCache(const QUrl &url, const QString &titleHint)
{
    auto track = std::make_shared<FileTrack>(url, titleHint, notifier());
    mCache.insert(url, track);
    return track;
}

#include "moc_filetrackprovider.cpp"
