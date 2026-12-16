/*
   SPDX-FileCopyrightText: 2018 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#ifndef TRACKMETADATAMODEL_H
#define TRACKMETADATAMODEL_H

#include "elisaLib_export.h"

#include "datatypes.h"
#include "elisautils.h"
#include "filescanner.h"
#include "modeldataloader.h"
#include "track/abstracttrackresolver.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QMutex>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>

class MusicListenersManager;

class ELISALIB_EXPORT TrackMetadataModel : public QAbstractListModel
{
    Q_OBJECT

    QML_ELEMENT

    Q_PROPERTY(QUrl coverUrl READ coverUrl NOTIFY coverUrlChanged)

    Q_PROPERTY(QString fileUrl READ fileUrl NOTIFY fileUrlChanged)

    Q_PROPERTY(qulonglong databaseId READ databaseId NOTIFY databaseIdChanged)

    Q_PROPERTY(MusicListenersManager *manager READ manager WRITE setManager NOTIFY managerChanged)

    Q_PROPERTY(AbstractTrackResolver *trackResolver READ trackResolver WRITE setTrackResolver NOTIFY trackResolverChanged)

    Q_PROPERTY(QString lyrics READ lyrics NOTIFY lyricsChanged)

    Q_PROPERTY(bool canModifyMetadata READ canModifyMetadata NOTIFY trackCapabilitiesChanged)

    Q_PROPERTY(bool hasLocalFile READ hasLocalFile NOTIFY trackCapabilitiesChanged)

    Q_PROPERTY(bool canAddMoreMetadata READ canAddMoreMetadata NOTIFY trackCapabilitiesChanged)

    Q_PROPERTY(bool showFormImage READ showFormImage NOTIFY trackCapabilitiesChanged)

    Q_PROPERTY(bool canDelete READ canDelete NOTIFY trackCapabilitiesChanged)

public:
    enum ColumnRoles {
        ItemNameRole = Qt::UserRole + 1,
        ItemTypeRole,
        HasDataRole,
    };

    Q_ENUM(ColumnRoles)

    enum ItemType {
        TextEntry,
        UrlEntry,
        IntegerEntry,
        RatingEntry,
        DateEntry,
        DurationEntry,
        LongTextEntry,
    };

    Q_ENUM(ItemType)

    using TrackDataType = DataTypes::TrackDataType;

    explicit TrackMetadataModel(QObject *parent = nullptr);

    ~TrackMetadataModel() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

    QHash<int, QByteArray> roleNames() const override;

    QUrl coverUrl() const;

    QString fileUrl() const;

    MusicListenersManager *manager() const;

    AbstractTrackResolver *trackResolver() const;

    QString lyrics() const;
    QString lyricsLocation() const;

    qulonglong databaseId() const;

    [[nodiscard]] bool canModifyMetadata() const;

    [[nodiscard]] bool hasLocalFile() const;

    [[nodiscard]] bool canAddMoreMetadata() const;

    [[nodiscard]] bool showFormImage() const;

    [[nodiscard]] bool canDelete() const;

Q_SIGNALS:

    void coverUrlChanged();

    void fileUrlChanged();

    void managerChanged();

    void trackResolverChanged();

    void lyricsChanged();

    void databaseIdChanged();

    void trackCapabilitiesChanged();

public Q_SLOTS:

    void initializeWithTrack(const TrackPtr &track);

    void initializeByIdAndUrl(ElisaUtils::PlayListEntryType type, qulonglong databaseId, const QUrl &url);

    void initializeByUrl(ElisaUtils::PlayListEntryType type, const QUrl &url);

    void initializeForNewRadio();

    void setManager(MusicListenersManager *newManager);

    void setTrackResolver(AbstractTrackResolver *resolver);

protected:
    void saveChanges();

    void undoChanges();

    virtual void filterDataFromTrackData();

    virtual void onCurrentTrackUpdated();

    virtual void onModelCleared();

    [[nodiscard]] const TrackPtr &track() const;

    void removeMetaData(DataTypes::ColumnsRoles metaData);

    TrackDataType::mapped_type dataFromType(TrackDataType::key_type metaData) const;

    virtual void fillLyricsDataFromTrack();

    const TrackDataType &allTrackData() const;

    virtual void initialize(MusicListenersManager *newManager, DatabaseInterface *trackDatabase);

    ModelDataLoader &modelDataLoader();

    const TrackDataType &displayedTrackData() const;

    DataTypes::ColumnsRoles trackKey(int index) const;

    void removeDataByIndex(int index);

    void addDataByIndex(int index);

    static QString nameFromRole(DataTypes::ColumnsRoles role);

    bool metadataExists(DataTypes::ColumnsRoles metadataRole) const;

    virtual void fillDataFromTrackData(const TrackMetadataModel::TrackDataType &trackData);

    virtual void fillDataForNewRadio();

private Q_SLOTS:

    void lyricsValueIsReady();

    void onTracksChanged(const QList<TrackChange> &changes);

    void onTracksReplaced(const QList<TrackReplacement> &replacements);

private:
    void clearModelData();

    void resolveTrack(ElisaUtils::PlayListEntryType type, qulonglong databaseId, const QUrl &url);

    void populateFromTrack(const TrackPtr &track);

    void fetchLyrics();

    void resetDisplayData();

    TrackDataType mFullData;

    TrackDataType mDisplayData;

    QUrl mCoverImage;

    QUrl mFileUrl;

    qulonglong mDatabaseId = 0;

    QList<TrackDataType::key_type> mDisplayKeys;

    ModelDataLoader mDataLoader;

    MusicListenersManager *mManager = nullptr;

    QPointer<AbstractTrackResolver> mTrackResolver;

    TrackPtr mTrack;

    // Bumped whenever the model is re-initialized or a new lyrics lookup starts;
    // a lookup result is only applied if it was started at the current generation.
    quint64 mLyricsGeneration = 0;

    struct LyricsLookupResult {
        quint64 generation = 0;

        QString content;

        QString location; // should be empty if is embedded
    };

    QFutureWatcher<LyricsLookupResult> mLyricsValueWatcher;
};

#endif // TRACKMETADATAMODEL_H
