/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "track.h"

#include <QString>

#include <optional>

class RadioTrackProvider;

class ELISALIB_EXPORT RadioTrack : public Track
{
public:
    struct LiveStreamMetadata {
        QString title;
        QString artist;

        bool operator==(const LiveStreamMetadata &) const = default;
    };

    RadioTrack(DataTypes::TrackDataType metadata, std::optional<qulonglong> databaseId, TrackNotifier *notifier = nullptr);
    ~RadioTrack() override;

    [[nodiscard]] ElisaUtils::PlayListEntryType entryType() const override;
    [[nodiscard]] std::optional<qulonglong> databaseId() const;
    [[nodiscard]] bool isLiveStream() const override;
    [[nodiscard]] bool canModifyMetadata() const override;
    [[nodiscard]] bool canDelete() const override;

    [[nodiscard]] QList<DataTypes::ColumnsRoles> metadataFields() const override;
    [[nodiscard]] bool isMetadataFieldReadOnly(DataTypes::ColumnsRoles role) const override;
    [[nodiscard]] bool isMetadataFieldRemovable(DataTypes::ColumnsRoles role) const override;

    [[nodiscard]] QString effectiveTitle() const override;
    [[nodiscard]] QString effectiveArtist() const override;
    [[nodiscard]] std::optional<std::chrono::milliseconds> effectiveDuration() const override;

    void setLiveStreamMetadata(const QString &streamTitle, const QString &streamArtist);
    void clearLiveStreamMetadata();
    void setRuntimeDuration(std::chrono::milliseconds runtimeDuration) override;

    [[nodiscard]] TrackRestoreData toRestoreData() const override;

    [[nodiscard]] std::optional<LiveStreamMetadata> liveStreamMetadata() const;

    void adoptDatabaseIdentity(qulonglong databaseId, DataTypes::TrackDataType metadata);
    void adoptFallbackMetadata(const DataTypes::TrackDataType &fallback) override;

private:
    friend class RadioTrackProvider;

    std::optional<qulonglong> mDatabaseId;
    std::optional<LiveStreamMetadata> mLiveMetadata;
};
