/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "faketrackresolver.h"
#include "mediaplaylist.h"
#include "track/database/databasetrack.h"
#include "track/database/radiotrack.h"
#include "track/pendingcontainertrack.h"
#include "track/unresolvedtrack.h"

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::Literals::StringLiterals;

class PlaylistTracksTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void duplicateRowsAndReplacement()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        QAbstractItemModelTester tester(&playlist);
        playlist.setTrackResolver(&resolver);
        auto first = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/first"_s), u"first"_s, resolver.notifier());
        auto second = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/second"_s), u"second"_s, resolver.notifier());
        playlist.enqueueTracks({first, second, first});
        QSignalSpy changed(&playlist, &MediaPlayList::dataChanged);

        resolver.notifier()->notify(first, {MediaPlayList::TitleRole});
        QCOMPARE(changed.size(), 2);
        QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 0);
        QCOMPARE(changed.at(1).at(0).value<QModelIndex>().row(), 2);
        QCOMPARE(changed.at(0).at(2).value<QList<int>>(), QList<int>{MediaPlayList::TitleRole});
        QVERIFY(playlist.moveRows({}, 0, 1, {}, 3));
        QVERIFY(playlist.removeRows(0, 1));
        resolver.notifier()->notifyReplaced(first, second);
        QCOMPARE(playlist.trackAt(0), TrackPtr(second));
        QCOMPARE(playlist.trackAt(1), TrackPtr(second));
        QCOMPARE(playlist.data(playlist.index(0), MediaPlayList::TrackObjectRole).value<TrackPtr>(), TrackPtr(second));
    }

    void expandAndCancel()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        QAbstractItemModelTester tester(&playlist);
        playlist.setTrackResolver(&resolver);
        auto container = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"album"_s, u"1"_s, QUrl{}, resolver.notifier());
        auto other = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/other"_s), u"other"_s, resolver.notifier());
        auto child = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/child"_s), u"child"_s, resolver.notifier());
        playlist.enqueueTracks({container, other});
        QCOMPARE(resolver.pendingContainerCount(), 1);
        QVERIFY(playlist.moveRows({}, 0, 1, {}, 2));
        resolver.completeContainer(0, {child});
        QTRY_COMPARE(playlist.trackAt(1), TrackPtr(child));
        QCOMPARE(playlist.trackAt(0), TrackPtr(other));

        playlist.enqueueTracks({container});
        QCOMPARE(resolver.pendingContainerCount(), 1);
        QVERIFY(playlist.removeRows(2, 1));
        resolver.completeContainer(0, {child});
        QCoreApplication::processEvents();
        QCOMPARE(playlist.rowCount(), 2);
    }

    void batchedMasksRemainSpecific()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        playlist.setTrackResolver(&resolver);
        auto first = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/first"_s), u"first"_s, resolver.notifier());
        auto second = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/second"_s), u"second"_s, resolver.notifier());
        playlist.enqueueTracks({first, first, second, first});
        QSignalSpy changed(&playlist, &MediaPlayList::dataChanged);
        resolver.notifier()->runBatched([&] {
            resolver.notifier()->notify(first, {MediaPlayList::TitleRole});
            resolver.notifier()->notify(first, {MediaPlayList::ArtistRole});
            resolver.notifier()->notify(second, {MediaPlayList::DurationRole});
        });
        QCOMPARE(changed.size(), 3);
        QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 0);
        QCOMPARE(changed.at(0).at(1).value<QModelIndex>().row(), 1);
        QCOMPARE(changed.at(0).at(2).value<QList<int>>(), (QList<int>{MediaPlayList::TitleRole, MediaPlayList::ArtistRole}));
        QCOMPARE(changed.at(1).at(0).value<QModelIndex>().row(), 2);
        QCOMPARE(changed.at(1).at(2).value<QList<int>>(), QList<int>{MediaPlayList::DurationRole});
        QCOMPARE(changed.at(2).at(0).value<QModelIndex>().row(), 3);
        QCOMPARE(changed.at(2).at(2).value<QList<int>>(), (QList<int>{MediaPlayList::TitleRole, MediaPlayList::ArtistRole}));
    }

    void invalidRestoreDoesNotInsert()
    {
        MediaPlayList playlist;
        QAbstractItemModelTester tester(&playlist);
        QSignalSpy inserted(&playlist, &MediaPlayList::rowsInserted);
        playlist.enqueueRestoredEntries({QStringList{u"invalid"_s}, QStringList{u"0"_s, u"title"_s, u"artist"_s, u"album"_s, {}, {}, u"0"_s}});
        QCOMPARE(playlist.rowCount(), 1);
        QCOMPARE(inserted.size(), 1);
        QCOMPARE(inserted.at(0).at(1).toInt(), 0);
        QCOMPARE(inserted.at(0).at(2).toInt(), 0);
        QCOMPARE(playlist.getEntriesForRestore().size(), 1);
    }

    void restoreRoundTripPreservesAllRows()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        playlist.setTrackResolver(&resolver);
        DataTypes::TrackDataType metadata;
        metadata[DataTypes::TitleRole] = u"Song"_s;
        metadata[DataTypes::ArtistRole] = u"Artist"_s;
        metadata[DataTypes::AlbumRole] = u"Album"_s;
        metadata[DataTypes::TrackNumberRole] = 4;
        metadata[DataTypes::DiscNumberRole] = 2;
        metadata[DataTypes::ResourceRole] = QUrl::fromLocalFile(u"/song"_s);
        auto databaseTrack = std::make_shared<DatabaseTrack>(42, metadata, resolver.notifier());
        auto missing = std::make_shared<UnresolvedTrack>(metadata, ElisaUtils::Track, u"42"_s, resolver.notifier());
        auto pending = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"Album"_s, u"7"_s, QUrl{}, resolver.notifier());
        playlist.enqueueTracks({databaseTrack, missing, pending});
        QCOMPARE(playlist.data(playlist.index(0), MediaPlayList::IsValidRole).toBool(), true);
        QCOMPARE(playlist.data(playlist.index(1), MediaPlayList::IsValidRole).toBool(), false);
        QCOMPARE(playlist.data(playlist.index(1), MediaPlayList::TrackNumberRole).toInt(), 4);
        const auto saved = playlist.getEntriesForRestore();
        QCOMPARE(saved.size(), 3);

        MediaPlayList restored;
        QAbstractItemModelTester tester(&restored);
        restored.enqueueRestoredEntries(saved);
        QCOMPARE(restored.rowCount(), 3);
        QCOMPARE(restored.getEntriesForRestore(), saved);
    }

    void containersCompleteOutOfOrder()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        QAbstractItemModelTester tester(&playlist);
        playlist.setTrackResolver(&resolver);
        auto first = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"first"_s, u"1"_s, QUrl{}, resolver.notifier());
        auto second = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"second"_s, u"2"_s, QUrl{}, resolver.notifier());
        auto child1 = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/1"_s), u"1"_s, resolver.notifier());
        auto child2 = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/2"_s), u"2"_s, resolver.notifier());
        auto child3 = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/3"_s), u"3"_s, resolver.notifier());
        playlist.enqueueTracks({first, second});
        QCOMPARE(resolver.pendingContainerCount(), 2);
        resolver.completeContainer(1, {child2, child3});
        QTRY_COMPARE(playlist.rowCount(), 3);
        resolver.completeContainer(0, {child1});
        QTRY_COMPARE(playlist.trackAt(0), TrackPtr(child1));
        QCOMPARE(playlist.trackAt(1), TrackPtr(child2));
        QCOMPARE(playlist.trackAt(2), TrackPtr(child3));
    }

    void resolverReplacementCancelsExpansion()
    {
        FakeTrackResolver oldResolver;
        FakeTrackResolver newResolver;
        MediaPlayList playlist;
        playlist.setTrackResolver(&oldResolver);
        auto container = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"album"_s, u"1"_s, QUrl{}, oldResolver.notifier());
        auto child = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/child"_s), u"child"_s, oldResolver.notifier());
        playlist.enqueueTracks({container});
        QCOMPARE(oldResolver.pendingContainerCount(), 1);
        playlist.setTrackResolver(&newResolver);
        oldResolver.completeContainer(0, {child});
        QCoreApplication::processEvents();
        QCOMPARE(playlist.rowCount(), 1);
        QCOMPARE(playlist.trackAt(0), TrackPtr(container));
    }

    void destructionDuringExpansion()
    {
        FakeTrackResolver resolver;
        auto playlist = std::make_unique<MediaPlayList>();
        playlist->setTrackResolver(&resolver);
        auto container = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"album"_s, u"1"_s, QUrl{}, resolver.notifier());
        playlist->enqueueTracks({container});
        QCOMPARE(resolver.pendingContainerCount(), 1);
        playlist.reset();
        resolver.completeContainer(0, {});
        QCoreApplication::processEvents();

        auto destroyedResolver = std::make_unique<FakeTrackResolver>();
        MediaPlayList survivingPlaylist;
        survivingPlaylist.setTrackResolver(destroyedResolver.get());
        auto other = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"other"_s, u"2"_s, QUrl{}, destroyedResolver->notifier());
        survivingPlaylist.enqueueTracks({other});
        QCOMPARE(destroyedResolver->pendingContainerCount(), 1);
        destroyedResolver.reset();
        QCoreApplication::processEvents();
        QCOMPARE(survivingPlaylist.rowCount(), 1);
        QCOMPARE(survivingPlaylist.trackAt(0), TrackPtr(other));
    }

    void emptyAndFailedContainersRemainVisible()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        QAbstractItemModelTester tester(&playlist);
        playlist.setTrackResolver(&resolver);
        auto empty = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"empty"_s, u"1"_s, QUrl{}, resolver.notifier());
        auto failed = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"failed"_s, u"2"_s, QUrl{}, resolver.notifier());
        playlist.enqueueTracks({empty, failed});
        QSignalSpy changed(&playlist, &MediaPlayList::dataChanged);
        resolver.completeContainer(0, {});
        QTRY_COMPARE(empty->state(), PendingContainerTrack::State::Empty);
        resolver.failContainer(0, ResolveError::Failed);
        QTRY_COMPARE(failed->state(), PendingContainerTrack::State::Failed);
        QCOMPARE(playlist.rowCount(), 2);
        QCOMPARE(playlist.trackAt(0), TrackPtr(empty));
        QCOMPARE(playlist.trackAt(1), TrackPtr(failed));
        QCOMPARE(changed.size(), 2);
    }

    void legacyRadioMetadataKeepsStationName()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist;
        playlist.setTrackResolver(&resolver);
        DataTypes::TrackDataType metadata;
        metadata[DataTypes::TitleRole] = u"Station"_s;
        metadata[DataTypes::ResourceRole] = QUrl(u"https://example.com/stream"_s);
        auto radio = std::make_shared<RadioTrack>(metadata, std::nullopt, resolver.notifier());
        playlist.enqueueTracks({radio});
        QVERIFY(playlist.setData(playlist.index(0), u"Song"_s, MediaPlayList::TitleRole));
        QVERIFY(playlist.setData(playlist.index(0), u"Artist"_s, MediaPlayList::ArtistRole));
        QCOMPARE(playlist.data(playlist.index(0), MediaPlayList::TitleRole).toString(), u"Song"_s);
        QCOMPARE(playlist.data(playlist.index(0), MediaPlayList::ArtistRole).toString(), u"Artist"_s);
        QCOMPARE(radio->toRestoreData().title, u"Station"_s);
        QCOMPARE(playlist.getEntriesForRestore().at(0).toStringList().at(1), u"Station"_s);
    }

    void largeBatchAndMidListBenchmark()
    {
        auto track = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/track"_s), u"track"_s);
        QList<TrackPtr> tracks(10000, track);
        MediaPlayList playlist;
        QBENCHMARK {
            playlist.enqueueTracks(tracks);
            QVERIFY(playlist.removeRows(2500, 5000));
            playlist.enqueueTracks(tracks.mid(0, 5000), 2500);
            playlist.clearPlayList();
        }
        QCOMPARE(playlist.rowCount(), 0);
    }
};

QTEST_GUILESS_MAIN(PlaylistTracksTest)

#include "playlisttrackstest.moc"