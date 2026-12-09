/*
   SPDX-FileCopyrightText: 2015 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "mediaplaylist.h"

#include "playListLogging.h"
#include "track/abstracttrackresolver.h"
#include "track/database/databasetrack.h"
#include "track/database/radiotrack.h"
#include "track/file/filetrack.h"
#include "track/pendingcontainertrack.h"
#include "track/track.h"
#include "track/trackrestoredata.h"
#include "track/trackutils.h"
#include "track/unresolvedtrack.h"

#include <QDebug>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QLocale>
#include <QMap>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSet>
#include <QTime>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace
{
QString albumGroupKey(const QString &album, const QString &albumArtist, qulonglong albumId)
{
    if (albumId != 0) {
        return QStringLiteral("db:") + QString::number(albumId);
    }

    const auto normalizedAlbum = album.simplified().toCaseFolded();
    if (normalizedAlbum.isEmpty()) {
        return {};
    }

    return QStringLiteral("tag:") + normalizedAlbum + QChar(0x1f) + albumArtist.simplified().toCaseFolded();
}

struct RowRoleMask {
    bool allRoles = false;
    QList<int> roles;
};

using RowRoleChanges = QMap<int, RowRoleMask>;

void addRowRoleChange(RowRoleChanges &changes, int row, const ChangedRoles &roles)
{
    auto &change = changes[row];
    if (roles.isEmpty()) {
        change.allRoles = true;
        change.roles.clear();
        return;
    }
    if (change.allRoles) {
        return;
    }
    for (const int role : roles) {
        if (!change.roles.contains(role)) {
            change.roles.append(role);
        }
    }
}

void emitRowRoleChanges(MediaPlayList *playlist, const RowRoleChanges &changes)
{
    auto first = -1;
    auto last = -1;
    auto previousRoles = QList<int>{};
    auto flush = [&] {
        if (first < 0) {
            return;
        }
        Q_EMIT playlist->dataChanged(playlist->index(first, 0), playlist->index(last, 0), previousRoles);
        first = -1;
        last = -1;
    };

    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        auto roles = it->allRoles ? QList<int>{} : it->roles;
        std::ranges::sort(roles);
        if (first >= 0 && (it.key() != last + 1 || roles != previousRoles)) {
            flush();
        }
        if (first < 0) {
            first = it.key();
            previousRoles = std::move(roles);
        }
        last = it.key();
    }
    flush();
}

TrackPtr fallbackTrackForEntry(const DataTypes::EntryData &entry)
{
    auto metadata = trackDataFromEntry(entry);
    const auto type = entry.musicData.hasElementType() ? entry.musicData.elementType() : ElisaUtils::FileName;
    const auto id = entry.musicData.databaseId();
    if (type == ElisaUtils::Album || type == ElisaUtils::Artist || type == ElisaUtils::Genre) {
        return std::make_shared<PendingContainerTrack>(type,
                                                       entry.title.isEmpty() ? metadata.title() : entry.title,
                                                       id != 0 ? QString::number(id) : QString{},
                                                       metadata.resourceURI());
    }
    if (type == ElisaUtils::Radio) {
        return std::make_shared<RadioTrack>(std::move(metadata), id != 0 ? std::optional<qulonglong>{id} : std::nullopt);
    }
    if (type == ElisaUtils::Track && id != 0) {
        return std::make_shared<DatabaseTrack>(id, std::move(metadata));
    }
    const auto url = entry.url.isValid() ? entry.url : metadata.resourceURI();
    if (type == ElisaUtils::FileName && url.isValid()) {
        auto track = std::make_shared<FileTrack>(url, metadata.title());
        track->setMetadata(std::move(metadata));
        return track;
    }
    auto track = std::make_shared<UnresolvedTrack>(std::move(metadata), type, id != 0 ? QString::number(id) : QString{});
    if (!entry.url.isValid() && !entry.musicData[DataTypes::ResourceRole].toUrl().isValid() && id == 0) {
        track->setAvailable(false);
    }
    return track;
}

TrackPtr fallbackTrackForRestore(const TrackRestoreData &restore)
{
    DataTypes::TrackDataType metadata;
    if (!restore.title.isEmpty()) {
        metadata[DataTypes::TitleRole] = restore.title;
    }
    if (!restore.artist.isEmpty()) {
        metadata[DataTypes::ArtistRole] = restore.artist;
    }
    if (!restore.album.isEmpty()) {
        metadata[DataTypes::AlbumRole] = restore.album;
    }
    if (restore.trackNumber.has_value()) {
        metadata[DataTypes::TrackNumberRole] = *restore.trackNumber;
    }
    if (restore.discNumber.has_value()) {
        metadata[DataTypes::DiscNumberRole] = *restore.discNumber;
    }
    if (restore.resourceUrl.isValid()) {
        metadata[DataTypes::ResourceRole] = restore.resourceUrl;
    }
    return std::make_shared<UnresolvedTrack>(std::move(metadata), restore.entryType, restore.providerRestoreId);
}

QCoro::Task<void> expandPendingContainer(QPointer<MediaPlayList> playlist,
                                         QPersistentModelIndex rowIndex,
                                         TrackPtr container,
                                         QPointer<AbstractTrackResolver> resolver,
                                         std::weak_ptr<int> generation);
} // namespace

struct PlayListRow {
    TrackPtr track;
    MediaPlayList::PlayState playState = MediaPlayList::NotPlaying;
};

class PlayListRowStore
{
public:
    [[nodiscard]] int size() const
    {
        return static_cast<int>(mRows.size());
    }

    [[nodiscard]] bool isEmpty() const
    {
        return mRows.isEmpty();
    }

    [[nodiscard]] const PlayListRow &at(int row) const
    {
        return mRows.at(row);
    }

    [[nodiscard]] QVarLengthArray<int, 2> rowsFor(const Track *track) const
    {
        QVarLengthArray<int, 2> result;
        if (const auto it = mTrackRows.constFind(track); it != mTrackRows.cend()) {
            result.reserve(it->size());
            for (const int row : *it) {
                result.append(row);
            }
        }
        return result;
    }

    void setPlayState(int row, MediaPlayList::PlayState state)
    {
        mRows[row].playState = state;
    }

    void insert(int row, QList<PlayListRow> rows)
    {
        Q_ASSERT(row >= 0 && row <= size());
        const bool append = row == size();
        const auto oldSize = size();
        mRows.reserve(oldSize + rows.size());
        for (auto &rowEntry : rows) {
            Q_ASSERT(rowEntry.track);
            mRows.append(std::move(rowEntry));
            if (append) {
                mTrackRows[mRows.back().track.get()].append(static_cast<int>(mRows.size()) - 1);
            }
        }
        if (!append) {
            std::rotate(mRows.begin() + row, mRows.begin() + oldSize, mRows.end());
            reindexRowsFrom(row);
        }
        assertInvariants();
    }

    void remove(int row, int count)
    {
        Q_ASSERT(row >= 0 && count >= 0 && row + count <= size());
        mRows.remove(row, count);
        reindexRowsFrom(row);
        assertInvariants();
    }

    void move(int sourceRow, int count, int destinationRow)
    {
        Q_ASSERT(sourceRow >= 0 && count > 0 && sourceRow + count <= size());
        Q_ASSERT(destinationRow >= 0 && destinationRow <= size() - count);
        QList<PlayListRow> moved;
        moved.reserve(count);
        for (auto i = 0; i < count; ++i) {
            moved.append(mRows.takeAt(sourceRow));
        }
        for (auto i = 0; i < moved.size(); ++i) {
            mRows.insert(destinationRow + i, std::move(moved[i]));
        }
        reindexRowsFrom(std::min(sourceRow, destinationRow));
        assertInvariants();
    }

    [[nodiscard]] QVarLengthArray<int, 2> replace(const Track *oldTrack, const TrackPtr &newTrack)
    {
        auto affectedRows = rowsFor(oldTrack);
        if (affectedRows.isEmpty() || !newTrack || oldTrack == newTrack.get()) {
            return {};
        }
        for (const int row : affectedRows) {
            mRows[row].track = newTrack;
        }
        mTrackRows.remove(oldTrack);
        auto &newRows = mTrackRows[newTrack.get()];
        for (const int row : affectedRows) {
            newRows.append(row);
        }
        std::ranges::sort(newRows);
        const auto uniqueEnd = std::unique(newRows.begin(), newRows.end());
        newRows.erase(uniqueEnd, newRows.end());
        assertInvariants();
        return affectedRows;
    }

    void clear()
    {
        mRows.clear();
        mTrackRows.clear();
        assertInvariants();
    }

private:
    void reindexRowsFrom(int startRow)
    {
        for (auto it = mTrackRows.begin(); it != mTrackRows.end();) {
            auto &rows = it.value();
            rows.erase(std::remove_if(rows.begin(),
                                      rows.end(),
                                      [startRow](int row) {
                                          return row >= startRow;
                                      }),
                       rows.end());
            if (rows.isEmpty()) {
                it = mTrackRows.erase(it);
            } else {
                ++it;
            }
        }
        for (auto row = startRow; row < size(); ++row) {
            mTrackRows[mRows[row].track.get()].append(row);
        }
    }

    void assertInvariants() const
    {
#ifndef QT_NO_DEBUG
        auto indexedRows = 0;
        for (auto it = mTrackRows.cbegin(); it != mTrackRows.cend(); ++it) {
            auto previous = -1;
            for (const int row : *it) {
                Q_ASSERT(row > previous && row < size());
                Q_ASSERT(mRows[row].track && mRows[row].track.get() == it.key());
                previous = row;
                ++indexedRows;
            }
        }
        Q_ASSERT(indexedRows == size());
#endif
    }

    QList<PlayListRow> mRows;
    QHash<const Track *, QVarLengthArray<int, 1>> mTrackRows;
};

class MediaPlayListPrivate
{
public:
    PlayListRowStore mRowStore;
    QPointer<AbstractTrackResolver> mResolver;
    std::shared_ptr<int> mExpansionGeneration = std::make_shared<int>();
    QMetaObject::Connection mTracksChangedConnection;
    QMetaObject::Connection mTracksReplacedConnection;
};

MediaPlayList::MediaPlayList(QObject *parent)
    : QAbstractListModel(parent)
    , d(new MediaPlayListPrivate)
{
}

MediaPlayList::~MediaPlayList() = default;

int MediaPlayList::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }

    return d->mRowStore.size();
}

void MediaPlayList::setTrackResolver(AbstractTrackResolver *resolver)
{
    if (d->mResolver == resolver) {
        return;
    }
    QObject::disconnect(d->mTracksChangedConnection);
    QObject::disconnect(d->mTracksReplacedConnection);
    d->mExpansionGeneration = std::make_shared<int>();
    d->mResolver = resolver;
    if (!resolver || !resolver->notifier()) {
        return;
    }

    auto *notifier = resolver->notifier();
    d->mTracksChangedConnection = connect(notifier, &TrackNotifier::tracksChanged, this, [this](const QList<TrackChange> &changes) {
        RowRoleChanges rows;
        for (const auto &change : changes) {
            if (!change.track) {
                continue;
            }
            for (const int row : d->mRowStore.rowsFor(change.track.get())) {
                addRowRoleChange(rows, row, change.roles);
            }
        }
        emitRowRoleChanges(this, rows);
    });
    d->mTracksReplacedConnection = connect(notifier, &TrackNotifier::tracksReplaced, this, [this](const QList<TrackReplacement> &replacements) {
        RowRoleChanges rows;
        for (const auto &replacement : replacements) {
            for (const int row : d->mRowStore.replace(replacement.oldTrack.get(), replacement.newTrack)) {
                addRowRoleChange(rows, row, {});
            }
        }
        emitRowRoleChanges(this, rows);
    });
}

void MediaPlayList::enqueueTracks(const QList<TrackPtr> &tracks, int insertAt)
{
    QList<PlayListRow> rows;
    rows.reserve(tracks.size());
    for (const auto &track : tracks) {
        if (track) {
            rows.append(PlayListRow{.track = track});
        }
    }
    if (rows.isEmpty()) {
        return;
    }

    const int firstRow = insertAt < 0 || insertAt > d->mRowStore.size() ? d->mRowStore.size() : insertAt;
    const int rowCount = static_cast<int>(rows.size());
    beginInsertRows({}, firstRow, firstRow + rowCount - 1);
    d->mRowStore.insert(firstRow, std::move(rows));
    endInsertRows();

    startPendingExpansions(firstRow, rowCount);
}

void MediaPlayList::startPendingExpansions(int firstRow, int count)
{
    if (!d->mResolver) {
        return;
    }
    QList<std::pair<QPersistentModelIndex, TrackPtr>> pending;
    for (auto row = firstRow; row < firstRow + count; ++row) {
        auto track = d->mRowStore.at(row).track;
        if (d->mResolver->isContainerType(track->entryType()) && dynamic_cast<PendingContainerTrack *>(track.get())) {
            pending.append({QPersistentModelIndex(index(row, 0)), std::move(track)});
        }
    }
    const auto resolver = d->mResolver;
    const std::weak_ptr<int> generation = d->mExpansionGeneration;
    for (auto &[rowIndex, track] : pending) {
        if (!generation.expired() && rowIndex.isValid()) {
            expandPendingContainer(this, rowIndex, std::move(track), resolver, generation);
        }
    }
}

TrackPtr MediaPlayList::trackAt(int row) const
{
    if (row < 0 || row >= d->mRowStore.size()) {
        return {};
    }
    return d->mRowStore.at(row).track;
}

QHash<int, QByteArray> MediaPlayList::roleNames() const
{
    auto roles = QAbstractItemModel::roleNames();

    roles[static_cast<int>(ColumnsRoles::IsValidRole)] = "isValid";
    roles[static_cast<int>(ColumnsRoles::DatabaseIdRole)] = "databaseId";
    roles[static_cast<int>(ColumnsRoles::TitleRole)] = "title";
    roles[static_cast<int>(ColumnsRoles::StringDurationRole)] = "duration";
    roles[static_cast<int>(ColumnsRoles::DurationRole)] = "durationInt";
    roles[static_cast<int>(ColumnsRoles::ArtistRole)] = "artist";
    roles[static_cast<int>(ColumnsRoles::AlbumArtistRole)] = "albumArtist";
    roles[static_cast<int>(ColumnsRoles::AlbumRole)] = "album";
    roles[static_cast<int>(ColumnsRoles::TrackNumberRole)] = "trackNumber";
    roles[static_cast<int>(ColumnsRoles::DiscNumberRole)] = "discNumber";
    roles[static_cast<int>(ColumnsRoles::RatingRole)] = "rating";
    roles[static_cast<int>(ColumnsRoles::GenreRole)] = "genre";
    roles[static_cast<int>(ColumnsRoles::LyricistRole)] = "lyricist";
    roles[static_cast<int>(ColumnsRoles::ComposerRole)] = "composer";
    roles[static_cast<int>(ColumnsRoles::CommentRole)] = "comment";
    roles[static_cast<int>(ColumnsRoles::YearRole)] = "year";
    roles[static_cast<int>(ColumnsRoles::ChannelsRole)] = "channels";
    roles[static_cast<int>(ColumnsRoles::BitRateRole)] = "bitRate";
    roles[static_cast<int>(ColumnsRoles::SampleRateRole)] = "sampleRate";
    roles[static_cast<int>(ColumnsRoles::CountRole)] = "count";
    roles[static_cast<int>(ColumnsRoles::IsPlayingRole)] = "isPlaying";
    roles[static_cast<int>(ColumnsRoles::IsSingleDiscAlbumRole)] = "isSingleDiscAlbum";
    roles[static_cast<int>(ColumnsRoles::SecondaryTextRole)] = "secondaryText";
    roles[static_cast<int>(ColumnsRoles::ImageUrlRole)] = "imageUrl";
    roles[static_cast<int>(ColumnsRoles::ShadowForImageRole)] = "shadowForImage";
    roles[static_cast<int>(ColumnsRoles::ResourceRole)] = "trackResource";
    roles[static_cast<int>(ColumnsRoles::FullDataRole)] = "trackData";
    roles[static_cast<int>(ColumnsRoles::AlbumIdRole)] = "albumId";
    roles[static_cast<int>(ColumnsRoles::AlbumSectionRole)] = "albumSection";
    roles[static_cast<int>(ColumnsRoles::AlbumGroupRole)] = "albumGroup";
    roles[static_cast<int>(ColumnsRoles::ElementTypeRole)] = "entryType";
    roles[static_cast<int>(ColumnsRoles::MetadataModifiableRole)] = "metadataModifiableRole";

    return roles;
}

QVariant MediaPlayList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= d->mRowStore.size()) {
        return {};
    }

    const auto &row = d->mRowStore.at(index.row());
    const auto &track = *row.track;
    const auto &metadata = track.metadata();
    const auto effectiveDuration = track.effectiveDuration();
    const auto duration = effectiveDuration.has_value() ? QTime::fromMSecsSinceStartOfDay(static_cast<int>(effectiveDuration->count())) : QTime{};

    switch (role) {
    case ColumnsRoles::IsValidRole:
        return track.isAvailable();
    case ColumnsRoles::IsPlayingRole:
        return static_cast<int>(row.playState);
    case ColumnsRoles::ElementTypeRole:
        return QVariant::fromValue(track.entryType());
    case ColumnsRoles::TitleRole:
    case Qt::DisplayRole:
        return track.displayTitle();
    case ColumnsRoles::ArtistRole:
        return track.effectiveArtist();
    case ColumnsRoles::AlbumArtistRole:
        return track.effectiveAlbumArtist();
    case ColumnsRoles::IsValidAlbumArtistRole:
        return !metadata.albumArtist().isEmpty();
    case ColumnsRoles::DurationRole:
        return duration;
    case ColumnsRoles::StringDurationRole:
        if (!duration.isValid()) {
            return {};
        }
        return duration.hour() == 0 ? QLocale().toString(duration, QStringLiteral("mm:ss")) : duration.toString();
    case ColumnsRoles::ImageUrlRole:
        return track.isAvailable() ? metadata.albumCover() : QUrl{QStringLiteral("image://icon/error")};
    case ColumnsRoles::ShadowForImageRole:
        return false;
    case ColumnsRoles::MetadataModifiableRole:
        return track.canModifyMetadata();
    case ColumnsRoles::AlbumSectionRole: {
        const auto coverUrl = track.isAvailable() ? metadata.albumCover() : QUrl{QStringLiteral("image://icon/error")};
        return QJsonDocument{QJsonArray{metadata.album(), track.effectiveAlbumArtist(), coverUrl.toString()}}.toJson();
    }
    case ColumnsRoles::AlbumGroupRole:
        return albumGroupKey(metadata.album(), track.effectiveAlbumArtist(), metadata.albumId());
    case ColumnsRoles::DatabaseIdRole:
        return qulonglong{0};
    case ColumnsRoles::FullDataRole: {
        if (!track.isAvailable()) {
            return {};
        }
        auto fullData = metadata;
        fullData[DataTypes::ElementTypeRole] = QVariant::fromValue(track.entryType());
        if (!track.effectiveTitle().isEmpty()) {
            fullData[DataTypes::TitleRole] = track.effectiveTitle();
        }
        if (!track.effectiveArtist().isEmpty()) {
            fullData[DataTypes::ArtistRole] = track.effectiveArtist();
        }
        if (effectiveDuration.has_value()) {
            fullData[DataTypes::DurationRole] = duration;
        }
        return QVariant::fromValue(std::move(fullData));
    }
    case ColumnsRoles::TrackObjectRole:
        return QVariant::fromValue(row.track);
    default: {
        const auto it = metadata.constFind(static_cast<DataTypes::ColumnsRoles>(role));
        return it == metadata.cend() ? QVariant{} : it.value();
    }
    }
}

bool MediaPlayList::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || index.row() < 0 || index.row() >= d->mRowStore.size()) {
        return false;
    }

    if (role == ColumnsRoles::IsPlayingRole) {
        d->mRowStore.setPlayState(index.row(), static_cast<PlayState>(value.toInt()));
        Q_EMIT dataChanged(index, index, {role});
        return true;
    }

    if (role != ColumnsRoles::TitleRole && role != ColumnsRoles::ArtistRole && role != ColumnsRoles::DurationRole) {
        return false;
    }

    auto track = d->mRowStore.at(index.row()).track;
    ChangedRoles changedRoles{role};
    if (auto radio = std::dynamic_pointer_cast<RadioTrack>(track); radio && (role == ColumnsRoles::TitleRole || role == ColumnsRoles::ArtistRole)) {
        const auto live = radio->liveStreamMetadata();
        auto title = live ? live->title : QString{};
        auto artist = live ? live->artist : QString{};
        if (role == ColumnsRoles::TitleRole) {
            title = value.toString();
        } else {
            artist = value.toString();
        }
        radio->setLiveStreamMetadata(title, artist);
    } else if (role == ColumnsRoles::DurationRole) {
        const auto duration = value.toTime();
        if (duration.isValid()) {
            track->setRuntimeDuration(std::chrono::milliseconds{duration.msecsSinceStartOfDay()});
        }
        changedRoles.append(ColumnsRoles::StringDurationRole);
    } else {
        auto metadata = track->metadata();
        metadata[static_cast<DataTypes::ColumnsRoles>(role)] = value;
        changedRoles = track->setMetadata(std::move(metadata));
    }
    if (!d->mResolver) {
        RowRoleChanges changes;
        if (!changedRoles.isEmpty()) {
            for (const int row : d->mRowStore.rowsFor(track.get())) {
                addRowRoleChange(changes, row, changedRoles);
            }
        }
        emitRowRoleChanges(this, changes);
    }
    return true;
}

bool MediaPlayList::removeRows(int row, int count, const QModelIndex &parent)
{
    if (parent.isValid() || count <= 0 || row < 0 || row > d->mRowStore.size() - count) {
        return false;
    }

    beginRemoveRows(parent, row, row + count - 1);
    d->mRowStore.remove(row, count);
    endRemoveRows();

    return true;
}

bool MediaPlayList::moveRows(const QModelIndex &sourceParent, int sourceRow, int count, const QModelIndex &destinationParent, int destinationChild)
{
    if (sourceParent != destinationParent || sourceParent.isValid() || count <= 0 || sourceRow < 0 || sourceRow > d->mRowStore.size() - count
        || destinationChild < 0 || destinationChild > d->mRowStore.size()) {
        return false;
    }

    if (!beginMoveRows(sourceParent, sourceRow, sourceRow + count - 1, destinationParent, destinationChild)) {
        return false;
    }

    const int destinationRow = destinationChild > sourceRow ? destinationChild - count : destinationChild;
    d->mRowStore.move(sourceRow, count, destinationRow);

    endMoveRows();

    return true;
}

void MediaPlayList::enqueueRestoredEntries(const QVariantList &newEntries)
{
    if (newEntries.isEmpty()) {
        return;
    }

    QList<TrackRestoreData> restoreData;
    QList<TrackPtr> tracks;
    for (const auto &oneData : newEntries) {
        const auto restore = TrackRestoreData::fromStringList(oneData.toStringList());
        if (!restore.has_value()) {
            continue;
        }
        restoreData.append(*restore);
        auto track = d->mResolver ? d->mResolver->trackForRestore(*restore) : fallbackTrackForRestore(*restore);
        tracks.append(track ? std::move(track) : fallbackTrackForRestore(*restore));
    }
    if (tracks.isEmpty()) {
        return;
    }

    const int firstRow = d->mRowStore.size();
    QList<PlayListRow> rows;
    rows.reserve(tracks.size());
    for (const auto &track : tracks) {
        rows.append(PlayListRow{.track = track});
    }
    beginInsertRows({}, firstRow, firstRow + static_cast<int>(rows.size()) - 1);
    d->mRowStore.insert(firstRow, std::move(rows));
    for (int offset = 0; offset < restoreData.size(); ++offset) {
        const auto &restore = restoreData[offset];
        const auto restoredId = restore.providerRestoreId.toULongLong();
        if (restore.entryType == ElisaUtils::Radio && restoredId != 0) {
            Q_EMIT newEntryInList(restoredId, {}, ElisaUtils::Radio);
        } else if (restore.resourceUrl.isValid()) {
            if (restore.resourceUrl.isLocalFile()) {
                const auto localPath = restore.resourceUrl.toLocalFile();
                if (QFileInfo::exists(localPath) || restore.title.isEmpty()) {
                    Q_EMIT newEntryInList(0, localPath, ElisaUtils::FileName);
                } else {
                    Q_EMIT newTrackByNameInList(restore.title,
                                                restore.artist,
                                                restore.album,
                                                restore.trackNumber.value_or(-1),
                                                restore.discNumber.value_or(-1));
                }
            } else {
                Q_EMIT newUrlInList(restore.resourceUrl, restore.entryType);
            }
        } else {
            Q_EMIT newTrackByNameInList(restore.title, restore.artist, restore.album, restore.trackNumber.value_or(-1), restore.discNumber.value_or(-1));
        }
    }
    endInsertRows();

    startPendingExpansions(firstRow, static_cast<int>(tracks.size()));
}

void MediaPlayList::enqueueOneEntry(const DataTypes::EntryData &entryData, int insertAt)
{
    enqueueMultipleEntries({entryData}, insertAt);
}

void MediaPlayList::enqueueMultipleEntries(const DataTypes::EntryDataList &entriesData, int insertAt)
{
    qCDebug(orgKdeElisaPlayList()) << "MediaPlayList::enqueueMultipleEntries" << entriesData.size() << insertAt;

    QList<DataTypes::EntryData> validEntries;
    QList<TrackPtr> tracks;
    validEntries.reserve(entriesData.size());
    tracks.reserve(entriesData.size());
    for (const auto &entryData : entriesData) {
        if (!entryData.isValid()) {
            continue;
        }
        validEntries.append(entryData);
        auto track = d->mResolver ? d->mResolver->trackForEntry(entryData) : fallbackTrackForEntry(entryData);
        tracks.append(track ? std::move(track) : fallbackTrackForEntry(entryData));
    }
    if (validEntries.isEmpty()) {
        return;
    }

    const int firstRow = insertAt < 0 || insertAt > d->mRowStore.size() ? d->mRowStore.size() : insertAt;
    QList<PlayListRow> rows;
    rows.reserve(tracks.size());
    for (const auto &track : tracks) {
        rows.append(PlayListRow{.track = track});
    }
    beginInsertRows({}, firstRow, firstRow + static_cast<int>(rows.size()) - 1);
    d->mRowStore.insert(firstRow, std::move(rows));
    for (const auto &entryData : std::as_const(validEntries)) {
        qCDebug(orgKdeElisaPlayList()) << "MediaPlayList::enqueueMultipleEntries" << entryData.musicData;
        const auto trackUrl = entryData.url.isValid() ? entryData.url : entryData.musicData[DataTypes::ResourceRole].toUrl();
        if (trackUrl.isValid()) {
            qCDebug(orgKdeElisaPlayList()) << "MediaPlayList::enqueueMultipleEntries" << "new url" << trackUrl << entryData.musicData.hasElementType()
                                           << entryData.musicData.elementType();
            Q_EMIT newUrlInList(trackUrl, entryData.musicData.hasElementType() ? entryData.musicData.elementType() : ElisaUtils::FileName);
        } else {
            Q_EMIT newEntryInList(entryData.musicData.databaseId(), entryData.title, entryData.musicData.elementType());
        }
    }
    endInsertRows();

    startPendingExpansions(firstRow, static_cast<int>(tracks.size()));
}

void MediaPlayList::clearPlayList()
{
    if (d->mRowStore.isEmpty()) {
        return;
    }

    beginRemoveRows({}, 0, d->mRowStore.size() - 1);
    d->mRowStore.clear();
    endRemoveRows();
}

QVariantList MediaPlayList::getEntriesForRestore() const
{
    QVariantList result;

    for (auto row = 0; row < d->mRowStore.size(); ++row) {
        result.append(d->mRowStore.at(row).track->toRestoreData().toStringList());
    }
    return result;
}

void MediaPlayList::trackInError(const QUrl &sourceInError, Elisa::Error playerError)
{
    QSet<const Track *> notifiedTracks;
    for (auto row = 0; row < d->mRowStore.size(); ++row) {
        const auto track = d->mRowStore.at(row).track;
        if (track->metadata().resourceURI() != sourceInError || notifiedTracks.contains(track.get())) {
            continue;
        }
        notifiedTracks.insert(track.get());
        const bool wasAvailable = track->isAvailable();
        track->notifyPlaybackError(playerError);
        if (!d->mResolver && wasAvailable && !track->isAvailable()) {
            RowRoleChanges changes;
            for (const int changedRow : d->mRowStore.rowsFor(track.get())) {
                addRowRoleChange(changes, changedRow, {});
            }
            emitRowRoleChanges(this, changes);
        }
    }
}

namespace
{
QCoro::Task<void> expandPendingContainer(QPointer<MediaPlayList> playlist,
                                         QPersistentModelIndex rowIndex,
                                         TrackPtr container,
                                         QPointer<AbstractTrackResolver> resolver,
                                         std::weak_ptr<int> generation)
{
    auto *pending = dynamic_cast<PendingContainerTrack *>(container.get());
    if (!pending || !resolver) {
        co_return;
    }

    auto result = co_await resolver->expandContainer(container->toRestoreData());
    if (!playlist || !resolver || generation.expired() || !rowIndex.isValid() || playlist->trackAt(rowIndex.row()) != container) {
        co_return;
    }
    if (!result.has_value()) {
        pending->markFailed({});
        co_return;
    }

    auto tracks = std::move(*result);
    tracks.removeIf([](const TrackPtr &track) {
        return !track;
    });
    if (tracks.isEmpty()) {
        pending->markEmpty();
        co_return;
    }

    const auto row = rowIndex.row();
    if (playlist->removeRows(row, 1)) {
        playlist->enqueueTracks(tracks, row);
    }
}
} // namespace

#include "moc_mediaplaylist.cpp"
