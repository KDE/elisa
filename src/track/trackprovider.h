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
#include <QPointer>
#include <QString>
#include <QUrl>

#include <expected>
#include <optional>
#include <variant>

class TrackNotifier;

enum class ResolveError {
    NotFound,
    TemporarilyUnavailable,
    Failed,
    Cancelled,
};

using LookupResult = std::expected<TrackPtr, ResolveError>;
using ExpansionResult = std::expected<QList<TrackPtr>, ResolveError>;

struct ELISALIB_EXPORT TrackMatchCriteria {
    QString title;
    QString artist;
    std::optional<QString> album;
    std::optional<int> trackNumber;
    std::optional<int> discNumber;

    bool operator==(const TrackMatchCriteria &) const = default;

    [[nodiscard]] bool isEmpty() const;
};

ELISALIB_EXPORT size_t qHash(const TrackMatchCriteria &criteria, size_t seed = 0);

struct ELISALIB_EXPORT TrackProviderIdKey {
    ElisaUtils::PlayListEntryType entryType = ElisaUtils::Unknown;
    std::variant<qulonglong, QString> providerRestoreId;

    bool operator==(const TrackProviderIdKey &) const = default;
};

ELISALIB_EXPORT size_t qHash(const TrackProviderIdKey &key, size_t seed = 0);

struct ELISALIB_EXPORT TrackUrlKey {
    QUrl url;

    bool operator==(const TrackUrlKey &) const = default;
};

ELISALIB_EXPORT size_t qHash(const TrackUrlKey &key, size_t seed = 0);

using TrackLookupKey = std::variant<TrackProviderIdKey, TrackUrlKey, TrackMatchCriteria>;

ELISALIB_EXPORT size_t qHash(const TrackLookupKey &key, size_t seed = 0);

struct NotHandled { };

struct DeferredLookup {
    QList<TrackLookupKey> candidates;
};

using ResolveDecision = std::variant<NotHandled, TrackPtr, DeferredLookup>;

class ELISALIB_EXPORT TrackProvider : public QObject
{
    Q_OBJECT

public:
    explicit TrackProvider(TrackNotifier *notifier, QObject *parent = nullptr);
    ~TrackProvider() override;

    [[nodiscard]] virtual ResolveDecision resolveEntry(const DataTypes::EntryData &entry);
    [[nodiscard]] virtual ResolveDecision resolveRestore(const TrackRestoreData &data);

    [[nodiscard]] virtual QCoro::Task<LookupResult> lookupTrack(TrackLookupKey key) = 0;

    [[nodiscard]] virtual bool isContainerType(ElisaUtils::PlayListEntryType type) const;
    [[nodiscard]] virtual QCoro::Task<ExpansionResult> expandContainer(TrackRestoreData container);
    virtual void onActiveTrackChanged(const TrackPtr &track);

Q_SIGNALS:
    void tracksAvailable();

protected:
    [[nodiscard]] TrackNotifier *notifier() const;

private:
    QPointer<TrackNotifier> mNotifier;
};
