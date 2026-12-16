/*
   SPDX-FileCopyrightText: 2018 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "models/trackmetadatamodel.h"
#include "models/editabletrackmetadatamodel.h"
#include "models/trackmetadataproxymodel.h"

#include "databasetestdata.h"
#include "faketrackresolver.h"
#include "track/database/databasetrack.h"
#include "track/database/databasetrackbridge.h"
#include "track/database/databasetrackprovider.h"
#include "track/database/radiotrack.h"
#include "track/file/filetrack.h"
#include "track/trackresolver.h"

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

class TestTrackMetadataModel : public TrackMetadataModel
{
public:
    using TrackMetadataModel::TrackMetadataModel;

    [[nodiscard]] int rowForRole(DataTypes::ColumnsRoles role) const
    {
        for (int row = 0; row < rowCount(); ++row) {
            if (trackKey(row) == role) {
                return row;
            }
        }
        return -1;
    }
};

class TestEditableTrackMetadataModel : public EditableTrackMetadataModel
{
public:
    using EditableTrackMetadataModel::EditableTrackMetadataModel;

    [[nodiscard]] int rowForRole(DataTypes::ColumnsRoles role) const
    {
        for (int row = 0; row < rowCount(); ++row) {
            if (trackKey(row) == role) {
                return row;
            }
        }
        return -1;
    }
};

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

        auto trackData = TrackMetadataModel::TrackDataType{{DataTypes::TitleRole, QStringLiteral("title")}, {DataTypes::AlbumRole, QStringLiteral("album")}};
        myModel.initializeWithTrack(std::make_shared<DatabaseTrack>(1, trackData));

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

        TrackResolver resolver;
        DatabaseTrackBridge bridge(&musicDb);
        auto *dbProvider = new DatabaseTrackProvider(&bridge, &resolver.notifier(), &resolver);
        resolver.registerProvider(dbProvider);

        TestTrackMetadataModel myModel;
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

        myModel.setTrackResolver(&resolver);

        auto trackId = musicDb.trackIdFromFileName(QUrl::fromLocalFile(QStringLiteral("/$1")));

        myModel.initializeByIdAndUrl(ElisaUtils::Track, trackId, QUrl::fromLocalFile(QStringLiteral("/$1")));

        QTRY_COMPARE(beginResetSpy.count(), 1);
        QCOMPARE(endResetSpy.count(), 1);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), trackRowCount);
        QCOMPARE(myModel.databaseId(), trackId);

        const QList<DataTypes::ColumnsRoles> populatedRoles = {
            DataTypes::TitleRole,
            DataTypes::ArtistRole,
            DataTypes::AlbumRole,
            DataTypes::AlbumArtistRole,
            DataTypes::TrackNumberRole,
            DataTypes::DiscNumberRole,
            DataTypes::RatingRole,
            DataTypes::GenreRole,
            DataTypes::LyricistRole,
            DataTypes::ComposerRole,
            DataTypes::PlayCounter,
        };
        // Zero/unknown duration is intentionally omitted from populated fields
        const QList<DataTypes::ColumnsRoles> emptyRoles = {
            DataTypes::DurationRole,
            DataTypes::CommentRole,
            DataTypes::YearRole,
            DataTypes::ChannelsRole,
            DataTypes::BitRateRole,
            DataTypes::SampleRateRole,
            DataTypes::LastPlayDate,
            DataTypes::LyricsRole,
        };
        auto verifyFieldPresence = [&]() {
            QCOMPARE(proxyModel.rowCount(), populatedRoles.size());
            for (const auto role : populatedRoles) {
                const int row = myModel.rowForRole(role);
                QVERIFY2(row >= 0, qPrintable(QString::number(static_cast<int>(role))));
                QVERIFY2(myModel.data(myModel.index(row, 0), TrackMetadataModel::HasDataRole).toBool(), qPrintable(QString::number(static_cast<int>(role))));
            }
            for (const auto role : emptyRoles) {
                const int row = myModel.rowForRole(role);
                QVERIFY2(row >= 0, qPrintable(QString::number(static_cast<int>(role))));
                QVERIFY2(!myModel.data(myModel.index(row, 0), TrackMetadataModel::HasDataRole).toBool(), qPrintable(QString::number(static_cast<int>(role))));
            }
        };
        verifyFieldPresence();

        proxyModel.setShowTagsWithNoData(true);
        QCOMPARE(proxyModel.rowCount(), trackRowCount);
        proxyModel.setShowTagsWithNoData(false);

        musicDb.trackHasStartedPlaying(QUrl::fromLocalFile(QStringLiteral("/$2")), QDateTime::currentDateTime());
        QCoreApplication::processEvents();

        QCOMPARE(beginResetSpy.count(), 1);
        QCOMPARE(endResetSpy.count(), 1);
        QCOMPARE(beginInsertRowsSpy.count(), 0);
        QCOMPARE(endInsertRowsSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(beginRemovedRowsSpy.count(), 0);
        QCOMPARE(endRemovedRowsSpy.count(), 0);
        QCOMPARE(myModel.rowCount(), trackRowCount);
        verifyFieldPresence();

        proxyModel.setShowTagsWithNoData(true);
        QCOMPARE(proxyModel.rowCount(), trackRowCount);
    }

    void initializeByUrlResetsModelAndClearsDatabaseId()
    {
        FakeTrackResolver resolver;
        TrackMetadataModel myModel;
        myModel.setTrackResolver(&resolver);
        TrackMetadataProxyModel proxyModel;
        proxyModel.setSourceModel(&myModel);
        QAbstractItemModelTester testModel(&myModel);
        QAbstractItemModelTester testProxyModel(&proxyModel);

        QSignalSpy beginResetSpy(&myModel, &TrackMetadataModel::modelAboutToBeReset);
        QSignalSpy endResetSpy(&myModel, &TrackMetadataModel::modelReset);
        QSignalSpy databaseIdChangedSpy(&myModel, &TrackMetadataModel::databaseIdChanged);

        auto trackData = TrackMetadataModel::TrackDataType{{DataTypes::TitleRole, QStringLiteral("Duvet")},
                                                           {DataTypes::AlbumRole, QStringLiteral("The Race of a Thousand Camels")}};
        myModel.initializeWithTrack(std::make_shared<DatabaseTrack>(84, trackData));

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

        // Calling initializeByUrl again while empty must not emit another reset or databaseIdChanged
        const auto thirdUrl = QUrl::fromLocalFile(QStringLiteral("/third.mp3"));
        myModel.initializeByUrl(ElisaUtils::Track, thirdUrl);

        QCOMPARE(myModel.databaseId(), 0);
        QCOMPARE(beginResetSpy.count(), 2);
        QCOMPARE(endResetSpy.count(), 2);
        QCOMPARE(databaseIdChangedSpy.count(), 2);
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

        myModel.initializeWithTrack(std::make_shared<FileTrack>(localAudioUrl, QStringLiteral("Sample")));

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
        myModel->initializeWithTrack(std::make_shared<FileTrack>(localAudioUrl, QStringLiteral("Sample")));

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
        myModel.initializeWithTrack(std::make_shared<FileTrack>(QUrl::fromLocalFile(tempDir.filePath(QStringLiteral("sample.mp3"))), QStringLiteral("Sample")));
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
        myModel.initializeWithTrack(std::make_shared<FileTrack>(QUrl::fromLocalFile(dirA.filePath(QStringLiteral("sample.mp3"))), QStringLiteral("A")));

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
        myModel.initializeWithTrack(std::make_shared<FileTrack>(QUrl::fromLocalFile(dirB.filePath(QStringLiteral("sample.mp3"))), QStringLiteral("B")));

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

    void tracksChangedAndReplacedUpdateModel()
    {
        class CapturingResolver : public FakeTrackResolver
        {
        public:
            TrackPtr pendingTrack;

            [[nodiscard]] TrackPtr trackForRestore(const TrackRestoreData &data) override
            {
                pendingTrack = FakeTrackResolver::trackForRestore(data);
                return pendingTrack;
            }
        };

        CapturingResolver resolver;
        TrackMetadataModel myModel;
        myModel.setTrackResolver(&resolver);
        QAbstractItemModelTester testModel(&myModel);

        const QUrl url = QUrl::fromLocalFile(QStringLiteral("/live-track.ogg"));
        myModel.initializeByUrl(ElisaUtils::Track, url);
        QVERIFY(resolver.pendingTrack != nullptr);
        QCOMPARE(myModel.rowCount(), 0);

        auto resolved = std::make_shared<FileTrack>(url, QStringLiteral("Initial Title"), &resolver.notifier());
        resolver.notifier().notifyReplaced(resolver.pendingTrack, resolved);
        QCOMPARE(myModel.rowCount(), trackRowCount);
        QCOMPARE(myModel.data(myModel.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("Initial Title"));
        QCOMPARE(myModel.canModifyMetadata(), true);
        QCOMPARE(myModel.hasLocalFile(), true);
        QCOMPARE(myModel.canAddMoreMetadata(), true);
        QCOMPARE(myModel.showFormImage(), true);
        QCOMPARE(myModel.canDelete(), false);

        DataTypes::TrackDataType updated;
        updated[DataTypes::ResourceRole] = url;
        updated[DataTypes::TitleRole] = QStringLiteral("Updated Title");
        resolved->setMetadata(updated);
        QCOMPARE(myModel.data(myModel.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("Updated Title"));

        // Radio track reports stream capabilities (editable & deletable, no local file/form-image/add-tags)
        const QUrl radioUrl(QStringLiteral("https://example.com/stream"));
        myModel.initializeByUrl(ElisaUtils::Radio, radioUrl);
        DataTypes::TrackDataType radioMeta;
        radioMeta[DataTypes::ResourceRole] = radioUrl;
        radioMeta[DataTypes::TitleRole] = QStringLiteral("Station");
        auto radio = std::make_shared<RadioTrack>(radioMeta, 7, &resolver.notifier());
        resolver.notifier().notifyReplaced(resolver.pendingTrack, radio);
        QCOMPARE(myModel.canModifyMetadata(), true);
        QCOMPARE(myModel.hasLocalFile(), false);
        QCOMPARE(myModel.canAddMoreMetadata(), false);
        QCOMPARE(myModel.showFormImage(), false);
        QCOMPARE(myModel.canDelete(), true);
    }

    void editableTrackValidation()
    {
        FakeTrackResolver resolver;
        TestEditableTrackMetadataModel model;
        model.setTrackResolver(&resolver);
        QAbstractItemModelTester testModel(&model);

        // Local FLAC DatabaseTrack: editing title stays valid (no bogus "Invalid URL.")
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QUrl flacUrl = QUrl::fromLocalFile(tempDir.filePath(QStringLiteral("song.flac")));
        DataTypes::TrackDataType trackMeta;
        trackMeta[DataTypes::ResourceRole] = flacUrl;
        trackMeta[DataTypes::TitleRole] = QStringLiteral("Original Title");
        trackMeta[DataTypes::ArtistRole] = QStringLiteral("Artist");
        auto dbTrack = std::make_shared<DatabaseTrack>(10, trackMeta, &resolver.notifier());

        model.initializeWithTrack(dbTrack);
        const int titleRow = model.rowForRole(DataTypes::TitleRole);
        const int durationRow = model.rowForRole(DataTypes::DurationRole);
        QVERIFY(titleRow >= 0);
        QVERIFY(durationRow >= 0);
        QVERIFY(model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());
        QCOMPARE(model.data(model.index(titleRow, 0), EditableTrackMetadataModel::ReadOnlyRole).toBool(), false);
        QCOMPARE(model.data(model.index(titleRow, 0), EditableTrackMetadataModel::RemovableFieldRole).toBool(), true);
        // Duration is read-only and non-removable
        QCOMPARE(model.data(model.index(durationRow, 0), EditableTrackMetadataModel::ReadOnlyRole).toBool(), true);
        QCOMPARE(model.data(model.index(durationRow, 0), EditableTrackMetadataModel::RemovableFieldRole).toBool(), false);

        QVERIFY(model.setData(model.index(titleRow, 0), QStringLiteral("Edited Title"), Qt::EditRole));
        QVERIFY(model.isDirty());
        QVERIFY(model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());

        // Background tracksChanged while dirty must NOT clobber unsaved edits
        DataTypes::TrackDataType bgUpdate = trackMeta;
        bgUpdate[DataTypes::TitleRole] = QStringLiteral("Background Rescan Title");
        dbTrack->setMetadata(bgUpdate);
        QCOMPARE(model.data(model.index(titleRow, 0), Qt::DisplayRole).toString(), QStringLiteral("Edited Title"));

        // Invalid index must safely return an empty QVariant
        QVERIFY(!model.data(QModelIndex{}, EditableTrackMetadataModel::ReadOnlyRole).isValid());
        QVERIFY(!model.data(QModelIndex{}, Qt::DisplayRole).isValid());

        // Clearing title reports "Empty title." and saveData() refuses to persist invalid data
        QSignalSpy saveSpy(&model, &EditableTrackMetadataModel::saveTrackModified);
        QVERIFY(model.setData(model.index(titleRow, 0), QString{}, Qt::EditRole));
        QVERIFY(!model.isDataValid());
        QCOMPARE(model.errorMessage(), QStringLiteral("Empty title."));
        model.saveData();
        QCOMPARE(saveSpy.count(), 0);
        QVERIFY(model.isDirty());

        QVERIFY(model.setData(model.index(titleRow, 0), QStringLiteral("Restored Title"), Qt::EditRole));
        QVERIFY(model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());

        // Re-initializing the model must clear isDirty so new tracks aren't stuck dirty
        QFile lrcFile(tempDir.filePath(QStringLiteral("sidecar.lrc")));
        QVERIFY(lrcFile.open(QIODevice::WriteOnly | QIODevice::Text));
        lrcFile.write("[00:01.00]Lyrics\n");
        lrcFile.close();
        auto fileTrack = std::make_shared<FileTrack>(QUrl::fromLocalFile(tempDir.filePath(QStringLiteral("sidecar.mp3"))), QStringLiteral("Sidecar"));
        model.initializeWithTrack(fileTrack);
        QVERIFY(!model.isDirty());
        const int lyricsRow = model.rowForRole(DataTypes::LyricsRole);
        QVERIFY(lyricsRow >= 0);
        QTRY_COMPARE(model.lyricsLocation(), QStringLiteral("sidecar.lrc"));
        QCOMPARE(model.data(model.index(lyricsRow, 0), EditableTrackMetadataModel::ReadOnlyRole).toBool(), true);

        // New radio: unsaved RadioTrack, canDelete == false, validates URL and title
        model.initializeForNewRadio();
        const int radioTitleRow = model.rowForRole(DataTypes::TitleRole);
        const int radioUrlRow = model.rowForRole(DataTypes::ResourceRole);
        QVERIFY(radioTitleRow >= 0);
        QVERIFY(radioUrlRow >= 0);
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.canDelete(), false);
        QCOMPARE(model.canModifyMetadata(), true);
        QVERIFY(!model.isDataValid());
        QCOMPARE(model.errorMessage(), QStringLiteral("Invalid URL."));
        QCOMPARE(model.data(model.index(radioTitleRow, 0), EditableTrackMetadataModel::ReadOnlyRole).toBool(), false);
        QCOMPARE(model.data(model.index(radioTitleRow, 0), EditableTrackMetadataModel::RemovableFieldRole).toBool(), false);
        QCOMPARE(model.data(model.index(radioUrlRow, 0), EditableTrackMetadataModel::ReadOnlyRole).toBool(), false);

        // Setting only title still reports Invalid URL
        QVERIFY(model.setData(model.index(radioTitleRow, 0), QStringLiteral("My Station"), Qt::EditRole));
        QVERIFY(!model.isDataValid());
        QCOMPARE(model.errorMessage(), QStringLiteral("Invalid URL."));

        // Setting a valid stream URL makes it valid and allows saveData()
        QVERIFY(model.setData(model.index(radioUrlRow, 0), QStringLiteral("https://radio.example.com/stream"), Qt::EditRole));
        QVERIFY(model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());
        model.saveData();
        QCOMPARE(saveSpy.count(), 1);
        QVERIFY(!model.isDirty());
    }

    void testStaleValidityClearedAndDirtyReplacementRefreshesCapabilities()
    {
        FakeTrackResolver resolver;
        TestEditableTrackMetadataModel model;
        model.setTrackResolver(&resolver);

        DataTypes::TrackDataType trackMeta;
        trackMeta[DataTypes::ResourceRole] = QUrl::fromLocalFile(QStringLiteral("/tmp/valid.flac"));
        trackMeta[DataTypes::TitleRole] = QStringLiteral("Valid Title");
        auto dbTrack = std::make_shared<DatabaseTrack>(42, trackMeta, &resolver.notifier());
        model.initializeWithTrack(dbTrack);
        QVERIFY(model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());

        // Clearing the model (e.g. null track or unresolved track) resets validity and emits signals
        QSignalSpy validSpy(&model, &EditableTrackMetadataModel::isDataValidChanged);
        QSignalSpy errorSpy(&model, &EditableTrackMetadataModel::errorMessageChanged);
        model.initializeWithTrack(nullptr);
        QVERIFY(!model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());
        QCOMPARE(validSpy.count(), 1);
        QCOMPARE(errorSpy.count(), 0);

        // Make an invalid edit on a track, then clear: errorMessage must reset and emit errorMessageChanged
        model.initializeWithTrack(dbTrack);
        const int titleRow = model.rowForRole(DataTypes::TitleRole);
        QVERIFY(model.setData(model.index(titleRow, 0), QString{}, Qt::EditRole));
        QVERIFY(!model.isDataValid());
        QCOMPARE(model.errorMessage(), QStringLiteral("Empty title."));

        validSpy.clear();
        errorSpy.clear();
        model.initializeWithTrack(nullptr);
        QVERIFY(!model.isDataValid());
        QVERIFY(model.errorMessage().isEmpty());
        QCOMPARE(errorSpy.count(), 1);

        // Replacement while dirty preserves draft and refreshes capabilities
        DataTypes::TrackDataType radioMeta;
        radioMeta[DataTypes::ResourceRole] = QUrl(QStringLiteral("https://radio.example.com/live"));
        radioMeta[DataTypes::TitleRole] = QStringLiteral("Ad-hoc Radio");
        auto unsavedRadio = std::make_shared<RadioTrack>(radioMeta, std::nullopt, &resolver.notifier());
        auto savedRadio = std::make_shared<RadioTrack>(radioMeta, qulonglong{99}, &resolver.notifier());

        model.initializeWithTrack(unsavedRadio);
        QCOMPARE(model.canDelete(), false);
        const int radioTitleRow = model.rowForRole(DataTypes::TitleRole);
        QVERIFY(model.setData(model.index(radioTitleRow, 0), QStringLiteral("Unsaved User Edit"), Qt::EditRole));
        QVERIFY(model.isDirty());

        QSignalSpy capSpy(&model, &TrackMetadataModel::trackCapabilitiesChanged);
        resolver.notifier().notifyReplaced(unsavedRadio, savedRadio);
        QVERIFY(model.isDirty());
        QCOMPARE(model.data(model.index(radioTitleRow, 0), Qt::DisplayRole).toString(), QStringLiteral("Unsaved User Edit"));
        QCOMPARE(model.canDelete(), true);
        QVERIFY(capSpy.count() >= 1);
    }

    void testRemoteDatabaseTrackReadOnlyAndOtherTrackUpdatesIgnored()
    {
        FakeTrackResolver resolver;
        TestEditableTrackMetadataModel model;
        model.setTrackResolver(&resolver);

        DataTypes::TrackDataType remoteMeta;
        remoteMeta[DataTypes::ResourceRole] = QUrl(QStringLiteral("smb://nas.local/music/song.flac"));
        remoteMeta[DataTypes::TitleRole] = QStringLiteral("Remote Song");
        auto remoteTrack = std::make_shared<DatabaseTrack>(50, remoteMeta, &resolver.notifier());

        model.initializeWithTrack(remoteTrack);
        QCOMPARE(model.canModifyMetadata(), false);
        QCOMPARE(model.canAddMoreMetadata(), false);
        QCOMPARE(model.hasLocalFile(), false);
        const int titleRow = model.rowForRole(DataTypes::TitleRole);
        QVERIFY(titleRow >= 0);
        QCOMPARE(model.data(model.index(titleRow, 0), EditableTrackMetadataModel::ReadOnlyRole).toBool(), true);
        QCOMPARE(model.data(model.index(titleRow, 0), EditableTrackMetadataModel::RemovableFieldRole).toBool(), false);

        // Updates to a different track must not reset EditableTrackMetadataModel
        DataTypes::TrackDataType otherMeta;
        otherMeta[DataTypes::ResourceRole] = QUrl::fromLocalFile(QStringLiteral("/tmp/other.flac"));
        otherMeta[DataTypes::TitleRole] = QStringLiteral("Other Song");
        auto otherTrack = std::make_shared<DatabaseTrack>(51, otherMeta, &resolver.notifier());

        QSignalSpy resetSpy(&model, &TrackMetadataModel::modelReset);
        QSignalSpy dataChangedSpy(&model, &TrackMetadataModel::dataChanged);
        otherMeta[DataTypes::TitleRole] = QStringLiteral("Other Song Renamed");
        otherTrack->setMetadata(otherMeta);
        QCOMPARE(resetSpy.count(), 0);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(model.data(model.index(titleRow, 0), Qt::DisplayRole).toString(), QStringLiteral("Remote Song"));
    }
};

QTEST_GUILESS_MAIN(TrackMetadataModelTests)

#include "trackmetadatamodeltest.moc"
