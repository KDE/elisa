/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "filetrack.h"

#include <utility>

namespace
{
bool isPlaceholderForUrl(const QString &title, const QUrl &url)
{
    return title.isEmpty() || title == url.fileName() || title == url.toDisplayString();
}

DataTypes::TrackDataType makeInitialFileMetadata(const QUrl &resourceUrl, const QString &titleHint)
{
    DataTypes::TrackDataType meta;
    if (!titleHint.isEmpty()) {
        meta[DataTypes::TitleRole] = titleHint;
    }
    if (!resourceUrl.isEmpty()) {
        meta[DataTypes::ResourceRole] = resourceUrl;
    }
    return meta;
}
} // namespace

FileTrack::FileTrack(const QUrl &resourceUrl, const QString &titleHint, TrackNotifier *notifier)
    : Track(makeInitialFileMetadata(resourceUrl, titleHint), notifier, true)
{
}

FileTrack::~FileTrack() = default;

ElisaUtils::PlayListEntryType FileTrack::entryType() const
{
    return ElisaUtils::FileName;
}

bool FileTrack::canModifyMetadata() const
{
    return metadata().resourceURI().isLocalFile();
}

ChangedRoles FileTrack::setMetadata(DataTypes::TrackDataType metadata)
{
    const QUrl resourceUrl = metadata.resourceURI();

    const QString incomingTitle = metadata.title();
    if (isPlaceholderForUrl(incomingTitle, resourceUrl)) {
        const QString existingTitle = this->metadata().title();
        if (!existingTitle.isEmpty()) {
            metadata[DataTypes::TitleRole] = existingTitle;
        }
    }

    mScanned = true;
    return Track::setMetadata(std::move(metadata));
}

bool FileTrack::isScanned() const
{
    return mScanned;
}
