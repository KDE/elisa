/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "track.h"

class DatabaseTrackProvider;

class ELISALIB_EXPORT DatabaseTrack : public Track
{
public:
    DatabaseTrack(qulonglong databaseId, DataTypes::TrackDataType metadata, TrackNotifier *notifier = nullptr);
    ~DatabaseTrack() override;

    [[nodiscard]] ElisaUtils::PlayListEntryType entryType() const override;
    [[nodiscard]] bool canModifyMetadata() const override;
    [[nodiscard]] TrackRestoreData toRestoreData() const override;

private:
    friend class DatabaseTrackProvider;

    [[nodiscard]] qulonglong databaseId() const;

    qulonglong mDatabaseId = 0;
};
