/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "track/abstracttrackresolver.h"
#include "track/database/databasetrack.h"
#include "track/database/radiotrack.h"
#include "track/file/filetrack.h"
#include "track/track.h"
#include "track/tracknotifier.h"
#include "track/trackrestoredata.h"
#include "track/trackutils.h"
#include "track/unresolvedtrack.h"

#include <QCoroFuture>
#include <QList>
#include <QPromise>

#include <memory>
#include <utility>

class FakeTrackResolver : public AbstractTrackResolver
{
public:
    explicit FakeTrackResolver(QObject *parent = nullptr)
        : AbstractTrackResolver(parent)
    {
    }

    ~FakeTrackResolver() override
    {
        while (!mPendingContainers.isEmpty()) {
            failContainer(0, ResolveError::TemporarilyUnavailable);
        }
    }

    [[nodiscard]] TrackNotifier *notifier() const override
    {
        return &mNotifier;
    }

    [[nodiscard]] TrackPtr trackForEntry(const DataTypes::EntryData &entry) override
    {
        const auto entryType = entry.musicData.hasElementType() ? entry.musicData.elementType() : ElisaUtils::FileName;
        const auto meta = trackDataFromEntry(entry);
        if (entryType == ElisaUtils::Radio) {
            return std::make_shared<RadioTrack>(meta, std::nullopt, &mNotifier);
        }
        if (entryType == ElisaUtils::Track && entry.musicData.hasDatabaseId()) {
            return std::make_shared<DatabaseTrack>(entry.musicData.databaseId(), meta, &mNotifier);
        }
        auto fileTrack = std::make_shared<FileTrack>(meta.resourceURI(), meta.title(), &mNotifier);
        fileTrack->setMetadata(meta);
        return fileTrack;
    }

    [[nodiscard]] TrackPtr trackForRestore(const TrackRestoreData &data) override
    {
        return std::make_shared<UnresolvedTrack>(DataTypes::TrackDataType{}, data.entryType, data.providerRestoreId, &mNotifier);
    }

    [[nodiscard]] bool isContainerType(ElisaUtils::PlayListEntryType type) const override
    {
        return type == ElisaUtils::Album || type == ElisaUtils::Artist || type == ElisaUtils::Genre;
    }

    [[nodiscard]] QCoro::Task<ExpansionResult> expandContainer(TrackRestoreData container) override
    {
        Q_UNUSED(container)
        auto promise = std::make_shared<QPromise<ExpansionResult>>();
        auto future = promise->future();
        promise->start();
        mPendingContainers.append(std::move(promise));
        co_return co_await future;
    }

    void completeContainer(int index, QList<TrackPtr> tracks)
    {
        auto promise = mPendingContainers.takeAt(index);
        promise->addResult(ExpansionResult{std::move(tracks)});
        promise->finish();
    }

    void failContainer(int index, ResolveError error)
    {
        auto promise = mPendingContainers.takeAt(index);
        promise->addResult(std::unexpected(error));
        promise->finish();
    }

    void setActiveTrack(const TrackPtr &track) override
    {
        Q_UNUSED(track)
    }

    [[nodiscard]] int pendingContainerCount() const
    {
        return mPendingContainers.size();
    }

private:
    mutable TrackNotifier mNotifier;
    QList<std::shared_ptr<QPromise<ExpansionResult>>> mPendingContainers;
};
