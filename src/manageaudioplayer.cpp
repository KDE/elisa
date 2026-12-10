/*
   SPDX-FileCopyrightText: 2016 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "manageaudioplayer.h"

#include "mediaplaylist.h"
#include "track/abstracttrackresolver.h"

#include "elisa_settings.h"

#include "playerLogging.h"

#include <QDateTime>
#include <QTimer>

#include <chrono>

ManageAudioPlayer::ManageAudioPlayer(QObject *parent)
    : QObject(parent)
{
}

QPersistentModelIndex ManageAudioPlayer::currentTrack() const
{
    return mCurrentTrack;
}

QAbstractItemModel *ManageAudioPlayer::playListModel() const
{
    return mPlayListModel;
}

int ManageAudioPlayer::urlRole() const
{
    return mUrlRole;
}

int ManageAudioPlayer::isPlayingRole() const
{
    return mIsPlayingRole;
}

QUrl ManageAudioPlayer::playerSource() const
{
    if (!mCurrentTrack.isValid()) {
        return QUrl();
    }

    return mCurrentTrack.data(mUrlRole).toUrl();
}

Elisa::MediaStatus ManageAudioPlayer::playerStatus() const
{
    return mPlayerStatus;
}

Elisa::PlaybackState ManageAudioPlayer::playerPlaybackState() const
{
    return mPlayerPlaybackState;
}

Elisa::Error ManageAudioPlayer::playerError() const
{
    return mPlayerError;
}

qint64 ManageAudioPlayer::audioDuration() const
{
    return mAudioDuration;
}

bool ManageAudioPlayer::playerIsSeekable() const
{
    return mPlayerIsSeekable;
}

qint64 ManageAudioPlayer::playerPosition() const
{
    return mPlayerPosition;
}

qint64 ManageAudioPlayer::playControlPosition() const
{
    return mPlayerPosition;
}

QVariantMap ManageAudioPlayer::persistentState() const
{
    auto persistentStateValue = QVariantMap();

    persistentStateValue[QStringLiteral("isPlaying")] = mPlayingState;

    persistentStateValue[QStringLiteral("playerPosition")] = mPlayerPosition;
    persistentStateValue[QStringLiteral("playerDuration")] = mAudioDuration;

    if (mCurrentTrack.isValid()) {
        persistentStateValue[QStringLiteral("audioPlayerCurrentTitle")] = mCurrentTrack.data(mTitleRole);
        persistentStateValue[QStringLiteral("audioPlayerCurrentArtistName")] = mCurrentTrack.data(mArtistNameRole);
        persistentStateValue[QStringLiteral("audioPlayerCurrentAlbumName")] = mCurrentTrack.data(mAlbumNameRole);
    } else {
        persistentStateValue[QStringLiteral("audioPlayerCurrentTitle")] = {};
        persistentStateValue[QStringLiteral("audioPlayerCurrentArtistName")] = {};
        persistentStateValue[QStringLiteral("audioPlayerCurrentAlbumName")] = {};
    }

    return persistentStateValue;
}

int ManageAudioPlayer::playListPosition() const
{
    if (mCurrentTrack.isValid()) {
        return mCurrentTrack.row();
    }

    return 0;
}

int ManageAudioPlayer::titleRole() const
{
    return mTitleRole;
}

int ManageAudioPlayer::artistNameRole() const
{
    return mArtistNameRole;
}

int ManageAudioPlayer::albumNameRole() const
{
    return mAlbumNameRole;
}

void ManageAudioPlayer::setCurrentTrack(const QPersistentModelIndex &currentTrack)
{
    mOldCurrentTrack = mCurrentTrack;

    mCurrentTrack = currentTrack;

    if (mCurrentTrack.isValid()) {
        restorePreviousState();
    }

    mPlayerError = Elisa::Error::NoError;

    if (mOldCurrentTrack != mCurrentTrack && !mGaplessHandoffInProgress) {
        disarmPendingNextSource();
    }

    if (mOldCurrentTrack != mCurrentTrack || mPlayingState) {
        Q_EMIT currentTrackChanged();
    }

    if (mGaplessHandoffInProgress) {
        updateActiveTrack();
        // The audio backend already switched to the next source: only keep the
        // playing marks of the play list in sync, stopping or reloading the
        // source would defeat the gapless transition.
        if (mPlayListModel) {
            if (mOldCurrentTrack.isValid() && mOldCurrentTrack != mCurrentTrack) {
                mPlayListModel->setData(mOldCurrentTrack, MediaPlayList::NotPlaying, mIsPlayingRole);
            }
            if (mCurrentTrack.isValid()) {
                mPlayListModel->setData(mCurrentTrack, MediaPlayList::IsPlaying, mIsPlayingRole);
            }
        }
        return;
    }

    switch (mPlayerPlaybackState) {
    case Elisa::PlaybackState::StoppedState:
        updateActiveTrack();
        mOldPlayerSource = mCurrentTrack.data(mUrlRole);
        Q_EMIT playerSourceChanged(mCurrentTrack.data(mUrlRole).toUrl());
        break;
    case Elisa::PlaybackState::PlayingState:
    case Elisa::PlaybackState::PausedState:
        if (mTrackResolver) {
            mTrackResolver->setActiveTrack(nullptr);
        }
        triggerStop();
        if (mPlayingState && !mCurrentTrack.isValid()) {
            mPlayingState = false;
        }
        mSkippingCurrentTrack = true;
        break;
    }
}

void ManageAudioPlayer::gaplessAboutToFinish()
{
    if (mPlayerPlaybackState != Elisa::PlaybackState::PlayingState || !mCurrentTrack.isValid()) {
        return;
    }

    Q_EMIT prepareNextSource();
}

void ManageAudioPlayer::setPendingNextSource(const QUrl &nextSource)
{
    if (nextSource.isEmpty()) {
        disarmPendingNextSource();
        return;
    }

    mPendingNextSource = nextSource;
    Q_EMIT setNextSourceInAudioWrapper(nextSource);
}

void ManageAudioPlayer::gaplessTrackChanged(const QUrl &source)
{
    if (source.isEmpty() || source != mPendingNextSource) {
        return;
    }

    mPendingNextSource.clear();

    const auto oldSource = playerSource();

    mGaplessHandoffInProgress = true;
    Q_EMIT finishedPlayingTrack(oldSource, QDateTime::currentDateTime());
    Q_EMIT skipNextTrack(ElisaUtils::SkipReason::Automatic);
    mGaplessHandoffInProgress = false;

    const auto newSource = playerSource();
    mOldPlayerSource = mCurrentTrack.data(mUrlRole);
    if (newSource != source) {
        // The play list advanced somewhere else than the armed source, for
        // example after a repeat mode change or a play list edit: force the
        // backend onto the track Elisa now considers current.
        Q_EMIT playerSourceChanged(newSource);
    } else {
        Q_EMIT startedPlayingTrack(newSource, QDateTime::currentDateTime());
    }
}

void ManageAudioPlayer::gaplessNextTrackChanged(const QPersistentModelIndex &nextTrack)
{
    mNextTrack = nextTrack;
    if (!mGaplessHandoffInProgress) {
        disarmPendingNextSource();
    }
}

void ManageAudioPlayer::disarmPendingNextSource()
{
    if (mPendingNextSource.isEmpty()) {
        return;
    }

    mPendingNextSource.clear();
    Q_EMIT setNextSourceInAudioWrapper(QUrl());
}

void ManageAudioPlayer::saveForUndoClearPlaylist()
{
    mUndoPlayingState = mPlayingState;

    mUndoPlayerPosition = mPlayerPosition;
    Q_EMIT saveUndoPositionInAudioWrapper(mUndoPlayerPosition);
}

void ManageAudioPlayer::restoreForUndoClearPlaylist()
{
    mPlayerPosition = mUndoPlayerPosition;
    Q_EMIT seek(mPlayerPosition);

    mPlayingState = mUndoPlayingState;
    Q_EMIT restoreUndoPositionInAudioWrapper();
}

void ManageAudioPlayer::setPlayListModel(QAbstractItemModel *aPlayListModel)
{
    if (mPlayListModel == aPlayListModel) {
        return;
    }

    if (mPlayListModel) {
        disconnect(mPlayListModel, &QAbstractItemModel::dataChanged, this, &ManageAudioPlayer::tracksDataChanged);
    }

    mPlayListModel = aPlayListModel;

    if (mPlayListModel) {
        connect(mPlayListModel, &QAbstractItemModel::dataChanged, this, &ManageAudioPlayer::tracksDataChanged);
    }

    Q_EMIT playListModelChanged();
}

void ManageAudioPlayer::setTrackResolver(AbstractTrackResolver *resolver)
{
    if (mTrackResolver == resolver) {
        return;
    }
    if (mTrackResolver) {
        mTrackResolver->setActiveTrack(nullptr);
    }
    mTrackResolver = resolver;
    updateActiveTrack();
}

void ManageAudioPlayer::setUrlRole(int value)
{
    mUrlRole = value;
    Q_EMIT urlRoleChanged();
    notifyPlayerSourceProperty();
    restorePreviousState();
}

void ManageAudioPlayer::setIsPlayingRole(int value)
{
    if (mIsPlayingRole == value) {
        return;
    }

    mIsPlayingRole = value;
    Q_EMIT isPlayingRoleChanged();
}

void ManageAudioPlayer::setPlayerStatus(Elisa::MediaStatus playerStatus)
{
    if (mPlayerStatus == playerStatus) {
        return;
    }

    mPlayerStatus = playerStatus;
    Q_EMIT playerStatusChanged();

    switch (mPlayerStatus) {
    case Elisa::MediaStatus::NoMedia:
        break;
    case Elisa::MediaStatus::LoadingMedia:
        break;
    case Elisa::MediaStatus::LoadedMedia:
        if (mPlayingState) {
            triggerPlay();
        }
        break;
    case Elisa::MediaStatus::BufferingMedia:
        break;
    case Elisa::MediaStatus::StalledMedia:
        break;
    case Elisa::MediaStatus::BufferedMedia:
        break;
    case Elisa::MediaStatus::EndOfMedia:
        break;
    case Elisa::MediaStatus::InvalidMedia:
        triggerSkipNextTrack();
        break;
    }
}

void ManageAudioPlayer::setPlayerPlaybackState(Elisa::PlaybackState playerPlaybackState)
{
    if (mPlayerPlaybackState == playerPlaybackState) {
        return;
    }

    mPlayerPlaybackState = playerPlaybackState;
    if (!mSkippingCurrentTrack) {
        if (mPlayerPlaybackState == Elisa::PlaybackState::StoppedState && mTrackResolver) {
            mTrackResolver->setActiveTrack(nullptr);
        } else if (mPlayerPlaybackState == Elisa::PlaybackState::PlayingState) {
            updateActiveTrack();
        }
    }
    Q_EMIT playerPlaybackStateChanged();

    if (!mSkippingCurrentTrack) {
        switch (mPlayerPlaybackState) {
        case Elisa::PlaybackState::StoppedState:
            if (mPlayerStatus == Elisa::MediaStatus::EndOfMedia) {
                Q_EMIT finishedPlayingTrack(mCurrentTrack.data(mUrlRole).toUrl(), QDateTime::currentDateTime());
            }
            if (mPlayerStatus == Elisa::MediaStatus::EndOfMedia || mPlayerStatus == Elisa::MediaStatus::InvalidMedia) {
                triggerSkipNextTrack();
            }
            if (mPlayListModel && mCurrentTrack.isValid()) {
                mPlayListModel->setData(mCurrentTrack, MediaPlayList::NotPlaying, mIsPlayingRole);
            }
            break;
        case Elisa::PlaybackState::PlayingState:
            if (mPlayListModel && mCurrentTrack.isValid()) {
                mPlayListModel->setData(mCurrentTrack, MediaPlayList::IsPlaying, mIsPlayingRole);
                Q_EMIT startedPlayingTrack(mCurrentTrack.data(mUrlRole).toUrl(), QDateTime::currentDateTime());
            }
            break;
        case Elisa::PlaybackState::PausedState:
            if (mPlayListModel && mCurrentTrack.isValid()) {
                mPlayListModel->setData(mCurrentTrack, MediaPlayList::IsPaused, mIsPlayingRole);
            }
            break;
        }
    } else {
        switch (mPlayerPlaybackState) {
        case Elisa::PlaybackState::StoppedState:
            notifyPlayerSourceProperty();
            mSkippingCurrentTrack = false;
            if (mPlayListModel && mOldCurrentTrack.isValid()) {
                mPlayListModel->setData(mOldCurrentTrack, MediaPlayList::NotPlaying, mIsPlayingRole);
            }
            break;
        case Elisa::PlaybackState::PlayingState:
            if (mPlayListModel && mCurrentTrack.isValid()) {
                mPlayListModel->setData(mCurrentTrack, MediaPlayList::IsPlaying, mIsPlayingRole);
                Q_EMIT startedPlayingTrack(mCurrentTrack.data(mUrlRole).toUrl(), QDateTime::currentDateTime());
            }
            break;
        case Elisa::PlaybackState::PausedState:
            if (mPlayListModel && mCurrentTrack.isValid()) {
                mPlayListModel->setData(mCurrentTrack, MediaPlayList::IsPaused, mIsPlayingRole);
            }
            break;
        }
    }
}

void ManageAudioPlayer::setPlayerError(Elisa::Error playerError)
{
    if (mPlayerError == playerError) {
        return;
    }

    mPlayerError = playerError;
    const auto track = mCurrentTrack.data(MediaPlayList::TrackObjectRole).value<TrackPtr>();
    const auto currentSource = playerSource();
    QString trackTitle = mCurrentTrack.data(mTitleRole).toString();
    Q_EMIT playerErrorChanged();

    if (playerError != Elisa::Error::NoError) {
        if (track) {
            track->notifyPlaybackError(playerError);
        }
        Q_EMIT sourceInError(currentSource, playerError);
        if (trackTitle.isEmpty() && currentSource.isValid()) {
            trackTitle = currentSource.isLocalFile() ? currentSource.fileName() : currentSource.toDisplayString();
        }
        if (!trackTitle.isEmpty()) {
            Q_EMIT displayTrackError(trackTitle);
        }
    }
}

void ManageAudioPlayer::ensurePause()
{
    if (mPlayingState) {
        mPlayingState = false;
        triggerPause();
    }
}

void ManageAudioPlayer::ensurePlay()
{
    if (!mPlayingState) {
        mPlayingState = true;
        triggerPlay();
    }
}

void ManageAudioPlayer::requestPlay()
{
    mPlayingState = true;
}

void ManageAudioPlayer::stop()
{
    mPlayingState = false;
    if (mTrackResolver) {
        mTrackResolver->setActiveTrack(nullptr);
    }
    triggerStop();
}

void ManageAudioPlayer::playPause()
{
    mPlayingState = !mPlayingState;

    switch (mPlayerStatus) {
    case Elisa::MediaStatus::LoadedMedia:
    case Elisa::MediaStatus::BufferingMedia:
    case Elisa::MediaStatus::BufferedMedia:
    case Elisa::MediaStatus::LoadingMedia:
        if (mPlayingState) {
            triggerPlay();
        } else {
            triggerPause();
        }
        break;
    case Elisa::MediaStatus::EndOfMedia:
        if (mPlayerPlaybackState == Elisa::PlaybackState::PlayingState && !mPlayingState) {
            triggerPause();
        } else if (mPlayerPlaybackState == Elisa::PlaybackState::PausedState && mPlayingState) {
            triggerPlay();
        }
        break;
    case Elisa::MediaStatus::NoMedia:
    case Elisa::MediaStatus::StalledMedia:
    case Elisa::MediaStatus::InvalidMedia:
        break;
    }
}

void ManageAudioPlayer::setAudioDuration(qint64 audioDuration)
{
    const auto index = mCurrentTrack;
    if (mAudioDuration != audioDuration) {
        mAudioDuration = audioDuration;
        Q_EMIT audioDurationChanged();
    }

    if (audioDuration <= 1 || audioDuration >= std::chrono::milliseconds{std::chrono::hours{24}}.count() || !index.isValid()) {
        return;
    }
    if (const auto track = index.data(MediaPlayList::TrackObjectRole).value<TrackPtr>()) {
        track->setRuntimeDuration(std::chrono::milliseconds{audioDuration});
    }
}

void ManageAudioPlayer::setPlayerIsSeekable(bool playerIsSeekable)
{
    if (mPlayerIsSeekable == playerIsSeekable) {
        return;
    }

    mPlayerIsSeekable = playerIsSeekable;
    Q_EMIT playerIsSeekableChanged();
}

void ManageAudioPlayer::setPlayerPosition(qint64 playerPosition)
{
    if (mPlayerPosition == playerPosition) {
        return;
    }

    mPlayerPosition = playerPosition;
    Q_EMIT playerPositionChanged();
    QTimer::singleShot(0, this, [this]() {
        Q_EMIT playControlPositionChanged();
    });
}

void ManageAudioPlayer::setPlayControlPosition(int playerPosition)
{
    qCDebug(orgKdeElisaPlayer()) << "ManageAudioPlayer::setPlayControlPosition" << playerPosition;
    Q_EMIT seek(playerPosition);
}

void ManageAudioPlayer::setPersistentState(const QVariantMap &persistentStateValue)
{
    if (mPersistentState == persistentStateValue) {
        return;
    }

    mPersistentState = persistentStateValue;

    Q_EMIT persistentStateChanged();

    if (mCurrentTrack.isValid()) {
        restorePreviousState();
    }
}

void ManageAudioPlayer::playerSeek(int position)
{
    qCDebug(orgKdeElisaPlayer()) << "ManageAudioPlayer::playerSeek" << position;
    Q_EMIT seek(position);
}

void ManageAudioPlayer::playListFinished()
{
    disarmPendingNextSource();

    mPlayingState = false;
}

void ManageAudioPlayer::tracksDataChanged(const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles)
{
    if (!mCurrentTrack.isValid()) {
        return;
    }

    if (!mPendingNextSource.isEmpty() && mPlayListModel && (roles.isEmpty() || roles.contains(mUrlRole))) {
        const QModelIndex nextIndex = mNextTrack.isValid() ? QModelIndex(mNextTrack) : mPlayListModel->index(mCurrentTrack.row() + 1, 0);
        if (nextIndex.isValid() && nextIndex.row() >= topLeft.row() && nextIndex.row() <= bottomRight.row() && topLeft.column() <= 0
            && bottomRight.column() >= 0) {
            const auto nextRowSource = nextIndex.data(mUrlRole).toUrl();
            if (nextRowSource != mPendingNextSource) {
                disarmPendingNextSource();
            }
        }
    }

    if (mCurrentTrack.row() > bottomRight.row() || mCurrentTrack.row() < topLeft.row()) {
        return;
    }

    if (mCurrentTrack.column() > bottomRight.column() || mCurrentTrack.column() < topLeft.column()) {
        return;
    }

    if (roles.isEmpty()) {
        notifyPlayerSourceProperty();
        restorePreviousState();
    } else {
        for (auto oneRole : roles) {
            if (oneRole == mUrlRole) {
                notifyPlayerSourceProperty();
                restorePreviousState();
            }
        }
    }
}

void ManageAudioPlayer::setTitleRole(int titleRole)
{
    if (mTitleRole == titleRole) {
        return;
    }

    mTitleRole = titleRole;
    Q_EMIT titleRoleChanged();

    if (mCurrentTrack.isValid()) {
        restorePreviousState();
    }
}

void ManageAudioPlayer::setArtistNameRole(int artistNameRole)
{
    if (mArtistNameRole == artistNameRole) {
        return;
    }

    mArtistNameRole = artistNameRole;
    Q_EMIT artistNameRoleChanged();

    if (mCurrentTrack.isValid()) {
        restorePreviousState();
    }
}

void ManageAudioPlayer::setAlbumNameRole(int albumNameRole)
{
    if (mAlbumNameRole == albumNameRole) {
        return;
    }

    mAlbumNameRole = albumNameRole;
    Q_EMIT albumNameRoleChanged();

    if (mCurrentTrack.isValid()) {
        restorePreviousState();
    }
}

void ManageAudioPlayer::notifyPlayerSourceProperty()
{
    auto newUrlValue = mCurrentTrack.data(mUrlRole);
    if (mSkippingCurrentTrack || mOldPlayerSource != newUrlValue) {
        updateActiveTrack();
        Q_EMIT playerSourceChanged(mCurrentTrack.data(mUrlRole).toUrl());

        mOldPlayerSource = newUrlValue;
    }
}

void ManageAudioPlayer::updateActiveTrack()
{
    if (mTrackResolver) {
        mTrackResolver->setActiveTrack(mCurrentTrack.data(MediaPlayList::TrackObjectRole).value<TrackPtr>());
    }
}

void ManageAudioPlayer::triggerPlay()
{
    QTimer::singleShot(0, this, [this]() {
        // While switching tracks the player still has the previous source loaded.
        // Playing now would restart that previous track and the backend could
        // report it as playing before we have seen it stop, so the new source would
        // never be loaded. The new track is started once it has been loaded (see
        // setPlayerStatus).
        if (mSkippingCurrentTrack) {
            return;
        }
        updateActiveTrack();
        Q_EMIT playerPlay();
    });
}

void ManageAudioPlayer::triggerPause()
{
    QTimer::singleShot(0, this, [this]() {
        Q_EMIT playerPause();
    });
}

void ManageAudioPlayer::triggerStop()
{
    QTimer::singleShot(0, this, [this]() {
        Q_EMIT playerStop();
    });
}

void ManageAudioPlayer::triggerSkipNextTrack(ElisaUtils::SkipReason reason /*= SkipReason::Automatic */)
{
    QTimer::singleShot(0, this, [this, reason]() {
        Q_EMIT skipNextTrack(reason);
    });
}

void ManageAudioPlayer::restorePreviousState()
{
    if (mPersistentState.isEmpty()) {
        return;
    }

    auto itTitle = mPersistentState.find(QStringLiteral("audioPlayerCurrentTitle"));
    auto itArtistName = mPersistentState.find(QStringLiteral("audioPlayerCurrentArtistName"));
    auto itAlbumName = mPersistentState.find(QStringLiteral("audioPlayerCurrentAlbumName"));

    if (itTitle == mPersistentState.end() || itArtistName == mPersistentState.end() || itAlbumName == mPersistentState.end()) {
        return;
    }

    if (*itTitle != mCurrentTrack.data(mTitleRole) || (itArtistName->isValid() && *itArtistName != mCurrentTrack.data(mArtistNameRole))
        || (itAlbumName->isValid() && *itAlbumName != mCurrentTrack.data(mAlbumNameRole))) {
        if (mCurrentTrack.isValid() && mCurrentTrack.data(mTitleRole).isValid() && mCurrentTrack.data(mArtistNameRole).isValid()
            && mCurrentTrack.data(mAlbumNameRole).isValid()) {
            mPersistentState.clear();
        }

        return;
    }

    if (!mCurrentTrack.data(mUrlRole).toUrl().isValid()) {
        return;
    }

    auto isPlaying = mPersistentState.find(QStringLiteral("isPlaying"));
    auto currentConfiguration = Elisa::ElisaConfiguration::self();
    bool autoPlay = currentConfiguration->playAtStartup();
    if (autoPlay && isPlaying != mPersistentState.end() && mPlayingState != isPlaying->toBool()) {
        mPlayingState = isPlaying->toBool();
    }

    auto playerPosition = mPersistentState.find(QStringLiteral("playerPosition"));
    if (playerPosition != mPersistentState.end()) {
        setPlayerPosition(playerPosition->toLongLong());
        Q_EMIT seek(mPlayerPosition);
    }
    auto playerDuration = mPersistentState.find(QStringLiteral("playerDuration"));
    if (playerDuration != mPersistentState.end()) {
        setAudioDuration(playerDuration->toLongLong());
    }

    mPersistentState.clear();
}

#include "moc_manageaudioplayer.cpp"
