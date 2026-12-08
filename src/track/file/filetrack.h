/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "track.h"

#include <QString>
#include <QUrl>

class ELISALIB_EXPORT FileTrack : public Track
{
public:
    explicit FileTrack(const QUrl &resourceUrl, const QString &titleHint = {}, TrackNotifier *notifier = nullptr);
    ~FileTrack() override;

    [[nodiscard]] ElisaUtils::PlayListEntryType entryType() const override;
    [[nodiscard]] bool canModifyMetadata() const override;

    ChangedRoles setMetadata(DataTypes::TrackDataType metadata) override;

    [[nodiscard]] bool isScanned() const;

private:
    bool mScanned = false;
    bool mHasPlaceholderTitle = false;
};
