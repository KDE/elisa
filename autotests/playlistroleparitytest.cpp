/*
   SPDX-FileCopyrightText: 2026 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "databaseinterface.h"
#include "databasetestdata.h"
#include "mediaplaylist.h"
#include "mediaplaylisttestconfig.h"
#include "trackslistener.h"

#include <QAbstractItemModelTester>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMetaEnum>
#include <QSignalSpy>
#include <QTest>
#include <QTime>
#include <QUrl>

using namespace Qt::Literals::StringLiterals;

class PlayListRoleParityTest : public QObject, public DatabaseTestData
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<QHash<QString, QUrl>>("QHash<QString,QUrl>");
        qRegisterMetaType<QList<qlonglong>>("QList<qlonglong>");
        qRegisterMetaType<QHash<qlonglong, int>>("QHash<qlonglong,int>");
        qRegisterMetaType<ElisaUtils::PlayListEntryType>("PlayListEntryType");
    }

    void init()
    {
        mPlayList = std::make_unique<MediaPlayList>();
        mModelTester = std::make_unique<QAbstractItemModelTester>(mPlayList.get());
        mDatabaseContent = std::make_unique<DatabaseInterface>();
        mListener = std::make_unique<TracksListener>(mDatabaseContent.get());

        mDataChangedSpy = std::make_unique<QSignalSpy>(mPlayList.get(), &MediaPlayList::dataChanged);

        mDatabaseContent->init(u"testDbRoleParity"_s);

        connect(mListener.get(), &TracksListener::trackHasChanged, mPlayList.get(), &MediaPlayList::trackChanged, Qt::QueuedConnection);
        connect(mListener.get(), &TracksListener::tracksListAdded, mPlayList.get(), &MediaPlayList::tracksListAdded, Qt::QueuedConnection);
        connect(mPlayList.get(), &MediaPlayList::newEntryInList, mListener.get(), &TracksListener::newEntryInList, Qt::QueuedConnection);
        connect(mPlayList.get(), &MediaPlayList::newUrlInList, mListener.get(), &TracksListener::newUrlInList, Qt::QueuedConnection);
        connect(mPlayList.get(), &MediaPlayList::newTrackByNameInList, mListener.get(), &TracksListener::trackByNameInList, Qt::QueuedConnection);
        connect(mDatabaseContent.get(), &DatabaseInterface::tracksAdded, mListener.get(), &TracksListener::tracksAdded);
        connect(mDatabaseContent.get(), &DatabaseInterface::trackRemoved, mListener.get(), &TracksListener::trackRemoved);

        mDatabaseContent->insertTracksList(mNewTracks);
    }

    void cleanup()
    {
        mDataChangedSpy.reset();
        mListener.reset();
        mDatabaseContent.reset();
        mModelTester.reset();
        mPlayList.reset();
    }

    void testRoleContract()
    {
        const auto index = [this](int row) {
            return mPlayList->index(row, 0);
        };

        // 0: valid DB track (album1)
        const auto track1Id = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(u"track1"_s, u"artist1"_s, u"album1"_s, 1, 1);
        mPlayList->enqueueOneEntry({{{DataTypes::DatabaseIdRole, track1Id}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}});
        QVERIFY(mDataChangedSpy->wait());

        // 1: second track of the same album
        const auto track3Id = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(u"track3"_s, u"artist3"_s, u"album1"_s, 3, 3);
        mPlayList->enqueueOneEntry({{{DataTypes::DatabaseIdRole, track3Id}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}});
        QVERIFY(mDataChangedSpy->wait());

        // 2: track of another album
        const auto album2TrackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(u"track1"_s, u"artist1"_s, u"album2"_s, 1, 1);
        mPlayList->enqueueOneEntry({{{DataTypes::DatabaseIdRole, album2TrackId}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}});
        QVERIFY(mDataChangedSpy->wait());

        // 3: valid DB radio
        DataTypes::TrackDataType dbRadio;
        dbRadio[DataTypes::CommentRole] = u"Test Comment"_s;
        dbRadio[DataTypes::ResourceRole] = QUrl::fromEncoded("http://ice2.somafm.com/defcon-128-aac");
        dbRadio[DataTypes::TitleRole] = u"Test Radio"_s;
        dbRadio[DataTypes::RatingRole] = 9;
        dbRadio[DataTypes::ImageUrlRole] = QUrl::fromEncoded("https://somafm.com/img3/defcon400.png");
        dbRadio[DataTypes::ElementTypeRole] = ElisaUtils::Radio;
        mDatabaseContent->insertTracksList(DataTypes::ListRadioDataType{dbRadio});

        const auto allRadios = mDatabaseContent->allRadiosData();
        qulonglong radioId = 0;
        for (const auto &r : allRadios) {
            if (r.title() == dbRadio[DataTypes::TitleRole].toString()) {
                radioId = r.databaseId();
                break;
            }
        }
        QVERIFY(radioId != 0);
        mPlayList->enqueueOneEntry({{{DataTypes::DatabaseIdRole, radioId}, {DataTypes::ElementTypeRole, ElisaUtils::Radio}}, {}, {}});
        QVERIFY(mDataChangedSpy->wait());

        // 4: valid ad-hoc radio
        mPlayList->enqueueOneEntry(
            {{{DataTypes::ElementTypeRole, ElisaUtils::Radio}, {DataTypes::ResourceRole, QUrl(u"https://example.com/live.ogg"_s)}}, u"Adhoc Radio"_s, {}});
        QVERIFY(mDataChangedSpy->wait());

        // 5: valid local file
        const auto sampleUrl = QUrl::fromLocalFile(QStringLiteral(MEDIAPLAYLIST_TESTS_SAMPLE_FILES_PATH) + u"/test.ogg"_s);
        mPlayList->enqueueOneEntry({{}, {}, sampleUrl});
        QVERIFY(mDataChangedSpy->wait());

        // 6: invalid (removed) track
        const auto track2Id = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(u"track2"_s, u"artist2"_s, u"album1"_s, 2, 2);
        mPlayList->enqueueOneEntry({{{DataTypes::DatabaseIdRole, track2Id}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}});
        QVERIFY(mDataChangedSpy->wait());
        mPlayList->trackRemoved(track2Id);

        // 7: pending album container
        const auto album1Id = mPlayList->data(index(0), MediaPlayList::FullDataRole).value<DataTypes::TrackDataType>().albumId();
        disconnect(mListener.get(), &TracksListener::tracksListAdded, mPlayList.get(), &MediaPlayList::tracksListAdded);
        mPlayList->enqueueMultipleEntries({{{{DataTypes::DatabaseIdRole, album1Id}, {DataTypes::ElementTypeRole, ElisaUtils::Album}}, u"album1"_s, {}}});

        QCOMPARE(mPlayList->rowCount(), 8);

        QVERIFY(mPlayList->setData(index(0), MediaPlayList::IsPlaying, MediaPlayList::IsPlayingRole));

        const auto metaEnum = QMetaEnum::fromType<MediaPlayList::ColumnsRoles>();
        QVERIFY(metaEnum.isValid());

        const auto roleName = [&](int role) {
            if (role == Qt::DisplayRole) {
                return u"DisplayRole"_s;
            }
            if (const char *key = metaEnum.valueToKey(role)) {
                return QString::fromLatin1(key);
            }
            return QString::number(role);
        };

        const auto valueMatches = [](const QVariant &actual, const QVariant &expected) {
            if (actual == expected) {
                return true;
            }
            const auto isUrlAndString = [](const QVariant &a, const QVariant &b) {
                return a.metaType().id() == QMetaType::QUrl && b.metaType().id() == QMetaType::QString;
            };
            if (isUrlAndString(actual, expected) || isUrlAndString(expected, actual)) {
                return actual.toString() == expected.toString();
            }
            return false;
        };

        auto verifyRow = [&](int row, std::initializer_list<std::pair<int, QVariant>> expectedList, const QString &label) {
            QMap<int, QVariant> expected;
            for (const auto &[role, value] : expectedList) {
                expected.insert(role, value);
            }
            const QModelIndex idx = index(row);
            for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
                const QVariant actual = mPlayList->data(idx, it.key());
                QVERIFY2(valueMatches(actual, it.value()),
                         qPrintable(u"%1 role %2: actual=%3 (%4) expected=%5 (%6)"_s.arg(label,
                                                                                         roleName(it.key()),
                                                                                         actual.toString(),
                                                                                         QString::fromLatin1(actual.typeName()),
                                                                                         it.value().toString(),
                                                                                         QString::fromLatin1(it.value().typeName()))));
            }

            const auto sectionDocument = QJsonDocument::fromJson(mPlayList->data(idx, MediaPlayList::AlbumSectionRole).toByteArray());
            QVERIFY2(sectionDocument.isArray(), qPrintable(label + u" AlbumSectionRole is not a JSON array"_s));
            const auto section = sectionDocument.array();
            QVERIFY2(section.size() >= 3, qPrintable(label + u" AlbumSectionRole has fewer than three elements"_s));
            const auto albumArtist = mPlayList->data(idx, MediaPlayList::AlbumArtistRole).toString();
            const auto effectiveAlbumArtist = albumArtist.isEmpty() ? mPlayList->data(idx, MediaPlayList::ArtistRole).toString() : albumArtist;
            QCOMPARE(section.at(0).toString(), mPlayList->data(idx, MediaPlayList::AlbumRole).toString());
            QCOMPARE(section.at(1).toString(), effectiveAlbumArtist);
            QCOMPARE(section.at(2).toString(), mPlayList->data(idx, MediaPlayList::ImageUrlRole).toString());

            const bool isValid = mPlayList->data(idx, MediaPlayList::IsValidRole).toBool();
            const auto type = mPlayList->data(idx, MediaPlayList::ElementTypeRole).value<ElisaUtils::PlayListEntryType>();
            const QVariant fullData = mPlayList->data(idx, MediaPlayList::FullDataRole);
            if (isValid && type != ElisaUtils::Album) {
                QVERIFY2(!fullData.value<DataTypes::TrackDataType>().isEmpty(), qPrintable(label + u" FullDataRole should be non-empty"_s));
            } else if (!isValid) {
                QVERIFY2(!fullData.isValid(), qPrintable(label + u" invalid row FullDataRole should be invalid"_s));
            }
        };

        const auto expectedDuration0 = QTime::fromMSecsSinceStartOfDay(1);
        const auto expectedStringDuration0 = QLocale().toString(expectedDuration0, u"mm:ss"_s);
        const QUrl expectedCover0(u"image://cover//$1"_s);
        verifyRow(0,
                  {
                      {MediaPlayList::TitleRole, u"track1"_s},
                      {MediaPlayList::ImageUrlRole, expectedCover0},
                      {MediaPlayList::DurationRole, expectedDuration0},
                      {MediaPlayList::StringDurationRole, expectedStringDuration0},
                      {MediaPlayList::ArtistRole, u"artist1"_s},
                      {MediaPlayList::AlbumRole, u"album1"_s},
                      {MediaPlayList::AlbumArtistRole, u"Various Artists"_s},
                      {MediaPlayList::IsValidAlbumArtistRole, true},
                      {MediaPlayList::TrackNumberRole, 1},
                      {MediaPlayList::DiscNumberRole, 1},
                      {MediaPlayList::RatingRole, 1},
                      {MediaPlayList::GenreRole, u"genre1"_s},
                      {MediaPlayList::LyricistRole, u"lyricist1"_s},
                      {MediaPlayList::ComposerRole, u"composer1"_s},
                      {MediaPlayList::ResourceRole, QUrl::fromLocalFile(u"/$1"_s)},
                      {MediaPlayList::DatabaseIdRole, track1Id},
                      {MediaPlayList::IsSingleDiscAlbumRole, false},
                      {MediaPlayList::AlbumIdRole, album1Id},
                      {MediaPlayList::HasEmbeddedCover, true},
                      {MediaPlayList::FileModificationTime, QDateTime::fromMSecsSinceEpoch(1)},
                      {MediaPlayList::PlayCounter, 0},
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Track)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::IsPlaying)},
                      {MediaPlayList::MetadataModifiableRole, true},
                  },
                  u"Row 0 (DB Track)"_s);

        verifyRow(1,
                  {
                      {MediaPlayList::TitleRole, u"track3"_s},
                      {MediaPlayList::ArtistRole, u"artist3"_s},
                      {MediaPlayList::AlbumRole, u"album1"_s},
                      {MediaPlayList::AlbumArtistRole, u"Various Artists"_s},
                      {MediaPlayList::DatabaseIdRole, track3Id},
                      {MediaPlayList::AlbumIdRole, album1Id},
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Track)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                      {MediaPlayList::MetadataModifiableRole, true},
                  },
                  u"Row 1 (DB Track, same album)"_s);

        verifyRow(2,
                  {
                      {MediaPlayList::TitleRole, u"track1"_s},
                      {MediaPlayList::ArtistRole, u"artist1"_s},
                      {MediaPlayList::AlbumRole, u"album2"_s},
                      {MediaPlayList::AlbumArtistRole, u"artist1"_s},
                      {MediaPlayList::DatabaseIdRole, album2TrackId},
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Track)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                      {MediaPlayList::MetadataModifiableRole, true},
                  },
                  u"Row 2 (DB Track, other album)"_s);

        verifyRow(3,
                  {
                      {MediaPlayList::TitleRole, dbRadio[DataTypes::TitleRole]},
                      {MediaPlayList::RatingRole, dbRadio[DataTypes::RatingRole]},
                      {MediaPlayList::CommentRole, dbRadio[DataTypes::CommentRole]},
                      {MediaPlayList::ResourceRole, dbRadio[DataTypes::ResourceRole]},
                      {MediaPlayList::ImageUrlRole, dbRadio[DataTypes::ImageUrlRole]},
                      {MediaPlayList::DatabaseIdRole, radioId},
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Radio)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                      {MediaPlayList::MetadataModifiableRole, true},
                  },
                  u"Row 3 (DB Radio)"_s);

        verifyRow(4,
                  {
                      {MediaPlayList::ResourceRole, QUrl(u"https://example.com/live.ogg"_s)},
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Radio)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                      {MediaPlayList::MetadataModifiableRole, true},
                  },
                  u"Row 4 (Adhoc Radio)"_s);
        QVERIFY2(!mPlayList->data(index(4), MediaPlayList::TitleRole).toString().isEmpty(), "Ad-hoc radio should expose a non-empty display title");

        verifyRow(5,
                  {
                      {MediaPlayList::TitleRole, u"Title"_s},
                      {MediaPlayList::ArtistRole, u"Artist"_s},
                      {MediaPlayList::AlbumRole, u"Test"_s},
                      {MediaPlayList::AlbumArtistRole, u"Album Artist"_s},
                      {MediaPlayList::ResourceRole, sampleUrl},
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Track)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                      {MediaPlayList::MetadataModifiableRole, true},
                  },
                  u"Row 5 (FileName)"_s);

        verifyRow(6,
                  {
                      {Qt::DisplayRole, u"track2"_s},
                      {MediaPlayList::TitleRole, u"track2"_s},
                      {MediaPlayList::ArtistRole, u"artist2"_s},
                      {MediaPlayList::AlbumArtistRole, u"artist2"_s},
                      {MediaPlayList::AlbumRole, u"album1"_s},
                      {MediaPlayList::TrackNumberRole, -1},
                      {MediaPlayList::IsSingleDiscAlbumRole, false},
                      {MediaPlayList::ImageUrlRole, QUrl(u"image://icon/error"_s)},
                      {MediaPlayList::ShadowForImageRole, false},
                      {MediaPlayList::IsValidRole, false},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                  },
                  u"Row 6 (Removed Track)"_s);

        verifyRow(7,
                  {
                      {MediaPlayList::ElementTypeRole, QVariant::fromValue(ElisaUtils::Album)},
                      {MediaPlayList::IsValidRole, true},
                      {MediaPlayList::IsPlayingRole, QVariant::fromValue(MediaPlayList::NotPlaying)},
                      {MediaPlayList::MetadataModifiableRole, false},
                  },
                  u"Row 7 (Pending Album Container)"_s);

        const auto albumGroup = [&](int row) {
            return mPlayList->data(index(row), MediaPlayList::AlbumGroupRole).toString();
        };
        QVERIFY2(!albumGroup(0).isEmpty(), "Rows belonging to an album must have a non-empty album group");
        QCOMPARE(albumGroup(0), albumGroup(1));
        QVERIFY2(albumGroup(0) != albumGroup(2), "Rows belonging to different albums must not share an album group");
        QVERIFY2(!albumGroup(5).isEmpty(), "Non-DB file track with album metadata must have a non-empty album group");
        QVERIFY2(albumGroup(5) != albumGroup(0), "Non-DB file track must not share an album group with a different DB album");
    }

private:
    std::unique_ptr<MediaPlayList> mPlayList;
    std::unique_ptr<QAbstractItemModelTester> mModelTester;
    std::unique_ptr<DatabaseInterface> mDatabaseContent;
    std::unique_ptr<TracksListener> mListener;
    std::unique_ptr<QSignalSpy> mDataChangedSpy;
};

QTEST_GUILESS_MAIN(PlayListRoleParityTest)

#include "playlistroleparitytest.moc"
