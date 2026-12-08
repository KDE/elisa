/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "trackprovider.h"

#include <QHash>

bool TrackMatchCriteria::isEmpty() const
{
    return title.isEmpty() && artist.isEmpty() && (!album.has_value() || album->isEmpty()) && !trackNumber.has_value() && !discNumber.has_value();
}

size_t qHash(const TrackMatchCriteria &criteria, size_t seed)
{
    return qHashMulti(seed,
                      criteria.title,
                      criteria.artist,
                      criteria.album.has_value(),
                      criteria.album.value_or(QString{}),
                      criteria.trackNumber.has_value(),
                      criteria.trackNumber.value_or(-1),
                      criteria.discNumber.has_value(),
                      criteria.discNumber.value_or(-1));
}

size_t qHash(const TrackProviderIdKey &key, size_t seed)
{
    return std::visit(
        [&key, seed](const auto &idVal) {
            return qHashMulti(seed, static_cast<int>(key.entryType), key.providerRestoreId.index(), idVal);
        },
        key.providerRestoreId);
}

size_t qHash(const TrackUrlKey &key, size_t seed)
{
    return qHash(key.url, seed);
}

size_t qHash(const TrackLookupKey &key, size_t seed)
{
    return std::visit(
        [&key, seed](const auto &value) {
            return qHashMulti(seed, key.index(), value);
        },
        key);
}

TrackProvider::TrackProvider(TrackNotifier *notifier, QObject *parent)
    : QObject(parent)
    , mNotifier(notifier)
{
}

TrackProvider::~TrackProvider() = default;

std::optional<TrackLookupKey> TrackProvider::deferredKeyForEntry(const DataTypes::EntryData &entry) const
{
    Q_UNUSED(entry)
    return std::nullopt;
}

std::optional<TrackLookupKey> TrackProvider::deferredKeyForRestore(const TrackRestoreData &data) const
{
    Q_UNUSED(data)
    return std::nullopt;
}

bool TrackProvider::isContainerType(ElisaUtils::PlayListEntryType type) const
{
    Q_UNUSED(type)
    return false;
}

QCoro::Task<QList<TrackPtr>> TrackProvider::expandContainer(TrackRestoreData container)
{
    Q_UNUSED(container)
    co_return {};
}

void TrackProvider::onActiveTrackChanged(const TrackPtr &track)
{
    Q_UNUSED(track)
}

TrackNotifier *TrackProvider::notifier() const
{
    return mNotifier;
}

#include "moc_trackprovider.cpp"
