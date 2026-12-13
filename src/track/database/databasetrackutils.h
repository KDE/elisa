/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "datatypes.h"
#include "elisautils.h"
#include "trackprovider.h"

#include <QString>
#include <QStringView>

#include <optional>

namespace DatabaseTrackUtils
{
[[nodiscard]] inline qulonglong parsePositiveId(QStringView text)
{
    if (text.isEmpty() || text == u"0") {
        return 0;
    }
    bool ok = false;
    const qulonglong value = text.toULongLong(&ok);
    return ok ? value : 0;
}

[[nodiscard]] inline std::optional<TrackLookupKey> numericProviderIdKey(ElisaUtils::PlayListEntryType entryType, QStringView restoreId)
{
    const qulonglong numericId = parsePositiveId(restoreId);
    if (numericId == 0) {
        return std::nullopt;
    }
    return TrackLookupKey{TrackProviderIdKey{.entryType = entryType, .providerRestoreId = QString::number(numericId)}};
}

[[nodiscard]] inline std::optional<TrackLookupKey> databaseIdKeyForEntry(const DataTypes::EntryData &entry, ElisaUtils::PlayListEntryType expectedType)
{
    if (!entry.musicData.hasElementType() || entry.musicData.elementType() != expectedType) {
        return std::nullopt;
    }
    const qulonglong id = entry.musicData.databaseId();
    if (id == 0) {
        return std::nullopt;
    }
    return TrackLookupKey{TrackProviderIdKey{.entryType = expectedType, .providerRestoreId = QString::number(id)}};
}
} // namespace DatabaseTrackUtils
