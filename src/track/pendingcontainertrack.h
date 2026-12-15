/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "track.h"

#include <QString>
#include <QUrl>

// DatabaseTrackProvider::resolveEntry returns a PendingContainerTrack, which users of the API (like MediaPlaylist)
// can use to load the album, artist etc using TrackResolver::expandContainer
class ELISALIB_EXPORT PendingContainerTrack : public Track
{
public:
    enum class State {
        Loading,
        Empty,
        Failed,
    };

    PendingContainerTrack(ElisaUtils::PlayListEntryType containerType,
                          QString containerTitle,
                          QString providerRestoreId = {},
                          QUrl resourceUrl = {},
                          TrackNotifier *notifier = nullptr);
    ~PendingContainerTrack() override;

    [[nodiscard]] ElisaUtils::PlayListEntryType entryType() const override;
    [[nodiscard]] TrackRestoreData toRestoreData() const override;

    [[nodiscard]] State state() const;

    void markEmpty();
    void markFailed(const QString &reason);

private:
    ElisaUtils::PlayListEntryType mContainerType = ElisaUtils::Unknown;
    QString mProviderRestoreId;
    State mState = State::Loading;
};
