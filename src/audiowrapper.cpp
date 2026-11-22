/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "audiowrapper.h"

#include "dragonLogging.h"
#include "powermanagementinterface.h"

#include <QTimer>

#include <DragonAudioOutput>
#include <DragonIcyMetadata>
#include <DragonPlayer>

#include <optional>

#include <chrono>

using namespace std::chrono_literals;

namespace
{

static_assert(static_cast<int>(DragonPlayer::PlaybackState::StoppedState) == static_cast<int>(Elisa::PlaybackState::StoppedState));
static_assert(static_cast<int>(DragonPlayer::PlaybackState::PlayingState) == static_cast<int>(Elisa::PlaybackState::PlayingState));
static_assert(static_cast<int>(DragonPlayer::PlaybackState::PausedState) == static_cast<int>(Elisa::PlaybackState::PausedState));

static_assert(static_cast<int>(DragonPlayer::MediaStatus::NoMedia) == static_cast<int>(Elisa::MediaStatus::NoMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::LoadingMedia) == static_cast<int>(Elisa::MediaStatus::LoadingMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::LoadedMedia) == static_cast<int>(Elisa::MediaStatus::LoadedMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::BufferingMedia) == static_cast<int>(Elisa::MediaStatus::BufferingMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::StalledMedia) == static_cast<int>(Elisa::MediaStatus::StalledMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::BufferedMedia) == static_cast<int>(Elisa::MediaStatus::BufferedMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::EndOfMedia) == static_cast<int>(Elisa::MediaStatus::EndOfMedia));
static_assert(static_cast<int>(DragonPlayer::MediaStatus::InvalidMedia) == static_cast<int>(Elisa::MediaStatus::InvalidMedia));

static_assert(static_cast<int>(DragonPlayer::Error::NoError) == static_cast<int>(Elisa::Error::NoError));
static_assert(static_cast<int>(DragonPlayer::Error::ResourceError) == static_cast<int>(Elisa::Error::ResourceError));
static_assert(static_cast<int>(DragonPlayer::Error::FormatError) == static_cast<int>(Elisa::Error::FormatError));
static_assert(static_cast<int>(DragonPlayer::Error::NetworkError) == static_cast<int>(Elisa::Error::NetworkError));
static_assert(static_cast<int>(DragonPlayer::Error::AccessDenied) == static_cast<int>(Elisa::Error::AccessDenied));

constexpr Elisa::PlaybackState toElisaPlaybackState(DragonPlayer::PlaybackState state)
{
    return static_cast<Elisa::PlaybackState>(static_cast<int>(state));
}

constexpr Elisa::MediaStatus toElisaMediaStatus(DragonPlayer::MediaStatus status)
{
    return static_cast<Elisa::MediaStatus>(static_cast<int>(status));
}

constexpr Elisa::Error toElisaError(DragonPlayer::Error error)
{
    return static_cast<Elisa::Error>(static_cast<int>(error));
}

} // namespace

class AudioWrapperPrivate
{
public:
    PowerManagementInterface mPowerInterface;

    DragonPlayer mPlayer;

    std::optional<qint64> mSavedPosition;

    qint64 mUndoSavedPosition = 0.0;

    Elisa::PlaybackState mCurrentPlaybackState = Elisa::PlaybackState::StoppedState;

    Elisa::MediaStatus mCurrentMediaStatus = Elisa::MediaStatus::NoMedia;

    bool mQueuedStatusUpdate = false;
};

static constexpr auto gaplessPrefinishMark = 2000ms;

AudioWrapper::AudioWrapper(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<AudioWrapperPrivate>())
{
    connect(&d->mPlayer, &DragonPlayer::playbackStateChanged, this, [this](DragonPlayer::PlaybackState, DragonPlayer::PlaybackState) {
        queueStatusChanged();
    });
    connect(&d->mPlayer, &DragonPlayer::statusChanged, this, [this](DragonPlayer::MediaStatus) {
        queueStatusChanged();
    });
    connect(&d->mPlayer, &DragonPlayer::errorChanged, this, [this](DragonPlayer::Error error) {
        Q_EMIT errorChanged(toElisaError(error));
    });
    connect(&d->mPlayer, &DragonPlayer::durationChanged, this, [this](std::optional<std::chrono::milliseconds> duration) {
        Q_EMIT durationChanged(duration ? duration->count() : 0);
    });
    connect(&d->mPlayer, &DragonPlayer::positionChanged, this, [this](std::chrono::milliseconds position) {
        Q_EMIT positionChanged(position.count());
    });
    connect(&d->mPlayer, &DragonPlayer::seekableChanged, this, &AudioWrapper::seekableChanged);
    connect(&d->mPlayer, &DragonPlayer::sourceChanged, this, &AudioWrapper::sourceChanged);
    connect(&d->mPlayer, &DragonPlayer::nextSourceChanged, this, &AudioWrapper::nextSourceChanged);
    connect(&d->mPlayer, &DragonPlayer::aboutToFinish, this, &AudioWrapper::aboutToFinish);
    connect(&d->mPlayer, &DragonPlayer::trackChanged, this, [this]() {
        Q_EMIT trackChanged(d->mPlayer.source());
    });
    d->mPlayer.setPrefinishMark(gaplessPrefinishMark);
    connect(d->mPlayer.audioOutput(), &DragonAudioOutput::volumeChanged, this, &AudioWrapper::playerVolumeChanged);
    connect(d->mPlayer.audioOutput(), &DragonAudioOutput::mutedChanged, this, &AudioWrapper::playerMutedChanged);
    connect(&d->mPlayer, &DragonPlayer::currentPlayingForRadiosChanged, this, [this](const DragonIcyMetadata &metadata) {
        Q_EMIT currentPlayingForRadiosChanged(metadata.streamTitle(), QString{});
    });
}

AudioWrapper::~AudioWrapper()
{
    d->mPowerInterface.setPreventSleep(false);
}

bool AudioWrapper::muted() const
{
    return d->mPlayer.audioOutput()->isMuted();
}

qreal AudioWrapper::volume() const
{
    // DragonMediaBackend returns 0.0-1.0 slider position, convert to Elisa's
    // 0-100 range
    return d->mPlayer.audioOutput()->volume() * 100.0;
}

QUrl AudioWrapper::source() const
{
    return d->mPlayer.source();
}

QUrl AudioWrapper::nextSource() const
{
    return d->mPlayer.nextSource();
}

Elisa::MediaStatus AudioWrapper::status() const
{
    return d->mCurrentMediaStatus;
}

Elisa::PlaybackState AudioWrapper::playbackState() const
{
    return d->mCurrentPlaybackState;
}

Elisa::Error AudioWrapper::error() const
{
    if (d->mPlayer.error() != DragonPlayer::Error::NoError) {
        qCWarning(orgKdeElisaPlayerDragon) << "AudioWrapper::error" << static_cast<int>(d->mPlayer.error()) << d->mPlayer.errorString();
    }

    return toElisaError(d->mPlayer.error());
}

qint64 AudioWrapper::duration() const
{
    return d->mPlayer.duration().value_or(std::chrono::milliseconds{0}).count();
}

qint64 AudioWrapper::position() const
{
    return static_cast<qint64>(d->mPlayer.position().count());
}

bool AudioWrapper::seekable() const
{
    return d->mPlayer.isSeekable();
}

void AudioWrapper::setMuted(bool muted)
{
    d->mPlayer.audioOutput()->setMuted(muted);
}

void AudioWrapper::setVolume(qreal volume)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::setVolume" << volume;

    // DragonMediaBackend expects 0.0-1.0 slider position and handles dB
    // conversion internally
    d->mPlayer.audioOutput()->setVolume(volume / 100.0);
}

void AudioWrapper::setSource(const QUrl &source)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::setSource" << source;

    d->mPlayer.setSource(source);
    d->mSavedPosition.reset();
}

void AudioWrapper::setNextSource(const QUrl &source)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::setNextSource" << source;

    d->mPlayer.setNextSource(source);
}

void AudioWrapper::setPosition(qint64 position)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::setPosition" << position;

    if (d->mPlayer.duration().value_or(std::chrono::milliseconds{0}) <= 0ms) {
        savePosition(position);
        return;
    }

    d->mPlayer.setPosition(std::chrono::milliseconds{position});
}

void AudioWrapper::play()
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::play";

    d->mPlayer.play();

    if (d->mSavedPosition) {
        qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::play" << "restore old position" << *d->mSavedPosition;

        setPosition(*d->mSavedPosition);
        d->mSavedPosition.reset();
    }
}

void AudioWrapper::pause()
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::pause";

    d->mPlayer.pause();
}

void AudioWrapper::stop()
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::stop";

    if (d->mPlayer.playbackState() == DragonPlayer::PlaybackState::StoppedState && d->mPlayer.status() != DragonPlayer::MediaStatus::LoadingMedia) {
        return;
    }

    d->mPlayer.stop();
}

void AudioWrapper::seek(qint64 position)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::seek" << position;

    d->mPlayer.setPosition(std::chrono::milliseconds{position});
}

void AudioWrapper::mediaStatusChanged()
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::mediaStatusChanged" << static_cast<int>(d->mPlayer.status());
}

void AudioWrapper::notifyStatusChanges()
{
    d->mQueuedStatusUpdate = false;

    const auto currentState = toElisaPlaybackState(d->mPlayer.playbackState());
    const auto currentStatus = toElisaMediaStatus(d->mPlayer.status());

    if (currentStatus != d->mCurrentMediaStatus) {
        d->mCurrentMediaStatus = currentStatus;
        Q_EMIT statusChanged(currentStatus);
        mediaStatusChanged();
    }
    if (currentState != d->mCurrentPlaybackState) {
        d->mCurrentPlaybackState = currentState;
        Q_EMIT playbackStateChanged(currentState);
        playerStateChanged();
    }
}

void AudioWrapper::queueStatusChanged()
{
    if (!d->mQueuedStatusUpdate) {
        QTimer::singleShot(0, this, &AudioWrapper::notifyStatusChanges);
        d->mQueuedStatusUpdate = true;
    }
}

void AudioWrapper::playerStateSignalChanges(Elisa::PlaybackState currentState)
{
    if (currentState != d->mCurrentPlaybackState) {
        d->mCurrentPlaybackState = currentState;
        Q_EMIT playbackStateChanged(currentState);
        playerStateChanged();
    }
}

void AudioWrapper::mediaStatusSignalChanges(Elisa::MediaStatus currentStatus)
{
    if (currentStatus != d->mCurrentMediaStatus) {
        d->mCurrentMediaStatus = currentStatus;
        Q_EMIT statusChanged(currentStatus);
        mediaStatusChanged();
    }
}

void AudioWrapper::playerStateChanged()
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::playerStateChanged" << static_cast<int>(d->mPlayer.playbackState());

    switch (d->mPlayer.playbackState()) {
    case DragonPlayer::PlaybackState::StoppedState:
        Q_EMIT stopped();
        d->mPowerInterface.setPreventSleep(false);
        break;
    case DragonPlayer::PlaybackState::PlayingState:
        Q_EMIT playing();
        d->mPowerInterface.setPreventSleep(true);
        break;
    case DragonPlayer::PlaybackState::PausedState:
        Q_EMIT paused();
        d->mPowerInterface.setPreventSleep(false);
        break;
    }
}

void AudioWrapper::saveUndoPosition(qint64 position)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::saveUndoPosition" << position;

    d->mUndoSavedPosition = position;
}

void AudioWrapper::restoreUndoPosition()
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::restoreUndoPosition";

    d->mSavedPosition = d->mUndoSavedPosition;
}

void AudioWrapper::savePosition(qint64 position)
{
    qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::savePosition" << position;

    if (!d->mSavedPosition) {
        d->mSavedPosition = position;
        qCDebug(orgKdeElisaPlayerDragon) << "AudioWrapper::savePosition" << "restore old position" << *d->mSavedPosition;
    }
}

void AudioWrapper::playerVolumeChanged()
{
    Q_EMIT volumeChanged();
}

void AudioWrapper::playerMutedChanged()
{
    Q_EMIT mutedChanged(muted());
}

#include "moc_audiowrapper.cpp"
