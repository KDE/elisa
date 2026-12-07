/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "trackrestoredata.h"

namespace
{
std::optional<int> parseOptionalNonNegativeInt(const QString &text)
{
    if (text.isEmpty()) {
        return std::nullopt;
    }
    bool ok = false;
    const int value = text.toInt(&ok);
    if (!ok || value < 0) {
        return std::nullopt;
    }
    return value;
}
} // namespace

QStringList TrackRestoreData::toStringList() const
{
    return {
        providerRestoreId,
        title,
        artist,
        album,
        trackNumber.has_value() ? QString::number(*trackNumber) : QString{},
        discNumber.has_value() ? QString::number(*discNumber) : QString{},
        QString::number(static_cast<int>(entryType)),
        resourceUrl.toString(),
    };
}

std::optional<TrackRestoreData> TrackRestoreData::fromStringList(const QStringList &serialized)
{
    if (serialized.size() != 7 && serialized.size() != 8) {
        return std::nullopt;
    }

    TrackRestoreData data;
    data.providerRestoreId = serialized[0];
    data.title = serialized[1];
    data.artist = serialized[2];
    data.album = serialized[3];
    data.trackNumber = parseOptionalNonNegativeInt(serialized[4]);
    data.discNumber = parseOptionalNonNegativeInt(serialized[5]);

    bool typeOk = false;
    const int rawType = serialized[6].toInt(&typeOk);
    if (typeOk && rawType >= 0 && rawType <= static_cast<int>(ElisaUtils::Unknown)) {
        data.entryType = static_cast<ElisaUtils::PlayListEntryType>(rawType);
    } else {
        data.entryType = ElisaUtils::Unknown;
    }

    if (serialized.size() == 8 && !serialized[7].isEmpty()) {
        data.resourceUrl = QUrl{serialized[7]};
    }

    return data;
}
