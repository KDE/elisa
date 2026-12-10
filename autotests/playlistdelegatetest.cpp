/*
   SPDX-FileCopyrightText: 2026 Ian Monroe <imonroe@kde.org>

   SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include "datatypes.h"
#include "faketrackresolver.h"
#include "manageaudioplayer.h"
#include "mediaplaylist.h"
#include "mediaplaylistproxymodel.h"

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QStringList>
#include <QTest>
#include <QUrl>

class PlayListDelegateTest : public QObject
{
    Q_OBJECT

private:
    static void populateValidTracks(MediaPlayList &playlist, int count)
    {
        DataTypes::EntryDataList entries;
        entries.reserve(count);

        for (int i = 1; i <= count; ++i) {
            const QUrl url = QUrl::fromLocalFile(QStringLiteral("/music/track%1.mp3").arg(i));
            const QString title = QStringLiteral("Track %1").arg(i);
            DataTypes::TrackDataType td;
            td[DataTypes::DatabaseIdRole] = qulonglong(i);
            td[DataTypes::TitleRole] = title;
            td[DataTypes::ArtistRole] = QStringLiteral("Artist");
            td[DataTypes::AlbumRole] = QStringLiteral("Album %1").arg((i - 1) / 5 + 1);
            td[DataTypes::ResourceRole] = url;
            td[DataTypes::ElementTypeRole] = QVariant::fromValue(ElisaUtils::Track);
            entries.append(DataTypes::EntryData{td, title, url});
        }

        playlist.enqueueMultipleEntries(entries);
    }

    static std::unique_ptr<QQuickView> createDelegateView(MediaPlayListProxyModel &proxy, bool reuseItems)
    {
        auto view = std::make_unique<QQuickView>();
        view->rootContext()->setContextProperty(QStringLiteral("testProxy"), &proxy);
        view->rootContext()->setContextProperty(QStringLiteral("testReuseItems"), reuseItems);

        const QByteArray qmlSource = R"(
            pragma ComponentBehavior: Bound
            import QtQuick
            import org.kde.elisa

            Item {
                id: root
                width: 400
                height: 400

                property var notifications: []
                property int createdCount: 0

                function showPassiveNotification(message) {
                    notifications = notifications.concat([message])
                }

                function delegateEntryAt(row) {
                    const item = listView.itemAtIndex(row)
                    return item ? item.entry : null
                }

                function layoutNow() {
                    listView.forceLayout()
                }

                ListView {
                    id: listView
                    objectName: "listView"
                    anchors.fill: parent
                    reuseItems: testReuseItems
                    model: testProxy
                    delegate: Item {
                        id: delegateRoot
                        required property var model
                        property alias entry: entry
                        width: listView.width
                        height: 40

                        BasePlayListDelegate {
                            id: entry
                            width: delegateRoot.width
                            height: delegateRoot.height
                            model: delegateRoot.model
                            listView: listView
                            Component.onCompleted: root.createdCount += 1
                        }
                    }
                }
            }
        )";

        const QUrl testQmlUrl(QStringLiteral("qrc:/test/playlistdelegatetest.qml"));
        QQmlComponent component(view->engine());
        component.setData(qmlSource, testQmlUrl);
        Q_ASSERT_X(!component.isError(), "createDelegateView", qPrintable(component.errorString()));

        auto *rootItem = qobject_cast<QQuickItem *>(component.create(view->rootContext()));
        Q_ASSERT(rootItem);
        view->setContent(testQmlUrl, &component, rootItem);
        view->resize(400, 400);
        QMetaObject::invokeMethod(rootItem, "layoutNow");
        return view;
    }

private Q_SLOTS:
    void clearPlayListDoesNotEmitNotifications_data()
    {
        QTest::addColumn<bool>("reuseItems");
        QTest::newRow("reuseItems=false") << false;
        QTest::newRow("reuseItems=true") << true;
    }

    void clearPlayListDoesNotEmitNotifications()
    {
        QFETCH(bool, reuseItems);

        FakeTrackResolver resolver;
        MediaPlayList playlist(resolver);
        MediaPlayListProxyModel proxy;
        proxy.setPlayListModel(&playlist);

        populateValidTracks(playlist, 20);
        QCOMPARE(proxy.rowCount(), 20);
        QCOMPARE(proxy.data(proxy.index(0, 0), MediaPlayList::IsValidRole).toBool(), true);

        auto view = createDelegateView(proxy, reuseItems);
        auto *root = view->rootObject();
        QVERIFY(root);
        QTRY_VERIFY(root->property("createdCount").toInt() >= 10);

        proxy.clearPlayList();
        QCOMPARE(proxy.rowCount(), 0);
        QMetaObject::invokeMethod(root, "layoutNow");
        QCoreApplication::processEvents();

        QCOMPARE(root->property("notifications").toStringList(), QStringList{});

        // Also ensure destroying the view (draining any pooled delegates) emits no notifications.
        view.reset();
    }

    void removeRowsDoesNotEmitNotifications()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist(resolver);
        MediaPlayListProxyModel proxy;
        proxy.setPlayListModel(&playlist);

        populateValidTracks(playlist, 15);
        QCOMPARE(proxy.rowCount(), 15);

        auto view = createDelegateView(proxy, false);
        auto *root = view->rootObject();
        QVERIFY(root);
        QTRY_VERIFY(root->property("createdCount").toInt() >= 10);

        proxy.removeRows(0, 5);
        QCOMPARE(proxy.rowCount(), 10);
        QMetaObject::invokeMethod(root, "layoutNow");
        QCoreApplication::processEvents();

        QCOMPARE(root->property("notifications").toStringList(), QStringList{});
    }

    void trackInErrorUpdatesDelegateValidityWithoutDelegateNotification()
    {
        FakeTrackResolver resolver;
        MediaPlayList playlist(resolver);
        MediaPlayListProxyModel proxy;
        proxy.setPlayListModel(&playlist);

        populateValidTracks(playlist, 3);
        QCOMPARE(proxy.rowCount(), 3);

        auto view = createDelegateView(proxy, true);
        auto *root = view->rootObject();
        QVERIFY(root);
        QTRY_COMPARE(root->property("createdCount").toInt(), 3);

        ManageAudioPlayer player;
        player.setPlayListModel(&proxy);
        player.setUrlRole(MediaPlayList::ResourceRole);
        player.setCurrentTrack(proxy.index(0, 0));
        player.setPlayerError(Elisa::Error::ResourceError);
        QCoreApplication::processEvents();

        QCOMPARE(proxy.data(proxy.index(0, 0), MediaPlayList::IsValidRole).toBool(), false);
        QCOMPARE(proxy.data(proxy.index(1, 0), MediaPlayList::IsValidRole).toBool(), true);

        QVariant delegate0Var;
        QVERIFY(QMetaObject::invokeMethod(root, "delegateEntryAt", Q_RETURN_ARG(QVariant, delegate0Var), Q_ARG(QVariant, 0)));
        auto *delegate0 = delegate0Var.value<QObject *>();
        QVERIFY(delegate0);
        QCOMPARE(delegate0->property("title").toString(), QStringLiteral("Track 1"));
        QCOMPARE(delegate0->property("isValid").toBool(), false);

        QVariant delegate1Var;
        QVERIFY(QMetaObject::invokeMethod(root, "delegateEntryAt", Q_RETURN_ARG(QVariant, delegate1Var), Q_ARG(QVariant, 1)));
        auto *delegate1 = delegate1Var.value<QObject *>();
        QVERIFY(delegate1);
        QCOMPARE(delegate1->property("title").toString(), QStringLiteral("Track 2"));
        QCOMPARE(delegate1->property("isValid").toBool(), true);

        // Passive notifications are owned by ElisaMainWindow via ManageAudioPlayer::displayTrackError,
        // never by BasePlayListDelegate itself.
        QCOMPARE(root->property("notifications").toStringList(), QStringList{});
    }
};

QTEST_MAIN(PlayListDelegateTest)

#include "playlistdelegatetest.moc"
