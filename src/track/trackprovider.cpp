/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "trackprovider.h"

bool TrackMatchCriteria::isEmpty() const
{
    return title.isEmpty() && artist.isEmpty() && (!album.has_value() || album->isEmpty()) && !trackNumber.has_value() && !discNumber.has_value();
}

TrackProvider::TrackProvider(TrackNotifier *notifier, QObject *parent)
    : QObject(parent)
    , mNotifier(notifier)
{
}

TrackProvider::~TrackProvider() = default;

ResolveDecision TrackProvider::resolveEntry(const DataTypes::EntryData &entry)
{
    Q_UNUSED(entry)
    return NotHandled{};
}

ResolveDecision TrackProvider::resolveRestore(const TrackRestoreData &data)
{
    Q_UNUSED(data)
    return NotHandled{};
}

bool TrackProvider::isContainerType(ElisaUtils::PlayListEntryType type) const
{
    Q_UNUSED(type)
    return false;
}

QCoro::Task<ExpansionResult> TrackProvider::expandContainer(TrackRestoreData container)
{
    Q_UNUSED(container)
    co_return std::unexpected(ResolveError::NotFound);
}

void TrackProvider::onActiveTrackChanged(const TrackPtr &track)
{
    Q_UNUSED(track)
}

TrackNotifier *TrackProvider::notifier() const
{
    return mNotifier.data();
}

#include "moc_trackprovider.cpp"
