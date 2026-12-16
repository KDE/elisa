/*
   SPDX-FileCopyrightText: 2020 (c) Matthieu Gallien <matthieu_gallien@yahoo.fr>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "editabletrackmetadatamodel.h"

#include <KLocalizedString>

EditableTrackMetadataModel::EditableTrackMetadataModel(QObject *parent)
    : TrackMetadataModel(parent)
{
}

QVariant EditableTrackMetadataModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }

    auto result = QVariant{};

    const auto currentKey = trackKey(index.row());

    switch (role) {
    case ReadOnlyRole: {
        const bool trackReadOnly = !track() || track()->isMetadataFieldReadOnly(currentKey);
        result = trackReadOnly || (currentKey == DataTypes::LyricsRole && !lyricsLocation().isEmpty());
        break;
    }
    case RemovableFieldRole:
        result = track() ? track()->isMetadataFieldRemovable(currentKey) : false;
        break;
    default:
        result = TrackMetadataModel::data(index, role);
    }

    return result;
}

QHash<int, QByteArray> EditableTrackMetadataModel::roleNames() const
{
    auto names = TrackMetadataModel::roleNames();

    names[EditableColumnRoles::ReadOnlyRole] = "isReadOnly";
    names[EditableColumnRoles::RemovableFieldRole] = "isRemovable";

    return names;
}

bool EditableTrackMetadataModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    auto result = TrackMetadataModel::setData(index, value, role);

    if (result) {
        modelHasBeenModified();
        validData();
    }

    return result;
}

void EditableTrackMetadataModel::saveData()
{
    validData();
    if (!mIsDataValid) {
        return;
    }

    saveChanges();
    if (mIsDirty) {
        mIsDirty = false;
        Q_EMIT isDirtyChanged();
    }

    auto newTrackData = allTrackData();

    newTrackData[DataTypes::ResourceRole] = QUrl::fromUserInput(newTrackData[DataTypes::ResourceRole].toString());

    QString imageUrl = dataFromType(DataTypes::ImageUrlRole).toString();
    if (!imageUrl.isEmpty() && !imageUrl.startsWith(QStringLiteral("http://")) && !imageUrl.startsWith(QStringLiteral("https://"))
        && !imageUrl.startsWith(QStringLiteral("file://"))) {
        newTrackData[DataTypes::ImageUrlRole] = QUrl::fromUserInput(QStringLiteral("file:/").append(imageUrl));
    }

    Q_EMIT saveTrackModified({newTrackData});
}

void EditableTrackMetadataModel::resetData()
{
    undoChanges();
    if (mIsDirty) {
        mIsDirty = false;
        Q_EMIT isDirtyChanged();
    }
}

void EditableTrackMetadataModel::deleteRadio()
{
    auto &track = displayedTrackData();
    if (track[DataTypes::DatabaseIdRole].toULongLong()) {
        Q_EMIT deleteRadioData(track[DataTypes::DatabaseIdRole].toULongLong());
    }
}

void EditableTrackMetadataModel::removeData(int index)
{
    removeDataByIndex(index);

    modelHasBeenModified();

    validData();
}

void EditableTrackMetadataModel::addData(int index)
{
    addDataByIndex(index);

    modelHasBeenModified();
    validData();
}

void EditableTrackMetadataModel::filterDataFromTrackData()
{
    TrackMetadataModel::filterDataFromTrackData();
    validData();
}

void EditableTrackMetadataModel::fillLyricsDataFromTrack()
{
    TrackMetadataModel::fillLyricsDataFromTrack();
    validData();
}

void EditableTrackMetadataModel::onCurrentTrackUpdated()
{
    if (mIsDirty) {
        Q_EMIT trackCapabilitiesChanged();
        return;
    }
    TrackMetadataModel::onCurrentTrackUpdated();
}

void EditableTrackMetadataModel::onModelCleared()
{
    if (mIsDirty) {
        mIsDirty = false;
        Q_EMIT isDirtyChanged();
    }
    if (!mErrorMessage.isEmpty()) {
        mErrorMessage.clear();
        Q_EMIT errorMessageChanged();
    }
    if (mIsDataValid) {
        mIsDataValid = false;
        Q_EMIT isDataValidChanged();
    }
}

void EditableTrackMetadataModel::initialize(MusicListenersManager *newManager, DatabaseInterface *trackDatabase)
{
    TrackMetadataModel::initialize(newManager, trackDatabase);

    connect(this, &EditableTrackMetadataModel::saveTrackModified, &modelDataLoader(), &ModelDataLoader::trackHasBeenModified);
    connect(this, &EditableTrackMetadataModel::deleteRadioData, &modelDataLoader(), &ModelDataLoader::removeRadio);
}

void EditableTrackMetadataModel::validData()
{
    const auto result = track() ? track()->validateMetadata(displayedTrackData())
                                : std::expected<void, QString>{std::unexpected(i18nc("@info:status Error message when track URL is invalid", "Invalid URL."))};

    const bool newValidState = result.has_value();
    const QString newErrorMessage = newValidState ? QString{} : result.error();

    if (mErrorMessage != newErrorMessage) {
        mErrorMessage = newErrorMessage;
        Q_EMIT errorMessageChanged();
    }

    if (mIsDataValid != newValidState) {
        mIsDataValid = newValidState;
        Q_EMIT isDataValidChanged();
    }
}

void EditableTrackMetadataModel::modelHasBeenModified()
{
    if (!mIsDirty) {
        mIsDirty = true;
        Q_EMIT isDirtyChanged();
    }
}

#include "moc_editabletrackmetadatamodel.cpp"
