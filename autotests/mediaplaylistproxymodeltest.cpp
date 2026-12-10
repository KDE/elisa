/*
   SPDX-FileCopyrightText: 2016 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>
   SPDX-FileCopyrightText: 2020 (c) Alexander Stippich <a.stippich@gmx.net>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "mediaplaylistproxymodeltest.h"
#include "mediaplaylisttestconfig.h"

#include "databaseinterface.h"
#include "datatypes.h"
#include "manageaudioplayer.h"
#include "mediaplaylist.h"
#include "mediaplaylistproxymodel.h"
#include "playlistparser.h"
#include "playlisttrackresolver.h"
#include "track/database/databasetrack.h"
#include "track/database/radiotrack.h"
#include "track/file/filetrack.h"

#include "elisa_settings.h"

#include "config-upnp-qt.h"
#include "kiofusehelper.h"
#include "mockkiofuse.h"

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QUrl>

using namespace Qt::Literals::StringLiterals;

using TestTrackData = QMap<MediaPlayList::ColumnsRoles, QVariant>;
using ListTestTrackData = QList<TestTrackData>;

static void validateTracks(const QAbstractItemModel *const playListModel, const ListTestTrackData &expectedTrackData)
{
    QVERIFY(playListModel);
    QCOMPARE(playListModel->rowCount(), expectedTrackData.size());
    for (auto i = 0; i < expectedTrackData.size(); ++i) {
        const auto index = playListModel->index(i, 0);
        const auto &oneTrack = expectedTrackData.at(i);
        for (const auto &[columnRole, expectedData] : oneTrack.asKeyValueRange()) {
            QCOMPARE(playListModel->data(index, columnRole), expectedData);
        }
    }
};

QList<QString> createdFiles;
static QUrl createTemporaryFile(const QString &fileName, const QString &contents)
{
    QFile file(QDir::tempPath() + QStringLiteral("/") + fileName);
    file.open(QIODeviceBase::WriteOnly | QIODeviceBase::Truncate);
    file.write(contents.toUtf8());
    const auto url = QUrl::fromLocalFile(file.fileName());
    createdFiles.append(url.toLocalFile());
    return url;
}

MediaPlayListProxyModelTest::MediaPlayListProxyModelTest(QObject *parent)
    : QObject(parent)
{
}

void MediaPlayListProxyModelTest::initTestCase()
{
    qRegisterMetaType<QHash<QString, QUrl>>("QHash<QString,QUrl>");
    qRegisterMetaType<QList<qlonglong>>("QList<qlonglong>");
    qRegisterMetaType<QHash<qlonglong, int>>("QHash<qlonglong,int>");
    qRegisterMetaType<ElisaUtils::PlayListEntryType>("PlayListEntryType");
}

void MediaPlayListProxyModelTest::init()
{
    mDatabaseContent = new DatabaseInterface;
    mDatabaseContent->init(QStringLiteral("testDbDirectContent"));
    mTrackResolver = new PlaylistTestTrackResolver(mDatabaseContent);
    mPlayList = new MediaPlayList(*mTrackResolver->resolver());
    mPlayListProxyModel = new MediaPlayListProxyModel;
    mPlayListProxyModel->setPlayListModel(mPlayList);
    mModelTester = new QAbstractItemModelTester(mPlayList);
    mProxyModelTester = new QAbstractItemModelTester(mPlayListProxyModel);

    mRowsAboutToBeMovedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::rowsAboutToBeMoved);
    mRowsAboutToBeRemovedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::rowsAboutToBeRemoved);
    mRowsAboutToBeInsertedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::rowsAboutToBeInserted);
    mRowsMovedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::rowsMoved);
    mRowsRemovedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::rowsRemoved);
    mRowsInsertedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::rowsInserted);
    mDataChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::dataChanged);

    mCurrentTrackChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackChanged);
    mDisplayUndoNotificationSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::displayUndoNotification);
    mNextTrackChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::nextTrackChanged);
    mPersistentStateChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::persistentStateChanged);
    mPlayListFinishedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::playListFinished);
    mPlayListLoadedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::playListLoaded);
    mPlayListLoadFailedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::playListLoadFailed);
    mPreviousTrackChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::previousTrackChanged);
    mRemainingTracksChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::remainingTracksChanged);
    mRepeatModeChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::repeatModeChanged);
    mShuffleModeChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::shuffleModeChanged);
    mTracksCountChangedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::tracksCountChanged);
    mTrackSeekedSpy = new QSignalSpy(mPlayListProxyModel, &MediaPlayListProxyModel::seek);

    mNewTrackByNameInListSpy = new QSignalSpy(mPlayList, &MediaPlayList::newTrackByNameInList);
    mNewEntryInListSpy = new QSignalSpy(mPlayList, &MediaPlayList::newEntryInList);
    mNewUrlInListSpy = new QSignalSpy(mPlayList, &MediaPlayList::newUrlInList);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 0);
    QCOMPARE(mDisplayUndoNotificationSpy->count(), 0);
    QCOMPARE(mNextTrackChangedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListLoadedSpy->count(), 0);
    QCOMPARE(mPlayListLoadFailedSpy->count(), 0);
    QCOMPARE(mPreviousTrackChangedSpy->count(), 0);
    QCOMPARE(mRemainingTracksChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mTracksCountChangedSpy->count(), 0);
    QCOMPARE(mTrackSeekedSpy->count(), 0);

    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 0);

    mDatabaseContent->insertTracksList(mNewTracks);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 0);
    QCOMPARE(mDisplayUndoNotificationSpy->count(), 0);
    QCOMPARE(mNextTrackChangedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListLoadedSpy->count(), 0);
    QCOMPARE(mPlayListLoadFailedSpy->count(), 0);
    QCOMPARE(mPreviousTrackChangedSpy->count(), 0);
    QCOMPARE(mRemainingTracksChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mTracksCountChangedSpy->count(), 0);
    QCOMPARE(mTrackSeekedSpy->count(), 0);

    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
}

void MediaPlayListProxyModelTest::cleanup()
{
    delete mPlayList;
    delete mPlayListProxyModel;
    delete mModelTester;
    delete mProxyModelTester;
    delete mTrackResolver;
    delete mDatabaseContent;

    delete mRowsAboutToBeMovedSpy;
    delete mRowsAboutToBeRemovedSpy;
    delete mRowsAboutToBeInsertedSpy;
    delete mRowsMovedSpy;
    delete mRowsRemovedSpy;
    delete mRowsInsertedSpy;
    delete mDataChangedSpy;

    delete mCurrentTrackChangedSpy;
    delete mDisplayUndoNotificationSpy;
    delete mNextTrackChangedSpy;
    delete mPersistentStateChangedSpy;
    delete mPlayListFinishedSpy;
    delete mPlayListLoadedSpy;
    delete mPlayListLoadFailedSpy;
    delete mPreviousTrackChangedSpy;
    delete mRemainingTracksChangedSpy;
    delete mRepeatModeChangedSpy;
    delete mShuffleModeChangedSpy;
    delete mTracksCountChangedSpy;
    delete mTrackSeekedSpy;

    delete mNewTrackByNameInListSpy;
    delete mNewEntryInListSpy;
    delete mNewUrlInListSpy;

    for (const auto &createdFile : createdFiles) {
        QFile file(createdFile);
        file.remove();
    }
}

void MediaPlayListProxyModelTest::m3uPlaylistParser_SimpleCase()
{
    const auto results = PlaylistParser::load(createTemporaryFile(QStringLiteral("simple.m3u"), QStringLiteral("/home/n/Music/1.mp3\n/home/n/Music/2.mp3\n")));

    QCOMPARE(results.value().tracks.count(), 2);
}

void MediaPlayListProxyModelTest::m3uPlaylistParser_CommentCase()
{
    const auto contents = QStringLiteral(R"--(#EXTM3U
#EXTINF:-1 tvg-id="ArianaAfghanistanInternationalTV.us" status="online",Ariana Afghanistan International TV (720p) [Not 24/7]
http://iptv.arianaafgtv.com/ariana/playlist.m3u8
#EXTINF:-1 tvg-id="ArianaTVNational.af" status="online",Ariana TV National (720p) [Not 24/7]
https://d10rltuy0iweup.cloudfront.net/ATNNAT/myStream/playlist.m3u8
)--");

    const auto results = PlaylistParser::load(createTemporaryFile(QStringLiteral("comment.m3u"), contents));

    QCOMPARE(results.value().tracks.count(), 2);
}

void MediaPlayListProxyModelTest::m3uPlaylistParser_WindowsLineTerminator()
{
    const auto contents = QStringLiteral(R"--(#EXTM3U\r
#EXTINF:-1 tvg-id="ArianaAfghanistanInternationalTV.us" status="online",Ariana Afghanistan International TV (720p) [Not 24/7]\r
http://iptv.arianaafgtv.com/ariana/playlist.m3u8\r
#EXTINF:-1 tvg-id="ArianaTVNational.af" status="online",Ariana TV National (720p) [Not 24/7]\r
https://d10rltuy0iweup.cloudfront.net/ATNNAT/myStream/playlist.m3u8\r
)--");

    const auto results = PlaylistParser::load(createTemporaryFile(QStringLiteral("windowslineterminator.m3u"), contents));

    QCOMPARE(results.value().tracks.count(), 2);
}

void MediaPlayListProxyModelTest::plsPlaylistParserCase()
{
    const auto contents = QStringLiteral(R"--([playlist]

File1=https://test.test-dom:8068
Length1=-1

File2=example2.mp3
Title2=Relative path
Length2=120

File3=/home/n/Music/1.mp3
Title3=Absolute path

NumberOfEntries=3
Version=2
)--");

    const auto results = PlaylistParser::load(createTemporaryFile(QStringLiteral("playlistparser.pls"), contents));

    QCOMPARE(results.value().tracks.count(), 3);
}

void MediaPlayListProxyModelTest::plsPlaylistParser_WindowsLineTerminator()
{
    const auto contents = QStringLiteral(R"--([playlist]\r
\r
File1=https://test.test-dom:8068\r
Length1=-1\r

File2=example2.mp3\r
Title2=Relative path\r
Length2=120\r
\r
File3=/home/n/Music/1.mp3\r
Title3=Absolute path\r
\r
NumberOfEntries=3\r
Version=2\r
)--");

    const auto results = PlaylistParser::load(createTemporaryFile(QStringLiteral("windowslineterminator.pls"), contents));

    QCOMPARE(results.value().tracks.count(), 3);
}

void MediaPlayListProxyModelTest::playlistParser_UnsupportedMimeTypeCase()
{
    // just exercising some odd code paths that used to crash
    const auto txtFile = createTemporaryFile(QStringLiteral("unsupported.txt"), QStringLiteral("not a playlist\n"));
    QVERIFY(!PlaylistParser::load(txtFile).has_value());

    const auto waxFile = createTemporaryFile(QStringLiteral("unsupported.wax"), QStringLiteral("/home/n/Music/1.mp3\n"));
    QVERIFY(!PlaylistParser::load(waxFile).has_value());
}

void MediaPlayListProxyModelTest::playlistParser_SaveUnsupportedMimeTypeCase()
{
    const auto playlist = PlaylistModel({QUrl::fromLocalFile(QStringLiteral("/home/n/Music/1.mp3"))});

    const auto txtUrl = createTemporaryFile(QStringLiteral("unsupported.txt"), QStringLiteral("not a playlist\n"));
    QVERIFY(!PlaylistParser::save(txtUrl, playlist));

    // a failed Save must not clobber an existing file
    QFile txtFile(txtUrl.toLocalFile());
    QVERIFY(txtFile.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(txtFile.readAll()), QStringLiteral("not a playlist\n"));
}

void MediaPlayListProxyModelTest::playlistParser_SupportedMimeTypeDetection()
{
    const QMimeDatabase mimeDb;

    QCOMPARE(PlaylistParser::formatForType(mimeDb.mimeTypeForFile(QStringLiteral("foo.m3u"))), PlaylistParser::Format::M3u);
    QCOMPARE(PlaylistParser::formatForType(mimeDb.mimeTypeForFile(QStringLiteral("foo.m3u8"))), PlaylistParser::Format::M3u);
    QCOMPARE(PlaylistParser::formatForType(mimeDb.mimeTypeForFile(QStringLiteral("foo.pls"))), PlaylistParser::Format::Pls);

    QVERIFY(!PlaylistParser::formatForType(mimeDb.mimeTypeForFile(QStringLiteral("foo.txt"))));
    QVERIFY(!PlaylistParser::formatForType(mimeDb.mimeTypeForFile(QStringLiteral("foo.wax"))));
    QVERIFY(!PlaylistParser::formatForType(mimeDb.mimeTypeForFile(QStringLiteral("foo.xml"))));

    QCOMPARE(ElisaUtils::isPlayList(mimeDb.mimeTypeForFile(QStringLiteral("foo.m3u"))), true);
    QCOMPARE(ElisaUtils::isPlayList(mimeDb.mimeTypeForFile(QStringLiteral("foo.wax"))), false);
}

void MediaPlayListProxyModelTest::m3uPlaylistParser_ToPlaylist()
{
    const QList entries{QUrl(QStringLiteral("/home/n/Music/1.mp3")), QUrl(QStringLiteral("/home/n/Music/2.mp3"))};

    const auto playlist = PlaylistModel(entries);

    const auto path = QUrl(QStringLiteral("toplaylist.m3u"));

    if (!PlaylistParser::save(path, playlist)) {
        QTEST_FAIL_ACTION;
    }

    QFile file(path.toLocalFile());
    file.open(QIODeviceBase::ReadOnly | QIODeviceBase::Text);
    createdFiles.append(path.toLocalFile());

    QCOMPARE(QString::fromUtf8(file.readAll()).count(QLatin1Char('\n')), 2);
}

void MediaPlayListProxyModelTest::plsPlaylistParser_ToPlaylist()
{
    const QList entries{QUrl(QStringLiteral("/home/n/Music/1.mp3")), QUrl(QStringLiteral("/home/n/Music/2.mp3"))};

    const auto playlist = PlaylistModel(entries);

    const auto path = QUrl(QStringLiteral("toplaylist.pls"));

    if (!PlaylistParser::save(path, playlist)) {
        QTEST_FAIL_ACTION;
    }

    QFile file(path.toLocalFile());
    file.open(QIODeviceBase::ReadOnly | QIODeviceBase::Text);
    createdFiles.append(path.toLocalFile());

    QCOMPARE(QString::fromUtf8(file.readAll()).count(QStringLiteral("\nFile")), 2);
}

void MediaPlayListProxyModelTest::playlistParser_KioFuseUrlCase()
{
#if QtDBus_FOUND
    ScopedMockKioFuse scopedKioFuse;
    if (!scopedKioFuse.isRegistered) {
        QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
    }

    const auto localUrl = createTemporaryFile(QStringLiteral("kio_load.m3u"), QStringLiteral("http://example.com/stream1\nhttp://example.com/stream2\n"));
    const QUrl remoteKioUrl(QStringLiteral("smb://nas/music/kio_load.m3u"));
    scopedKioFuse.setMountMapping(remoteKioUrl.toString(), localUrl.toLocalFile());

    const auto results = PlaylistParser::load(remoteKioUrl);
    QVERIFY(results.has_value());
    QCOMPARE(results.value().tracks.count(), 2);
    QCOMPARE(results.value().tracks.at(0), QUrl(QStringLiteral("http://example.com/stream1")));
    QCOMPARE(results.value().tracks.at(1), QUrl(QStringLiteral("http://example.com/stream2")));

    // When URL cannot be mounted locally, returns nullopt gracefully
    const QUrl unmountedUrl(QStringLiteral("sftp://unreachable/stream.m3u"));
    QVERIFY(!PlaylistParser::load(unmountedUrl).has_value());
#endif
}

void MediaPlayListProxyModelTest::playlistParser_SaveKioFuseUrlCase()
{
#if QtDBus_FOUND
    ScopedMockKioFuse scopedKioFuse;
    if (!scopedKioFuse.isRegistered) {
        QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
    }

    const auto localUrl = createTemporaryFile(QStringLiteral("kio_save.m3u"), QString{});
    const QUrl remoteKioUrl(QStringLiteral("smb://nas/music/kio_save.m3u"));
    scopedKioFuse.setMountMapping(QStringLiteral("smb://nas/music"), QFileInfo(localUrl.toLocalFile()).absolutePath());

    const QList entries{QUrl(QStringLiteral("http://example.com/1")), QUrl(QStringLiteral("http://example.com/2"))};
    const auto playlist = PlaylistModel(entries);

    QVERIFY(PlaylistParser::save(remoteKioUrl, playlist));

    QFile file(localUrl.toLocalFile());
    QVERIFY(file.open(QIODeviceBase::ReadOnly | QIODeviceBase::Text));
    QCOMPARE(QString::fromUtf8(file.readAll()).count(QLatin1Char('\n')), 2);

    // When saving a new remote file that does not exist yet, only the parent
    // directory needs to be mounted
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QUrl remoteParentUrl(QStringLiteral("sftp://dev/home/ian"));
    const QUrl newRemoteFileUrl(QStringLiteral("sftp://dev/home/ian/boom.m3u8"));
    scopedKioFuse.setMountMapping(remoteParentUrl.toString(), tempDir.path());

    QVERIFY(PlaylistParser::save(newRemoteFileUrl, playlist));

    QFile newFile(QDir(tempDir.path()).filePath(QStringLiteral("boom.m3u8")));
    QVERIFY(newFile.open(QIODeviceBase::ReadOnly | QIODeviceBase::Text));
    QCOMPARE(QString::fromUtf8(newFile.readAll()).count(QLatin1Char('\n')), 2);

    // When URL cannot be mounted locally, save fails gracefully
    const QUrl unmountedUrl(QStringLiteral("sftp://unreachable/stream.m3u"));
    QVERIFY(!PlaylistParser::save(unmountedUrl, playlist));
#endif
}

void MediaPlayListProxyModelTest::simpleInitialCase()
{
    auto newTrackID =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track6"), QStringLiteral("artist1 and artist2"), QStringLiteral("album2"), 6, 1);
    auto newTrackData = mDatabaseContent->trackDataFromDatabaseId(newTrackID);
    mPlayListProxyModel->enqueue({{{{DataTypes::DatabaseIdRole, newTrackID}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
}

void MediaPlayListProxyModelTest::enqueueAlbumCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album2"), QStringLiteral("artist1"), QStringLiteral("/"))}},
          QStringLiteral("album2"),
          {}}},
        {},
        {});

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 6);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
}

void MediaPlayListProxyModelTest::enqueueArtistCase()
{
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, QStringLiteral("artist1"), {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 1);

    QCOMPARE(mRowsAboutToBeInsertedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 7);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime(), QTime());
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumIdRole).toULongLong(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
}

void MediaPlayListProxyModelTest::enqueueMultipleAlbumsCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album2"), QStringLiteral("artist1"), QStringLiteral("/"))}},
          QStringLiteral("album2"),
          {}},
         {{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album3"), QStringLiteral("artist2"), QStringLiteral("/"))}},
          QStringLiteral("album3"),
          {}}},
        {},
        {});

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 9);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumIdRole).toULongLong(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 11);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::AlbumIdRole).toULongLong(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 12);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(7, 0), MediaPlayList::AlbumIdRole).toULongLong(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 13);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(8, 0), MediaPlayList::AlbumIdRole).toULongLong(), 3);
}

void MediaPlayListProxyModelTest::enqueueTrackByUrl()
{
    auto newTrackID =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track6"), QStringLiteral("artist1 and artist2"), QStringLiteral("album2"), 6, 1);
    auto trackData = mDatabaseContent->trackDataFromDatabaseId(newTrackID);
    mPlayListProxyModel->enqueue({{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, trackData.resourceURI()}}, {}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 1);

    QCOMPARE(mNewUrlInListSpy->at(0).at(0).toUrl(), trackData.resourceURI());
    QCOMPARE(mNewUrlInListSpy->at(0).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Track);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 1);
}

void MediaPlayListProxyModelTest::enqueueTracksByUrl()
{
    auto firstNewTrackID =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track6"), QStringLiteral("artist1 and artist2"), QStringLiteral("album2"), 6, 1);
    auto firstTrackData = mDatabaseContent->trackDataFromDatabaseId(firstNewTrackID);
    auto secondNewTrackID =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    auto secondTrackData = mDatabaseContent->trackDataFromDatabaseId(secondNewTrackID);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, firstTrackData.resourceURI()}}, {}, {}},
                                  {{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, secondTrackData.resourceURI()}}, {}, {}}},
                                 {},
                                 {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 2);

    QCOMPARE(mNewUrlInListSpy->at(0).at(0).toUrl(), firstTrackData.resourceURI());
    QCOMPARE(mNewUrlInListSpy->at(0).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Track);
    QCOMPARE(mNewUrlInListSpy->at(1).at(0).toUrl(), secondTrackData.resourceURI());
    QCOMPARE(mNewUrlInListSpy->at(1).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Track);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 2);
}

void MediaPlayListProxyModelTest::enqueueRadioStreamsFromM3uFile()
{
    const auto firstStreamUrl = QUrl(QStringLiteral("http://airspectrum.example.com:8114/1648_128"));
    const auto secondStreamUrl = QUrl(QStringLiteral("https://example.com:7000"));

    const auto m3uUrl =
        createTemporaryFile(QStringLiteral("radioStreams.m3u"), firstStreamUrl.toString() + QLatin1Char('\n') + secondStreamUrl.toString() + QLatin1Char('\n'));

    mPlayListProxyModel->loadPlayList(m3uUrl);

    QCOMPARE(mPlayListProxyModel->rowCount(), 2);
    QCOMPARE(mNewUrlInListSpy->count(), 2);
    QCOMPARE(mNewUrlInListSpy->at(0).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Radio);
    QCOMPARE(mNewUrlInListSpy->at(1).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Radio);

    const auto firstIndex = mPlayListProxyModel->index(0, 0);
    const auto secondIndex = mPlayListProxyModel->index(1, 0);

    QCOMPARE(mPlayListProxyModel->data(firstIndex, MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(secondIndex, MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);

    QCOMPARE(mPlayListProxyModel->data(firstIndex, MediaPlayList::ColumnsRoles::ElementTypeRole).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Radio);
    QCOMPARE(mPlayListProxyModel->data(firstIndex, MediaPlayList::ColumnsRoles::ResourceRole).toUrl(), firstStreamUrl);
    QCOMPARE(mPlayListProxyModel->data(firstIndex, MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("1648_128"));

    QCOMPARE(mPlayListProxyModel->data(secondIndex, MediaPlayList::ColumnsRoles::ElementTypeRole).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Radio);
    QCOMPARE(mPlayListProxyModel->data(secondIndex, MediaPlayList::ColumnsRoles::ResourceRole).toUrl(), secondStreamUrl);
    QCOMPARE(mPlayListProxyModel->data(secondIndex, MediaPlayList::ColumnsRoles::TitleRole).toString(), secondStreamUrl.toString());

    QCOMPARE(mDataChangedSpy->count(), 0);
}

void MediaPlayListProxyModelTest::enqueueRadioStreamFromPlsFile()
{
    const auto streamUrl = QUrl(QStringLiteral("http://192.0.2.1:8117/stream"));

    const auto plsUrl = createTemporaryFile(QStringLiteral("radioStream.pls"),
                                            QStringLiteral("[playlist]\nNumberOfEntries=1\nFile1=") + streamUrl.toString()
                                                + QStringLiteral("\nTitle1=Extreme Deep House Radio\nLength1=-1\nVersion=2\n"));

    mPlayListProxyModel->loadPlayList(plsUrl);

    QCOMPARE(mPlayListProxyModel->rowCount(), 1);
    QCOMPARE(mNewUrlInListSpy->count(), 1);
    QCOMPARE(mNewUrlInListSpy->at(0).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Radio);

    const auto index = mPlayListProxyModel->index(0, 0);

    QCOMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mDataChangedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::ElementTypeRole).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::Radio);
    QCOMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::ResourceRole).toUrl(), streamUrl);
}

void MediaPlayListProxyModelTest::enqueueRemoteFileUrlFromM3uFile()
{
    const auto remoteFileUrl = QUrl(QStringLiteral("ftp://files.example.com:21/stream.mp3"));

    const auto m3uUrl = createTemporaryFile(QStringLiteral("remoteFile.m3u"), remoteFileUrl.toString() + QLatin1Char('\n'));

    mPlayListProxyModel->loadPlayList(m3uUrl);

    QCOMPARE(mPlayListProxyModel->rowCount(), 1);
    QCOMPARE(mNewUrlInListSpy->count(), 1);
    QCOMPARE(mNewUrlInListSpy->at(0).at(0).toUrl(), remoteFileUrl);
    QCOMPARE(mNewUrlInListSpy->at(0).at(1).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::FileName);

    const auto index = mPlayListProxyModel->index(0, 0);

    QTRY_COMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QTRY_COMPARE(mDataChangedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::ElementTypeRole).value<ElisaUtils::PlayListEntryType>(), ElisaUtils::FileName);
    QCOMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::ResourceRole).toUrl(), remoteFileUrl);
    QCOMPARE(mPlayListProxyModel->data(index, MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("stream.mp3"));
}

void MediaPlayListProxyModelTest::testCanOpenLoadedPlaylist()
{
    MediaPlayList playList(*mTrackResolver->resolver());
    MediaPlayListProxyModel model;
    model.setPlayListModel(&playList);

    // Initially false when no playlist is loaded
    QCOMPARE(model.canOpenLoadedPlaylist(), false);

    // Remote unmounted URL that is not local
    const QUrl remoteHttp(QStringLiteral("http://example.com/remote.m3u"));
    model.loadPlayList(remoteHttp);
    QCOMPARE(model.canOpenLoadedPlaylist(), false);

    // Local playlist file
    const auto localM3uUrl = createTemporaryFile(QStringLiteral("local_can_open.m3u"), QStringLiteral("http://stream.example.com:8000/1\n"));
    model.loadPlayList(localM3uUrl);
#if KFKIO_FOUND
    QCOMPARE(model.canOpenLoadedPlaylist(), true);
#else
    QCOMPARE(model.canOpenLoadedPlaylist(), false);
#endif

#if QtDBus_FOUND
    ScopedMockKioFuse scopedKioFuse;
    if (!scopedKioFuse.isRegistered) {
        QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
    }

    const auto kioMountedFile = createTemporaryFile(QStringLiteral("kio_can_open.m3u"), QStringLiteral("http://stream.example.com:8000/2\n"));
    const QUrl remoteKioUrl(QStringLiteral("smb://nas/music/kio_can_open.m3u"));
    scopedKioFuse.setMountMapping(remoteKioUrl.toString(), kioMountedFile.toLocalFile());

    MediaPlayList kioPlayList(*mTrackResolver->resolver());
    MediaPlayListProxyModel kioModel;
    kioModel.setPlayListModel(&kioPlayList);

    kioModel.loadPlayList(remoteKioUrl);
    // KioFuseHelper::mostLocalUrl resolves remoteKioUrl to local file, so
    // canOpenLoadedPlaylist is true when KIO is enabled
#if KFKIO_FOUND
    QCOMPARE(kioModel.canOpenLoadedPlaylist(), true);
#else
    QCOMPARE(kioModel.canOpenLoadedPlaylist(), false);
#endif
#endif
}

void MediaPlayListProxyModelTest::loadPlayList_KioFuseUrl()
{
#if QtDBus_FOUND
    ScopedMockKioFuse scopedKioFuse;
    if (!scopedKioFuse.isRegistered) {
        QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
    }

    const auto streamUrl1 = QUrl(QStringLiteral("http://airspectrum.cdnstream1.com:8114/1648_128"));
    const auto streamUrl2 = QUrl(QStringLiteral("https://radiointernet.co:7000"));

    const auto localM3u =
        createTemporaryFile(QStringLiteral("kioRadioStreams.m3u"), streamUrl1.toString() + QLatin1Char('\n') + streamUrl2.toString() + QLatin1Char('\n'));

    const QUrl remoteKioUrl(QStringLiteral("smb://nas/music/kioRadioStreams.m3u"));
    scopedKioFuse.setMountMapping(remoteKioUrl.toString(), localM3u.toLocalFile());

    mPlayListProxyModel->loadPlayList(remoteKioUrl);

    QCOMPARE(mPlayListProxyModel->rowCount(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(), streamUrl1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(), streamUrl2);
#if KFKIO_FOUND
    QCOMPARE(mPlayListProxyModel->canOpenLoadedPlaylist(), true);
#else
    QCOMPARE(mPlayListProxyModel->canOpenLoadedPlaylist(), false);
#endif
#endif
}

void MediaPlayListProxyModelTest::loadPlayList_CircularProtectionWithKioUrl()
{
#if QtDBus_FOUND
    ScopedMockKioFuse scopedKioFuse;
    if (!scopedKioFuse.isRegistered) {
        QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
    }

    QTemporaryFile selfRefFile(QDir::tempPath() + QStringLiteral("/circular_XXXXXX.m3u"));
    QVERIFY(selfRefFile.open());
    const QString selfRefPath = selfRefFile.fileName();
    createdFiles.append(selfRefPath);

    selfRefFile.write((selfRefPath + QStringLiteral("\nhttp://stream.example.com/song\n")).toUtf8());
    selfRefFile.close();

    const QUrl remoteKioUrl(QStringLiteral("smb://nas/music/circular.m3u"));
    scopedKioFuse.setMountMapping(remoteKioUrl.toString(), selfRefPath);

    // In HEAD, processedFiles is initialized with localUrl.toLocalFile(),
    // preventing infinite recursion
    mPlayListProxyModel->loadPlayList(remoteKioUrl);

    // Only the stream entry should be loaded, self-reference ignored
    QCOMPARE(mPlayListProxyModel->rowCount(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(),
             QUrl(QStringLiteral("http://stream.example.com/song")));
#endif
}

void MediaPlayListProxyModelTest::loadPlayList_RelativeTracksWithKioUrl()
{
#if QtDBus_FOUND
    ScopedMockKioFuse scopedKioFuse;
    if (!scopedKioFuse.isRegistered) {
        QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
    }

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    // Create a dummy track file in the temporary directory
    const QString trackFileName = QStringLiteral("track.ogg");
    QFile trackFile(tempDir.filePath(trackFileName));
    QVERIFY(trackFile.open(QIODeviceBase::WriteOnly));
    trackFile.write("dummy audio content\n");
    trackFile.close();

    // Create a PLS playlist file with relative track path in the same directory
    const QString plsFileName = QStringLiteral("relative.pls");
    QFile plsFile(tempDir.filePath(plsFileName));
    QVERIFY(plsFile.open(QIODeviceBase::WriteOnly));
    plsFile.write(QStringLiteral("[playlist]\nNumberOfEntries=1\nFile1=track.ogg\nTitle1="
                                 "Test Relative\nLength1=-1\nVersion=2\n")
                      .toUtf8());
    plsFile.close();

    const QUrl remoteKioUrl(QStringLiteral("smb://nas/music/relative.pls"));
    scopedKioFuse.setMountMapping(remoteKioUrl.toString(), plsFile.fileName());

    mPlayListProxyModel->loadPlayList(remoteKioUrl);

    QCOMPARE(mPlayListProxyModel->rowCount(), 1);
    const QUrl resolvedTrackUrl = mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl();
    QCOMPARE(resolvedTrackUrl, QUrl::fromLocalFile(tempDir.filePath(trackFileName)));
#endif
}

void MediaPlayListProxyModelTest::enqueueReplaceAndPlay()
{
    auto firstTrackID =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track6"), QStringLiteral("artist1 and artist2"), QStringLiteral("album2"), 6, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::DatabaseIdRole, firstTrackID}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::DatabaseIdRole, secondTrackId}, {DataTypes::ElementTypeRole, ElisaUtils::Track}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album1"), QStringLiteral("Various Artists"), QStringLiteral("/"))}},
          QStringLiteral("album1"),
          {}}},
        ElisaUtils::ReplacePlayList,
        ElisaUtils::TriggerPlay);

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime(), QTime());
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 4);
}

void MediaPlayListProxyModelTest::removeFirstTrackOfAlbum()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album2"), QStringLiteral("artist1"), QStringLiteral("/"))}},
          QStringLiteral("album2"),
          {}}},
        {},
        {});

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
}

void MediaPlayListProxyModelTest::testSaveLoadPlayList()
{
    MediaPlayList myPlayListRestore(*mTrackResolver->resolver());
    MediaPlayListProxyModel myPlayListProxyModelRestore;
    myPlayListProxyModelRestore.setPlayListModel(&myPlayListRestore);
    QAbstractItemModelTester testModelRestore(&myPlayListProxyModelRestore);

    QSignalSpy currentTrackChangedRestoreSpy(&myPlayListProxyModelRestore, &MediaPlayListProxyModel::currentTrackChanged);
    QSignalSpy shuffleModeChangedRestoreSpy(&myPlayListProxyModelRestore, &MediaPlayListProxyModel::shuffleModeChanged);
    QSignalSpy repeatModeChangedRestoreSpy(&myPlayListProxyModelRestore, &MediaPlayListProxyModel::repeatModeChanged);
    QSignalSpy playListFinishedRestoreSpy(&myPlayListProxyModelRestore, &MediaPlayListProxyModel::playListFinished);
    QSignalSpy playListLoadedRestoreSpy(&myPlayListProxyModelRestore, &MediaPlayListProxyModel::playListLoaded);
    QSignalSpy playListLoadFailedRestoreSpy(&myPlayListProxyModelRestore, &MediaPlayListProxyModel::playListLoadFailed);

    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadFailedRestoreSpy.count(), 0);

    const auto firstUrl = QUrl::fromLocalFile(QStringLiteral(MEDIAPLAYLIST_TESTS_SAMPLE_FILES_PATH) + QStringLiteral("/test.ogg"));
    const auto secondUrl = QUrl::fromLocalFile(QStringLiteral(MEDIAPLAYLIST_TESTS_SAMPLE_FILES_PATH) + QStringLiteral("/test2.ogg"));
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, firstUrl}}, {}, {}}}, {}, {});
    QTRY_VERIFY(mPlayListProxyModel->index(0, 0).data(MediaPlayList::IsValidRole).toBool());
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, secondUrl}}, {}, {}}}, {}, {});
    QTRY_VERIFY(mPlayListProxyModel->index(1, 0).data(MediaPlayList::IsValidRole).toBool());

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListLoadedSpy->count(), 0);
    QCOMPARE(mPlayListLoadFailedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadFailedRestoreSpy.count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    QTemporaryFile playlistFile(QStringLiteral("./myPlaylistXXXXXX.m3u8"));
    playlistFile.open();

    QCOMPARE(mPlayListProxyModel->savePlayList(QUrl::fromLocalFile(playlistFile.fileName())), true);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListLoadedSpy->count(), 0);
    QCOMPARE(mPlayListLoadFailedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadFailedRestoreSpy.count(), 0);

    myPlayListProxyModelRestore.loadPlayList(QUrl::fromLocalFile(playlistFile.fileName()));

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListLoadedSpy->count(), 0);
    QCOMPARE(mPlayListLoadFailedSpy->count(), 0);
    QTRY_COMPARE(currentTrackChangedRestoreSpy.count(), 1);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadedRestoreSpy.count(), 1);
    QCOMPARE(playListLoadFailedRestoreSpy.count(), 0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListLoadedSpy->count(), 0);
    QCOMPARE(mPlayListLoadFailedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 1);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);
    QCOMPARE(playListLoadedRestoreSpy.count(), 1);
    QCOMPARE(playListLoadFailedRestoreSpy.count(), 0);

    QCOMPARE(myPlayListProxyModelRestore.currentTrack(), QPersistentModelIndex(myPlayListProxyModelRestore.index(0, 0)));
    QCOMPARE(myPlayListProxyModelRestore.rowCount(), 2);
    QCOMPARE(myPlayListProxyModelRestore.index(0, 0).data(MediaPlayList::ResourceRole).toUrl(), firstUrl);
    QCOMPARE(myPlayListProxyModelRestore.index(1, 0).data(MediaPlayList::ResourceRole).toUrl(), secondUrl);
}

void MediaPlayListProxyModelTest::testSavePersistentState()
{
    MediaPlayList myPlayListRead(*mTrackResolver->resolver());
    QAbstractItemModelTester testModelRead(&myPlayListRead);
    MediaPlayListProxyModel myPlayListReadProxyModel;
    myPlayListReadProxyModel.setPlayListModel(&myPlayListRead);
    QAbstractItemModelTester testProxyModelRead(&myPlayListReadProxyModel);

    QSignalSpy rowsAboutToBeMovedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::rowsAboutToBeMoved);
    QSignalSpy rowsAboutToBeRemovedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::rowsAboutToBeRemoved);
    QSignalSpy rowsAboutToBeInsertedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::rowsAboutToBeInserted);
    QSignalSpy rowsMovedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::rowsMoved);
    QSignalSpy rowsRemovedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::rowsRemoved);
    QSignalSpy rowsInsertedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::rowsInserted);
    QSignalSpy persistentStateChangedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::persistentStateChanged);
    QSignalSpy mDataChangedSpyRead(&myPlayListReadProxyModel, &MediaPlayListProxyModel::dataChanged);

    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);

    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);

    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QVERIFY(!mPlayListProxyModel->currentTrack().isValid());
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album3"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 0);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    mPlayListProxyModel->switchTo(1);

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(1, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 0);
    QCOMPARE(persistentStateChangedSpyRead.count(), 0);
    QCOMPARE(mDataChangedSpyRead.count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QVERIFY(!myPlayListReadProxyModel.currentTrack().isValid());

    validateTracks(mPlayListProxyModel,
                   {
                       {
                           {MediaPlayList::ColumnsRoles::IsValidRole, true},
                           {MediaPlayList::ColumnsRoles::TitleRole, u"track1"_s},
                           {MediaPlayList::ColumnsRoles::DurationRole, QTime()},
                           {MediaPlayList::ColumnsRoles::ArtistRole, u"artist1"_s},
                           {MediaPlayList::ColumnsRoles::AlbumArtistRole, u"Various Artists"_s},
                           {MediaPlayList::ColumnsRoles::AlbumRole, u"album1"_s},
                           {MediaPlayList::ColumnsRoles::TrackNumberRole, 1},
                           {MediaPlayList::ColumnsRoles::DiscNumberRole, 1},
                           {MediaPlayList::ColumnsRoles::ImageUrlRole, QUrl(u"image://cover//$1"_s)},
                           {MediaPlayList::ColumnsRoles::ResourceRole, QUrl::fromUserInput(u"/$1"_s)},
                           {MediaPlayList::ColumnsRoles::IsPlayingRole, false},
                           {MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole, false},
                       },
                       {
                           {MediaPlayList::ColumnsRoles::IsValidRole, true},
                           {MediaPlayList::ColumnsRoles::TitleRole, u"track2"_s},
                           {MediaPlayList::ColumnsRoles::DurationRole, QTime::fromMSecsSinceStartOfDay(12)},
                           {MediaPlayList::ColumnsRoles::ArtistRole, u"artist2"_s},
                           {MediaPlayList::ColumnsRoles::AlbumArtistRole, u"artist2"_s},
                           {MediaPlayList::ColumnsRoles::AlbumRole, u"album3"_s},
                           {MediaPlayList::ColumnsRoles::TrackNumberRole, 2},
                           {MediaPlayList::ColumnsRoles::DiscNumberRole, 1},
                           {MediaPlayList::ColumnsRoles::ImageUrlRole, QUrl::fromLocalFile(u"album3"_s)},
                           {MediaPlayList::ColumnsRoles::ResourceRole, QUrl::fromUserInput(u"/$12"_s)},
                           {MediaPlayList::ColumnsRoles::IsPlayingRole, false},
                           {MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole, true},
                       },
                   });

    myPlayListReadProxyModel.setPersistentState(mPlayListProxyModel->persistentState());

    QCOMPARE(mDataChangedSpyRead.wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(rowsAboutToBeRemovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeMovedSpyRead.count(), 0);
    QCOMPARE(rowsAboutToBeInsertedSpyRead.count(), 1);
    QCOMPARE(rowsRemovedSpyRead.count(), 0);
    QCOMPARE(rowsMovedSpyRead.count(), 0);
    QCOMPARE(rowsInsertedSpyRead.count(), 1);
    QCOMPARE(persistentStateChangedSpyRead.count(), 2);
    QCOMPARE(mDataChangedSpyRead.count(), 2);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QCOMPARE(myPlayListReadProxyModel.currentTrack(), myPlayListReadProxyModel.index(0, 0));

    validateTracks(&myPlayListReadProxyModel,
                   {
                       {
                           {MediaPlayList::ColumnsRoles::IsValidRole, true},
                           {MediaPlayList::ColumnsRoles::TitleRole, u"track1"_s},
                           {MediaPlayList::ColumnsRoles::DurationRole, QTime()},
                           {MediaPlayList::ColumnsRoles::ArtistRole, u"artist1"_s},
                           {MediaPlayList::ColumnsRoles::AlbumArtistRole, u"Various Artists"_s},
                           {MediaPlayList::ColumnsRoles::AlbumRole, u"album1"_s},
                           {MediaPlayList::ColumnsRoles::TrackNumberRole, 1},
                           {MediaPlayList::ColumnsRoles::DiscNumberRole, 1},
                           {MediaPlayList::ColumnsRoles::ImageUrlRole, QUrl(u"image://cover//$1"_s)},
                           {MediaPlayList::ColumnsRoles::ResourceRole, QUrl::fromUserInput(u"/$1"_s)},
                           {MediaPlayList::ColumnsRoles::IsPlayingRole, false},
                           {MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole, false},
                       },
                       {
                           {MediaPlayList::ColumnsRoles::IsValidRole, true},
                           {MediaPlayList::ColumnsRoles::TitleRole, u"track2"_s},
                           {MediaPlayList::ColumnsRoles::DurationRole, QTime::fromMSecsSinceStartOfDay(12)},
                           {MediaPlayList::ColumnsRoles::ArtistRole, u"artist2"_s},
                           {MediaPlayList::ColumnsRoles::AlbumArtistRole, u"artist2"_s},
                           {MediaPlayList::ColumnsRoles::AlbumRole, u"album3"_s},
                           {MediaPlayList::ColumnsRoles::TrackNumberRole, 2},
                           {MediaPlayList::ColumnsRoles::DiscNumberRole, 1},
                           {MediaPlayList::ColumnsRoles::ImageUrlRole, QUrl::fromLocalFile(u"album3"_s)},
                           {MediaPlayList::ColumnsRoles::ResourceRole, QUrl::fromUserInput(u"/$12"_s)},
                           {MediaPlayList::ColumnsRoles::IsPlayingRole, false},
                           {MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole, true},
                       },
                   });
}

void MediaPlayListProxyModelTest::testRestoreSettings()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QVERIFY(mDataChangedSpy->wait());

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QVariantMap settings;
    settings[QStringLiteral("currentTrack")] = 2;
    settings[QStringLiteral("shuffleMode")] = MediaPlayListProxyModel::Shuffle::Track;
    settings[QStringLiteral("randomMapping")] = QVariantList({QVariant(2), QVariant(0), QVariant(3), QVariant(1)});
    settings[QStringLiteral("repeatMode")] = true;

    mPlayListProxyModel->setPersistentState(settings);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
}

void MediaPlayListProxyModelTest::testSaveAndRestoreSettings()
{
    MediaPlayList myPlayListRestore(*mTrackResolver->resolver());
    QAbstractItemModelTester testModelRestore(&myPlayListRestore);
    MediaPlayListProxyModel myPlayListRestoreProxyModel;
    myPlayListRestoreProxyModel.setPlayListModel(&myPlayListRestore);
    QAbstractItemModelTester testProxyModelRestore(&myPlayListRestoreProxyModel);

    QSignalSpy currentTrackChangedRestoreSpy(&myPlayListRestoreProxyModel, &MediaPlayListProxyModel::currentTrackChanged);
    QSignalSpy shuffleModeChangedRestoreSpy(&myPlayListRestoreProxyModel, &MediaPlayListProxyModel::shuffleModeChanged);
    QSignalSpy repeatModeChangedRestoreSpy(&myPlayListRestoreProxyModel, &MediaPlayListProxyModel::repeatModeChanged);
    QSignalSpy playListFinishedRestoreSpy(&myPlayListRestoreProxyModel, &MediaPlayListProxyModel::playListFinished);

    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 0);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QVERIFY(mDataChangedSpy->wait());

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QVERIFY(mCurrentTrackChangedSpy->count() >= 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    const auto oldCurrentTrackChangedCount = mCurrentTrackChangedSpy->count();

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 0);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 0);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 0);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);

    myPlayListRestoreProxyModel.setPersistentState(mPlayListProxyModel->persistentState());

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(currentTrackChangedRestoreSpy.count(), 1);
    QCOMPARE(shuffleModeChangedRestoreSpy.count(), 1);
    QCOMPARE(repeatModeChangedRestoreSpy.count(), 1);
    QCOMPARE(playListFinishedRestoreSpy.count(), 0);

    QCOMPARE(myPlayListRestoreProxyModel.repeatMode(), MediaPlayListProxyModel::Repeat::Playlist);
    QCOMPARE(myPlayListRestoreProxyModel.shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);
}

void MediaPlayListProxyModelTest::shufflePlayList()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 5);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
}

void MediaPlayListProxyModelTest::testTrackShuffleMode()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);

    mPlayListProxyModel->switchTo(3);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QVERIFY(mCurrentTrackChangedSpy->count() >= 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);
    QCOMPARE(mPlayListProxyModel->repeatMode(), MediaPlayListProxyModel::Repeat::Playlist);

    // The current track should now be the first in the randomized list
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    const auto oldCurrentTrackChangedCount = mCurrentTrackChangedSpy->count();

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 3);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->removeRow(1);

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist7"), QStringLiteral("album3"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mRowsInsertedSpy->count(), 5);
    QVERIFY(mRowsInsertedSpy->constLast().at(1).toInt() > 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mRowsInsertedSpy->count(), 6);
    QVERIFY(mRowsInsertedSpy->constLast().at(1).toInt() > 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrackRow(), 1);
}

void MediaPlayListProxyModelTest::testAlbumShuffleMode()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);

    mPlayListProxyModel->switchTo(2);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Album);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Album);
    QCOMPARE(mPlayListProxyModel->repeatMode(), MediaPlayListProxyModel::Repeat::Playlist);

    // The current track should now be the second in the playlist (i.e. the
    // second track of the currently playing album, which should be the first
    // album in the randomized list)
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    const auto oldCurrentTrackChangedCount = mCurrentTrackChangedSpy->count();

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 3);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->removeRow(1);

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist7"), QStringLiteral("album3"), 1, 1)},
           {DataTypes::AlbumIdRole, 6}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsInsertedSpy->count(), 5);
    QVERIFY(mRowsInsertedSpy->constLast().at(1).toInt() > 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1)},
           {DataTypes::AlbumIdRole, 6}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsInsertedSpy->count(), 6);
    QVERIFY(mRowsInsertedSpy->constLast().at(1).toInt() > 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    QCOMPARE(mCurrentTrackChangedSpy->count(), oldCurrentTrackChangedCount + 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrackRow(), 2);
}

void MediaPlayListProxyModelTest::testEnqueueShuffleMode()
{
    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1)},
           {DataTypes::AlbumIdRole, 4}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)},
           {DataTypes::AlbumIdRole, 3}},
          QStringLiteral("track5"),
          {}},
         {{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)},
           {DataTypes::AlbumIdRole, 3}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->removeRow(0);
    mPlayListProxyModel->removeRow(0);
    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->tracksCount(), 0);
    QVERIFY(mCurrentTrackChangedSpy->count() >= 1);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Album);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)},
           {DataTypes::AlbumIdRole, 3}},
          QStringLiteral("track5"),
          {}},
         {{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)},
           {DataTypes::AlbumIdRole, 3}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QVERIFY(mCurrentTrackChangedSpy->count() >= 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 2);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QVERIFY(mPlayListFinishedSpy->count() >= 1);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)},
           {DataTypes::AlbumIdRole, 2}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    QVERIFY(mPlayListProxyModel->currentTrackRow() <= 1);
    QVERIFY(mCurrentTrackChangedSpy->count() >= 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 2);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QVERIFY(mPlayListFinishedSpy->count() >= 1);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->currentTrack(), MediaPlayList::AlbumRole), QStringLiteral("album2"));
    QVERIFY(mPlayListProxyModel->currentTrackRow() >= 1);
    QVERIFY(mPlayListProxyModel->currentTrackRow() <= 2);
}

void MediaPlayListProxyModelTest::testSwitchShuffleMode()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});

    QCOMPARE(mDataChangedSpy->wait(), true);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);
    QCOMPARE(mPlayListProxyModel->repeatMode(), MediaPlayListProxyModel::Repeat::Playlist);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::NoShuffle);
    mPlayListProxyModel->switchTo(5);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 2);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::NoShuffle);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 3);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Album);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 4);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Album);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 5);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::NoShuffle);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 6);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::NoShuffle);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Album);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 7);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Album);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::NoShuffle);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 8);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::NoShuffle);
}

void MediaPlayListProxyModelTest::randomAndContinuePlayList()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->shuffleMode(), MediaPlayListProxyModel::Shuffle::Track);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->repeatMode(), MediaPlayListProxyModel::Repeat::Playlist);

    mPlayListProxyModel->switchTo(3);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 5);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
}

void MediaPlayListProxyModelTest::continuePlayList()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->repeatMode(), MediaPlayListProxyModel::Repeat::Playlist);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 5);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::previousAndNextTracksTest()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    QTRY_COMPARE(mCurrentTrackChangedSpy->count(), 1);
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist4"), QStringLiteral("album1"), 4, 4)}},
          QStringLiteral("track4"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album1"), 2, 2)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    QCOMPARE(mPreviousTrackChangedSpy->count(), 0);
    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mNextTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex());
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mPreviousTrackChangedSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mNextTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->switchTo(4);

    QCOMPARE(mPreviousTrackChangedSpy->count(), 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mNextTrackChangedSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex());

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);

    QCOMPARE(mPreviousTrackChangedSpy->count(), 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mNextTrackChangedSpy->count(), 4);

    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mPreviousTrackChangedSpy->count(), 3);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mNextTrackChangedSpy->count(), 5);

    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QVERIFY(mPlayListProxyModel->previousTrack() != QPersistentModelIndex());
    QVERIFY(mPlayListProxyModel->currentTrack() != QPersistentModelIndex());
    QVERIFY(mPlayListProxyModel->nextTrack() != QPersistentModelIndex());
}

void MediaPlayListProxyModelTest::remainingTracksTest()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist4"), QStringLiteral("album1"), 4, 4)}},
          QStringLiteral("track4"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album1"), 2, 2)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mRemainingTracksChangedSpy->count(), 6);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->remainingTracks(), 4);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mRemainingTracksChangedSpy->count(), 7);
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
    QCOMPARE(mPlayListProxyModel->remainingTracks(), 3);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 1);
    QCOMPARE(mRepeatModeChangedSpy->count(), 0);
    QCOMPARE(mRemainingTracksChangedSpy->count(), 8);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::NoShuffle);
    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 2);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mRemainingTracksChangedSpy->count(), 10);

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::One);
    QCOMPARE(mPlayListProxyModel->remainingTracks(), -1);
}

void MediaPlayListProxyModelTest::clearPlayListCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album2"), QStringLiteral("artist1"), QStringLiteral("/"))}},
          QStringLiteral("album2"),
          {}}},
        {},
        {});

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mTracksCountChangedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 6);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->clearPlayList();

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mTracksCountChangedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack().isValid(), false);
}

void MediaPlayListProxyModelTest::undoClearPlayListCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album2"), QStringLiteral("artist1"), QStringLiteral("/"))}},
          QStringLiteral("album2"),
          {}}},
        {},
        {});

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mTracksCountChangedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 6);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->clearPlayList();

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mTracksCountChangedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack().isValid(), false);

    mPlayListProxyModel->undoClearPlayList();

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mTracksCountChangedSpy->count(), 5);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 6);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mDisplayUndoNotificationSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 6);

    QVERIFY(mDataChangedSpy->wait());

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::undoReplacePlayListCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole, mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album2"), QStringLiteral("artist1"), QStringLiteral("/"))}},
          QStringLiteral("album2"),
          {}}},
        {},
        {});

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mTracksCountChangedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 6);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Album},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->albumIdFromTitleAndArtist(QStringLiteral("album1"), QStringLiteral("Various Artists"), QStringLiteral("/"))}},
          QStringLiteral("album1"),
          {}}},
        ElisaUtils::ReplacePlayList,
        ElisaUtils::TriggerPlay);

    QVERIFY(mRowsAboutToBeInsertedSpy->wait());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 3);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 3);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 7);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime(), QTime());
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 4);

    mPlayListProxyModel->undoClearPlayList();

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 4);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 5);
    QCOMPARE(mRowsRemovedSpy->count(), 4);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 5);
    QCOMPARE(mTracksCountChangedSpy->count(), 9);
    QCOMPARE(mPersistentStateChangedSpy->count(), 10);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 6);
    QCOMPARE(mNewEntryInListSpy->count(), 2);
    QCOMPARE(mCurrentTrackChangedSpy->count(), 5);
    QCOMPARE(mDisplayUndoNotificationSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 6);

    QVERIFY(mDataChangedSpy->wait());

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 7);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 8);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 9);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 10);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndSkipPreviousAndContinueCase()
{
    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::Playlist);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 0);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album1"), 2, 2)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 5);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 6);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 7);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 8);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 9);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 10);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 11);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 12);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));

    mPlayListProxyModel->setRepeatMode(MediaPlayListProxyModel::Repeat::One);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 12);
    QCOMPARE(mShuffleModeChangedSpy->count(), 0);
    QCOMPARE(mRepeatModeChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));

    mPlayListProxyModel->skipPreviousTrack(2001);

    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));

    mPlayListProxyModel->skipNextTrack(ElisaUtils::SkipReason::Manual);

    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));
    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(5, 0)));

    mPlayListProxyModel->skipNextTrack(ElisaUtils::SkipReason::Manual);

    QCOMPARE(mPlayListProxyModel->nextTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
    QCOMPARE(mPlayListProxyModel->previousTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndRemoveMultipleNotBeginCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album1"), 2, 2)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album1"), 4, 1)}},
          QStringLiteral("track4"),
          {}}},
        {},
        {});

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    qDebug() << mPlayListProxyModel->currentTrack() << QPersistentModelIndex(mPlayListProxyModel->index(1, 0));
    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->removeRow(1);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndPlayCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndSkipNextCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndSkipPreviousCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndSkipPreviousWithSeekCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mTrackSeekedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mTrackSeekedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipPreviousTrack(10000);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mTrackSeekedSpy->count(), 1);

    mPlayListProxyModel->skipPreviousTrack(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
    QCOMPARE(mTrackSeekedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testRemoveSelection()
{
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, QStringLiteral("artist1"), {}}},
                                 ElisaUtils::PlayListEnqueueMode::ReplacePlayList,
                                 ElisaUtils::PlayListEnqueueTriggerPlay::TriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mRowsAboutToBeInsertedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 7);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(),
             QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);

    mPlayListProxyModel->removeSelection({2, 4, 5});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 4);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 4);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 4);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(),
             QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
}

void MediaPlayListProxyModelTest::testReplaceAndPlayArtist()
{
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, QStringLiteral("artist3"), {}}},
                                 ElisaUtils::PlayListEnqueueMode::ReplacePlayList,
                                 ElisaUtils::PlayListEnqueueTriggerPlay::TriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mRowsAboutToBeInsertedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 1);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DurationRole).toTime().msecsSinceStartOfDay(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ImageUrlRole).toUrl(),
             QUrl(QStringLiteral("image://cover//$1")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(),
             QUrl::fromUserInput(QStringLiteral("/$3")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole).toBool(), false);

    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, QStringLiteral("artist4"), {}}},
                                 ElisaUtils::PlayListEnqueueMode::ReplacePlayList,
                                 ElisaUtils::PlayListEnqueueTriggerPlay::TriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mRowsAboutToBeInsertedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 3);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 3);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 7);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 1);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DurationRole).toTime().msecsSinceStartOfDay(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ImageUrlRole).toUrl(),
             QUrl(QStringLiteral("image://cover//$1")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(),
             QUrl::fromUserInput(QStringLiteral("/$4")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole).toBool(), false);
}

void MediaPlayListProxyModelTest::testReplaceAndPlayTrackId()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3);

    QCOMPARE(firstTrackId != 0, true);

    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}},
                                 ElisaUtils::PlayListEnqueueMode::ReplacePlayList,
                                 ElisaUtils::PlayListEnqueueTriggerPlay::TriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 1);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DurationRole).toTime().msecsSinceStartOfDay(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ImageUrlRole).toUrl(),
             QUrl(QStringLiteral("image://cover//$1")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(),
             QUrl::fromUserInput(QStringLiteral("/$3")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole).toBool(), false);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist4"), QStringLiteral("album1"), 4, 4);

    QCOMPARE(secondTrackId != 0, true);

    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}},
                                 ElisaUtils::PlayListEnqueueMode::ReplacePlayList,
                                 ElisaUtils::PlayListEnqueueTriggerPlay::TriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 1);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DurationRole).toTime().msecsSinceStartOfDay(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ImageUrlRole).toUrl(),
             QUrl(QStringLiteral("image://cover//$1")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ResourceRole).toUrl(),
             QUrl::fromUserInput(QStringLiteral("/$4")));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsSingleDiscAlbumRole).toBool(), false);
}

void MediaPlayListProxyModelTest::testTrackBeenRemoved()
{
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, QStringLiteral("artist1"), {}}},
                                 ElisaUtils::PlayListEnqueueMode::ReplacePlayList,
                                 ElisaUtils::PlayListEnqueueTriggerPlay::TriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mRowsAboutToBeInsertedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 7);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(),
             QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);

    auto removedTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);

    QCOMPARE(removedTrackId != 0, true);

    auto removedTrack = mDatabaseContent->trackDataFromDatabaseId(removedTrackId);

    QVERIFY(!removedTrack.isEmpty());

    Q_EMIT mDatabaseContent->trackRemoved(removedTrack[DataTypes::DatabaseIdRole].toULongLong());

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->tracksCount(), 7);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(),
             QStringLiteral("Various Artists"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 3);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(4, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track5"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 5);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(5, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::IsValidRole).toBool(), true);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::TitleRole).toString(), QStringLiteral("track6"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::ArtistRole).toString(),
             QStringLiteral("artist1 and artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::AlbumArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::AlbumRole).toString(), QStringLiteral("album2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::TrackNumberRole).toInt(), 6);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(6, 0), MediaPlayList::ColumnsRoles::DiscNumberRole).toInt(), 1);
}

void MediaPlayListProxyModelTest::finishPlayList()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mPlayListFinishedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::removeBeforeCurrentTrack()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track5"), QStringLiteral("artist1"), QStringLiteral("album2"), 5, 1)}},
          QStringLiteral("track5"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(3, 0)));

    mPlayListProxyModel->removeRow(1);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);
}

void MediaPlayListProxyModelTest::switchToTrackTest()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist3"), QStringLiteral("album1"), 3, 3)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist4"), QStringLiteral("album1"), 4, 4)}},
          QStringLiteral("track4"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album1"), 2, 2)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->switchTo(4);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(4, 0)));
}

void MediaPlayListProxyModelTest::singleTrack()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndRemoveCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex());
}

void MediaPlayListProxyModelTest::testBringUpAndRemoveLastCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1)}},
          QStringLiteral("track3"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(1, 0)));

    mPlayListProxyModel->skipNextTrack();

    QCOMPARE(mCurrentTrackChangedSpy->count(), 3);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(2, 0)));

    mPlayListProxyModel->removeRow(2);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 4);
    QCOMPARE(mPlayListFinishedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndRemoveMultipleCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album1"), 2, 2)}},
          QStringLiteral("track2"),
          {}}},
        {},
        {});

    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpAndDownCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));

    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mCurrentTrackChangedSpy->count(), 2);
    QCOMPARE(mPlayListFinishedSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex());
}

void MediaPlayListProxyModelTest::testBringUpCase()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::DatabaseIdRole,
            mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1)}},
          QStringLiteral("track1"),
          {}}},
        {},
        {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testBringUpCaseFromNewAlbum()
{
    auto newTrackID =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);

    QVERIFY(newTrackID != 0);

    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, newTrackID}}, QStringLiteral("track1"), {}}},
                                 {},
                                 {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }
    QCOMPARE(mCurrentTrackChangedSpy->count(), 1);
    QCOMPARE(mPlayListFinishedSpy->count(), 0);

    QCOMPARE(mPlayListProxyModel->currentTrack(), QPersistentModelIndex(mPlayListProxyModel->index(0, 0)));
}

void MediaPlayListProxyModelTest::testSetData()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album3"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);

    QCOMPARE(mPlayListProxyModel->setData(mPlayListProxyModel->index(2, 0), true, MediaPlayList::ColumnsRoles::IsPlayingRole), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), false);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::ColumnsRoles::IsPlayingRole).toBool(), true);

    QCOMPARE(mPlayListProxyModel->setData(mPlayListProxyModel->index(2, 0), true, MediaPlayList::ColumnsRoles::SecondaryTextRole), false);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->setData(mPlayListProxyModel->index(4, 0), true, MediaPlayList::ColumnsRoles::TitleRole), false);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mPlayListProxyModel->setData({}, true, MediaPlayList::ColumnsRoles::TitleRole), false);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);
}

void MediaPlayListProxyModelTest::testHasHeader()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->removeRow(2);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::testHasHeaderWithRemove()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->removeRow(2);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->removeRow(0);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::testHasHeaderMoveFirst()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album2"), 4, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->moveRowTo(0, 3);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::testHasHeaderMoveAnother()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album2"), 4, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->moveRowTo(3, 0);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::testHasHeaderAlbumWithSameTitle()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist2"), QStringLiteral("album3"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist2"), QStringLiteral("album3"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist2"), QStringLiteral("album3"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    auto fithTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track9"), QStringLiteral("artist2"), QStringLiteral("album3"), 9, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fithTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 5);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 5);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 5);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 5);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 5);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 5);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 5);

    auto sixthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist7"), QStringLiteral("album3"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, sixthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 6);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 6);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 5);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 6);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 6);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 6);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 6);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 6);
}

void MediaPlayListProxyModelTest::testHasHeaderMoveFirstLikeQml()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album2"), 4, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->moveRowTo(0, 3);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::testHasHeaderMoveAnotherLikeQml()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album2"), 4, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->moveRowTo(3, 0);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::testHasHeaderYetAnotherMoveLikeQml()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album2"), 4, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->moveRowTo(0, 2);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);

    mPlayListProxyModel->moveRowTo(2, 0);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 4);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 2);
    QCOMPARE(mRowsInsertedSpy->count(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mDataChangedSpy->count(), 4);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 4);
}

void MediaPlayListProxyModelTest::enqueueFiles()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, QUrl::fromLocalFile(QStringLiteral("/$1"))}}, {}, {}},
         {{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::ResourceRole, QUrl::fromLocalFile(QStringLiteral("/$2"))}}, {}, {}}},
        {},
        {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 2);

    QCOMPARE(mDataChangedSpy->wait(300), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime(), QTime());
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("album1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 2);
}

void MediaPlayListProxyModelTest::enqueueSampleFiles()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::ResourceRole, QUrl::fromLocalFile(QStringLiteral(MEDIAPLAYLIST_TESTS_SAMPLE_FILES_PATH) + QStringLiteral("/test.ogg"))}},
          {},
          {}},
         {{{DataTypes::ElementTypeRole, ElisaUtils::Track},
           {DataTypes::ResourceRole, QUrl::fromLocalFile(QStringLiteral(MEDIAPLAYLIST_TESTS_SAMPLE_FILES_PATH) + QStringLiteral("/test2.ogg"))}},
          {},
          {}}},
        {},
        {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 2);

    while (mDataChangedSpy->count() < 2) {
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 2);

#if KFFileMetaData_FOUND
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("Title"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("Test"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("Artist"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 1000);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("Title2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral("Test2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral("Artist2"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 1000);
#else
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("test.ogg"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral(""));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral(""));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TrackNumberRole).toInt(), -1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DiscNumberRole).toInt(), -1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 0);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("test2.ogg"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::AlbumRole).toString(), QStringLiteral(""));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::ArtistRole).toString(), QStringLiteral(""));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TrackNumberRole).toInt(), -1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DiscNumberRole).toInt(), -1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay(), 0);
#endif
}

void MediaPlayListProxyModelTest::enqueueEmpty()
{
    mPlayListProxyModel->enqueue(DataTypes::EntryDataList{}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);

    mPlayListProxyModel->enqueue(DataTypes::EntryDataList{}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);

    mPlayListProxyModel->enqueue(DataTypes::EntryDataList{}, ElisaUtils::AppendPlayList, ElisaUtils::DoNotTriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);

    mPlayListProxyModel->enqueue(DataTypes::EntryDataList{}, ElisaUtils::AppendPlayList, ElisaUtils::DoNotTriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);

    mPlayListProxyModel->enqueue(DataTypes::EntryDataList{}, ElisaUtils::AppendPlayList, ElisaUtils::DoNotTriggerPlay);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 0);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 0);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
}

void MediaPlayListProxyModelTest::enqueueNext_data()
{
    QTest::addColumn<MediaPlayListProxyModel::Shuffle>("shuffleMode");

    QTest::addRow("no-shuffle") << MediaPlayListProxyModel::NoShuffle;
    QTest::addRow("shuffle-tracks") << MediaPlayListProxyModel::Track;
    QTest::addRow("shuffle-albums") << MediaPlayListProxyModel::Album;
}

void MediaPlayListProxyModelTest::enqueueNext()
{
    QFETCH(MediaPlayListProxyModel::Shuffle, shuffleMode);

    const QList<DataTypes::EntryData> trackEntries = {
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$1"_s)}}, {}, {}},
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$2"_s)}}, {}, {}},
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$3"_s)}}, {}, {}},
    };
    mPlayListProxyModel->enqueue(trackEntries, ElisaUtils::AfterCurrentTrack, {});

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 3);
    QCOMPARE(mPlayListProxyModel->rowCount(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 3);
    QCOMPARE(mPlayListProxyModel->rowCount(), 3);

    ListTestTrackData expectedSourceModelTracks = {
        {{MediaPlayList::TitleRole, u"track1"_s}},
        {{MediaPlayList::TitleRole, u"track2"_s}},
        {{MediaPlayList::TitleRole, u"track3"_s}},
    };

    validateTracks(mPlayList, expectedSourceModelTracks);

    mPlayListProxyModel->setShuffleMode(shuffleMode);

    const QList<DataTypes::EntryData> trackEntries2 = {
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$4"_s)}}, {}, {}},
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$9"_s)}}, {}, {}},
    };

    mPlayListProxyModel->switchTo(1);
    int currentSourceRow = mPlayListProxyModel->mapToSource(mPlayListProxyModel->currentTrack()).row();
    mPlayListProxyModel->enqueue(trackEntries2, ElisaUtils::AfterCurrentTrack, {});
    expectedSourceModelTracks.insert(currentSourceRow + 1, {{MediaPlayList::TitleRole, u"track4"_s}});
    expectedSourceModelTracks.insert(currentSourceRow + 2, {{MediaPlayList::TitleRole, u"track5"_s}});

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 5);
    QCOMPARE(mPlayListProxyModel->rowCount(), 5);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 5);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 5);
    QCOMPARE(mPlayListProxyModel->rowCount(), 5);

    validateTracks(mPlayList, expectedSourceModelTracks);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(1, 0));
    QCOMPARE(mRowsInsertedSpy->constLast().at(1).toInt(), 2);
    QCOMPARE(mRowsInsertedSpy->constLast().at(2).toInt(), 3);

    const QList<DataTypes::EntryData> trackEntries3 = {
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$10"_s)}}, {}, {}},
        {{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/$22"_s)}}, {}, {}},
    };

    mPlayListProxyModel->switchTo(0);
    currentSourceRow = mPlayListProxyModel->mapToSource(mPlayListProxyModel->currentTrack()).row();
    mPlayListProxyModel->enqueue(trackEntries3, ElisaUtils::AfterCurrentTrack, {});
    expectedSourceModelTracks.insert(currentSourceRow + 1, {{MediaPlayList::TitleRole, u"track6"_s}});
    expectedSourceModelTracks.insert(currentSourceRow + 2, {{MediaPlayList::TitleRole, u"track9"_s}});

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 5);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 7);
    QCOMPARE(mPlayListProxyModel->rowCount(), 7);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 7);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 0);
    QCOMPARE(mNewUrlInListSpy->count(), 7);
    QCOMPARE(mPlayListProxyModel->rowCount(), 7);

    validateTracks(mPlayList, expectedSourceModelTracks);
    QCOMPARE(mPlayListProxyModel->currentTrack(), mPlayListProxyModel->index(0, 0));
    QCOMPARE(mRowsInsertedSpy->constLast().at(1).toInt(), 1);
    QCOMPARE(mRowsInsertedSpy->constLast().at(2).toInt(), 2);
}

void MediaPlayListProxyModelTest::testMoveAndShuffle()
{
    auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 0);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 1);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 1);
    QCOMPARE(mPersistentStateChangedSpy->count(), 1);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 1);

    auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 1);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 2);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 2);
    QCOMPARE(mPersistentStateChangedSpy->count(), 2);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 2);

    auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 2);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 3);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);

    mPlayListProxyModel->moveRowTo(2, 0);

    QCOMPARE(mRowsAboutToBeRemovedSpy->count(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeInsertedSpy->count(), 3);
    QCOMPARE(mRowsRemovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsInsertedSpy->count(), 3);
    QCOMPARE(mPersistentStateChangedSpy->count(), 4);
    QCOMPARE(mDataChangedSpy->count(), 3);
    QCOMPARE(mNewTrackByNameInListSpy->count(), 0);
    QCOMPARE(mNewEntryInListSpy->count(), 3);
}

void MediaPlayListProxyModelTest::testMoveCurrentTrack()
{
    const auto firstTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album2"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, firstTrackId}}, {}, {}}}, {}, {});

    const auto secondTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track2"), QStringLiteral("artist1"), QStringLiteral("album2"), 2, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, secondTrackId}}, {}, {}}}, {}, {});

    const auto thirdTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, thirdTrackId}}, {}, {}}}, {}, {});

    const auto fourthTrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track4"), QStringLiteral("artist1"), QStringLiteral("album2"), 4, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, fourthTrackId}}, {}, {}}}, {}, {});

    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QTRY_VERIFY(mPlayListProxyModel->index(row, 0).data(MediaPlayList::IsValidRole).toBool());
    }

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);

    // Set current track index
    mPlayListProxyModel->switchTo(1);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 2);

    // Move current track
    mPlayListProxyModel->moveRowTo(1, 2);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 2);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 3);

    // Move previous track to after current track
    mPlayListProxyModel->moveRowTo(1, 3);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 2);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 2);

    // Move next track to before current track
    mPlayListProxyModel->moveRowTo(2, 0);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 3);
    QCOMPARE(mRowsMovedSpy->count(), 3);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 2);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 3);

    // Move into position of current track (from below)
    mPlayListProxyModel->moveRowTo(0, 2);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 4);
    QCOMPARE(mRowsMovedSpy->count(), 4);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 0);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 2);

    // Move into position of current track (from above)
    mPlayListProxyModel->moveRowTo(3, 1);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 5);
    QCOMPARE(mRowsMovedSpy->count(), 5);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 2);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 3);

    // Move current track to start
    mPlayListProxyModel->moveRowTo(2, 0);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 6);
    QCOMPARE(mRowsMovedSpy->count(), 6);
    QCOMPARE(mPlayListProxyModel->previousTrack().isValid(), false);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 0);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 1);

    // Move current track to end
    mPlayListProxyModel->moveRowTo(0, 3);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 7);
    QCOMPARE(mRowsMovedSpy->count(), 7);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 2);
    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 3);
    QCOMPARE(mPlayListProxyModel->nextTrack().isValid(), false);
}

void MediaPlayListProxyModelTest::testMoveRowsUpdatesNextTrack()
{
    for (int trackNumber = 1; trackNumber <= 5; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 0);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->nextTrack().data(MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));

    QSignalSpy currentTrackRowChangedSpy(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackRowChanged);
    const auto nextTrackChangedCount = mNextTrackChangedSpy->count();
    const auto previousTrackChangedCount = mPreviousTrackChangedSpy->count();

    // moving a block that follows the current track replaces its next track
    mPlayListProxyModel->moveRows(1, 2, 5);

    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 0);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->nextTrack().data(MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(currentTrackRowChangedSpy.count(), 0);
    QCOMPARE(mNextTrackChangedSpy->count(), nextTrackChangedCount + 1);
    QCOMPARE(mPreviousTrackChangedSpy->count(), previousTrackChangedCount);
}

void MediaPlayListProxyModelTest::testMoveRows()
{
    for (int trackNumber = 1; trackNumber <= 4; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    QCOMPARE(mPlayListProxyModel->rowCount(), 4);

    mPlayListProxyModel->moveRows(0, 2, 4);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(0).at(1).toInt(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(0).at(2).toInt(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(0).at(4).toInt(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 5);
    QCOMPARE(mPlayListProxyModel->rowCount(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));

    mPlayListProxyModel->moveRows(2, 2, 0);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(1).at(1).toInt(), 2);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(1).at(2).toInt(), 3);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(1).at(4).toInt(), 0);
    QCOMPARE(mPersistentStateChangedSpy->count(), 6);
    QCOMPARE(mPlayListProxyModel->rowCount(), 4);
    for (int trackNumber = 1; trackNumber <= 4; ++trackNumber) {
        QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(trackNumber - 1, 0), MediaPlayList::TitleRole).toString(),
                 QStringLiteral("track%1").arg(trackNumber));
    }

    // moving a block to the end of the list, destinationChild == rowCount
    mPlayListProxyModel->moveRows(0, 2, 4);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 3);
    QCOMPARE(mRowsMovedSpy->count(), 3);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(2).at(1).toInt(), 0);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(2).at(2).toInt(), 1);
    QCOMPARE(mRowsAboutToBeMovedSpy->at(2).at(4).toInt(), 4);
    QCOMPARE(mPersistentStateChangedSpy->count(), 7);
    QCOMPARE(mPlayListProxyModel->rowCount(), 4);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track3"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track4"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track1"));
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(3, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track2"));
}

void MediaPlayListProxyModelTest::testMoveRowsAndShuffle()
{
    for (int trackNumber = 1; trackNumber <= 4; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    QList<int> initialMapping;
    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        initialMapping.append(mPlayListProxyModel->mapRowToSource(row));
    }

    mPlayListProxyModel->moveRows(0, 2, 4);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 1);
    QCOMPARE(mRowsMovedSpy->count(), 1);
    QCOMPARE(mPlayListProxyModel->rowCount(), 4);
    QCOMPARE(mPlayListProxyModel->mapRowToSource(0), initialMapping.at(2));
    QCOMPARE(mPlayListProxyModel->mapRowToSource(1), initialMapping.at(3));
    QCOMPARE(mPlayListProxyModel->mapRowToSource(2), initialMapping.at(0));
    QCOMPARE(mPlayListProxyModel->mapRowToSource(3), initialMapping.at(1));

    // the source model order is untouched while shuffling
    for (int trackNumber = 1; trackNumber <= 4; ++trackNumber) {
        QCOMPARE(mPlayList->data(mPlayList->index(trackNumber - 1, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("track%1").arg(trackNumber));
    }

    mPlayListProxyModel->moveRows(2, 2, 0);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 2);
    QCOMPARE(mRowsMovedSpy->count(), 2);
    QCOMPARE(mPlayListProxyModel->rowCount(), 4);
    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        QCOMPARE(mPlayListProxyModel->mapRowToSource(row), initialMapping.at(row));
    }
}

void MediaPlayListProxyModelTest::testMoveRowsCurrentTrack()
{
    for (int trackNumber = 1; trackNumber <= 4; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    mPlayListProxyModel->switchTo(0);

    QSignalSpy currentTrackRowChangedSpy(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackRowChanged);

    // Move the block containing the current track
    mPlayListProxyModel->moveRows(0, 2, 4);

    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 2);
    QCOMPARE(mPlayListProxyModel->previousTrack().row(), 1);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 3);
    QCOMPARE(currentTrackRowChangedSpy.count(), 1);

    // Move it back
    mPlayListProxyModel->moveRows(2, 2, 0);

    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 0);
    QCOMPARE(currentTrackRowChangedSpy.count(), 2);

    // Move a block across the current track
    mPlayListProxyModel->switchTo(3);
    mPlayListProxyModel->moveRows(0, 2, 4);

    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 1);
    QCOMPARE(currentTrackRowChangedSpy.count(), 4);

    // Move a block that does not affect the current track
    mPlayListProxyModel->switchTo(0);
    mPlayListProxyModel->moveRows(2, 2, 1);

    QCOMPARE(mPlayListProxyModel->currentTrack().row(), 0);
    QCOMPARE(currentTrackRowChangedSpy.count(), 5);
}

void MediaPlayListProxyModelTest::testMoveRowsInvalidInput()
{
    for (int trackNumber = 1; trackNumber <= 3; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    mPlayListProxyModel->moveRows(0, 0, 1);
    mPlayListProxyModel->moveRows(0, -1, 1);
    mPlayListProxyModel->moveRows(1, 1, 1);
    mPlayListProxyModel->moveRows(-1, 1, 0);
    mPlayListProxyModel->moveRows(0, 1, -1);
    mPlayListProxyModel->moveRows(0, 1, 4);
    mPlayListProxyModel->moveRows(1, 2, 2);
    mPlayListProxyModel->moveRows(2, 2, 0);
    mPlayListProxyModel->moveRows(0, 2, 2);

    QCOMPARE(mRowsAboutToBeMovedSpy->count(), 0);
    QCOMPARE(mRowsMovedSpy->count(), 0);
    QCOMPARE(mPlayListProxyModel->rowCount(), 3);
    for (int trackNumber = 1; trackNumber <= 3; ++trackNumber) {
        QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(trackNumber - 1, 0), MediaPlayList::TitleRole).toString(),
                 QStringLiteral("track%1").arg(trackNumber));
    }
}

void MediaPlayListProxyModelTest::testRemoveRows()
{
    for (int trackNumber = 1; trackNumber <= 5; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    mPlayListProxyModel->removeRows(0, 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 3);
    for (int trackNumber = 3; trackNumber <= 5; ++trackNumber) {
        QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(trackNumber - 3, 0), MediaPlayList::TitleRole).toString(),
                 QStringLiteral("track%1").arg(trackNumber));
    }

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    if (mPlayListProxyModel->mapRowToSource(0) == 0) {
        mPlayListProxyModel->moveRowTo(0, 1);
    }
    QVERIFY(mPlayListProxyModel->mapRowToSource(0) != 0);

    const auto remainingTitle = mPlayListProxyModel->data(mPlayListProxyModel->index(2, 0), MediaPlayList::TitleRole).toString();
    mPlayListProxyModel->removeRows(0, 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 1);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), remainingTitle);

    mPlayListProxyModel->removeRows(-1, 1);
    mPlayListProxyModel->removeRows(0, 0);
    mPlayListProxyModel->removeRows(0, 2);

    QCOMPARE(mPlayListProxyModel->rowCount(), 1);
}

void MediaPlayListProxyModelTest::testAlbumBlockAt()
{
    const auto groupAt = [this](int row) {
        return mPlayListProxyModel->data(mPlayListProxyModel->index(row, 0), MediaPlayList::AlbumGroupRole).toString();
    };
    const auto checkBlocks = [this, groupAt]() {
        const auto rowCount = mPlayListProxyModel->rowCount();
        for (int row = 0; row < rowCount; ++row) {
            const auto block = mPlayListProxyModel->albumBlockAt(row);
            QVERIFY(block.isValid);

            const auto firstRow = block.firstRow;
            const auto count = block.count;
            QVERIFY(firstRow >= 0);
            QVERIFY(count > 0);
            QVERIFY(firstRow <= row);
            QVERIFY(row < firstRow + count);

            const auto group = groupAt(row);
            if (group.isEmpty()) {
                QCOMPARE(firstRow, row);
                QCOMPARE(count, 1);
                continue;
            }
            for (int blockRow = firstRow; blockRow < firstRow + count; ++blockRow) {
                QCOMPARE(groupAt(blockRow), group);
            }
            if (firstRow > 0) {
                QVERIFY(groupAt(firstRow - 1) != group);
            }
            if (firstRow + count < rowCount) {
                QVERIFY(groupAt(firstRow + count) != group);
            }
        }
    };

    for (int trackNumber = 1; trackNumber <= 2; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }
    auto album1TrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track1"), QStringLiteral("artist1"), QStringLiteral("album1"), 1, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, album1TrackId}}, {}, {}}}, {}, {});
    QCOMPARE(mDataChangedSpy->wait(), true);
    auto album2TrackId =
        mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track3"), QStringLiteral("artist1"), QStringLiteral("album2"), 3, 1);
    mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, album2TrackId}}, {}, {}}}, {}, {});
    QCOMPARE(mDataChangedSpy->wait(), true);

    QCOMPARE(mPlayListProxyModel->rowCount(), 4);

    const auto compareBlock = [this](int row, int firstRow, int count) {
        const auto block = mPlayListProxyModel->albumBlockAt(row);
        QVERIFY(block.isValid);
        QCOMPARE(block.firstRow, firstRow);
        QCOMPARE(block.count, count);
    };
    const auto verifyInvalidBlock = [this](int row) {
        QVERIFY(!mPlayListProxyModel->albumBlockAt(row).isValid);
    };

    compareBlock(0, 0, 2);
    compareBlock(1, 0, 2);
    compareBlock(2, 2, 1);
    compareBlock(3, 3, 1);
    verifyInvalidBlock(-1);
    verifyInvalidBlock(4);

    checkBlocks();

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    checkBlocks();
    verifyInvalidBlock(4);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Album);
    checkBlocks();
    const auto firstBlock = mPlayListProxyModel->albumBlockAt(0);
    const auto secondBlock = mPlayListProxyModel->albumBlockAt(firstBlock.firstRow + firstBlock.count);
    QCOMPARE(firstBlock.count + secondBlock.count, 4);
    QCOMPARE(std::min(firstBlock.count, secondBlock.count), 1);
    QCOMPARE(std::max(firstBlock.count, secondBlock.count), 3);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::NoShuffle);

    const QList<DataTypes::EntryData> radioEntries = {
        {{{DataTypes::ResourceRole, QUrl(QStringLiteral("http://airspectrum.example.com:8114/1648_128"))}}, {}, {}},
        {{{DataTypes::ResourceRole, QUrl(QStringLiteral("https://example.com:7000"))}}, {}, {}},
    };

    mPlayListProxyModel->enqueue(radioEntries, {}, {});
    QTRY_COMPARE(mPlayListProxyModel->rowCount(), 6);

    compareBlock(4, 4, 1);
    compareBlock(5, 5, 1);

    checkBlocks();
}

void MediaPlayListProxyModelTest::testRemoveCurrentTrackWithShuffle()
{
    for (int trackNumber = 1; trackNumber <= 3; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);

    mPlayListProxyModel->switchTo(1);
    QCOMPARE(mPlayListProxyModel->currentTrackRow(), 1);
    const auto removedTitle = mPlayListProxyModel->data(mPlayListProxyModel->index(1, 0), MediaPlayList::TitleRole).toString();

    QSignalSpy currentTrackChangedSpy(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackChanged);

    mPlayListProxyModel->removeRow(1);

    QCOMPARE(mPlayListProxyModel->rowCount(), 2);
    QCOMPARE(currentTrackChangedSpy.count(), 1);
    QCOMPARE(mPlayListProxyModel->currentTrackRow(), 1);
    QVERIFY(mPlayListProxyModel->currentTrack().isValid());
    QVERIFY(mPlayListProxyModel->currentTrack().data(MediaPlayList::TitleRole).toString() != removedTitle);
}

void MediaPlayListProxyModelTest::testRemainingDurationWithShuffle()
{
    for (int trackNumber = 1; trackNumber <= 3; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    // make sure the shuffled order differs from the order of the source model
    mPlayListProxyModel->moveRowTo(2, 0);
    QVERIFY(mPlayListProxyModel->mapRowToSource(0) != 0);

    mPlayListProxyModel->switchTo(1);

    int expectedRemainingDuration = 0;
    for (int row = 1; row < mPlayListProxyModel->rowCount(); ++row) {
        expectedRemainingDuration += mPlayListProxyModel->data(mPlayListProxyModel->index(row, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay();
    }
    QCOMPARE(mPlayListProxyModel->remainingTracksDuration(), expectedRemainingDuration);
}

void MediaPlayListProxyModelTest::testMapFromSource()
{
    for (int trackNumber = 1; trackNumber <= 3; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }

    QVERIFY(!mPlayListProxyModel->mapFromSource(QModelIndex()).isValid());

    const auto sourceIdx0 = mPlayList->index(0, 0);
    const auto proxyIdx0 = mPlayListProxyModel->mapFromSource(sourceIdx0);
    QVERIFY(proxyIdx0.isValid());
    QCOMPARE(proxyIdx0.model(), mPlayListProxyModel);
    QCOMPARE(proxyIdx0.row(), 0);

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    mPlayListProxyModel->moveRowTo(2, 0);
    QVERIFY(mPlayListProxyModel->mapRowToSource(0) != 0);

    for (int sourceRow = 0; sourceRow < mPlayList->rowCount(); ++sourceRow) {
        const auto sourceIdx = mPlayList->index(sourceRow, 0);
        const auto mappedProxyIdx = mPlayListProxyModel->mapFromSource(sourceIdx);
        QVERIFY(mappedProxyIdx.isValid());
        QCOMPARE(mappedProxyIdx.model(), mPlayListProxyModel);
        QCOMPARE(mPlayListProxyModel->mapToSource(mappedProxyIdx), sourceIdx);
    }
}

void MediaPlayListProxyModelTest::testTotalDurationAndRadioCountWithShuffle()
{
    for (int trackNumber = 1; trackNumber <= 2; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Radio}, {DataTypes::ResourceRole, QUrl(QStringLiteral("https://example.com/stream.ogg"))}},
          QStringLiteral("Test Radio"),
          {}}},
        {},
        {});
    QVERIFY(mPlayListProxyModel->index(2, 0).data(MediaPlayList::IsValidRole).toBool());

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    mPlayListProxyModel->moveRowTo(2, 0);
    QVERIFY(mPlayListProxyModel->mapRowToSource(0) != 0);

    int expectedDuration = 0;
    for (int row = 0; row < mPlayListProxyModel->rowCount(); ++row) {
        expectedDuration += mPlayListProxyModel->data(mPlayListProxyModel->index(row, 0), MediaPlayList::DurationRole).toTime().msecsSinceStartOfDay();
    }
    QCOMPARE(mPlayListProxyModel->totalTracksDuration(), expectedDuration);
    QCOMPARE(mPlayListProxyModel->radioCount(), 1);
}

void MediaPlayListProxyModelTest::testShuffleIcyUpdateTargetsCurrentRow()
{
    for (int trackNumber = 1; trackNumber <= 2; ++trackNumber) {
        auto trackId = mDatabaseContent->trackIdFromTitleAlbumTrackDiscNumber(QStringLiteral("track%1").arg(trackNumber),
                                                                              QStringLiteral("artist1"),
                                                                              QStringLiteral("album2"),
                                                                              trackNumber,
                                                                              1);
        mPlayListProxyModel->enqueue({{{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, trackId}}, {}, {}}}, {}, {});
        QCOMPARE(mDataChangedSpy->wait(), true);
    }
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Radio}, {DataTypes::ResourceRole, QUrl(QStringLiteral("https://example.com/stream.ogg"))}},
          QStringLiteral("My Station"),
          {}}},
        {},
        {});
    QVERIFY(mPlayListProxyModel->index(2, 0).data(MediaPlayList::IsValidRole).toBool());

    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    mPlayListProxyModel->moveRowTo(mPlayListProxyModel->mapRowFromSource(2), 0);
    QCOMPARE(mPlayListProxyModel->mapRowToSource(0), 2);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::ElementTypeRole).value<ElisaUtils::PlayListEntryType>(),
             ElisaUtils::Radio);

    ManageAudioPlayer player;
    player.setUrlRole(MediaPlayList::ResourceRole);
    player.setIsPlayingRole(MediaPlayList::IsPlayingRole);
    player.setPlayListModel(mPlayListProxyModel);
    connect(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackChanged, &player, &ManageAudioPlayer::setCurrentTrack);
    player.setTrackResolver(mTrackResolver->resolver());

    mPlayListProxyModel->switchTo(0);
    QCOMPARE(mPlayListProxyModel->currentTrackObject(), mPlayList->trackAt(2));
    mTrackResolver->radioProvider()->onLiveStreamMetadataChanged(u"Current Song"_s, u"Current Artist"_s);

    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("Current Song"));
    QCOMPARE(mPlayListProxyModel->index(0, 0).data(MediaPlayList::ArtistRole).toString(), u"Current Artist"_s);
    QCOMPARE(mPlayList->index(0, 0).data(MediaPlayList::TitleRole).toString(), u"track1"_s);

    player.stop();
    mTrackResolver->radioProvider()->onLiveStreamMetadataChanged(u"Late Song"_s, {});
    QCOMPARE(mPlayListProxyModel->index(0, 0).data(MediaPlayList::TitleRole).toString(), u"My Station"_s);
}

void MediaPlayListProxyModelTest::testRadioStationNamePreservedAcrossRestore()
{
    mPlayListProxyModel->enqueue(
        {{{{DataTypes::ElementTypeRole, ElisaUtils::Radio}, {DataTypes::ResourceRole, QUrl(QStringLiteral("https://example.com/stream.ogg"))}},
          QStringLiteral("My Station"),
          {}}},
        {},
        {});
    QVERIFY(mPlayListProxyModel->index(0, 0).data(MediaPlayList::IsValidRole).toBool());

    ManageAudioPlayer player;
    player.setUrlRole(MediaPlayList::ResourceRole);
    player.setIsPlayingRole(MediaPlayList::IsPlayingRole);
    player.setPlayListModel(mPlayListProxyModel);
    connect(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackChanged, &player, &ManageAudioPlayer::setCurrentTrack);
    player.setTrackResolver(mTrackResolver->resolver());

    mPlayListProxyModel->switchTo(0);
    mTrackResolver->radioProvider()->onLiveStreamMetadataChanged(u"Current Song"_s, u"Current Artist"_s);
    QCOMPARE(mPlayListProxyModel->data(mPlayListProxyModel->index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("Current Song"));

    const auto restored = mPlayList->getEntriesForRestore();
    QCOMPARE(restored.size(), 1);

    PlaylistTestTrackResolver restoredResolver(mDatabaseContent);
    MediaPlayList restoredList(*restoredResolver.resolver());
    restoredList.enqueueRestoredEntries(restored);
    QCOMPARE(restoredList.data(restoredList.index(0, 0), MediaPlayList::TitleRole).toString(), QStringLiteral("My Station"));
}

void MediaPlayListProxyModelTest::testRuntimeDurationFollowsShuffledSelection()
{
    auto *notifier = &mTrackResolver->resolver()->notifier();
    const auto first = std::make_shared<DatabaseTrack>(
        1,
        DataTypes::TrackDataType{{DataTypes::ResourceRole, QUrl::fromLocalFile(u"/first.mp3"_s)}, {DataTypes::TitleRole, u"First"_s}},
        notifier);
    const auto second = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/second.mp3"_s), u"Second"_s, notifier);
    mPlayList->enqueueTracks({first, second, second});
    mPlayListProxyModel->setShuffleMode(MediaPlayListProxyModel::Shuffle::Track);
    mPlayListProxyModel->moveRowTo(mPlayListProxyModel->mapRowFromSource(1), 0);
    QCOMPARE(mPlayListProxyModel->mapRowToSource(0), 1);

    ManageAudioPlayer player;
    player.setUrlRole(MediaPlayList::ResourceRole);
    player.setIsPlayingRole(MediaPlayList::IsPlayingRole);
    player.setPlayListModel(mPlayListProxyModel);
    connect(mPlayListProxyModel, &MediaPlayListProxyModel::currentTrackChanged, &player, &ManageAudioPlayer::setCurrentTrack);
    mPlayListProxyModel->switchTo(0);
    player.setAudioDuration(64000);

    const auto duration = QTime::fromMSecsSinceStartOfDay(64000);
    QCOMPARE(mPlayList->index(0).data(MediaPlayList::DurationRole).toTime(), QTime{});
    QCOMPARE(mPlayList->index(1).data(MediaPlayList::DurationRole).toTime(), duration);
    QCOMPARE(mPlayList->index(2).data(MediaPlayList::DurationRole).toTime(), duration);

    mPlayListProxyModel->switchTo(mPlayListProxyModel->mapRowFromSource(0));
    player.setAudioDuration(64000);
    QCOMPARE(mPlayList->index(0).data(MediaPlayList::DurationRole).toTime(), duration);
}

void MediaPlayListProxyModelTest::testGaplessDoesNotPrepareLiveStream()
{
    auto *notifier = &mTrackResolver->resolver()->notifier();
    const auto first = std::make_shared<FileTrack>(QUrl::fromLocalFile(u"/first.mp3"_s), u"First"_s, notifier);
    const auto nextFileUrl = QUrl::fromLocalFile(u"/next.mp3"_s);
    const auto nextFile = std::make_shared<FileTrack>(nextFileUrl, u"Next"_s, notifier);
    const auto radio =
        std::make_shared<RadioTrack>(DataTypes::TrackDataType{{DataTypes::ResourceRole, QUrl(u"https://example.com/stream"_s)}}, std::nullopt, notifier);
    mPlayList->enqueueTracks({first, radio, nextFile});
    mPlayListProxyModel->switchTo(0);
    QCOMPARE(mPlayListProxyModel->nextTrack().row(), 1);
    QSignalSpy sourceReady(mPlayListProxyModel, &MediaPlayListProxyModel::gaplessNextSourceReady);

    mPlayListProxyModel->prepareGaplessNextSource();
    QCOMPARE(sourceReady.size(), 0);

    mPlayListProxyModel->removeRow(1);
    mPlayListProxyModel->prepareGaplessNextSource();
    QCOMPARE(sourceReady.size(), 1);
    QCOMPARE(sourceReady.first().first().toUrl(), nextFileUrl);
}

QTEST_GUILESS_MAIN(MediaPlayListProxyModelTest)

#include "moc_mediaplaylistproxymodeltest.cpp"
