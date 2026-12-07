/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#pragma once

#include "datatypes.h"
#include "elisaLib_export.h"
#include "elisautils.h"
#include "track.h"
#include "trackrestoredata.h"

#include <QCoroTask>
#include <QList>
#include <QObject>

class TrackNotifier;

class ELISALIB_EXPORT AbstractTrackResolver : public QObject
{
    Q_OBJECT

public:
    explicit AbstractTrackResolver(QObject *parent = nullptr);
    ~AbstractTrackResolver() override = default;

    [[nodiscard]] virtual TrackNotifier *notifier() const = 0;

    [[nodiscard]] virtual TrackPtr trackForEntry(const DataTypes::EntryData &entry) = 0;
    [[nodiscard]] virtual TrackPtr trackForRestore(const TrackRestoreData &data) = 0;

    [[nodiscard]] virtual bool isContainerType(ElisaUtils::PlayListEntryType type) const = 0;
    [[nodiscard]] virtual QCoro::Task<QList<TrackPtr>> expandContainer(TrackRestoreData container) = 0;
    virtual void setActiveTrack(const TrackPtr &track) = 0;
};
