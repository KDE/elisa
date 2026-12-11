/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "config-upnp-qt.h"
#include "databasetestdata.h"
#include "mediaplaylisttestconfig.h"
#include "mockkiofuse.h"

#include "databaseinterface.h"
#include "datatypes.h"
#include "track/database/databasetrack.h"
#include "track/database/databasetrackbridge.h"
#include "track/database/databasetrackprovider.h"
#include "track/database/radiotrack.h"
#include "track/database/radiotrackprovider.h"
#include "track/file/filetrack.h"
#include "track/file/filetrackprovider.h"
#include "track/pendingcontainertrack.h"
#include "track/track.h"
#include "track/tracknotifier.h"
#include "track/trackprovider.h"
#include "track/trackresolver.h"
#include "track/trackrestoredata.h"
#include "track/unresolvedtrack.h"

#include <QCoreApplication>
#include <QCoroTest>
#include <QFile>
#include <QList>
#include <QMetaObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QThreadPool>
#include <QTime>
#include <QUrl>

#include <chrono>
#include <coroutine>
#include <memory>
#include <utility>

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace
{
class ThreadedDatabaseFixture
{
    Q_DISABLE_COPY_MOVE(ThreadedDatabaseFixture)

public:
    explicit ThreadedDatabaseFixture(const QString &connectionName)
    {
        mDatabase = new DatabaseInterface;
        mDatabase->moveToThread(&mThread);
        mThread.start();

        QMetaObject::invokeMethod(
            mDatabase,
            [db = mDatabase, connectionName]() {
                db->init(connectionName);
            },
            Qt::BlockingQueuedConnection);
    }

    ~ThreadedDatabaseFixture()
    {
        if (mDatabase) {
            QMetaObject::invokeMethod(
                mDatabase,
                [db = mDatabase]() {
                    delete db;
                },
                Qt::BlockingQueuedConnection);
            mDatabase = nullptr;
        }
        mThread.quit();
        mThread.wait();
    }

    [[nodiscard]] DatabaseInterface *database() const
    {
        return mDatabase;
    }

    template<typename Fn>
    auto callSync(Fn &&fn)
    {
        using R = std::invoke_result_t<Fn, DatabaseInterface &>;
        if constexpr (std::is_void_v<R>) {
            QMetaObject::invokeMethod(
                mDatabase,
                [db = mDatabase, f = std::forward<Fn>(fn)]() mutable {
                    f(*db);
                },
                Qt::BlockingQueuedConnection);
        } else {
            R result{};
            QMetaObject::invokeMethod(
                mDatabase,
                [db = mDatabase, f = std::forward<Fn>(fn), &result]() mutable {
                    result = f(*db);
                },
                Qt::BlockingQueuedConnection);
            return result;
        }
    }

    void destroyDatabaseEarly()
    {
        if (!mDatabase) {
            return;
        }
        QMetaObject::invokeMethod(
            mDatabase,
            [db = mDatabase]() {
                delete db;
            },
            Qt::BlockingQueuedConnection);
        mDatabase = nullptr;
    }

private:
    QThread mThread;
    DatabaseInterface *mDatabase = nullptr;
};

struct TestResolverFixture {
    TrackResolver resolver;
    DatabaseTrackProvider *databaseProvider = nullptr;
    RadioTrackProvider *radioProvider = nullptr;
    FileTrackProvider *fileProvider = nullptr;

    explicit TestResolverFixture(DatabaseTrackBridge *bridge)
        : databaseProvider(new DatabaseTrackProvider(bridge, &resolver.notifier(), &resolver))
        , radioProvider(new RadioTrackProvider(bridge, &resolver.notifier(), &resolver))
        , fileProvider(new FileTrackProvider(&resolver.notifier(), &resolver))
    {
        resolver.registerProvider(databaseProvider);
        resolver.registerProvider(radioProvider);
        resolver.registerProvider(fileProvider);
    }
};

class TestTrack final : public Track
{
public:
    TestTrack(QString title, TrackNotifier *notifier)
        : Track(DataTypes::TrackDataType{{DataTypes::TitleRole, std::move(title)}}, notifier)
    {
    }

    [[nodiscard]] ElisaUtils::PlayListEntryType entryType() const override
    {
        return ElisaUtils::Track;
    }
};

class ControllableTrackProvider final : public TrackProvider
{
    struct LookupCall {
        TrackLookupKey key;
        std::optional<LookupResult> result;
        std::coroutine_handle<> continuation;
    };

    struct PendingLookup {
        std::shared_ptr<LookupCall> call;

        [[nodiscard]] bool await_ready() const noexcept
        {
            return false;
        }

        void await_suspend(std::coroutine_handle<> continuation) const noexcept
        {
            call->continuation = continuation;
        }

        LookupResult await_resume() const
        {
            return std::move(*call->result);
        }
    };

public:
    explicit ControllableTrackProvider(TrackNotifier *notifier, QObject *parent = nullptr)
        : TrackProvider(notifier, parent)
    {
    }

    [[nodiscard]] ResolveDecision resolveRestore(const TrackRestoreData &data) override
    {
        QList<TrackLookupKey> candidates;
        TrackMatchCriteria primary;
        primary.title = data.title.isEmpty() ? u"shared-primary"_s : data.title;
        candidates.append(primary);
        candidates.append(TrackUrlKey{.url = data.resourceUrl});
        return DeferredLookup{.candidates = std::move(candidates)};
    }

    [[nodiscard]] QCoro::Task<LookupResult> lookupTrack(TrackLookupKey key) override
    {
        auto call = std::make_shared<LookupCall>();
        call->key = std::move(key);
        mCalls.append(call);
        co_return co_await PendingLookup{std::move(call)};
    }

    [[nodiscard]] qsizetype requestCount() const
    {
        return mCalls.size();
    }

    [[nodiscard]] const TrackLookupKey &requestKey(qsizetype index) const
    {
        return mCalls.at(index)->key;
    }

    void completeRequest(qsizetype index, LookupResult result)
    {
        const auto call = mCalls.at(index);
        call->result.emplace(std::move(result));
        const auto continuation = std::exchange(call->continuation, {});
        if (continuation) {
            continuation.resume();
        }
    }

private:
    QList<std::shared_ptr<LookupCall>> mCalls;
};
} // namespace

class TrackResolverTest : public QObject, public DatabaseTestData
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void cleanup()
    {
        QThreadPool::globalInstance()->waitForDone();
    }

    void testDatabaseProviderCacheDedupAndEviction()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverDbDedup"_s);
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        const qulonglong trackId = dbFixture.callSync([](DatabaseInterface &db) {
            return db.trackIdFromTitleAlbumTrackDiscNumber(u"track2"_s, u"artist1"_s, u"album2"_s, 2, 1);
        });
        QVERIFY(trackId != 0);

        const auto fullTrackData = dbFixture.callSync([trackId](DatabaseInterface &db) {
            return db.trackDataFromDatabaseId(trackId);
        });
        QVERIFY(!fullTrackData.isEmpty());

        QList<TrackReplacement> replacements;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacements](const QList<TrackReplacement> &batch) {
            replacements.append(batch);
        });

        {
            const DataTypes::EntryData browseEntry{fullTrackData, fullTrackData.title(), {}};
            TrackPtr first = resolver.trackForEntry(browseEntry);
            TrackPtr second = resolver.trackForEntry(browseEntry);
            QVERIFY(first != nullptr);
            QCOMPARE(first.get(), second.get());
            QCOMPARE(first->entryType(), ElisaUtils::Track);
            QCOMPARE(first->toRestoreData().providerRestoreId, QString::number(trackId));
            QCOMPARE(fixture.databaseProvider->cachedTrackCount(), 1);

            // Restore by ID resolves asynchronously to the exact same cached DatabaseTrack instance
            TrackRestoreData restoreById;
            restoreById.providerRestoreId = QString::number(trackId);
            restoreById.entryType = ElisaUtils::Track;

            TrackPtr pending = resolver.trackForRestore(restoreById);
            QVERIFY(pending != nullptr);
            QVERIFY(pending != first);
            QVERIFY(!pending->isAvailable());

            QTRY_COMPARE(replacements.size(), 1);
            QCOMPARE(replacements.at(0).oldTrack, pending);
            QCOMPARE(replacements.at(0).newTrack.get(), first.get());
            replacements.clear();
            pending.reset();
            second.reset();

            QCOMPARE(fixture.databaseProvider->cachedTrackCount(), 1);
        }

        // Dropping all strong TrackPtr holders deterministically evicts the weak cache entry
        QCOMPARE(fixture.databaseProvider->cachedTrackCount(), 0);
    }

    void testBridgeLookupsAndExpansions()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverBridgeQueries"_s);
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        DatabaseTrackBridge bridge(dbFixture.database());
        const qulonglong trackId = dbFixture.callSync([](DatabaseInterface &db) {
            return db.trackIdFromTitleAlbumTrackDiscNumber(u"track1"_s, u"artist1"_s, u"album1"_s, 1, 1);
        });
        QVERIFY(trackId != 0);

        const auto trackById = QCoro::waitFor(bridge.lookupTrackById(trackId));
        QVERIFY(trackById.has_value());
        QVERIFY(!trackById->isEmpty());

        const auto missingTrack = QCoro::waitFor(bridge.lookupTrackById(999999));
        QVERIFY(!missingTrack.has_value());
        QCOMPARE(missingTrack.error(), ResolveError::NotFound);

        const auto invalidTrackId = QCoro::waitFor(bridge.lookupTrackById(0));
        QVERIFY(!invalidTrackId.has_value());
        QCOMPARE(invalidTrackId.error(), ResolveError::NotFound);

        const auto trackByUrl = QCoro::waitFor(bridge.lookupTrackByUrl(QUrl::fromLocalFile(u"/$1"_s)));
        QVERIFY(trackByUrl.has_value());
        QVERIFY(!trackByUrl->isEmpty());

        const auto missingTrackUrl = QCoro::waitFor(bridge.lookupTrackByUrl(QUrl::fromLocalFile(u"/missing-track"_s)));
        QVERIFY(!missingTrackUrl.has_value());
        QCOMPARE(missingTrackUrl.error(), ResolveError::NotFound);

        const auto invalidTrackUrl = QCoro::waitFor(bridge.lookupTrackByUrl(QUrl(u"http://["_s)));
        QVERIFY(!invalidTrackUrl.has_value());
        QCOMPARE(invalidTrackUrl.error(), ResolveError::NotFound);

        const auto invalidTrackTags = QCoro::waitFor(bridge.lookupTrackByTags({}));
        QVERIFY(!invalidTrackTags.has_value());
        QCOMPARE(invalidTrackTags.error(), ResolveError::NotFound);

        const auto tracksByArtist = QCoro::waitFor(bridge.expandArtist(u"artist1"_s));
        QVERIFY(tracksByArtist.has_value());
        QVERIFY(!tracksByArtist->isEmpty());

        const auto emptyExpansion = QCoro::waitFor(bridge.expandArtist(u"missing-artist"_s));
        QVERIFY(emptyExpansion.has_value());
        QVERIFY(emptyExpansion->isEmpty());

        const auto invalidAlbum = QCoro::waitFor(bridge.expandAlbum(0));
        QVERIFY(!invalidAlbum.has_value());
        QCOMPARE(invalidAlbum.error(), ResolveError::NotFound);

        const auto invalidArtist = QCoro::waitFor(bridge.expandArtist({}));
        QVERIFY(!invalidArtist.has_value());
        QCOMPARE(invalidArtist.error(), ResolveError::NotFound);

        const auto invalidGenre = QCoro::waitFor(bridge.expandGenre({}));
        QVERIFY(!invalidGenre.has_value());
        QCOMPARE(invalidGenre.error(), ResolveError::NotFound);
    }

    void testBridgeTeardownSafety()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverBridgeTeardown"_s);
        DatabaseTrackBridge bridge(dbFixture.database());

        dbFixture.destroyDatabaseEarly();

        const auto result = QCoro::waitFor(bridge.lookupTrackById(1));
        QVERIFY(!result.has_value());
        QCOMPARE(result.error(), ResolveError::TemporarilyUnavailable);

        const auto expanded = QCoro::waitFor(bridge.expandArtist(u"artist1"_s));
        QVERIFY(!expanded.has_value());
        QCOMPARE(expanded.error(), ResolveError::TemporarilyUnavailable);

        const auto invalidLookup = QCoro::waitFor(bridge.lookupTrackById(0));
        QVERIFY(!invalidLookup.has_value());
        QCOMPARE(invalidLookup.error(), ResolveError::NotFound);

        const auto invalidExpansion = QCoro::waitFor(bridge.expandAlbum(0));
        QVERIFY(!invalidExpansion.has_value());
        QCOMPARE(invalidExpansion.error(), ResolveError::NotFound);
    }

    void testTracksAddedBatchModifyAndRemoval()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverDbEvents"_s);
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        const qulonglong track1Id = dbFixture.callSync([](DatabaseInterface &db) {
            return db.trackIdFromTitleAlbumTrackDiscNumber(u"track1"_s, u"artist1"_s, u"album1"_s, 1, 1);
        });
        const qulonglong track2Id = dbFixture.callSync([](DatabaseInterface &db) {
            return db.trackIdFromTitleAlbumTrackDiscNumber(u"track2"_s, u"artist2"_s, u"album1"_s, 2, 2);
        });
        QVERIFY(track1Id != 0);
        QVERIFY(track2Id != 0);

        const auto track2Data = dbFixture.callSync([track2Id](DatabaseInterface &db) {
            return db.trackDataFromDatabaseId(track2Id);
        });

        QList<TrackReplacement> replacements;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacements](const QList<TrackReplacement> &batch) {
            replacements.append(batch);
        });

        TrackPtr pending = resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::Track}, {DataTypes::DatabaseIdRole, track1Id}}, {}, {}});
        QVERIFY(pending != nullptr);
        QVERIFY(!pending->isAvailable());
        QTRY_COMPARE(replacements.size(), 1);
        QCOMPARE(replacements.constFirst().oldTrack, pending);
        TrackPtr track1 = replacements.constFirst().newTrack;
        TrackPtr track2 = resolver.trackForEntry({track2Data, track2Data.title(), {}});
        QVERIFY(track1 && track2);
        QVERIFY(track1->isAvailable());
        QCOMPARE(track1->displayTitle(), u"track1"_s);
        QCOMPARE(track1->effectiveArtist(), u"artist1"_s);
        QCOMPARE(track1->metadata().album(), u"album1"_s);
        QCOMPARE(track1->metadata().trackNumber(), 1);
        QCOMPARE(track1->metadata().discNumber(), 1);
        QCOMPARE(track1->metadata().resourceURI(), QUrl::fromLocalFile(u"/$1"_s));
        // 1 ms sentinel duration on track1 is normalized to nullopt
        QVERIFY(!track1->effectiveDuration().has_value());
        QCOMPARE(track2->effectiveDuration(), std::optional<std::chrono::milliseconds>{2ms});

        QList<QList<TrackChange>> changeEmissions;
        connect(&resolver.notifier(), &TrackNotifier::tracksChanged, this, [&changeEmissions](const QList<TrackChange> &changes) {
            changeEmissions.append(changes);
        });

        // Modify track1 in DB -> narrow ChangedRoles notification
        DataTypes::TrackDataType modified1{true,
                                           u"$1"_s,
                                           u"0"_s,
                                           u"track1"_s,
                                           u"artist1"_s,
                                           u"album1"_s,
                                           u"Various Artists"_s,
                                           7,
                                           3,
                                           QTime::fromMSecsSinceStartOfDay(1500),
                                           QUrl::fromLocalFile(u"/$1"_s),
                                           QDateTime::fromMSecsSinceEpoch(100),
                                           QUrl::fromLocalFile(u"album1"_s),
                                           5,
                                           false,
                                           u"genre1"_s,
                                           u"composer1"_s,
                                           u"lyricist1"_s,
                                           false};
        dbFixture.callSync([&modified1](DatabaseInterface &db) {
            db.insertTracksList({modified1});
        });

        QTRY_COMPARE(changeEmissions.size(), 1);
        QCOMPARE(changeEmissions.at(0).size(), 1);
        QCOMPARE(changeEmissions.at(0).at(0).track, track1);
        QVERIFY(changeEmissions.at(0).at(0).roles.contains(DataTypes::TrackNumberRole));
        QVERIFY(changeEmissions.at(0).at(0).roles.contains(DataTypes::DurationRole));
        QVERIFY(changeEmissions.at(0).at(0).roles.contains(DataTypes::StringDurationRole));
        QCOMPARE(track1->metadata().trackNumber(), 7);
        QCOMPARE(track1->metadata().discNumber(), 3);
        QCOMPARE(track1->effectiveDuration(), std::optional<std::chrono::milliseconds>{1500ms});

        // Batched tracksAdded emission updates multiple cached tracks in a single coalesced signal
        changeEmissions.clear();
        auto batch1 = dbFixture.callSync([track1Id](DatabaseInterface &db) {
            return db.trackDataFromDatabaseId(track1Id);
        });
        batch1[DataTypes::DatabaseIdRole] = track1Id;
        batch1[DataTypes::TitleRole] = u"Batch Title 1"_s;
        DataTypes::TrackDataType batch2 = track2Data;
        batch2[DataTypes::DatabaseIdRole] = track2Id;
        batch2[DataTypes::TitleRole] = u"Batch Title 2"_s;
        Q_EMIT bridge.tracksAdded({batch1, batch2});

        QCOMPARE(changeEmissions.size(), 1);
        QCOMPARE(changeEmissions.at(0).size(), 2);
        QCOMPARE(track1->displayTitle(), u"Batch Title 1"_s);
        QCOMPARE(track2->displayTitle(), u"Batch Title 2"_s);

        // Removing track1 marks it unavailable while retaining all metadata
        changeEmissions.clear();
        dbFixture.callSync([](DatabaseInterface &db) {
            db.removeTracksList({QUrl::fromLocalFile(u"/$1"_s)});
        });

        QTRY_VERIFY(!track1->isAvailable());
        QVERIFY(!track1->unavailableReason().isEmpty());
        QCOMPARE(track1->displayTitle(), u"Batch Title 1"_s);
        QCOMPARE(track1->effectiveArtist(), u"artist1"_s);
        QCOMPARE(track1->metadata().album(), u"album1"_s);
        QCOMPARE(track1->metadata().trackNumber(), 7);
        QCOMPARE(track1->metadata().discNumber(), 3);
        QCOMPARE(track1->metadata().resourceURI(), QUrl::fromLocalFile(u"/$1"_s));
        QVERIFY(track2->isAvailable());

        // Bulk clearData() propagates cleanedDatabase and marks remaining live cached tracks unavailable
        dbFixture.callSync([](DatabaseInterface &db) {
            db.clearData();
        });
        QTRY_VERIFY(!track2->isAvailable());
        QVERIFY(!track2->unavailableReason().isEmpty());
    }

    void testPendingRegistryPruningAndLateBatchResolution()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverPending"_s);
        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        // Expired unresolved tracks are pruned cleanly
        {
            TrackRestoreData ephemeral;
            ephemeral.title = u"ephemeral"_s;
            ephemeral.artist = u"nobody"_s;
            ephemeral.entryType = ElisaUtils::Track;
            TrackPtr temp = resolver.trackForRestore(ephemeral);
            QVERIFY(temp != nullptr);
            QCOMPARE(resolver.pendingKeyCount(), 1);
        }
        resolver.prunePending();
        QCOMPARE(resolver.pendingKeyCount(), 0);

        // Restore two duplicate 7-element tag entries + one URL entry before DB is populated
        const auto legacySevenA = TrackRestoreData::fromStringList({{}, u"track3"_s, u"artist3"_s, u"album1"_s, u"3"_s, u"3"_s, {}});
        QVERIFY(legacySevenA.has_value());
        TrackPtr dupTag1 = resolver.trackForRestore(*legacySevenA);
        TrackPtr dupTag2 = resolver.trackForRestore(*legacySevenA);

        TrackRestoreData urlRestore;
        urlRestore.title = u"track1"_s;
        urlRestore.entryType = ElisaUtils::Track;
        urlRestore.resourceUrl = QUrl::fromLocalFile(u"/$1"_s);
        TrackPtr byUrl = resolver.trackForRestore(urlRestore);

        // Buffer runtime duration on byUrl (whose DB fixture duration is the 1 ms sentinel -> nullopt)
        byUrl->setRuntimeDuration(184000ms);
        resolver.setActiveTrack(byUrl);

        // Wait for initial cold-DB lookup to settle ("Track not found"), still waiting in mPendingByKey
        QTRY_VERIFY(!byUrl->unavailableReason().isEmpty());
        QVERIFY(!dupTag1->isAvailable());
        QCOMPARE(resolver.pendingKeyCount(), 2);
        QCOMPARE(replacementBatches.size(), 0);

        // Late tracksAdded batch resolves all three waiting UnresolvedTracks in one batched emission
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        QTRY_COMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.at(0).size(), 3);

        TrackPtr resolvedDup1;
        TrackPtr resolvedDup2;
        TrackPtr resolvedByUrl;
        for (const auto &rep : replacementBatches.at(0)) {
            if (rep.oldTrack == dupTag1) {
                resolvedDup1 = rep.newTrack;
            } else if (rep.oldTrack == dupTag2) {
                resolvedDup2 = rep.newTrack;
            } else if (rep.oldTrack == byUrl) {
                resolvedByUrl = rep.newTrack;
            }
        }

        QVERIFY(resolvedDup1 && resolvedDup2 && resolvedByUrl);
        // Duplicate restored rows resolve to the exact same 1:1 DatabaseTrack pointer
        QCOMPARE(resolvedDup1.get(), resolvedDup2.get());
        QVERIFY(resolvedDup1->isAvailable());
        QCOMPARE(resolvedDup1->displayTitle(), u"track3"_s);
        QCOMPARE(resolvedDup1->effectiveArtist(), u"artist3"_s);
        QCOMPARE(resolvedDup1->metadata().album(), u"album1"_s);
        QCOMPARE(resolvedDup1->metadata().trackNumber(), 3);
        QCOMPARE(resolvedDup1->metadata().discNumber(), 3);
        QCOMPARE(resolvedDup1->metadata().resourceURI(), QUrl::fromLocalFile(u"/$3"_s));
        QCOMPARE(resolvedDup1->effectiveDuration(), std::optional<std::chrono::milliseconds>{3ms});

        // Buffered runtime duration replayed onto resolved track, and activeTrack forwarded automatically
        QVERIFY(resolvedByUrl->isAvailable());
        QCOMPARE(resolvedByUrl->effectiveDuration(), std::optional<std::chrono::milliseconds>{184000ms});
        QCOMPARE(resolver.activeTrack().get(), resolvedByUrl.get());
        QCOMPARE(resolver.pendingKeyCount(), 0);

        dbFixture.callSync([](DatabaseInterface &db) {
            db.removeTracksList({QUrl::fromLocalFile(u"/$3"_s)});
        });
        QTRY_VERIFY(!resolvedDup1->isAvailable());
        QVERIFY(!resolvedDup2->isAvailable());
        QCOMPARE(resolvedDup1->displayTitle(), u"track3"_s);
        QVERIFY(resolvedByUrl->isAvailable());
    }

    void testPendingRequestsKeepLateFallbackCandidatesIndependent()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        const auto restoreForUrl = [](const QUrl &url) {
            TrackRestoreData restore;
            restore.entryType = ElisaUtils::Track;
            restore.resourceUrl = url;
            return restore;
        };

        TrackMatchCriteria primaryCriteria;
        primaryCriteria.title = u"shared-primary"_s;
        const TrackLookupKey primary = primaryCriteria;
        const QUrl firstUrl(u"file:///first-fallback"_s);
        const QUrl secondUrl(u"file:///second-fallback"_s);
        TrackPtr firstPending = resolver.trackForRestore(restoreForUrl(firstUrl));
        QVERIFY(firstPending != nullptr);
        QTRY_COMPARE(provider.requestCount(), 1);
        QVERIFY(provider.requestKey(0) == primary);

        // This request joins the same primary key only after the first lookup has started.
        TrackPtr secondPending = resolver.trackForRestore(restoreForUrl(secondUrl));
        QVERIFY(secondPending != nullptr);
        QCOMPARE(resolver.pendingKeyCount(), 1);
        QTRY_COMPARE(provider.requestCount(), 2);
        QVERIFY(provider.requestKey(1) == primary);

        provider.completeRequest(0, std::unexpected(ResolveError::NotFound));
        provider.completeRequest(1, std::unexpected(ResolveError::NotFound));
        QTRY_COMPARE(provider.requestCount(), 4);
        QVERIFY(provider.requestKey(2) == TrackLookupKey{TrackUrlKey{.url = firstUrl}});
        QVERIFY(provider.requestKey(3) == TrackLookupKey{TrackUrlKey{.url = secondUrl}});

        auto firstResolved = std::make_shared<TestTrack>(u"first"_s, &resolver.notifier());
        auto secondResolved = std::make_shared<TestTrack>(u"second"_s, &resolver.notifier());
        provider.completeRequest(2, firstResolved);
        provider.completeRequest(3, secondResolved);

        QTRY_COMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.constFirst().size(), 2);
        QCOMPARE(replacementBatches.constFirst().at(0).oldTrack, firstPending);
        QCOMPARE(replacementBatches.constFirst().at(0).newTrack, firstResolved);
        QCOMPARE(replacementBatches.constFirst().at(1).oldTrack, secondPending);
        QCOMPARE(replacementBatches.constFirst().at(1).newTrack, secondResolved);
        QCOMPARE(resolver.pendingKeyCount(), 0);
    }

    void testInitialCompletionDrainDoesNotWaitForSlowerLookup()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.resourceUrl = QUrl(u"file:///ready-first"_s);
        TrackPtr firstPending = resolver.trackForRestore(restore);
        restore.resourceUrl = QUrl(u"file:///delayed-second"_s);
        TrackPtr secondPending = resolver.trackForRestore(restore);
        QTRY_COMPARE(provider.requestCount(), 2);

        auto firstResolved = std::make_shared<TestTrack>(u"ready"_s, &resolver.notifier());
        provider.completeRequest(0, firstResolved);
        QTRY_COMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.constFirst().size(), 1);
        QCOMPARE(replacementBatches.constFirst().constFirst().oldTrack, firstPending);
        QCOMPARE(resolver.pendingKeyCount(), 1);

        auto secondResolved = std::make_shared<TestTrack>(u"delayed"_s, &resolver.notifier());
        provider.completeRequest(1, secondResolved);
        QTRY_COMPARE(replacementBatches.size(), 2);
        QCOMPARE(replacementBatches.at(1).size(), 1);
        QCOMPARE(replacementBatches.at(1).constFirst().oldTrack, secondPending);
        QCOMPARE(replacementBatches.at(1).constFirst().newTrack, secondResolved);
    }

    void testReentrantReadyResultSchedulesAnotherDrain()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.resourceUrl = QUrl(u"file:///reentrant-first"_s);
        TrackPtr firstPending = resolver.trackForRestore(restore);
        restore.resourceUrl = QUrl(u"file:///reentrant-second"_s);
        TrackPtr secondPending = resolver.trackForRestore(restore);
        QTRY_COMPARE(provider.requestCount(), 2);

        auto firstResolved = std::make_shared<TestTrack>(u"first"_s, &resolver.notifier());
        auto secondResolved = std::make_shared<TestTrack>(u"second"_s, &resolver.notifier());
        QList<QList<TrackReplacement>> replacementBatches;
        bool completedSecondDuringBatch = false;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
            if (!completedSecondDuringBatch && batch.constFirst().oldTrack == firstPending) {
                completedSecondDuringBatch = true;
                provider.completeRequest(1, secondResolved);
            }
        });

        provider.completeRequest(0, firstResolved);
        QTRY_COMPARE(replacementBatches.size(), 2);
        QVERIFY(completedSecondDuringBatch);
        QCOMPARE(replacementBatches.at(0).size(), 1);
        QCOMPARE(replacementBatches.at(0).constFirst().oldTrack, firstPending);
        QCOMPARE(replacementBatches.at(0).constFirst().newTrack, firstResolved);
        QCOMPARE(replacementBatches.at(1).size(), 1);
        QCOMPARE(replacementBatches.at(1).constFirst().oldTrack, secondPending);
        QCOMPARE(replacementBatches.at(1).constFirst().newTrack, secondResolved);
        QCOMPARE(resolver.pendingKeyCount(), 0);
    }

    void testInitialAndProviderRecheckSuccessOverlap()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.resourceUrl = QUrl(u"file:///overlap-success"_s);
        TrackPtr pending = resolver.trackForRestore(restore);
        QTRY_COMPARE(provider.requestCount(), 1);

        Q_EMIT provider.tracksAvailable();
        QTRY_COMPARE(provider.requestCount(), 2);

        auto initialResult = std::make_shared<TestTrack>(u"initial"_s, &resolver.notifier());
        auto recheckResult = std::make_shared<TestTrack>(u"recheck"_s, &resolver.notifier());
        provider.completeRequest(0, initialResult);
        QTRY_COMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.constFirst().constFirst().newTrack, initialResult);

        provider.completeRequest(1, recheckResult);
        QCoreApplication::processEvents();
        QCOMPARE(replacementBatches.size(), 1);
        QCOMPARE(resolver.pendingKeyCount(), 0);
    }

    void testProviderRecheckRetriesInitialFailure()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.resourceUrl = QUrl(u"file:///retry-after-failure"_s);
        TrackPtr pending = resolver.trackForRestore(restore);
        QTRY_COMPARE(provider.requestCount(), 1);
        provider.completeRequest(0, std::unexpected(ResolveError::NotFound));
        QTRY_COMPARE(provider.requestCount(), 2);
        provider.completeRequest(1, std::unexpected(ResolveError::NotFound));
        QTRY_VERIFY(!pending->unavailableReason().isEmpty());

        Q_EMIT provider.tracksAvailable();
        QTRY_COMPARE(provider.requestCount(), 3);
        auto recheckResult = std::make_shared<TestTrack>(u"retry"_s, &resolver.notifier());
        provider.completeRequest(2, recheckResult);
        QTRY_COMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.constFirst().size(), 1);
        QCOMPARE(replacementBatches.constFirst().constFirst().oldTrack, pending);
        QCOMPARE(replacementBatches.constFirst().constFirst().newTrack, recheckResult);
        QCOMPARE(resolver.pendingKeyCount(), 0);
    }

    void testProviderSuccessDiscardsQueuedInitialFailure()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.resourceUrl = QUrl(u"file:///stale-initial-failure"_s);
        TrackPtr pending = resolver.trackForRestore(restore);
        QTRY_COMPARE(provider.requestCount(), 1);
        Q_EMIT provider.tracksAvailable();
        QTRY_COMPARE(provider.requestCount(), 2);

        provider.completeRequest(0, std::unexpected(ResolveError::NotFound));
        QTRY_COMPARE(provider.requestCount(), 3);
        provider.completeRequest(2, std::unexpected(ResolveError::NotFound));

        auto recheckResult = std::make_shared<TestTrack>(u"recheck wins"_s, &resolver.notifier());
        provider.completeRequest(1, recheckResult);
        QCOMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.constFirst().constFirst().newTrack, recheckResult);

        QCoreApplication::processEvents();
        QCOMPARE(replacementBatches.size(), 1);
        QVERIFY(pending->unavailableReason().isEmpty());
        QCOMPARE(resolver.pendingKeyCount(), 0);
    }

    void testProviderRecheckBatchesIndependentRecords()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<QList<TrackReplacement>> replacementBatches;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacementBatches](const QList<TrackReplacement> &batch) {
            replacementBatches.append(batch);
        });

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.title = u"first-recheck-key"_s;
        restore.resourceUrl = QUrl(u"file:///recheck-first"_s);
        TrackPtr firstPending = resolver.trackForRestore(restore);
        restore.title = u"second-recheck-key"_s;
        restore.resourceUrl = QUrl(u"file:///recheck-second"_s);
        TrackPtr secondPending = resolver.trackForRestore(restore);
        QTRY_COMPARE(provider.requestCount(), 2);

        Q_EMIT provider.tracksAvailable();
        QTRY_COMPARE(provider.requestCount(), 3);
        auto firstResolved = std::make_shared<TestTrack>(u"first recheck"_s, &resolver.notifier());
        auto secondResolved = std::make_shared<TestTrack>(u"second recheck"_s, &resolver.notifier());
        TrackMatchCriteria firstPrimary;
        firstPrimary.title = u"first-recheck-key"_s;
        TrackMatchCriteria secondPrimary;
        secondPrimary.title = u"second-recheck-key"_s;
        const bool firstRecordRecheckedFirst = provider.requestKey(2) == TrackLookupKey{firstPrimary};
        QVERIFY(firstRecordRecheckedFirst || provider.requestKey(2) == TrackLookupKey{secondPrimary});
        provider.completeRequest(2, firstRecordRecheckedFirst ? firstResolved : secondResolved);
        QTRY_COMPARE(provider.requestCount(), 4);
        QCOMPARE(replacementBatches.size(), 0);

        provider.completeRequest(3, firstRecordRecheckedFirst ? secondResolved : firstResolved);
        QTRY_COMPARE(replacementBatches.size(), 1);
        QCOMPARE(replacementBatches.constFirst().size(), 2);
        bool firstReplaced = false;
        bool secondReplaced = false;
        for (const auto &replacement : replacementBatches.constFirst()) {
            if (replacement.oldTrack == firstPending) {
                QCOMPARE(replacement.newTrack, firstResolved);
                firstReplaced = true;
            } else if (replacement.oldTrack == secondPending) {
                QCOMPARE(replacement.newTrack, secondResolved);
                secondReplaced = true;
            }
        }
        QVERIFY(firstReplaced);
        QVERIFY(secondReplaced);

        provider.completeRequest(0, std::make_shared<TestTrack>(u"stale initial first"_s, &resolver.notifier()));
        provider.completeRequest(1, std::make_shared<TestTrack>(u"stale initial second"_s, &resolver.notifier()));
        QCoreApplication::processEvents();
        QCOMPARE(replacementBatches.size(), 1);
    }

    void testPrunedLookupCannotReplaceSameKeyRecreation()
    {
        TrackResolver resolver;
        ControllableTrackProvider provider(&resolver.notifier(), &resolver);
        resolver.registerProvider(&provider);

        QList<TrackReplacement> replacements;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacements](const QList<TrackReplacement> &batch) {
            replacements.append(batch);
        });

        TrackRestoreData restore;
        restore.entryType = ElisaUtils::Track;
        restore.resourceUrl = QUrl(u"file:///recreated-fallback"_s);

        TrackPtr oldPending = resolver.trackForRestore(restore);
        QVERIFY(oldPending != nullptr);
        QTRY_COMPARE(provider.requestCount(), 1);
        oldPending.reset();
        resolver.prunePending();
        QCOMPARE(resolver.pendingKeyCount(), 0);

        TrackPtr recreatedPending = resolver.trackForRestore(restore);
        QVERIFY(recreatedPending != nullptr);
        QTRY_COMPARE(provider.requestCount(), 2);
        QCOMPARE(resolver.pendingKeyCount(), 1);

        auto staleResult = std::make_shared<TestTrack>(u"stale"_s, &resolver.notifier());
        provider.completeRequest(0, staleResult);
        QCOMPARE(replacements.size(), 0);
        QCOMPARE(resolver.pendingKeyCount(), 1);

        auto currentResult = std::make_shared<TestTrack>(u"current"_s, &resolver.notifier());
        provider.completeRequest(1, currentResult);
        QTRY_COMPARE(replacements.size(), 1);
        QCOMPARE(replacements.constFirst().oldTrack, recreatedPending);
        QCOMPARE(replacements.constFirst().newTrack, currentResult);
        QCOMPARE(resolver.pendingKeyCount(), 0);
    }

    void testRadioProviderIcyOverlayAdoptionAndModifiedUrlRestore()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverRadio"_s);
        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        const QUrl oldStreamUrl(u"http://old.example.com:8000/live"_s);
        const QUrl newStreamUrl(u"http://new.example.com:8000/live"_s);

        auto initialRadio = DataTypes::radioTrackData(oldStreamUrl, u"SomaFM Defcon"_s);
        initialRadio[DataTypes::CommentRole] = u"Station Comment"_s;
        dbFixture.callSync([&initialRadio](DatabaseInterface &db) {
            db.insertTracksList({initialRadio});
        });

        const qulonglong radioId = dbFixture.callSync([&oldStreamUrl](DatabaseInterface &db) {
            return db.radioIdFromFileName(oldStreamUrl);
        });
        QVERIFY(radioId != 0);

        // Ad-hoc stream URL matching a saved station adopts its database identity asynchronously
        TrackPtr adhocMatchingSaved =
            resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::Radio}, {DataTypes::ResourceRole, oldStreamUrl}}, {}, {}});
        QVERIFY(adhocMatchingSaved != nullptr);
        QCOMPARE(adhocMatchingSaved->entryType(), ElisaUtils::Radio);
        QVERIFY(adhocMatchingSaved->isLiveStream());
        QVERIFY(adhocMatchingSaved->isAvailable());
        QTRY_COMPARE(adhocMatchingSaved->toRestoreData().providerRestoreId, QString::number(radioId));
        QCOMPARE(adhocMatchingSaved->displayTitle(), u"SomaFM Defcon"_s);

        // Live ICY overlay updates effective/display title non-destructively and clears on active-track switch
        QList<TrackChange> radioChanges;
        connect(&resolver.notifier(), &TrackNotifier::tracksChanged, this, [&radioChanges](const QList<TrackChange> &changes) {
            radioChanges.append(changes);
        });

        resolver.setActiveTrack(adhocMatchingSaved);
        fixture.radioProvider->onLiveStreamMetadataChanged(u"Hackers Theme - Orbital"_s, u"Orbital"_s);

        QCOMPARE(adhocMatchingSaved->displayTitle(), u"Hackers Theme - Orbital"_s);
        QCOMPARE(adhocMatchingSaved->effectiveArtist(), u"Orbital"_s);
        // Stored station metadata & restore data preserve the station name, never the ICY overlay
        QCOMPARE(adhocMatchingSaved->metadata().title(), u"SomaFM Defcon"_s);
        QCOMPARE(adhocMatchingSaved->toRestoreData().title, u"SomaFM Defcon"_s);
        QVERIFY(!radioChanges.isEmpty());
        QVERIFY(radioChanges.last().roles.contains(DataTypes::TitleRole));
        QVERIFY(radioChanges.last().roles.contains(DataTypes::ArtistRole));

        // Empty ICY artist preserves existing station artist if configured, and switching active track clears overlay
        resolver.setActiveTrack(nullptr);
        QCOMPARE(adhocMatchingSaved->displayTitle(), u"SomaFM Defcon"_s);
        QCOMPARE(adhocMatchingSaved->effectiveArtist(), QString{});

        // Modify station URL in DB -> live RadioTrack updates and modified-URL restore by providerRestoreId resolves new URL
        auto modifiedRadio = dbFixture.callSync([radioId](DatabaseInterface &db) {
            return db.radioDataFromDatabaseId(radioId);
        });
        modifiedRadio[DataTypes::ResourceRole] = newStreamUrl;
        dbFixture.callSync([&modifiedRadio](DatabaseInterface &db) {
            db.insertTracksList({modifiedRadio});
        });

        QTRY_COMPARE(adhocMatchingSaved->metadata().resourceURI(), newStreamUrl);

        // Release cache and restore using oldStreamUrl + saved providerRestoreId -> resolves newStreamUrl
        radioChanges.clear();
        adhocMatchingSaved.reset();
        QCOMPARE(fixture.radioProvider->cachedRadioByIdCount(), 0);
        QCOMPARE(fixture.radioProvider->cachedRadioByUrlCount(), 0);

        QList<TrackReplacement> replacements;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacements](const QList<TrackReplacement> &batch) {
            replacements.append(batch);
        });

        TrackRestoreData staleUrlRestore;
        staleUrlRestore.providerRestoreId = QString::number(radioId);
        staleUrlRestore.entryType = ElisaUtils::Radio;
        staleUrlRestore.resourceUrl = oldStreamUrl;

        TrackPtr pendingRadio = resolver.trackForRestore(staleUrlRestore);
        QVERIFY(pendingRadio != nullptr);
        QTRY_COMPARE(replacements.size(), 1);
        TrackPtr restoredRadio = replacements.at(0).newTrack;
        QVERIFY(restoredRadio->isAvailable());
        QCOMPARE(restoredRadio->metadata().resourceURI(), newStreamUrl);
        QCOMPARE(restoredRadio->displayTitle(), u"SomaFM Defcon"_s);

        // Removing the radio from DB and emitting radioRemoved marks it unavailable while keeping station metadata
        dbFixture.callSync([radioId](DatabaseInterface &db) {
            db.removeRadio(radioId);
            Q_EMIT db.radioRemoved(radioId);
        });
        QTRY_VERIFY(!restoredRadio->isAvailable());
        QCOMPARE(restoredRadio->displayTitle(), u"SomaFM Defcon"_s);

        // Saving a brand-new radio station upgrades a live ad-hoc RadioTrack in place via radioAdded
        const QUrl laterSavedUrl(u"http://groove.example.com:8000/salad"_s);
        TrackPtr liveAdhoc =
            resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::Radio}, {DataTypes::ResourceRole, laterSavedUrl}}, u"Temporary Name"_s, {}});
        QVERIFY(liveAdhoc != nullptr);
        QVERIFY(liveAdhoc->toRestoreData().providerRestoreId.isEmpty());

        auto newlySavedRadio = DataTypes::radioTrackData(laterSavedUrl, u"Groove Salad"_s);
        dbFixture.callSync([&newlySavedRadio](DatabaseInterface &db) {
            db.insertTracksList({newlySavedRadio});
        });

        const qulonglong newlySavedId = dbFixture.callSync([&laterSavedUrl](DatabaseInterface &db) {
            return db.radioIdFromFileName(laterSavedUrl);
        });
        QVERIFY(newlySavedId != 0);
        QTRY_COMPARE(liveAdhoc->toRestoreData().providerRestoreId, QString::number(newlySavedId));
        QCOMPARE(liveAdhoc->displayTitle(), u"Groove Salad"_s);
    }

    void testLocalFilePrefersDatabaseAndScansUnindexedAndKioFiles()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverFiles"_s);
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        QList<TrackReplacement> replacements;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacements](const QList<TrackReplacement> &batch) {
            replacements.append(batch);
        });

        // 1. Local file URL present in DatabaseInterface resolves to DatabaseTrack (not FileTrack)
        TrackPtr indexedPending = resolver.trackForEntry({{}, {}, QUrl::fromLocalFile(u"/$2"_s)});
        QVERIFY(indexedPending != nullptr);
        QTRY_COMPARE(replacements.size(), 1);
        TrackPtr indexedResolved = replacements.takeFirst().newTrack;
        QCOMPARE(indexedResolved->entryType(), ElisaUtils::Track);
        QVERIFY(std::dynamic_pointer_cast<DatabaseTrack>(indexedResolved) != nullptr);
        QCOMPARE(indexedResolved->displayTitle(), u"track2"_s);
        QCOMPARE(indexedResolved->effectiveArtist(), u"artist2"_s);

        // 2. Unindexed local sample file resolves via FileTrackProvider coroutine scan on QThreadPool
        const QString samplePath = QStringLiteral(MEDIAPLAYLIST_TESTS_SAMPLE_FILES_PATH) + u"/test.ogg"_s;
        const QUrl sampleUrl = QUrl::fromLocalFile(samplePath);
        QVERIFY(QFile::exists(samplePath));

        TrackPtr unindexedPending = resolver.trackForEntry({{}, {}, sampleUrl});
        QVERIFY(unindexedPending != nullptr);
        QTRY_COMPARE(replacements.size(), 1);
        TrackPtr scannedFile = replacements.takeFirst().newTrack;
        QCOMPARE(scannedFile->entryType(), ElisaUtils::FileName);
        auto concreteFile = std::dynamic_pointer_cast<FileTrack>(scannedFile);
        QVERIFY(concreteFile != nullptr);
        QVERIFY(concreteFile->isAvailable());
        QVERIFY(concreteFile->isScanned());

#if KFFileMetaData_FOUND
        QCOMPARE(concreteFile->displayTitle(), u"Title"_s);
        QCOMPARE(concreteFile->effectiveArtist(), u"Artist"_s);
        QCOMPARE(concreteFile->metadata().album(), u"Test"_s);
        QCOMPARE(concreteFile->effectiveDuration(), std::optional<std::chrono::milliseconds>{1000ms});
#endif

        // Subsequent trackForEntry for the same unindexed file hits the 1:1 FileTrackProvider weak cache
        TrackPtr cachedHit = resolver.trackForEntry({{}, {}, sampleUrl});
        QCOMPARE(cachedHit.get(), scannedFile.get());
        QCOMPARE(fixture.fileProvider->cachedFileCount(), 1);

        cachedHit.reset();
        scannedFile.reset();
        concreteFile.reset();
        QCOMPARE(fixture.fileProvider->cachedFileCount(), 0);

#if QtDBus_FOUND
        // 3. Remote KIO URL mounted through MockKioFuse scans asynchronously off the GUI thread
        ScopedMockKioFuse scopedKioFuse;
        if (!scopedKioFuse.isRegistered) {
            QSKIP("D-Bus session bus unavailable for mock KIOFuse service");
        }

        const QUrl remoteKioUrl(u"sftp://nas.example.com/music/test.ogg"_s);
        scopedKioFuse.setMountMapping(remoteKioUrl.toString(), samplePath);

        TrackPtr kioTrack = resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::FileName}, {DataTypes::ResourceRole, remoteKioUrl}}, {}, {}});
        auto kioFileTrack = std::dynamic_pointer_cast<FileTrack>(kioTrack);
        QVERIFY(kioFileTrack != nullptr);
        QVERIFY(kioFileTrack->isAvailable());
        QCOMPARE(kioFileTrack->metadata().resourceURI(), remoteKioUrl);

        QTRY_VERIFY(kioFileTrack->isScanned());
        QVERIFY(kioFileTrack->isAvailable());
        QCOMPARE(kioFileTrack->metadata().resourceURI(), remoteKioUrl);
#if KFFileMetaData_FOUND
        QCOMPARE(kioFileTrack->displayTitle(), u"Title"_s);
        QCOMPARE(kioFileTrack->effectiveArtist(), u"Artist"_s);
        QCOMPARE(kioFileTrack->metadata().album(), u"Test"_s);
        QCOMPARE(kioFileTrack->effectiveDuration(), std::optional<std::chrono::milliseconds>{1000ms});
#endif
#endif
    }

    void testBatchContainerExpansionAndAlbumTrackWatching()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverContainers"_s);
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        const qulonglong album2Id = dbFixture.callSync([](DatabaseInterface &db) {
            return db.albumIdFromTitleAndArtist(u"album2"_s, u"artist1"_s, u"/"_s);
        });
        const qulonglong album3Id = dbFixture.callSync([](DatabaseInterface &db) {
            return db.albumIdFromTitleAndArtist(u"album3"_s, u"artist2"_s, u"/"_s);
        });
        QVERIFY(album2Id != 0);
        QVERIFY(album3Id != 0);

        // Container entries construct PendingContainerTrack placeholders in State::Loading
        TrackPtr albumPlaceholder =
            resolver.trackForEntry({{{DataTypes::DatabaseIdRole, album2Id}, {DataTypes::ElementTypeRole, ElisaUtils::Album}}, u"album2"_s, {}});
        auto pendingAlbum2 = std::dynamic_pointer_cast<PendingContainerTrack>(albumPlaceholder);
        QVERIFY(pendingAlbum2 != nullptr);
        QCOMPARE(pendingAlbum2->state(), PendingContainerTrack::State::Loading);

        TrackPtr album3Placeholder =
            resolver.trackForEntry({{{DataTypes::DatabaseIdRole, album3Id}, {DataTypes::ElementTypeRole, ElisaUtils::Album}}, u"album3"_s, {}});
        TrackPtr artistPlaceholder = resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, u"artist1"_s, {}});
        TrackPtr genrePlaceholder = resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::Genre}}, u"genre3"_s, {}});
        TrackPtr emptyArtistPlaceholder = resolver.trackForEntry({{{DataTypes::ElementTypeRole, ElisaUtils::Artist}}, u"nonexistent_artist"_s, {}});

        // Concurrent container expansion requests complete cleanly without nested-transaction conflicts
        auto album2Task = resolver.expandContainer(albumPlaceholder->toRestoreData());
        auto album3Task = resolver.expandContainer(album3Placeholder->toRestoreData());
        auto artistTask = resolver.expandContainer(artistPlaceholder->toRestoreData());
        auto genreTask = resolver.expandContainer(genrePlaceholder->toRestoreData());
        auto emptyTask = resolver.expandContainer(emptyArtistPlaceholder->toRestoreData());

        const auto album2Tracks = QCoro::waitFor(std::move(album2Task));
        const auto album3Tracks = QCoro::waitFor(std::move(album3Task));
        const auto artist1Tracks = QCoro::waitFor(std::move(artistTask));
        const auto genre3Tracks = QCoro::waitFor(std::move(genreTask));
        const auto emptyTracks = QCoro::waitFor(std::move(emptyTask));

        QVERIFY(album2Tracks.has_value());
        QVERIFY(album3Tracks.has_value());
        QVERIFY(artist1Tracks.has_value());
        QVERIFY(genre3Tracks.has_value());
        QVERIFY(emptyTracks.has_value());

        QCOMPARE(album2Tracks->size(), 6);
        QCOMPARE(album3Tracks->size(), 3);
        QCOMPARE(artist1Tracks->size(), 7);
        QVERIFY(!genre3Tracks->isEmpty());
        QVERIFY(emptyTracks->isEmpty());

        const QStringList artistTrackPaths{u"/$1"_s, u"/$5"_s, u"/$6"_s, u"/$7"_s, u"/$8"_s, u"/$9"_s, u"/$10"_s};
        for (qsizetype i = 0; i < artistTrackPaths.size(); ++i) {
            QVERIFY(artist1Tracks->at(i)->isAvailable());
            QCOMPARE(artist1Tracks->at(i)->metadata().resourceURI(), QUrl::fromLocalFile(artistTrackPaths.at(i)));
        }

        auto pendingEmpty = std::dynamic_pointer_cast<PendingContainerTrack>(emptyArtistPlaceholder);
        QVERIFY(pendingEmpty != nullptr);
        pendingEmpty->markEmpty();
        QCOMPARE(pendingEmpty->state(), PendingContainerTrack::State::Empty);
        QVERIFY(!pendingEmpty->isAvailable());

        // Overlapping tracks between album2 and artist1 share 1:1 DatabaseTrack instances
        QCOMPARE(album2Tracks->at(0).get(), artist1Tracks->at(1).get());

        // Regression fix (§2.2): album-expanded tracks are registered in DatabaseTrackProvider::mCache
        // and receive subsequent trackModified / trackRemoved updates
        QList<TrackChange> changes;
        connect(&resolver.notifier(), &TrackNotifier::tracksChanged, this, [&changes](const QList<TrackChange> &batch) {
            changes.append(batch);
        });

        DataTypes::TrackDataType updatedAlbum2Track1{true,
                                                     u"$5"_s,
                                                     u"0"_s,
                                                     u"track1 remastered"_s,
                                                     u"artist1"_s,
                                                     u"album2"_s,
                                                     u"artist1"_s,
                                                     1,
                                                     1,
                                                     QTime::fromMSecsSinceStartOfDay(5000),
                                                     QUrl::fromLocalFile(u"/$5"_s),
                                                     QDateTime::fromMSecsSinceEpoch(50),
                                                     QUrl::fromLocalFile(u"album2"_s),
                                                     5,
                                                     true,
                                                     u"genre1"_s,
                                                     u"composer1"_s,
                                                     u"lyricist1"_s,
                                                     true};
        dbFixture.callSync([&updatedAlbum2Track1](DatabaseInterface &db) {
            db.insertTracksList({updatedAlbum2Track1});
        });

        QTRY_COMPARE(album2Tracks->at(0)->displayTitle(), u"track1 remastered"_s);
        QVERIFY(!changes.isEmpty());

        dbFixture.callSync([](DatabaseInterface &db) {
            db.removeTracksList({QUrl::fromLocalFile(u"/$1"_s)});
        });
        QTRY_VERIFY(!artist1Tracks->constFirst()->isAvailable());
        QCOMPARE(artist1Tracks->constFirst()->displayTitle(), u"track1"_s);
        for (qsizetype i = 1; i < artist1Tracks->size(); ++i) {
            QVERIFY(artist1Tracks->at(i)->isAvailable());
        }
    }

    void testAbsentElementTypeStaleIdFallbackAndProviderDestruction()
    {
        ThreadedDatabaseFixture dbFixture(u"testResolverHardening"_s);
        dbFixture.callSync([this](DatabaseInterface &db) {
            db.insertTracksList(mNewTracks);
        });

        DatabaseTrackBridge bridge(dbFixture.database());
        TestResolverFixture fixture(&bridge);
        auto &resolver = fixture.resolver;

        // 1. Entry with absent ElementTypeRole and no URL/ID must not be hijacked as an Album container
        const DataTypes::EntryData titleOnlyEntry{{}, u"Just A Title"_s, {}};
        TrackPtr titleOnly = resolver.trackForEntry(titleOnlyEntry);
        QVERIFY(titleOnly != nullptr);
        QVERIFY(std::dynamic_pointer_cast<PendingContainerTrack>(titleOnly) == nullptr);
        QVERIFY(titleOnly->entryType() != ElisaUtils::Album);

        // 2. Restore with a stale numeric ID immediately falls back to its valid URL on initial lookup
        QList<TrackReplacement> replacements;
        connect(&resolver.notifier(), &TrackNotifier::tracksReplaced, this, [&replacements](const QList<TrackReplacement> &batch) {
            replacements.append(batch);
        });

        TrackRestoreData staleIdRestore;
        staleIdRestore.providerRestoreId = u"999999"_s;
        staleIdRestore.entryType = ElisaUtils::Track;
        staleIdRestore.resourceUrl = QUrl::fromLocalFile(u"/$2"_s);

        TrackPtr pending = resolver.trackForRestore(staleIdRestore);
        QVERIFY(pending != nullptr);
        QTRY_COMPARE(replacements.size(), 1);
        QCOMPARE(replacements.at(0).oldTrack, pending);
        QVERIFY(replacements.at(0).newTrack->isAvailable());
        QCOMPARE(replacements.at(0).newTrack->displayTitle(), u"track2"_s);

        // 3. Destroying a registered provider leaves TrackResolver safe to query and expand
        delete fixture.databaseProvider;
        fixture.databaseProvider = nullptr;

        QVERIFY(!resolver.isContainerType(ElisaUtils::Album));
        TrackRestoreData albumContainer;
        albumContainer.entryType = ElisaUtils::Album;
        albumContainer.providerRestoreId = u"1"_s;
        const auto noProviderExpand = QCoro::waitFor(resolver.expandContainer(albumContainer));
        QVERIFY(!noProviderExpand.has_value());
        QCOMPARE(noProviderExpand.error(), ResolveError::NotFound);
    }
};

QTEST_GUILESS_MAIN(TrackResolverTest)

#include "trackresolvertest.moc"
