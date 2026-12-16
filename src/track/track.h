/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisa.h"
#include "elisaLib_export.h"
#include "elisautils.h"
#include "tracknotifier.h"
#include "trackrestoredata.h"
#include "trackutils.h"

#include <QList>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <chrono>
#include <expected>
#include <memory>
#include <optional>

class Track;

using TrackPtr = std::shared_ptr<Track>;
using WeakTrackPtr = std::weak_ptr<Track>;

// contains TrackDataType, which has the actual details about the track
// Track and its subtypes are used to control the lifetime of track - loading, loaded, unavailable etc -
// and to contain the complexity and attributes of different sources

// to avoid the overhead of being a QObject, emitChanged calls methods on the TrackNotifier
class ELISALIB_EXPORT Track : public std::enable_shared_from_this<Track>
{
    Q_DISABLE_COPY_MOVE(Track)

public:
    virtual ~Track();

    [[nodiscard]] const DataTypes::TrackDataType &metadata() const;
    [[nodiscard]] bool isAvailable() const;
    [[nodiscard]] const QString &unavailableReason() const;

    [[nodiscard]] QString displayTitle() const;
    [[nodiscard]] QString displayUrl() const;
    [[nodiscard]] QString effectiveAlbumArtist() const;

    [[nodiscard]] virtual ElisaUtils::PlayListEntryType entryType() const = 0;
    [[nodiscard]] virtual QString effectiveTitle() const;
    [[nodiscard]] virtual QString effectiveArtist() const;
    [[nodiscard]] virtual std::optional<std::chrono::milliseconds> effectiveDuration() const;
    [[nodiscard]] virtual bool isLiveStream() const;
    [[nodiscard]] virtual bool canModifyMetadata() const;
    [[nodiscard]] virtual bool canDelete() const;
    [[nodiscard]] virtual bool canAddMoreMetadata() const;
    [[nodiscard]] virtual bool hasLocalFile() const;

    [[nodiscard]] virtual QList<DataTypes::ColumnsRoles> metadataFields() const;
    [[nodiscard]] virtual bool isMetadataFieldReadOnly(DataTypes::ColumnsRoles role) const;
    [[nodiscard]] virtual bool isMetadataFieldRemovable(DataTypes::ColumnsRoles role) const;
    [[nodiscard]] virtual std::expected<void, QString> validateMetadata(const DataTypes::TrackDataType &draft) const;

    [[nodiscard]] virtual TrackRestoreData toRestoreData() const;

    virtual ChangedRoles setMetadata(DataTypes::TrackDataType metadata);
    void setAvailable(bool available, QString reason = {});

    virtual void setRuntimeDuration(std::chrono::milliseconds runtimeDuration);
    virtual void notifyPlaybackError(Elisa::Error error);
    virtual void adoptFallbackMetadata(const DataTypes::TrackDataType &fallback);

protected:
    Track(DataTypes::TrackDataType metadata, TrackNotifier *notifier = nullptr, bool available = true, QString unavailableReason = {});

    void emitChanged(ChangedRoles roles);

private:
    DataTypes::TrackDataType mMetadata;
    QPointer<TrackNotifier> mNotifier;
    bool mAvailable = true;
    QString mUnavailableReason;
};

Q_DECLARE_METATYPE(TrackPtr)
