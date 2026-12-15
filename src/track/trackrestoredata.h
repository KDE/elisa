/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "elisaLib_export.h"
#include "elisautils.h"

#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

// used for Elisa state-saving
struct ELISALIB_EXPORT TrackRestoreData {
    QString providerRestoreId;
    QString title;
    QString artist;
    QString album;
    std::optional<int> trackNumber;
    std::optional<int> discNumber;
    ElisaUtils::PlayListEntryType entryType = ElisaUtils::Unknown;
    QUrl resourceUrl;

    bool operator==(const TrackRestoreData &) const = default;

    [[nodiscard]] QStringList toStringList() const;
    [[nodiscard]] static std::optional<TrackRestoreData> fromStringList(const QStringList &serialized);
};
