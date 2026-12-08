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

FileTrackProvider::~FileTrackProvider()
{
    *mAlive = false;
}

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

TrackPtr FileTrackProvider::tryResolveEntry(const DataTypes::EntryData &entry)
{
    const QUrl url = nonStreamFileUrl(entry);
    if (!url.isValid()) {
        return nullptr;
    }

    if (auto existing = findCached(url)) {
        return existing;
    }

    // Local/schemeless URLs defer through TrackResolver so DatabaseTrackProvider gets first crack at indexed files.
    if (url.isLocalFile() || url.scheme().isEmpty()) {
        return nullptr;
    }

    const QString titleHint = !entry.title.isEmpty() ? entry.title : entry.musicData[DataTypes::TitleRole].toString();
    auto track = createAndCache(url, titleHint);
    scanAsync(url, track, notifier());
    return track;
}

TrackPtr FileTrackProvider::tryResolveRestore(const TrackRestoreData &data)
{
    Q_UNUSED(data)
    return nullptr;
}

std::optional<TrackLookupKey> FileTrackProvider::deferredKeyForEntry(const DataTypes::EntryData &entry) const
{
    const QUrl url = nonStreamFileUrl(entry);
    if (!url.isValid()) {
        return std::nullopt;
    }

    return TrackLookupKey{TrackUrlKey{.url = url}};
}

std::optional<TrackLookupKey> FileTrackProvider::deferredKeyForRestore(const TrackRestoreData &data) const
{
    if (!data.resourceUrl.isValid() || ElisaUtils::isStreamUrl(data.resourceUrl)) {
        return std::nullopt;
    }

    return TrackLookupKey{TrackUrlKey{.url = data.resourceUrl}};
}

QCoro::Task<TrackPtr> FileTrackProvider::lookupTrack(TrackLookupKey key)
{
    const auto *urlKey = std::get_if<TrackUrlKey>(&key);
    if (!urlKey || !urlKey->url.isValid() || ElisaUtils::isStreamUrl(urlKey->url)) {
        co_return nullptr;
    }

    const QUrl url = urlKey->url;
    if (auto existing = findCached(url)) {
        co_return existing;
    }

    QPointer<FileTrackProvider> self(this);
    auto scanned = co_await scanFileOnThreadPool(url);
    if (!self || !scanned.isValid()) {
        co_return nullptr;
    }

    if (auto existing = self->findCached(url)) {
        co_return existing;
    }

    auto track = self->createAndCache(url, scanned.title());
    track->setMetadata(std::move(scanned));
    co_return track;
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
    int count = 0;
    for (const auto &weakTrack : mCache) {
        if (!weakTrack.expired()) {
            ++count;
        }
    }
    return count;
}

std::shared_ptr<FileTrack> FileTrackProvider::findCached(const QUrl &url)
{
    const auto it = mCache.constFind(url);
    if (it == mCache.cend()) {
        return nullptr;
    }
    if (auto existing = it->lock()) {
        return existing;
    }
    mCache.erase(it);
    return nullptr;
}

std::shared_ptr<FileTrack> FileTrackProvider::createAndCache(const QUrl &url, const QString &titleHint)
{
    auto track = std::shared_ptr<FileTrack>(new FileTrack(url, titleHint, notifier()), [alive = mAlive, this, url](FileTrack *ptr) {
        if (*alive) {
            if (const auto it = mCache.constFind(url); it != mCache.cend() && it->expired()) {
                mCache.erase(it);
            }
        }
        delete ptr;
    });
    mCache.insert(url, track);
    return track;
}

#include "moc_filetrackprovider.cpp"
