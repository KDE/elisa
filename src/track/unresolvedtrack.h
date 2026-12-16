/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "track.h"

#include <QString>

#include <chrono>
#include <optional>

// for a track that is either still being loaded, or failed to load
class ELISALIB_EXPORT UnresolvedTrack : public Track
{
public:
    UnresolvedTrack(DataTypes::TrackDataType fallback,
                    ElisaUtils::PlayListEntryType entryType,
                    QString providerRestoreId = {},
                    TrackNotifier *notifier = nullptr);
    ~UnresolvedTrack() override;

    [[nodiscard]] ElisaUtils::PlayListEntryType entryType() const override;
    [[nodiscard]] bool isLiveStream() const override;
    [[nodiscard]] QList<DataTypes::ColumnsRoles> metadataFields() const override;
    [[nodiscard]] TrackRestoreData toRestoreData() const override;

    void setRuntimeDuration(std::chrono::milliseconds runtimeDuration) override;

    void replayBufferedCalls(Track &target) const;

private:
    ElisaUtils::PlayListEntryType mEntryType = ElisaUtils::Unknown;
    QString mProviderRestoreId;
    std::optional<std::chrono::milliseconds> mBufferedRuntimeDuration;
};
