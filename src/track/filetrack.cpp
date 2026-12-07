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
    , mHasPlaceholderTitle(!titleHint.isEmpty())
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
    QUrl resourceUrl = metadata.resourceURI();
    if (resourceUrl.isEmpty()) {
        resourceUrl = this->metadata().resourceURI();
        if (!resourceUrl.isEmpty()) {
            metadata[DataTypes::ResourceRole] = resourceUrl;
        }
    }

    const QString incomingTitle = metadata.title();
    const bool incomingIsPlaceholder = isPlaceholderForUrl(incomingTitle, resourceUrl);
    if (incomingIsPlaceholder) {
        const QString existingTitle = this->metadata().title();
        if (!existingTitle.isEmpty()) {
            metadata[DataTypes::TitleRole] = existingTitle;
        } else {
            mHasPlaceholderTitle = !incomingTitle.isEmpty();
        }
    } else {
        mHasPlaceholderTitle = false;
    }

    mScanned = true;
    return Track::setMetadata(std::move(metadata));
}

bool FileTrack::isScanned() const
{
    return mScanned;
}
