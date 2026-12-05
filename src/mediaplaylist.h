/*
   SPDX-FileCopyrightText: 2015 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef MEDIAPLAYLIST_H
#define MEDIAPLAYLIST_H

#include "elisaLib_export.h"

#include "datatypes.h"
#include "elisa.h"
#include "elisautils.h"

#include <QAbstractListModel>
#include <QQmlEngine>

#include <memory>
#include <tuple>
#include <utility>

class MediaPlayListPrivate;
class MediaPlayListEntry;
class QDebug;

class ELISALIB_EXPORT MediaPlayList : public QAbstractListModel
{
    Q_OBJECT

    QML_ELEMENT

public:
    enum ColumnsRoles {
        TitleRole = DataTypes::TitleRole,
        SecondaryTextRole,
        ImageUrlRole,
        ShadowForImageRole,
        ChildModelRole,
        DurationRole,
        StringDurationRole,
        ArtistRole,
        AllArtistsRole,
        HighestTrackRating,
        AlbumRole,
        AlbumArtistRole,
        IsValidAlbumArtistRole,
        TrackNumberRole,
        DiscNumberRole,
        RatingRole,
        GenreRole,
        LyricistRole,
        ComposerRole,
        CommentRole,
        YearRole,
        ChannelsRole,
        BitRateRole,
        SampleRateRole,
        ResourceRole,
        IdRole,
        ParentIdRole,
        DatabaseIdRole,
        IsSingleDiscAlbumRole,
        ContainerDataRole,
        IsPartialDataRole,
        AlbumIdRole,
        HasEmbeddedCover,
        FileModificationTime,
        FirstPlayDate,
        LastPlayDate,
        PlayCounter,
        ElementTypeRole,
        LyricsRole,
        FullDataRole,
        IsDirectoryRole,
        IsPlayListRole,
        FilePathRole,
        PlayFrequency,
        IsValidRole,
        CountRole,
        IsPlayingRole,
        AlbumSectionRole,
        AlbumGroupRole,
        MetadataModifiableRole,
    };

    Q_ENUM(ColumnsRoles)

    enum PlayState {
        NotPlaying,
        IsPlaying,
        IsPaused,
    };

    Q_ENUM(PlayState)

    using ListTrackDataType = DataTypes::ListTrackDataType;

    using TrackDataType = DataTypes::TrackDataType;

    explicit MediaPlayList(QObject *parent = nullptr);

    ~MediaPlayList() override;

    [[nodiscard]] int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    bool removeRows(int row, int count, const QModelIndex &parent = QModelIndex()) override;

    bool moveRows(const QModelIndex &sourceParent, int sourceRow, int count, const QModelIndex &destinationParent, int destinationChild) override;

    void clearPlayList();

    void enqueueRestoredEntries(const QVariantList &newEntries);

    [[nodiscard]] QVariantList getEntriesForRestore() const;

Q_SIGNALS:

    void newTrackByNameInList(const QVariant &title, const QVariant &artist, const QVariant &album, const QVariant &trackNumber, const QVariant &discNumber);

    void newEntryInList(qulonglong newDatabaseId, const QString &entryTitle, ElisaUtils::PlayListEntryType databaseIdType);

    void newUrlInList(const QUrl &entryUrl, ElisaUtils::PlayListEntryType databaseIdType);

public Q_SLOTS:

    void tracksListAdded(qulonglong newDatabaseId,
                         const QString &entryTitle,
                         ElisaUtils::PlayListEntryType databaseIdType,
                         const MediaPlayList::ListTrackDataType &tracks);

    void trackChanged(const MediaPlayList::TrackDataType &track);

    void trackRemoved(qulonglong trackId);

    void trackInError(const QUrl &sourceInError, Elisa::Error playerError);

    void enqueueOneEntry(const DataTypes::EntryData &entryData, int insertAt = -1);

    /**
     * Insert `entriesData` into the playlist at index `insertAt`.
     *
     * If `insertAt` is negative or larger than the playlist size then the entries
     * will be enqueued at the end of the playlist.
     */
    void enqueueMultipleEntries(const DataTypes::EntryDataList &entriesData, int insertAt = -1);

private:
    std::unique_ptr<MediaPlayListPrivate> d;
};

class MediaPlayListEntry
{
public:
    MediaPlayListEntry() = default;

    MediaPlayListEntry(qulonglong id,
                       QVariant title,
                       QVariant artist,
                       QVariant album,
                       QVariant trackUrl,
                       QVariant trackNumber,
                       QVariant discNumber,
                       ElisaUtils::PlayListEntryType entryType = ElisaUtils::Unknown)
        : mTitle(std::move(title))
        , mAlbum(std::move(album))
        , mArtist(std::move(artist))
        , mTrackUrl(std::move(trackUrl))
        , mTrackNumber(std::move(trackNumber))
        , mDiscNumber(std::move(discNumber))
        , mId(id)
        , mEntryType(entryType)
    {
    }

    explicit MediaPlayListEntry(const MediaPlayList::TrackDataType &track)
        : mTitle(track[DataTypes::TitleRole])
        , mAlbum(track[DataTypes::AlbumRole])
        , mTrackNumber(track[DataTypes::TrackNumberRole])
        , mDiscNumber(track[DataTypes::DiscNumberRole])
        , mId(track[DataTypes::DatabaseIdRole].toULongLong())
        , mIsValid(true)
    {
    }

    explicit MediaPlayListEntry(QUrl fileName)
        : mTrackUrl(std::move(fileName))
    {
    }

    explicit MediaPlayListEntry(qulonglong id, const QString &entryTitle, ElisaUtils::PlayListEntryType type)
        : mTitle(entryTitle)
        , mId(id)
        , mIsValid(true)
        , mEntryType(type)
    {
    }

    QVariant mTitle;

    QVariant mAlbum;

    QVariant mArtist;

    QVariant mTrackUrl;

    QVariant mTrackNumber;

    QVariant mDiscNumber;

    qulonglong mId = 0;

    bool mIsValid = false;

    ElisaUtils::PlayListEntryType mEntryType = ElisaUtils::PlayListEntryType::Unknown;

    MediaPlayList::PlayState mIsPlaying = MediaPlayList::NotPlaying;
};

QDebug operator<<(const QDebug &stream, const MediaPlayListEntry &data);

static_assert(static_cast<int>(MediaPlayList::TitleRole) == static_cast<int>(DataTypes::TitleRole));
static_assert(static_cast<int>(MediaPlayList::SecondaryTextRole) == static_cast<int>(DataTypes::SecondaryTextRole));
static_assert(static_cast<int>(MediaPlayList::ImageUrlRole) == static_cast<int>(DataTypes::ImageUrlRole));
static_assert(static_cast<int>(MediaPlayList::ShadowForImageRole) == static_cast<int>(DataTypes::ShadowForImageRole));
static_assert(static_cast<int>(MediaPlayList::ChildModelRole) == static_cast<int>(DataTypes::ChildModelRole));
static_assert(static_cast<int>(MediaPlayList::DurationRole) == static_cast<int>(DataTypes::DurationRole));
static_assert(static_cast<int>(MediaPlayList::StringDurationRole) == static_cast<int>(DataTypes::StringDurationRole));
static_assert(static_cast<int>(MediaPlayList::ArtistRole) == static_cast<int>(DataTypes::ArtistRole));
static_assert(static_cast<int>(MediaPlayList::AllArtistsRole) == static_cast<int>(DataTypes::AllArtistsRole));
static_assert(static_cast<int>(MediaPlayList::HighestTrackRating) == static_cast<int>(DataTypes::HighestTrackRating));
static_assert(static_cast<int>(MediaPlayList::AlbumRole) == static_cast<int>(DataTypes::AlbumRole));
static_assert(static_cast<int>(MediaPlayList::AlbumArtistRole) == static_cast<int>(DataTypes::AlbumArtistRole));
static_assert(static_cast<int>(MediaPlayList::IsValidAlbumArtistRole) == static_cast<int>(DataTypes::IsValidAlbumArtistRole));
static_assert(static_cast<int>(MediaPlayList::TrackNumberRole) == static_cast<int>(DataTypes::TrackNumberRole));
static_assert(static_cast<int>(MediaPlayList::DiscNumberRole) == static_cast<int>(DataTypes::DiscNumberRole));
static_assert(static_cast<int>(MediaPlayList::RatingRole) == static_cast<int>(DataTypes::RatingRole));
static_assert(static_cast<int>(MediaPlayList::GenreRole) == static_cast<int>(DataTypes::GenreRole));
static_assert(static_cast<int>(MediaPlayList::LyricistRole) == static_cast<int>(DataTypes::LyricistRole));
static_assert(static_cast<int>(MediaPlayList::ComposerRole) == static_cast<int>(DataTypes::ComposerRole));
static_assert(static_cast<int>(MediaPlayList::CommentRole) == static_cast<int>(DataTypes::CommentRole));
static_assert(static_cast<int>(MediaPlayList::YearRole) == static_cast<int>(DataTypes::YearRole));
static_assert(static_cast<int>(MediaPlayList::ChannelsRole) == static_cast<int>(DataTypes::ChannelsRole));
static_assert(static_cast<int>(MediaPlayList::BitRateRole) == static_cast<int>(DataTypes::BitRateRole));
static_assert(static_cast<int>(MediaPlayList::SampleRateRole) == static_cast<int>(DataTypes::SampleRateRole));
static_assert(static_cast<int>(MediaPlayList::ResourceRole) == static_cast<int>(DataTypes::ResourceRole));
static_assert(static_cast<int>(MediaPlayList::IdRole) == static_cast<int>(DataTypes::IdRole));
static_assert(static_cast<int>(MediaPlayList::ParentIdRole) == static_cast<int>(DataTypes::ParentIdRole));
static_assert(static_cast<int>(MediaPlayList::DatabaseIdRole) == static_cast<int>(DataTypes::DatabaseIdRole));
static_assert(static_cast<int>(MediaPlayList::IsSingleDiscAlbumRole) == static_cast<int>(DataTypes::IsSingleDiscAlbumRole));
static_assert(static_cast<int>(MediaPlayList::ContainerDataRole) == static_cast<int>(DataTypes::ContainerDataRole));
static_assert(static_cast<int>(MediaPlayList::IsPartialDataRole) == static_cast<int>(DataTypes::IsPartialDataRole));
static_assert(static_cast<int>(MediaPlayList::AlbumIdRole) == static_cast<int>(DataTypes::AlbumIdRole));
static_assert(static_cast<int>(MediaPlayList::HasEmbeddedCover) == static_cast<int>(DataTypes::HasEmbeddedCover));
static_assert(static_cast<int>(MediaPlayList::FileModificationTime) == static_cast<int>(DataTypes::FileModificationTime));
static_assert(static_cast<int>(MediaPlayList::FirstPlayDate) == static_cast<int>(DataTypes::FirstPlayDate));
static_assert(static_cast<int>(MediaPlayList::LastPlayDate) == static_cast<int>(DataTypes::LastPlayDate));
static_assert(static_cast<int>(MediaPlayList::PlayCounter) == static_cast<int>(DataTypes::PlayCounter));
static_assert(static_cast<int>(MediaPlayList::ElementTypeRole) == static_cast<int>(DataTypes::ElementTypeRole));
static_assert(static_cast<int>(MediaPlayList::LyricsRole) == static_cast<int>(DataTypes::LyricsRole));
static_assert(static_cast<int>(MediaPlayList::FullDataRole) == static_cast<int>(DataTypes::FullDataRole));
static_assert(static_cast<int>(MediaPlayList::IsDirectoryRole) == static_cast<int>(DataTypes::IsDirectoryRole));
static_assert(static_cast<int>(MediaPlayList::IsPlayListRole) == static_cast<int>(DataTypes::IsPlayListRole));
static_assert(static_cast<int>(MediaPlayList::FilePathRole) == static_cast<int>(DataTypes::FilePathRole));

#endif // MEDIAPLAYLIST_H
