/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "databaseinterface.h"
#include "track/database/databasetrackbridge.h"
#include "track/database/databasetrackprovider.h"
#include "track/database/radiotrackprovider.h"
#include "track/file/filetrackprovider.h"
#include "track/trackresolver.h"

#include <memory>

class PlaylistTestTrackResolver
{
public:
    explicit PlaylistTestTrackResolver(DatabaseInterface *database)
        : mBridge(std::make_unique<DatabaseTrackBridge>(database))
        , mResolver(std::make_unique<TrackResolver>())
        , mDatabaseProvider(std::make_unique<DatabaseTrackProvider>(mBridge.get(), &mResolver->notifier()))
        , mRadioProvider(std::make_unique<RadioTrackProvider>(mBridge.get(), &mResolver->notifier()))
        , mFileProvider(std::make_unique<FileTrackProvider>(&mResolver->notifier()))
    {
        mResolver->registerProvider(mDatabaseProvider.get());
        mResolver->registerProvider(mRadioProvider.get());
        mResolver->registerProvider(mFileProvider.get());
    }

    [[nodiscard]] TrackResolver *resolver() const
    {
        return mResolver.get();
    }

    [[nodiscard]] RadioTrackProvider *radioProvider() const
    {
        return mRadioProvider.get();
    }

private:
    std::unique_ptr<DatabaseTrackBridge> mBridge;
    std::unique_ptr<TrackResolver> mResolver;
    std::unique_ptr<DatabaseTrackProvider> mDatabaseProvider;
    std::unique_ptr<RadioTrackProvider> mRadioProvider;
    std::unique_ptr<FileTrackProvider> mFileProvider;
};