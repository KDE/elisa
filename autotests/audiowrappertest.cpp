/*
 * SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>
 * SPDX-License-Identifier: LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
 */

#include "config-upnp-qt.h"

#include "audiowrapper.h"

#include "elisa_settings.h"
#include "manageaudioplayer.h"

#include <chrono>

#include <KLocalizedString>

#include <QSignalSpy>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTest>
#include <QUrl>

using namespace Qt::Literals::StringLiterals;

namespace
{
constexpr auto kTimeout = std::chrono::seconds(2);
constexpr auto kEndOfMediaTimeout = std::chrono::seconds(3);
constexpr auto kSettleWait = std::chrono::milliseconds(150);
constexpr auto kSeekTolerance = std::chrono::milliseconds(200);
constexpr auto kUndoRestoreTolerance = std::chrono::milliseconds(500);

void seekToAndVerify(AudioWrapper &wrapper, qint64 target)
{
    wrapper.seek(target);
    QTRY_COMPARE_LE_WITH_TIMEOUT(std::chrono::milliseconds(qAbs(wrapper.position() - target)), kSeekTolerance, kTimeout);
}

bool hasReloadedSince(const QSignalSpy &statusChangedSpy, int sinceCount)
{
    for (int i = sinceCount; i < statusChangedSpy.count(); ++i) {
        if (statusChangedSpy.at(i).at(0).value<Elisa::MediaStatus>() == Elisa::MediaStatus::LoadedMedia) {
            return true;
        }
    }
    return false;
}
} // namespace

class AudioWrapperTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        KLocalizedString::setApplicationDomain(QByteArrayLiteral("elisa"));
    }

    void constructAndDefaults()
    {
        AudioWrapper wrapper;

        QVERIFY(!wrapper.muted());
        QVERIFY(wrapper.source().isEmpty());
        QCOMPARE(wrapper.status(), Elisa::MediaStatus::NoMedia);
        QCOMPARE(wrapper.playbackState(), Elisa::PlaybackState::StoppedState);
        QCOMPARE(wrapper.error(), Elisa::Error::NoError);
        QVERIFY(!wrapper.seekable());

        // No source loaded: playback controls must be safe no-ops
        wrapper.play();
        wrapper.pause();
        wrapper.stop();
        wrapper.seek(0);
    }

    void playPauseStopCycle()
    {
        AudioWrapper wrapper;
        QSignalSpy playingSpy(&wrapper, &AudioWrapper::playing);
        QSignalSpy pausedSpy(&wrapper, &AudioWrapper::paused);
        QSignalSpy stoppedSpy(&wrapper, &AudioWrapper::stopped);
        QSignalSpy playbackStateChangedSpy(&wrapper, &AudioWrapper::playbackStateChanged);

        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playingSpy.count(), 1, kTimeout);

        wrapper.pause();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PausedState, kTimeout);
        QTRY_COMPARE_EQ_WITH_TIMEOUT(pausedSpy.count(), 1, kTimeout);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        wrapper.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);
        QTRY_COMPARE_EQ_WITH_TIMEOUT(stoppedSpy.count(), 1, kTimeout);

        QCOMPARE(playbackStateChangedSpy.count(), 4);
    }

    void seekDuringPlayback()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.position(), 0, kTimeout);
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.duration(), 0, kTimeout);

        seekToAndVerify(wrapper, wrapper.duration() / 2);

        wrapper.stop();
    }

    void setPositionProperty()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.duration(), 0, kTimeout);

        const qint64 target = wrapper.duration() / 3;
        wrapper.setPosition(target);
        QTRY_COMPARE_LE_WITH_TIMEOUT(std::chrono::milliseconds(qAbs(wrapper.position() - target)), kSeekTolerance, kTimeout);

        wrapper.stop();
    }

    void loadSignals()
    {
        AudioWrapper wrapper;
        QSignalSpy statusChangedSpy(&wrapper, &AudioWrapper::statusChanged);
        QSignalSpy durationChangedSpy(&wrapper, &AudioWrapper::durationChanged);
        QSignalSpy seekableChangedSpy(&wrapper, &AudioWrapper::seekableChanged);

        wrapper.setSource(sTestTrackUrl);
        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        QTRY_COMPARE_GE_WITH_TIMEOUT(durationChangedSpy.count(), 1, kTimeout);
        QVERIFY(wrapper.duration() > 0);

        QTRY_COMPARE_GE_WITH_TIMEOUT(statusChangedSpy.count(), 1, kTimeout);
        QTRY_VERIFY_WITH_TIMEOUT(wrapper.seekable(), kTimeout);
        QTRY_COMPARE_GE_WITH_TIMEOUT(seekableChangedSpy.count(), 1, kTimeout);

        wrapper.stop();
    }

    void positionUpdates()
    {
        AudioWrapper wrapper;
        QSignalSpy positionChangedSpy(&wrapper, &AudioWrapper::positionChanged);
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);
        QTRY_COMPARE_GE_WITH_TIMEOUT(positionChangedSpy.count(), 2, kTimeout);

        wrapper.stop();
    }

    void endOfMedia()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.status(), Elisa::MediaStatus::EndOfMedia, kEndOfMediaTimeout);

        wrapper.setSource(sTestTrackUrl);
        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        wrapper.stop();
    }

    void invalidSource()
    {
        AudioWrapper wrapper;
        QSignalSpy errorChangedSpy(&wrapper, &AudioWrapper::errorChanged);
        QSignalSpy statusChangedSpy(&wrapper, &AudioWrapper::statusChanged);

        wrapper.setSource(QUrl::fromLocalFile(sFixtureDir + u"/does-not-exist.ogg"_s));
        wrapper.play();

        QTRY_VERIFY_WITH_TIMEOUT(wrapper.error() != Elisa::Error::NoError || wrapper.status() == Elisa::MediaStatus::InvalidMedia, kTimeout);
        QVERIFY(errorChangedSpy.count() >= 1 || statusChangedSpy.count() >= 1);
    }

    void multiFormat_data()
    {
        QTest::addColumn<QString>("fileName");

        QTest::newRow("ogg") << u"test.ogg"_s;
        QTest::newRow("mp3") << u"test.mp3"_s;
        QTest::newRow("m4a") << u"test.m4a"_s;
    }

    void multiFormat()
    {
        QFETCH(QString, fileName);

        AudioWrapper wrapper;
        wrapper.setSource(QUrl::fromLocalFile(sFixtureDir + u"/"_s + fileName));

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.duration(), 0, kTimeout);
        QCOMPARE(wrapper.error(), Elisa::Error::NoError);
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.position(), 0, kTimeout);

        wrapper.stop();
    }

    void volumeAndMute()
    {
        AudioWrapper wrapper;

        wrapper.setSource(sTestTrackUrl);
        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        wrapper.setVolume(50);
        QTRY_COMPARE_LE_WITH_TIMEOUT(qAbs(wrapper.volume() - 50.0), 10.0, kTimeout);

        wrapper.setMuted(true);
        QTRY_VERIFY_WITH_TIMEOUT(wrapper.muted(), kTimeout);

        wrapper.setMuted(false);
        QTRY_VERIFY_WITH_TIMEOUT(!wrapper.muted(), kTimeout);

        wrapper.stop();
    }

    void volumeBoundaryValues()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);
        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        wrapper.setVolume(0);
        QTRY_COMPARE_LE_WITH_TIMEOUT(wrapper.volume(), 1.0, kTimeout);

        wrapper.setVolume(100);
        QTRY_COMPARE_GE_WITH_TIMEOUT(wrapper.volume(), 99.0, kTimeout);

        wrapper.stop();
    }

    void undoPositionRestore()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.position(), 0, kTimeout);
        QTRY_COMPARE_GT_WITH_TIMEOUT(wrapper.duration(), 0, kTimeout);

        seekToAndVerify(wrapper, wrapper.duration() / 2);

        const qint64 savedPosition = wrapper.position();
        wrapper.saveUndoPosition(savedPosition);
        wrapper.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);

        wrapper.restoreUndoPosition();
        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);
        QTRY_COMPARE_LE_WITH_TIMEOUT(std::chrono::milliseconds(qAbs(wrapper.position() - savedPosition)), kUndoRestoreTolerance, kTimeout);

        wrapper.stop();
    }

    void clearSource()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        // Clearing the source must at minimum stop playback.
        wrapper.setSource(QUrl());
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);
    }

    void repeatedControls()
    {
        AudioWrapper wrapper;
        QSignalSpy playingSpy(&wrapper, &AudioWrapper::playing);
        QSignalSpy stoppedSpy(&wrapper, &AudioWrapper::stopped);
        wrapper.setSource(sTestTrackUrl);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        // Repeated play while playing must be a no-op.
        wrapper.play();
        QTest::qWait(kSettleWait);
        QCOMPARE(playingSpy.count(), 1);
        QCOMPARE(wrapper.playbackState(), Elisa::PlaybackState::PlayingState);

        wrapper.stop();
        wrapper.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);
        QTest::qWait(kSettleWait);
        QCOMPARE(stoppedSpy.count(), 1);
    }

    void stopImmediatelyAfterPlay()
    {
        AudioWrapper wrapper;
        wrapper.setSource(sTestTrackUrl);

        // Stop before the backend has reported PlayingState. The player must
        // settle on StoppedState no matter how quickly the stop follows.
        wrapper.play();
        wrapper.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);

        QTest::qWait(kSettleWait);
        QCOMPARE(wrapper.playbackState(), Elisa::PlaybackState::StoppedState);
    }

    void reselectSameTrackAfterStop()
    {
        AudioWrapper wrapper;

        // First click of a double click
        wrapper.setSource(sTestTrackUrl);
        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        // Second click
        wrapper.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);

        wrapper.setSource(sTestTrackUrl);
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.status(), Elisa::MediaStatus::LoadedMedia, kTimeout);
        QCOMPARE(wrapper.error(), Elisa::Error::NoError);

        wrapper.play();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        wrapper.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(wrapper.playbackState(), Elisa::PlaybackState::StoppedState, kTimeout);
    }

    void doubleClickReselectRestartsPlayback()
    {
        Elisa::ElisaConfiguration::self()->setDefaults();

        // Wire ManageAudioPlayer and AudioWrapper exactly like
        // ElisaApplication::initUserInterface does.
        ManageAudioPlayer playerControl;
        AudioWrapper wrapper;

        QObject::connect(&playerControl, &ManageAudioPlayer::playerPlay, &wrapper, &AudioWrapper::play);
        QObject::connect(&playerControl, &ManageAudioPlayer::playerPause, &wrapper, &AudioWrapper::pause);
        QObject::connect(&playerControl, &ManageAudioPlayer::playerStop, &wrapper, &AudioWrapper::stop);
        QObject::connect(&playerControl, &ManageAudioPlayer::playerSourceChanged, &wrapper, &AudioWrapper::setSource);
        QObject::connect(&wrapper, &AudioWrapper::playbackStateChanged, &playerControl, &ManageAudioPlayer::setPlayerPlaybackState);
        QObject::connect(&wrapper, &AudioWrapper::statusChanged, &playerControl, &ManageAudioPlayer::setPlayerStatus);
        QObject::connect(&wrapper, &AudioWrapper::errorChanged, &playerControl, &ManageAudioPlayer::setPlayerError);
        QSignalSpy statusChangedSpy(&wrapper, &AudioWrapper::statusChanged);

        QStandardItemModel playList;
        playList.appendRow(new QStandardItem);
        playList.item(0, 0)->setData(sTestTrackUrl, Qt::UserRole + 1);

        playerControl.setPlayListModel(&playList);
        playerControl.setUrlRole(Qt::UserRole + 1);
        playerControl.setIsPlayingRole(Qt::UserRole + 2);

        const auto trackIndex = playList.index(0, 0);

        // First click of a double-click: select the track and start playback.
        playerControl.setCurrentTrack(trackIndex);
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerStatus(), Elisa::MediaStatus::LoadedMedia, kTimeout);

        playerControl.ensurePlay();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerPlaybackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        while (statusChangedSpy.wait(150)) { }

        // Second click
        const auto statusCountBeforeReselect = statusChangedSpy.count();
        playerControl.setCurrentTrack(QPersistentModelIndex(trackIndex));

        QTRY_VERIFY_WITH_TIMEOUT(hasReloadedSince(statusChangedSpy, statusCountBeforeReselect), kTimeout);
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerPlaybackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        playerControl.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerPlaybackState(), Elisa::PlaybackState::StoppedState, kTimeout);
    }

    void gaplessHandoffAdvancesPlaylist()
    {
        Elisa::ElisaConfiguration::self()->setDefaults();

        ManageAudioPlayer playerControl;
        AudioWrapper wrapper;
        QStandardItemModel playList;

        constexpr int urlRole = Qt::UserRole + 1;
        constexpr int isPlayingRole = Qt::UserRole + 2;
        const QUrl secondTrackUrl = QUrl::fromLocalFile(sFixtureDir + u"/testMultiple.ogg"_s);

        auto *firstItem = new QStandardItem;
        firstItem->setData(sTestTrackUrl, urlRole);
        playList.appendRow(firstItem);

        auto *secondItem = new QStandardItem;
        secondItem->setData(secondTrackUrl, urlRole);
        playList.appendRow(secondItem);

        QObject::connect(&playerControl, &ManageAudioPlayer::playerPlay, &wrapper, &AudioWrapper::play);
        QObject::connect(&playerControl, &ManageAudioPlayer::playerPause, &wrapper, &AudioWrapper::pause);
        QObject::connect(&playerControl, &ManageAudioPlayer::playerStop, &wrapper, &AudioWrapper::stop);
        QObject::connect(&playerControl, &ManageAudioPlayer::playerSourceChanged, &wrapper, &AudioWrapper::setSource);
        QObject::connect(&playerControl, &ManageAudioPlayer::setNextSourceInAudioWrapper, &wrapper, &AudioWrapper::setNextSource);
        QObject::connect(&wrapper, &AudioWrapper::aboutToFinish, &playerControl, &ManageAudioPlayer::gaplessAboutToFinish);
        QObject::connect(&wrapper, &AudioWrapper::trackChanged, &playerControl, &ManageAudioPlayer::gaplessTrackChanged);
        QObject::connect(&wrapper, &AudioWrapper::playbackStateChanged, &playerControl, &ManageAudioPlayer::setPlayerPlaybackState);
        QObject::connect(&wrapper, &AudioWrapper::statusChanged, &playerControl, &ManageAudioPlayer::setPlayerStatus);
        QObject::connect(&wrapper, &AudioWrapper::errorChanged, &playerControl, &ManageAudioPlayer::setPlayerError);

        QObject::connect(&playerControl, &ManageAudioPlayer::prepareNextSource, &playerControl, [&playerControl, &playList]() {
            const auto nextRow = playerControl.currentTrack().row() + 1;
            if (nextRow < playList.rowCount()) {
                playerControl.setPendingNextSource(playList.data(playList.index(nextRow, 0), urlRole).toUrl());
            }
        });
        QObject::connect(&playerControl, &ManageAudioPlayer::skipNextTrack, &playerControl, [&playerControl, &playList]() {
            const auto nextRow = playerControl.currentTrack().row() + 1;
            if (nextRow < playList.rowCount()) {
                playerControl.setCurrentTrack(playList.index(nextRow, 0));
            }
        });

        playerControl.setPlayListModel(&playList);
        playerControl.setUrlRole(urlRole);
        playerControl.setIsPlayingRole(isPlayingRole);

        QSignalSpy startedPlayingTrackSpy(&playerControl, &ManageAudioPlayer::startedPlayingTrack);
        QSignalSpy finishedPlayingTrackSpy(&playerControl, &ManageAudioPlayer::finishedPlayingTrack);

        playerControl.setCurrentTrack(playList.index(0, 0));
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerStatus(), Elisa::MediaStatus::LoadedMedia, kTimeout);

        playerControl.ensurePlay();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerPlaybackState(), Elisa::PlaybackState::PlayingState, kTimeout);

        // Wait for the real backend to emit aboutToFinish, consume the queued
        // nextSource (clearing wrapper.nextSource() before emitting
        // trackChanged), and advance ManageAudioPlayer to the second track.
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.currentTrack(), QPersistentModelIndex(playList.index(1, 0)), kEndOfMediaTimeout);
        QVERIFY(wrapper.nextSource().isEmpty());
        QCOMPARE(finishedPlayingTrackSpy.count(), 1);
        QCOMPARE(finishedPlayingTrackSpy.at(0).at(0).toUrl(), sTestTrackUrl);
        QCOMPARE(startedPlayingTrackSpy.count(), 2);
        QCOMPARE(startedPlayingTrackSpy.at(1).at(0).toUrl(), secondTrackUrl);
        QCOMPARE(playerControl.playerPlaybackState(), Elisa::PlaybackState::PlayingState);

        playerControl.stop();
        QTRY_COMPARE_EQ_WITH_TIMEOUT(playerControl.playerPlaybackState(), Elisa::PlaybackState::StoppedState, kTimeout);
    }

private:
    static const QString sFixtureDir;
    static const QUrl sTestTrackUrl;
};

const QString AudioWrapperTest::sFixtureDir = QStringLiteral(LOCAL_FILE_TESTS_SAMPLE_FILES_PATH) + u"/music"_s;
const QUrl AudioWrapperTest::sTestTrackUrl = QUrl::fromLocalFile(sFixtureDir + u"/test.ogg"_s);

QTEST_GUILESS_MAIN(AudioWrapperTest)

#include "audiowrappertest.moc"
