/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "track/track.h"

#include "track/abstracttrackresolver.h"
#include "track/database/databasetrack.h"
#include "track/database/radiotrack.h"
#include "track/file/filetrack.h"
#include "track/pendingcontainertrack.h"
#include "track/tracknotifier.h"
#include "track/trackprovider.h"
#include "track/trackrestoredata.h"
#include "track/trackutils.h"
#include "track/unresolvedtrack.h"

#include <QDateTime>
#include <QHash>
#include <QTest>
#include <QTime>
#include <QUrl>

#include <chrono>

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace
{
DataTypes::TrackDataType makeMeta(const QString &title = {}, const QUrl &resourceUrl = {}, std::optional<std::chrono::milliseconds> duration = std::nullopt)
{
    DataTypes::TrackDataType meta;
    if (!title.isEmpty()) {
        meta[DataTypes::TitleRole] = title;
    }
    if (!resourceUrl.isEmpty()) {
        meta[DataTypes::ResourceRole] = resourceUrl;
    }
    if (duration.has_value()) {
        meta[DataTypes::DurationRole] = QTime::fromMSecsSinceStartOfDay(static_cast<int>(duration->count()));
    }
    return meta;
}
} // namespace

class TrackTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testTrackDataNormalizationAndEntryConversion()
    {
        DataTypes::TrackDataType sentinelOneMs;
        sentinelOneMs[DataTypes::DatabaseIdRole] = qulonglong{99};
        sentinelOneMs[DataTypes::ElementTypeRole] = QVariant::fromValue(ElisaUtils::Track);
        sentinelOneMs[DataTypes::TitleRole] = u"Sentinel Track"_s;
        sentinelOneMs[DataTypes::DurationRole] = QTime::fromMSecsSinceStartOfDay(1);
        sentinelOneMs[DataTypes::TrackNumberRole] = -1;
        sentinelOneMs[DataTypes::DiscNumberRole] = -1;

        const auto normalizedOneMs = normalizeTrackData(sentinelOneMs);
        QCOMPARE(normalizedOneMs.title(), u"Sentinel Track"_s);
        QVERIFY(!normalizedOneMs.contains(DataTypes::DatabaseIdRole));
        QVERIFY(!normalizedOneMs.contains(DataTypes::ElementTypeRole));
        QVERIFY(!normalizedOneMs.contains(DataTypes::DurationRole));

        DataTypes::TrackDataType zeroMs;
        zeroMs[DataTypes::DurationRole] = QTime(0, 0, 0, 0);
        QVERIFY(!normalizeTrackData(zeroMs).contains(DataTypes::DurationRole));

        DataTypes::TrackDataType invalidTime;
        invalidTime[DataTypes::DurationRole] = QTime();
        QVERIFY(!normalizeTrackData(invalidTime).contains(DataTypes::DurationRole));

        DataTypes::TrackDataType twoMs;
        twoMs[DataTypes::DurationRole] = QTime::fromMSecsSinceStartOfDay(2);
        QCOMPARE(normalizeTrackData(twoMs).duration(), QTime::fromMSecsSinceStartOfDay(2));

        DatabaseTrack normalizedTrack(99, sentinelOneMs, nullptr);
        QVERIFY(!normalizedTrack.metadata().contains(DataTypes::DurationRole));
        QVERIFY(!normalizedTrack.metadata().contains(DataTypes::DatabaseIdRole));
        QCOMPARE(normalizedTrack.entryType(), ElisaUtils::Track);
        const auto sentinelRestore = normalizedTrack.toRestoreData();
        QVERIFY(!sentinelRestore.trackNumber.has_value());
        QVERIFY(!sentinelRestore.discNumber.has_value());

        DataTypes::EntryData fallbackEntry{{}, u"Fallback Title"_s, QUrl::fromLocalFile(u"/tmp/fallback.ogg"_s)};
        const auto fromFallback = trackDataFromEntry(fallbackEntry);
        QCOMPARE(fromFallback.title(), u"Fallback Title"_s);
        QCOMPARE(fromFallback.resourceURI(), QUrl::fromLocalFile(u"/tmp/fallback.ogg"_s));

        DataTypes::EntryData mapWinsEntry{
            {{DataTypes::TitleRole, u"Map Title"_s}, {DataTypes::ResourceRole, QUrl::fromLocalFile(u"/tmp/map.ogg"_s)}},
            u"Ignored Hint"_s,
            QUrl::fromLocalFile(u"/tmp/ignored.ogg"_s),
        };
        const auto fromMap = trackDataFromEntry(mapWinsEntry);
        QCOMPARE(fromMap.title(), u"Map Title"_s);
        QCOMPARE(fromMap.resourceURI(), QUrl::fromLocalFile(u"/tmp/map.ogg"_s));
    }

    void testDiffTrackDataRoles()
    {
        DataTypes::TrackDataType a;
        a[DataTypes::TitleRole] = u"Song"_s;
        a[DataTypes::ArtistRole] = u"Artist"_s;
        a = normalizeTrackData(a);

        DataTypes::TrackDataType b = a;
        QVERIFY(diffTrackDataRoles(a, b).isEmpty());

        b[DataTypes::DurationRole] = QTime::fromMSecsSinceStartOfDay(95000);
        const auto durDiff = diffTrackDataRoles(a, b);
        QCOMPARE(durDiff.size(), 2);
        QVERIFY(durDiff.contains(DataTypes::DurationRole));
        QVERIFY(durDiff.contains(DataTypes::StringDurationRole));

        DataTypes::TrackDataType c = b;
        c[DataTypes::AlbumArtistRole] = u"Various Artists"_s;
        c = normalizeTrackData(c);
        const auto aaAddedDiff = diffTrackDataRoles(b, c);
        QCOMPARE(aaAddedDiff.size(), 2);
        QVERIFY(aaAddedDiff.contains(DataTypes::AlbumArtistRole));
        QVERIFY(aaAddedDiff.contains(DataTypes::IsValidAlbumArtistRole));

        DataTypes::TrackDataType d = c;
        d[DataTypes::AlbumArtistRole] = u"Another Album Artist"_s;
        d = normalizeTrackData(d);
        const auto aaEditedDiff = diffTrackDataRoles(c, d);
        QCOMPARE(aaEditedDiff.size(), 1);
        QCOMPARE(aaEditedDiff.at(0), static_cast<int>(DataTypes::AlbumArtistRole));
    }

    void testRestoreDataSerialization()
    {
        TrackRestoreData original;
        original.providerRestoreId = u"123"_s;
        original.title = u"Track Title"_s;
        original.artist = u"Track Artist"_s;
        original.album = u"Track Album"_s;
        original.trackNumber = 4;
        original.discNumber = 2;
        original.entryType = ElisaUtils::Track;
        original.resourceUrl = QUrl::fromLocalFile(u"/music/track.flac"_s);

        const QStringList serialized8 = original.toStringList();
        QCOMPARE(serialized8.size(), 8);
        const auto parsed8 = TrackRestoreData::fromStringList(serialized8);
        QVERIFY(parsed8.has_value());
        QCOMPARE(*parsed8, original);

        const QStringList legacy7 = {
            u""_s,
            u"Legacy Title"_s,
            u"Legacy Artist"_s,
            u"Legacy Album"_s,
            u"1"_s,
            u""_s,
            u""_s,
        };
        const auto parsed7 = TrackRestoreData::fromStringList(legacy7);
        QVERIFY(parsed7.has_value());
        QCOMPARE(parsed7->title, u"Legacy Title"_s);
        QCOMPARE(parsed7->trackNumber, std::optional<int>{1});
        QVERIFY(!parsed7->discNumber.has_value());
        QCOMPARE(parsed7->entryType, ElisaUtils::Unknown);
        QVERIFY(parsed7->resourceUrl.isEmpty());

        QVERIFY(!TrackRestoreData::fromStringList({}).has_value());
        QVERIFY(!TrackRestoreData::fromStringList({u"1"_s, u"2"_s, u"3"_s, u"4"_s, u"5"_s, u"6"_s}).has_value());
        QVERIFY(!TrackRestoreData::fromStringList({u"1"_s, u"2"_s, u"3"_s, u"4"_s, u"5"_s, u"6"_s, u"7"_s, u"8"_s, u"9"_s}).has_value());
    }

    void testTrackNotifierAndBatching()
    {
        TrackNotifier notifier;
        QList<QList<TrackChange>> changeEmissions;
        QList<QList<TrackReplacement>> replacementEmissions;
        QStringList emissionOrder;

        connect(&notifier, &TrackNotifier::tracksChanged, &notifier, [&](const QList<TrackChange> &changes) {
            changeEmissions.append(changes);
            emissionOrder.append(u"changed"_s);
        });
        connect(&notifier, &TrackNotifier::tracksReplaced, &notifier, [&](const QList<TrackReplacement> &replacements) {
            replacementEmissions.append(replacements);
            emissionOrder.append(u"replaced"_s);
        });

        auto track1 = std::make_shared<DatabaseTrack>(1, makeMeta(u"T1"_s), &notifier);
        auto track2 = std::make_shared<DatabaseTrack>(2, makeMeta(u"T2"_s), &notifier);

        track1->setMetadata(makeMeta(u"T1"_s));
        QCOMPARE(changeEmissions.size(), 0);

        track1->setMetadata(makeMeta(u"T1 Edited"_s));
        QCOMPARE(changeEmissions.size(), 1);
        QCOMPARE(changeEmissions.at(0).size(), 1);
        QCOMPARE(changeEmissions.at(0).at(0).track, static_cast<TrackPtr>(track1));
        QCOMPARE(changeEmissions.at(0).at(0).roles.size(), 1);
        QCOMPARE(changeEmissions.at(0).at(0).roles.at(0), static_cast<int>(DataTypes::TitleRole));

        changeEmissions.clear();
        emissionOrder.clear();

        notifier.runBatched([&] {
            // Silent nested batch with no edits does not flush prematurely
            notifier.runBatched([&] {
                DataTypes::TrackDataType m1 = track1->metadata();
                m1[DataTypes::TitleRole] = u"T1 Batch"_s;
                track1->setMetadata(m1);

                m1[DataTypes::ArtistRole] = u"Artist Batch"_s;
                track1->setMetadata(m1);

                track2->setRuntimeDuration(60000ms);
            });
            QCOMPARE(changeEmissions.size(), 0);
            QCOMPARE(replacementEmissions.size(), 0);

            auto unresolved = std::make_shared<UnresolvedTrack>(makeMeta(u"U"_s), ElisaUtils::Track, u"1"_s, &notifier);
            notifier.notifyReplaced(unresolved, track1);
        });

        QCOMPARE(emissionOrder, (QStringList{u"replaced"_s, u"changed"_s}));
        QCOMPARE(replacementEmissions.size(), 1);
        QCOMPARE(replacementEmissions.at(0).size(), 1);
        QCOMPARE(replacementEmissions.at(0).at(0).newTrack, track1);

        QCOMPARE(changeEmissions.size(), 1);
        QCOMPARE(changeEmissions.at(0).size(), 2);
        QCOMPARE(changeEmissions.at(0).at(0).track, static_cast<TrackPtr>(track1));
        QVERIFY(changeEmissions.at(0).at(0).roles.contains(DataTypes::TitleRole));
        QVERIFY(changeEmissions.at(0).at(0).roles.contains(DataTypes::ArtistRole));
        QCOMPARE(changeEmissions.at(0).at(1).track, static_cast<TrackPtr>(track2));
        QVERIFY(changeEmissions.at(0).at(1).roles.contains(DataTypes::DurationRole));
        QVERIFY(changeEmissions.at(0).at(1).roles.contains(DataTypes::StringDurationRole));

        // Empty batch emits nothing
        changeEmissions.clear();
        replacementEmissions.clear();
        notifier.runBatched([] {
            // no-op
        });
        QCOMPARE(changeEmissions.size(), 0);
        QCOMPARE(replacementEmissions.size(), 0);

        // Track outliving a destroyed TrackNotifier mutates safely without crashing
        std::shared_ptr<DatabaseTrack> survivor;
        {
            TrackNotifier ephemeralNotifier;
            survivor = std::make_shared<DatabaseTrack>(3, makeMeta(u"Survivor"_s), &ephemeralNotifier);
        }
        survivor->setMetadata(makeMeta(u"Survivor Edited"_s));
        QCOMPARE(survivor->displayTitle(), u"Survivor Edited"_s);
    }

    void testDatabaseTrack()
    {
        TrackNotifier notifier;
        int changeCount = 0;
        ChangedRoles lastRoles;
        connect(&notifier, &TrackNotifier::tracksChanged, &notifier, [&](const QList<TrackChange> &changes) {
            changeCount += changes.size();
            lastRoles = changes.last().roles;
        });

        DataTypes::TrackDataType meta;
        meta[DataTypes::TitleRole] = u"DB Song"_s;
        meta[DataTypes::ArtistRole] = u"DB Artist"_s;
        meta[DataTypes::AlbumRole] = u"DB Album"_s;
        meta[DataTypes::ResourceRole] = QUrl::fromLocalFile(u"/music/db_song.ogg"_s);

        auto localDbTrack = std::make_shared<DatabaseTrack>(77, meta, &notifier);
        QCOMPARE(localDbTrack->entryType(), ElisaUtils::Track);
        QVERIFY(localDbTrack->isAvailable());
        QVERIFY(!localDbTrack->isLiveStream());
        QVERIFY(localDbTrack->canModifyMetadata());
        QCOMPARE(localDbTrack->displayTitle(), u"DB Song"_s);
        QCOMPARE(localDbTrack->displayUrl(), u"/music/db_song.ogg"_s);
        QCOMPARE(localDbTrack->effectiveAlbumArtist(), u"DB Artist"_s);

        const auto restore = localDbTrack->toRestoreData();
        QCOMPARE(restore.providerRestoreId, u"77"_s);
        QCOMPARE(restore.title, u"DB Song"_s);
        QCOMPARE(restore.entryType, ElisaUtils::Track);
        QCOMPARE(restore.resourceUrl, meta.resourceURI());

        // Invalid boundary durations (<= 1ms or >= 24h) are rejected without emitting changes
        localDbTrack->setRuntimeDuration(0ms);
        localDbTrack->setRuntimeDuration(1ms);
        localDbTrack->setRuntimeDuration(std::chrono::hours{24});
        QCOMPARE(changeCount, 0);
        QVERIFY(!localDbTrack->effectiveDuration().has_value());

        localDbTrack->setRuntimeDuration(210000ms);
        QCOMPARE(changeCount, 1);
        QCOMPARE(localDbTrack->effectiveDuration(), std::optional<std::chrono::milliseconds>{210000ms});
        QCOMPARE(lastRoles.size(), 2);
        QVERIFY(lastRoles.contains(DataTypes::DurationRole));
        QVERIFY(lastRoles.contains(DataTypes::StringDurationRole));

        // Subsequent runtime duration does not overwrite known duration
        localDbTrack->setRuntimeDuration(300000ms);
        QCOMPARE(changeCount, 1);
        QCOMPARE(localDbTrack->effectiveDuration(), std::optional<std::chrono::milliseconds>{210000ms});

        localDbTrack->notifyPlaybackError(Elisa::Error::NoError);
        QVERIFY(localDbTrack->isAvailable());
        QCOMPARE(changeCount, 1);

        localDbTrack->notifyPlaybackError(Elisa::Error::ResourceError);
        QVERIFY(!localDbTrack->isAvailable());
        QVERIFY(!localDbTrack->unavailableReason().isEmpty());
        QCOMPARE(localDbTrack->metadata().title(), u"DB Song"_s);
        QCOMPARE(localDbTrack->metadata().artist(), u"DB Artist"_s);
        QCOMPARE(localDbTrack->metadata().album(), u"DB Album"_s);
        QCOMPARE(changeCount, 2);
        QVERIFY(lastRoles.isEmpty());

        DataTypes::TrackDataType remoteMeta;
        remoteMeta[DataTypes::ResourceRole] = QUrl(u"smb://nas/music/song.ogg"_s);
        auto remoteDbTrack = std::make_shared<DatabaseTrack>(78, remoteMeta, nullptr);
        QVERIFY(!remoteDbTrack->canModifyMetadata());
        QCOMPARE(remoteDbTrack->displayTitle(), u"song.ogg"_s);
    }

    void testFileTrackPlaceholderProtection()
    {
        TrackNotifier notifier;
        const QUrl fileUrl = QUrl::fromLocalFile(u"/music/sample.ogg"_s);

        auto track = std::make_shared<FileTrack>(fileUrl, u"sample.ogg"_s, &notifier);
        QCOMPARE(track->entryType(), ElisaUtils::FileName);
        QVERIFY(track->isAvailable());
        QVERIFY(track->canModifyMetadata());
        QVERIFY(!track->isScanned());
        QCOMPARE(track->displayTitle(), u"sample.ogg"_s);
        QVERIFY(track->toRestoreData().providerRestoreId.isEmpty());

        // Real scanned tag title replaces initial filename placeholder
        DataTypes::TrackDataType scanned;
        scanned[DataTypes::TitleRole] = u"Real Scanned Title"_s;
        scanned[DataTypes::ArtistRole] = u"Real Artist"_s;
        scanned[DataTypes::ResourceRole] = fileUrl;
        track->setMetadata(scanned);
        QVERIFY(track->isScanned());
        QCOMPARE(track->metadata().title(), u"Real Scanned Title"_s);
        QCOMPARE(track->displayTitle(), u"Real Scanned Title"_s);

        // Filename placeholder or empty title never overwrites real scanned tag title
        DataTypes::TrackDataType placeholderOverwrite = scanned;
        placeholderOverwrite[DataTypes::TitleRole] = u"sample.ogg"_s;
        const auto diffFromFilename = track->setMetadata(placeholderOverwrite);
        QVERIFY(!diffFromFilename.contains(DataTypes::TitleRole));
        QCOMPARE(track->metadata().title(), u"Real Scanned Title"_s);

        DataTypes::TrackDataType emptyOverwrite = scanned;
        emptyOverwrite.remove(DataTypes::TitleRole);
        const auto diffFromEmpty = track->setMetadata(emptyOverwrite);
        QVERIFY(!diffFromEmpty.contains(DataTypes::TitleRole));
        QCOMPARE(track->metadata().title(), u"Real Scanned Title"_s);

        // Genuine tag edit still updates title
        DataTypes::TrackDataType editedTag = scanned;
        editedTag[DataTypes::TitleRole] = u"Updated Tag Title"_s;
        const auto diffFromEdit = track->setMetadata(editedTag);
        QVERIFY(diffFromEdit.contains(DataTypes::TitleRole));
        QCOMPARE(track->metadata().title(), u"Updated Tag Title"_s);

        // Caller #EXTINF hint is preserved when scan only produces a filename fallback
        const QUrl ftpUrl(u"ftp://example.com/pub/stream01.ogg"_s);
        auto remoteTrack = std::make_shared<FileTrack>(ftpUrl, u"Playlist Custom Title"_s, nullptr);
        QVERIFY(!remoteTrack->canModifyMetadata());
        DataTypes::TrackDataType ftpScan;
        ftpScan[DataTypes::TitleRole] = u"stream01.ogg"_s;
        ftpScan[DataTypes::ResourceRole] = ftpUrl;
        remoteTrack->setMetadata(ftpScan);
        QCOMPARE(remoteTrack->displayTitle(), u"Playlist Custom Title"_s);
    }

    void testRadioTrackLiveOverlayAndAdoption()
    {
        TrackNotifier notifier;
        QList<ChangedRoles> emittedRoles;
        connect(&notifier, &TrackNotifier::tracksChanged, &notifier, [&](const QList<TrackChange> &changes) {
            for (const auto &c : changes) {
                emittedRoles.append(c.roles);
            }
        });

        DataTypes::TrackDataType stationMeta;
        stationMeta[DataTypes::TitleRole] = u"SomaFM Groove Salad"_s;
        stationMeta[DataTypes::ArtistRole] = u"SomaFM"_s;
        stationMeta[DataTypes::AlbumRole] = u"Radio Stations"_s;
        stationMeta[DataTypes::ResourceRole] = QUrl(u"https://somafm.com:8000"_s);

        auto radio = std::make_shared<RadioTrack>(stationMeta, qulonglong{15}, &notifier);
        QCOMPARE(radio->entryType(), ElisaUtils::Radio);
        QVERIFY(radio->isLiveStream());
        QVERIFY(radio->canModifyMetadata());
        QVERIFY(!radio->effectiveDuration().has_value());
        QVERIFY(!radio->liveStreamMetadata().has_value());

        // setRuntimeDuration is a no-op on live streams
        radio->setRuntimeDuration(120000ms);
        QVERIFY(!radio->effectiveDuration().has_value());
        QVERIFY(emittedRoles.isEmpty());

        // Dragon ICY update with streamTitle only (empty artist preserves station artist)
        radio->setLiveStreamMetadata(u"Tycho - Awake"_s, QString{});
        QCOMPARE(radio->effectiveTitle(), u"Tycho - Awake"_s);
        QCOMPARE(radio->displayTitle(), u"Tycho - Awake"_s);
        QCOMPARE(radio->effectiveArtist(), u"SomaFM"_s);
        QCOMPARE(radio->metadata().title(), u"SomaFM Groove Salad"_s);
        QCOMPARE(emittedRoles.size(), 1);
        QCOMPARE(emittedRoles.at(0).size(), 1);
        QCOMPARE(emittedRoles.at(0).at(0), static_cast<int>(DataTypes::TitleRole));

        // Duplicate ICY update emits nothing
        radio->setLiveStreamMetadata(u"Tycho - Awake"_s, QString{});
        QCOMPARE(emittedRoles.size(), 1);

        // ICY update with both title and artist
        radio->setLiveStreamMetadata(u"Roygbiv"_s, u"Boards of Canada"_s);
        QCOMPARE(radio->effectiveTitle(), u"Roygbiv"_s);
        QCOMPARE(radio->effectiveArtist(), u"Boards of Canada"_s);
        QCOMPARE(emittedRoles.size(), 2);
        QVERIFY(emittedRoles.at(1).contains(DataTypes::TitleRole));
        QVERIFY(emittedRoles.at(1).contains(DataTypes::ArtistRole));

        // Restore serialization ALWAYS writes persistent station name & id, never live overlay
        const auto restore = radio->toRestoreData();
        QCOMPARE(restore.providerRestoreId, u"15"_s);
        QCOMPARE(restore.title, u"SomaFM Groove Salad"_s);
        QCOMPARE(restore.artist, u"SomaFM"_s);
        QCOMPARE(restore.entryType, ElisaUtils::Radio);

        // Clearing live overlay reverts effective title/artist to station metadata
        radio->clearLiveStreamMetadata();
        QVERIFY(!radio->liveStreamMetadata().has_value());
        QCOMPARE(radio->effectiveTitle(), u"SomaFM Groove Salad"_s);
        QCOMPARE(radio->effectiveArtist(), u"SomaFM"_s);
        QCOMPARE(emittedRoles.size(), 3);
        QVERIFY(emittedRoles.at(2).contains(DataTypes::TitleRole));
        QVERIFY(emittedRoles.at(2).contains(DataTypes::ArtistRole));

        // Ad-hoc stream display title fallback and database identity adoption
        auto adhoc = std::make_shared<RadioTrack>(makeMeta({}, QUrl(u"https://example.com:7000"_s)), std::nullopt, nullptr);
        QCOMPARE(adhoc->displayTitle(), u"https://example.com:7000"_s);
        QVERIFY(adhoc->toRestoreData().providerRestoreId.isEmpty());

        auto adhocWithPath = std::make_shared<RadioTrack>(makeMeta({}, QUrl(u"http://stream.example.com/1648_128"_s)), std::nullopt, nullptr);
        QCOMPARE(adhocWithPath->displayTitle(), u"1648_128"_s);

        adhoc->adoptDatabaseIdentity(22, stationMeta);
        QCOMPARE(adhoc->toRestoreData().providerRestoreId, u"22"_s);
        QCOMPARE(adhoc->displayTitle(), u"SomaFM Groove Salad"_s);
    }

    void testUnresolvedTrackBufferedReplay()
    {
        TrackNotifier notifier;
        DataTypes::TrackDataType fallback;
        fallback[DataTypes::TitleRole] = u"Restored Song"_s;
        fallback[DataTypes::ResourceRole] = QUrl::fromLocalFile(u"/music/restored.ogg"_s);

        auto unresolved = std::make_shared<UnresolvedTrack>(fallback, ElisaUtils::Track, u"55"_s, &notifier);
        QVERIFY(!unresolved->isAvailable());
        QCOMPARE(unresolved->entryType(), ElisaUtils::Track);
        QCOMPARE(unresolved->metadata().resourceURI(), fallback.resourceURI());
        QCOMPARE(unresolved->toRestoreData().providerRestoreId, u"55"_s);

        // Invalid 1ms / >=24h durations do not poison the replay buffer
        unresolved->setRuntimeDuration(1ms);
        unresolved->setRuntimeDuration(std::chrono::hours{24});
        QVERIFY(!unresolved->effectiveDuration().has_value());

        unresolved->setRuntimeDuration(175000ms);
        QCOMPARE(unresolved->effectiveDuration(), std::optional<std::chrono::milliseconds>{175000ms});

        auto targetUnknownDur = std::make_shared<DatabaseTrack>(55, makeMeta(u"Restored Song"_s), nullptr);
        unresolved->replayBufferedCalls(*targetUnknownDur);
        QCOMPARE(targetUnknownDur->effectiveDuration(), std::optional<std::chrono::milliseconds>{175000ms});

        auto targetKnownDur = std::make_shared<DatabaseTrack>(55, makeMeta(u"Restored Song"_s, {}, 200000ms), nullptr);
        unresolved->replayBufferedCalls(*targetKnownDur);
        QCOMPARE(targetKnownDur->effectiveDuration(), std::optional<std::chrono::milliseconds>{200000ms});

        auto radioTarget = std::make_shared<RadioTrack>(makeMeta(u"Radio"_s), std::nullopt, nullptr);
        unresolved->replayBufferedCalls(*radioTarget);
        QVERIFY(!radioTarget->effectiveDuration().has_value());
    }

    void testPendingContainerTrackStates()
    {
        TrackNotifier notifier;
        int notifications = 0;
        connect(&notifier, &TrackNotifier::tracksChanged, &notifier, [&](const QList<TrackChange> &changes) {
            notifications += changes.size();
        });

        auto container = std::make_shared<PendingContainerTrack>(ElisaUtils::Album, u"Selected Ambient Works"_s, u"9"_s, QUrl{}, &notifier);
        QCOMPARE(container->entryType(), ElisaUtils::Album);
        QCOMPARE(container->state(), PendingContainerTrack::State::Loading);
        QVERIFY(!container->isAvailable());
        QVERIFY(!container->unavailableReason().isEmpty());
        QCOMPARE(container->displayTitle(), u"Selected Ambient Works"_s);

        const auto restore = container->toRestoreData();
        QCOMPARE(restore.providerRestoreId, u"9"_s);
        QCOMPARE(restore.title, u"Selected Ambient Works"_s);
        QCOMPARE(restore.entryType, ElisaUtils::Album);

        const QString loadingReason = container->unavailableReason();
        container->markEmpty();
        QCOMPARE(container->state(), PendingContainerTrack::State::Empty);
        QVERIFY(!container->isAvailable());
        const QString emptyReason = container->unavailableReason();
        QVERIFY(emptyReason != loadingReason);
        QCOMPARE(notifications, 1);

        // Idempotent repeat
        container->markEmpty();
        QCOMPARE(notifications, 1);

        container->markFailed({});
        QCOMPARE(container->state(), PendingContainerTrack::State::Failed);
        QVERIFY(!container->unavailableReason().isEmpty());
        QVERIFY(container->unavailableReason() != emptyReason);
        QCOMPARE(notifications, 2);

        container->markFailed(u"Read failed"_s);
        QCOMPARE(container->state(), PendingContainerTrack::State::Failed);
        QCOMPARE(container->unavailableReason(), u"Read failed"_s);
        QCOMPARE(notifications, 3);
    }

    void testLookupKeys()
    {
        TrackMatchCriteria emptyCriteria;
        QVERIFY(emptyCriteria.isEmpty());
        emptyCriteria.album = u""_s;
        QVERIFY(emptyCriteria.isEmpty());
        emptyCriteria.title = u"Track 1"_s;
        QVERIFY(!emptyCriteria.isEmpty());
    }

    void testMetadataSchemaValidationAndCapabilities()
    {
        // Local DatabaseTrack
        auto dbTrack = std::make_shared<DatabaseTrack>(42, makeMeta(u"FLAC Song"_s, QUrl::fromLocalFile(u"/music/song.flac"_s)), nullptr);
        QCOMPARE(dbTrack->databaseId(), std::optional<qulonglong>{42});
        QCOMPARE(dbTrack->metadataFields().size(), 19);
        QVERIFY(dbTrack->metadataFields().contains(DataTypes::TitleRole));
        QVERIFY(dbTrack->metadataFields().contains(DataTypes::LyricsRole));
        QVERIFY(!dbTrack->metadataFields().contains(DataTypes::ResourceRole));
        QVERIFY(dbTrack->canModifyMetadata());
        QVERIFY(!dbTrack->canDelete());
        QVERIFY(dbTrack->canAddMoreMetadata());
        QVERIFY(dbTrack->hasLocalFile());
        QVERIFY(!dbTrack->isMetadataFieldReadOnly(DataTypes::TitleRole));
        QVERIFY(!dbTrack->isMetadataFieldReadOnly(DataTypes::ArtistRole));
        QVERIFY(dbTrack->isMetadataFieldReadOnly(DataTypes::ResourceRole));
        QVERIFY(dbTrack->isMetadataFieldReadOnly(DataTypes::DurationRole));
        QVERIFY(dbTrack->isMetadataFieldReadOnly(DataTypes::BitRateRole));
        QVERIFY(dbTrack->isMetadataFieldRemovable(DataTypes::TitleRole));
        QVERIFY(dbTrack->isMetadataFieldRemovable(DataTypes::ArtistRole));
        QVERIFY(!dbTrack->isMetadataFieldRemovable(DataTypes::DurationRole));
        QVERIFY(!dbTrack->isMetadataFieldRemovable(DataTypes::ResourceRole));

        DataTypes::TrackDataType validDraft;
        validDraft[DataTypes::TitleRole] = u"Edited Title"_s;
        QVERIFY(dbTrack->validateMetadata(validDraft).has_value());

        DataTypes::TrackDataType emptyTitleDraft;
        emptyTitleDraft[DataTypes::TitleRole] = QString{};
        const auto emptyTitleRes = dbTrack->validateMetadata(emptyTitleDraft);
        QVERIFY(!emptyTitleRes.has_value());
        QVERIFY(!emptyTitleRes.error().isEmpty());

        // Remote (non-local) DatabaseTrack is read-only
        auto remoteDbTrack = std::make_shared<DatabaseTrack>(43, makeMeta(u"Remote Song"_s, QUrl(u"https://example.com/song.mp3"_s)), nullptr);
        QVERIFY(!remoteDbTrack->canModifyMetadata());
        QVERIFY(!remoteDbTrack->canAddMoreMetadata());
        QVERIFY(!remoteDbTrack->hasLocalFile());
        QVERIFY(remoteDbTrack->isMetadataFieldReadOnly(DataTypes::TitleRole));
        QVERIFY(!remoteDbTrack->isMetadataFieldRemovable(DataTypes::TitleRole));

        // FileTrack
        auto fileTrack = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/tmp/unindexed.ogg"_s), u"Unindexed"_s, nullptr);
        QCOMPARE(fileTrack->metadataFields().size(), 19);
        QVERIFY(fileTrack->canModifyMetadata());
        QVERIFY(!fileTrack->canDelete());
        QVERIFY(fileTrack->canAddMoreMetadata());
        QVERIFY(fileTrack->hasLocalFile());
        QVERIFY(!fileTrack->isMetadataFieldReadOnly(DataTypes::TitleRole));
        QVERIFY(fileTrack->isMetadataFieldRemovable(DataTypes::TitleRole));
        QVERIFY(fileTrack->validateMetadata(validDraft).has_value());

        DataTypes::TrackDataType validUrlDraft = validDraft;
        validUrlDraft[DataTypes::ResourceRole] = QUrl::fromLocalFile(u"/tmp/edited.ogg"_s);
        QVERIFY(fileTrack->validateMetadata(validUrlDraft).has_value());

        DataTypes::TrackDataType badUrlDraft = validDraft;
        badUrlDraft[DataTypes::ResourceRole] = QUrl(u"relative/path.ogg"_s);
        const auto badFileUrl = fileTrack->validateMetadata(badUrlDraft);
        QVERIFY(!badFileUrl.has_value());
        QCOMPARE(badFileUrl.error(), u"Invalid URL."_s);

        // Saved RadioTrack
        auto savedRadio = std::make_shared<RadioTrack>(makeMeta(u"My Radio"_s, QUrl(u"http://radio.example.com/stream"_s)), qulonglong{7}, nullptr);
        QCOMPARE(savedRadio->databaseId(), std::optional<qulonglong>{7});
        const QList<DataTypes::ColumnsRoles> expectedRadioFields = {
            DataTypes::TitleRole,
            DataTypes::ResourceRole,
            DataTypes::CommentRole,
            DataTypes::ImageUrlRole,
        };
        QCOMPARE(savedRadio->metadataFields(), expectedRadioFields);
        QVERIFY(savedRadio->canModifyMetadata());
        QVERIFY(savedRadio->canDelete());
        QVERIFY(!savedRadio->canAddMoreMetadata());
        QVERIFY(!savedRadio->hasLocalFile());
        QVERIFY(!savedRadio->isMetadataFieldReadOnly(DataTypes::TitleRole));
        QVERIFY(!savedRadio->isMetadataFieldReadOnly(DataTypes::ResourceRole));
        QVERIFY(!savedRadio->isMetadataFieldReadOnly(DataTypes::CommentRole));
        QVERIFY(!savedRadio->isMetadataFieldReadOnly(DataTypes::ImageUrlRole));
        QVERIFY(savedRadio->isMetadataFieldReadOnly(DataTypes::ArtistRole));
        QVERIFY(!savedRadio->isMetadataFieldRemovable(DataTypes::TitleRole));
        QVERIFY(!savedRadio->isMetadataFieldRemovable(DataTypes::ResourceRole));

        DataTypes::TrackDataType radioDraft;
        radioDraft[DataTypes::TitleRole] = u"Radio Name"_s;
        radioDraft[DataTypes::ResourceRole] = QUrl(u"not-a-valid-url"_s);
        const auto badRadioUrl = savedRadio->validateMetadata(radioDraft);
        QVERIFY(!badRadioUrl.has_value());
        QVERIFY(!badRadioUrl.error().isEmpty());

        radioDraft[DataTypes::ResourceRole] = QUrl(u"https://stream.example.com/live"_s);
        QVERIFY(savedRadio->validateMetadata(radioDraft).has_value());

        radioDraft[DataTypes::TitleRole] = QString{};
        const auto emptyRadioTitle = savedRadio->validateMetadata(radioDraft);
        QVERIFY(!emptyRadioTitle.has_value());
        QVERIFY(!emptyRadioTitle.error().isEmpty());

        // Unsaved RadioTrack cannot be deleted
        auto unsavedRadio = std::make_shared<RadioTrack>(DataTypes::TrackDataType{}, std::nullopt, nullptr);
        QVERIFY(!unsavedRadio->databaseId().has_value());
        QVERIFY(!unsavedRadio->canDelete());
        QVERIFY(unsavedRadio->canModifyMetadata());
        QCOMPARE(unsavedRadio->metadataFields(), expectedRadioFields);
        QVERIFY(!unsavedRadio->validateMetadata(DataTypes::TrackDataType{}).has_value());

        // RadioTrack with databaseId 0 normalizes to nullopt (matching DatabaseTrack)
        auto zeroIdRadio = std::make_shared<RadioTrack>(makeMeta(u"Zero Radio"_s, QUrl(u"https://radio.example.com/zero"_s)), qulonglong{0}, nullptr);
        QVERIFY(!zeroIdRadio->databaseId().has_value());
        QVERIFY(!zeroIdRadio->canDelete());

        // UnresolvedTrack
        auto unresolved =
            std::make_shared<UnresolvedTrack>(makeMeta(u"Loading"_s, QUrl::fromLocalFile(u"/tmp/loading.ogg"_s)), ElisaUtils::Track, u"1"_s, nullptr);
        QVERIFY(unresolved->metadataFields().isEmpty());
        QVERIFY(!unresolved->canModifyMetadata());
        QVERIFY(!unresolved->canDelete());
        QVERIFY(!unresolved->canAddMoreMetadata());
        QVERIFY(unresolved->isMetadataFieldReadOnly(DataTypes::TitleRole));
        QVERIFY(!unresolved->isMetadataFieldRemovable(DataTypes::TitleRole));
    }
};

QTEST_APPLESS_MAIN(TrackTest)

#include "tracktest.moc"
