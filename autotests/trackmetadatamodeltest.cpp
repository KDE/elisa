/*
   SPDX-FileCopyrightText: 2018 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "models/trackmetadatamodel.h"
#include "models/trackmetadataproxymodel.h"

#include "databasetestdata.h"

#include <QAbstractItemModelTester>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QThreadPool>

#include <memory>
#include <thread>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <QSignalSpy>
#include <QTest>

constexpr auto trackRowCount = 19;

class TrackMetadataModelTests : public QObject, public DatabaseTestData
{
    Q_OBJECT

public:
    explicit TrackMetadataModelTests(QObject *aParent = nullptr)
        : QObject(aParent)
    {
    }

private Q_SLOTS:

    void initTestCase()
    {
    }

    void loadOneTrackData()
    {
        TrackMetadataModel myModel;
        TrackMetadataProxyModel proxyModel;
        proxyModel.setSourceModel(&myModel);
        QAbstractItemModelTester testModel(&myModel);
        QAbstractItemModelTester testProxyModel(&proxyModel);

        QSignalSpy beginResetSpy(&myModel, &TrackMetadataModel::modelAboutToBeReset);
        QSignalSpy endResetSpy(&myModel, &TrackMetadataModel::modelReset);
        QSignalSpy beginInsertRowsSpy(&myModel, &TrackMetadataModel::rowsAboutToBeInserted);
        QSignalSpy endInsertRowsSpy(&myModel, &TrackMetadataModel::rowsInserted);
        QSignalSpy dataChangedSpy(&myModel, &TrackMetadataModel::dataChanged);
        QSignalSpy beginRemovedRowsSpy(&myModel, &TrackMetadataModel::rowsAboutToBeRemoved);
        QSignalSpy endRemovedRowsSpy(&myModel, &TrackMetadataModel::rowsRemoved);

        QCOMPARE(beginResetSpy.count(), 0);
        QCOMPARE(endResetSpy.count(), 0);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), 0);
        QCOMPARE(proxyModel.rowCount(), 0);

        auto trackData = TrackMetadataModel::TrackDataType{{DataTypes::DatabaseIdRole, 1},
                                                           {DataTypes::TitleRole, QStringLiteral("title")},
                                                           {DataTypes::AlbumRole, QStringLiteral("album")}};
        myModel.trackData(trackData);

        QCOMPARE(beginResetSpy.count(), 1);
        QCOMPARE(endResetSpy.count(), 1);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), trackRowCount);
        QCOMPARE(proxyModel.rowCount(), 2);

        proxyModel.setShowTagsWithNoData(true);
        QCOMPARE(proxyModel.rowCount(), trackRowCount);
    }

    void modifyTrackInDatabase()
    {
        QTemporaryFile databaseFile;
        databaseFile.open();

        qDebug() << "addOneTrackWithoutAlbumArtist" << databaseFile.fileName();

        DatabaseInterface musicDb;

        musicDb.init(QStringLiteral("testDb"), databaseFile.fileName());

        musicDb.insertTracksList(mNewTracks);

        TrackMetadataModel myModel;
        TrackMetadataProxyModel proxyModel;
        proxyModel.setSourceModel(&myModel);
        QAbstractItemModelTester testModel(&myModel);
        QAbstractItemModelTester testProxyModel(&proxyModel);

        QSignalSpy beginResetSpy(&myModel, &TrackMetadataModel::modelAboutToBeReset);
        QSignalSpy endResetSpy(&myModel, &TrackMetadataModel::modelReset);
        QSignalSpy beginInsertRowsSpy(&myModel, &TrackMetadataModel::rowsAboutToBeInserted);
        QSignalSpy endInsertRowsSpy(&myModel, &TrackMetadataModel::rowsInserted);
        QSignalSpy dataChangedSpy(&myModel, &TrackMetadataModel::dataChanged);
        QSignalSpy beginRemovedRowsSpy(&myModel, &TrackMetadataModel::rowsAboutToBeRemoved);
        QSignalSpy endRemovedRowsSpy(&myModel, &TrackMetadataModel::rowsRemoved);

        QCOMPARE(beginResetSpy.count(), 0);
        QCOMPARE(endResetSpy.count(), 0);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), 0);
        QCOMPARE(proxyModel.rowCount(), 0);

        myModel.setDatabase(&musicDb);

        auto trackId = musicDb.trackIdFromFileName(QUrl::fromLocalFile(QStringLiteral("/$1")));

        myModel.initializeByIdAndUrl(ElisaUtils::Track, trackId, QUrl::fromLocalFile(QStringLiteral("/$1")));

        QCOMPARE(beginResetSpy.count(), 1);
        QCOMPARE(endResetSpy.count(), 1);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), trackRowCount);
        QCOMPARE(proxyModel.rowCount(), 12);

        proxyModel.setShowTagsWithNoData(true);
        QCOMPARE(proxyModel.rowCount(), trackRowCount);
        proxyModel.setShowTagsWithNoData(false);

        musicDb.trackHasStartedPlaying(QUrl::fromLocalFile(QStringLiteral("/$2")), QDateTime::currentDateTime());

        QCOMPARE(beginResetSpy.count(), 1);
        QCOMPARE(endResetSpy.count(), 1);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), trackRowCount);
        QCOMPARE(proxyModel.rowCount(), 12);

        proxyModel.setShowTagsWithNoData(true);
        QCOMPARE(proxyModel.rowCount(), trackRowCount);
    }

    void initializeByUrlResetsModelAndClearsDatabaseId()
    {
        TrackMetadataModel myModel;
        TrackMetadataProxyModel proxyModel;
        proxyModel.setSourceModel(&myModel);
        QAbstractItemModelTester testModel(&myModel);
        QAbstractItemModelTester testProxyModel(&proxyModel);

        QSignalSpy beginResetSpy(&myModel, &TrackMetadataModel::modelAboutToBeReset);
        QSignalSpy endResetSpy(&myModel, &TrackMetadataModel::modelReset);
        QSignalSpy databaseIdChangedSpy(&myModel, &TrackMetadataModel::databaseIdChanged);
        QSignalSpy needDataByUrlSpy(&myModel, &TrackMetadataModel::needDataByUrl);

        auto trackData = TrackMetadataModel::TrackDataType{{DataTypes::DatabaseIdRole, 84},
                                                           {DataTypes::TitleRole, QStringLiteral("Duvet")},
                                                           {DataTypes::AlbumRole, QStringLiteral("The Race of a Thousand Camels")}};
        myModel.trackData(trackData);

        QCOMPARE(myModel.databaseId(), 84);
        QCOMPARE(beginResetSpy.count(), 1);
        QCOMPARE(endResetSpy.count(), 1);
        QCOMPARE(databaseIdChangedSpy.count(), 1);
        QCOMPARE(proxyModel.rowCount(), 2);

        const auto nextUrl = QUrl::fromLocalFile(QStringLiteral("/next.mp3"));
        myModel.initializeByUrl(ElisaUtils::Track, nextUrl);

        QCOMPARE(myModel.databaseId(), 0);
        QCOMPARE(beginResetSpy.count(), 2);
        QCOMPARE(endResetSpy.count(), 2);
        QCOMPARE(databaseIdChangedSpy.count(), 2);
        QCOMPARE(proxyModel.rowCount(), 0);
        QCOMPARE(needDataByUrlSpy.count(), 1);

        // Calling initializeByUrl again while empty must not emit another reset or databaseIdChanged
        const auto thirdUrl = QUrl::fromLocalFile(QStringLiteral("/third.mp3"));
        myModel.initializeByUrl(ElisaUtils::Track, thirdUrl);

        QCOMPARE(myModel.databaseId(), 0);
        QCOMPARE(beginResetSpy.count(), 2);
        QCOMPARE(endResetSpy.count(), 2);
        QCOMPARE(databaseIdChangedSpy.count(), 2);
        QCOMPARE(needDataByUrlSpy.count(), 2);
    }

    void fetchesSidecarLyricsForNonIndexedLocalFile()
    {
        auto lyrics = "[00:01.00]Hello from sidecar\n";
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString lrcPath = tempDir.filePath(QStringLiteral("sample.lrc"));
        QFile lrcFile(lrcPath);
        QVERIFY(lrcFile.open(QIODevice::WriteOnly | QIODevice::Text));
        lrcFile.write(lyrics);
        lrcFile.close();

        const QUrl localAudioUrl = QUrl::fromLocalFile(tempDir.filePath(QStringLiteral("sample.mp3")));

        TrackMetadataModel myModel;
        QAbstractItemModelTester testModel(&myModel);
        QSignalSpy lyricsChangedSpy(&myModel, &TrackMetadataModel::lyricsChanged);

        const auto trackData = TrackMetadataModel::TrackDataType{
            {DataTypes::ResourceRole, localAudioUrl},
            {DataTypes::TitleRole, QStringLiteral("Sample")},
        };
        myModel.trackData(trackData);

        QTRY_COMPARE(lyricsChangedSpy.count(), 1);
        QCOMPARE(myModel.lyrics(), QString::fromLocal8Bit(lyrics));
        QCOMPARE(myModel.lyricsLocation(), QStringLiteral("sample.lrc"));
    }

    void destroyingModelWithLyricsLookupInFlightIsSafe()
    {
#ifdef Q_OS_UNIX
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString lrcPath = tempDir.filePath(QStringLiteral("sample.lrc"));
        const QByteArray lrcPathBytes = QFile::encodeName(lrcPath);
        QCOMPARE(::mkfifo(lrcPathBytes.constData(), 0600), 0);

        // Hold the FIFO open read-write so fetchLyrics() opens sample.lrc without blocking
        // and then blocks inside readAll() until we close our descriptor.
        const int fifoFd = ::open(lrcPathBytes.constData(), O_RDWR | O_NONBLOCK);
        QVERIFY(fifoFd >= 0);

        const QUrl localAudioUrl = QUrl::fromLocalFile(tempDir.filePath(QStringLiteral("sample.mp3")));
        auto myModel = std::make_unique<TrackMetadataModel>();
        myModel->trackData(TrackMetadataModel::TrackDataType{{DataTypes::ResourceRole, localAudioUrl}, { DataTypes::TitleRole, QStringLiteral("Sample") }});

        // Give the pool worker a moment to enter readAll() so the future is running.
        QTest::qWait(50);

        // Close the FIFO after 600 ms if ~TrackMetadataModel blocks in waitForFinished(),
        // or immediately once myModel.reset() returns.
        QSemaphore release;
        std::thread releaser([&release, fifoFd]() {
            release.tryAcquire(1, 600);
            ::close(fifoFd);
        });

        QElapsedTimer timer;
        timer.start();
        myModel.reset();
        const qint64 destroyElapsedMs = timer.elapsed();

        release.release();
        releaser.join();

        // Let the in-flight lyrics worker finish; it must not touch the destroyed model.
        QThreadPool::globalInstance()->waitForDone();

        // Destruction must not wait for the worker (previously blocked in waitForFinished).
        QVERIFY2(destroyElapsedMs < 200, qPrintable(QStringLiteral("destructor blocked for %1 ms").arg(destroyElapsedMs)));
#else
        QSKIP("Requires POSIX FIFO");
#endif
    }

    void staleLyricsResultIsIgnoredAfterReinitialization()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        QFile lrcFile(tempDir.filePath(QStringLiteral("sample.lrc")));
        QVERIFY(lrcFile.open(QIODevice::WriteOnly | QIODevice::Text));
        lrcFile.write("[00:01.00]Stale\n");
        lrcFile.close();

        TrackMetadataModel myModel;
        myModel.trackData(TrackMetadataModel::TrackDataType{{DataTypes::ResourceRole, QUrl::fromLocalFile(tempDir.filePath(QStringLiteral("sample.mp3")))},
                                                            {DataTypes::TitleRole, QStringLiteral("Sample")}});
        // switch to another track before the lookup result is delivered
        myModel.initializeByUrl(ElisaUtils::Track, QUrl::fromLocalFile(QStringLiteral("/other.mp3")));

        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(100);

        QVERIFY(myModel.lyrics().isEmpty());
        QVERIFY(myModel.lyricsLocation().isEmpty());
    }

    void supersededLyricsLookupResultIsIgnored()
    {
#ifdef Q_OS_UNIX
        // The first lookup blocks inside readAll() on a FIFO held open by this test.
        QTemporaryDir dirA;
        QVERIFY(dirA.isValid());
        const QString fifoPath = dirA.filePath(QStringLiteral("sample.lrc"));
        const QByteArray fifoPathBytes = QFile::encodeName(fifoPath);
        QCOMPARE(::mkfifo(fifoPathBytes.constData(), 0600), 0);
        const int fifoFd = ::open(fifoPathBytes.constData(), O_RDWR | O_NONBLOCK);
        QVERIFY(fifoFd >= 0);

        TrackMetadataModel myModel;
        myModel.trackData(TrackMetadataModel::TrackDataType{{DataTypes::ResourceRole, QUrl::fromLocalFile(dirA.filePath(QStringLiteral("sample.mp3")))},
                                                            { DataTypes::TitleRole,
                                                              QStringLiteral("A") }});

        // Give the pool worker a moment to enter readAll() so the first lookup is in flight.
        QTest::qWait(50);

        // A second lookup supersedes the first while it is still in flight.
        QTemporaryDir dirB;
        QVERIFY(dirB.isValid());
        QFile lrcFile(dirB.filePath(QStringLiteral("sample.lrc")));
        QVERIFY(lrcFile.open(QIODevice::WriteOnly | QIODevice::Text));
        lrcFile.write("[00:01.00]Second\n");
        lrcFile.close();

        myModel.initializeByUrl(ElisaUtils::Track, QUrl::fromLocalFile(dirB.filePath(QStringLiteral("sample.mp3"))));
        myModel.trackData(TrackMetadataModel::TrackDataType{{DataTypes::ResourceRole, QUrl::fromLocalFile(dirB.filePath(QStringLiteral("sample.mp3")))},
                                                            { DataTypes::TitleRole,
                                                              QStringLiteral("B") }});

        QTRY_COMPARE(myModel.lyrics(), QStringLiteral("[00:01.00]Second\n"));

        // Let the superseded lookup finish: its result must be ignored.
        ::close(fifoFd);
        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(100);

        QCOMPARE(myModel.lyrics(), QStringLiteral("[00:01.00]Second\n"));
        QCOMPARE(myModel.lyricsLocation(), QStringLiteral("sample.lrc"));
#else
        QSKIP("Requires POSIX FIFO");
#endif
    }
};

QTEST_GUILESS_MAIN(TrackMetadataModelTests)

#include "trackmetadatamodeltest.moc"
