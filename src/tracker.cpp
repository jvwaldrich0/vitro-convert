// SPDX-License-Identifier: GPL-3.0-or-later
#include "tracker.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QUrl>

using namespace Qt::StringLiterals;

static const QString Server = u"org.kde.kuiserver"_s, View = u"org.kde.JobViewV3"_s;

Tracker::Tracker(const QString &kind, const QString &title, const QString &from, const QString &to, QObject *parent)
    : QObject(parent)
{
    static int number = 0;
    m_own = u"/io/github/jvwaldrich0/VitroConvert/Job%1"_s.arg(++number);
    m_about = {{u"title"_s, title}, {u"descriptionLabel1"_s, tr("Source")}, {u"descriptionValue1"_s, from}, {u"descriptionLabel2"_s, tr("Destination")}, {u"descriptionValue2"_s, to}, {u"vitroJob"_s, kind}, {u"vitroCancel"_s, m_own}};
    m_wait.setSingleShot(true); // what is done in a moment isn't worth a notice
    connect(&m_wait, &QTimer::timeout, this, &Tracker::begin);
    m_wait.start(500);
}

Tracker::~Tracker()
{
    finish(1, {}, {});
}

void Tracker::begin()
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    bus.registerObject(m_own, this, QDBusConnection::ExportScriptableSlots);
    QDBusMessage call = QDBusMessage::createMethodCall(Server, u"/JobViewServer"_s, u"org.kde.JobViewServerV2"_s, u"requestView"_s);
    call << QStringLiteral(APP_ID) << 1 << QVariantMap(m_about); // it can be cancelled
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError())
            return;
        m_view = reply.value().path();
        QDBusConnection::sessionBus().connect(Server, m_view, View, u"cancelRequested"_s, this, SLOT(asked()));
        send(m_about);
        progress(m_done, m_total, m_left);
    });
}

void Tracker::send(const QVariantMap &what)
{
    if (m_view.isEmpty())
        return;
    QDBusMessage call = QDBusMessage::createMethodCall(Server, m_view, View, u"update"_s);
    call << what;
    QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
}

void Tracker::progress(qint64 done, qint64 total, double left)
{
    m_done = done;
    m_total = total;
    m_left = left;
    if (m_view.isEmpty() || (m_clock.isValid() && m_clock.elapsed() < 250))
        return;
    m_clock.start();
    QVariantMap what{{u"percent"_s, uint(total > 0 ? qBound(0ll, done * 100 / total, 100ll) : 0)}};
    if (total > 0) {
        what[u"totalBytes"_s] = qulonglong(total); // of the originals
        what[u"processedBytes"_s] = qulonglong(done);
        what[u"speed"_s] = qulonglong(left > 0 ? double(total - done) / left : 0); // the desktop tells the time from it
    }
    send(what);
}

void Tracker::finish(int code, const QString &error, const QString &made)
{
    if (std::exchange(m_ended, true))
        return;
    m_wait.stop();
    if (!m_view.isEmpty()) {
        QVariantMap last;
        if (!code)
            last[u"percent"_s] = 100u;
        if (!made.isEmpty())
            last[u"destUrl"_s] = QUrl::fromLocalFile(made).toString();
        send(last);
        QDBusMessage call = QDBusMessage::createMethodCall(Server, m_view, View, u"terminate"_s);
        call << uint(code) << error << QVariantMap();
        QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
    }
    QDBusConnection::sessionBus().unregisterObject(m_own);
}
