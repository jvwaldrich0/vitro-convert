// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engines.h"
#include "formats.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <vector>

class Look;
class Run;
class Tracker;
class Work;

// The files, kept together by kind, with what they become, and the work: how many at the same time, and how it goes.
class Queue : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("one for the window")
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int ready MEMBER m_ready NOTIFY changed) // that can be converted now
    Q_PROPERTY(int failed MEMBER m_failed NOTIFY changed)
    Q_PROPERTY(int done MEMBER m_done NOTIFY changed)
    Q_PROPERTY(int left MEMBER m_left NOTIFY changed) // waiting or in work
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool looking MEMBER m_looking NOTIFY changed)
    Q_PROPERTY(double part MEMBER m_part NOTIFY moved) // of all, 0 to 1
    Q_PROPERTY(double seconds MEMBER m_seconds NOTIFY moved) // left, or -1
    Q_PROPERTY(QVariantMap groups MEMBER m_groups NOTIFY groupsChanged) // by the number of the kind
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged) // empty is beside each original
    Q_PROPERTY(bool gpu READ gpu NOTIFY groupsChanged) // the graphics card can encode
    Q_PROPERTY(bool confined READ confined CONSTANT)
    Q_PROPERTY(QStringList lacking MEMBER m_lacking NOTIFY groupsChanged) // tools that files here would need

public:
    enum State { Looking, Ready, Unfit, Waiting, Working, Done, Failed, Stopped };
    Q_ENUM(State)

    explicit Queue(QObject *parent = nullptr);
    ~Queue() override;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_rows.size()); }
    bool busy() const { return m_left > 0; }
    bool gpu() const { return !m_engines.tools().encoder.isEmpty(); }
    bool confined() const;
    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);

    Q_INVOKABLE void add(const QStringList &paths); // files, and folders with files
    Q_INVOKABLE void addUrls(const QList<QUrl> &urls);
    Q_INVOKABLE void choose(int kind, const QString &what, const QVariant &value); // to, quality, size, strip, codec, gpu
    Q_INVOKABLE void start(); // all that is ready
    Q_INVOKABLE void retry(quint64 id);
    Q_INVOKABLE void retryAll();
    Q_INVOKABLE void again(quint64 id); // one that is done, for another format
    Q_INVOKABLE void cancel(quint64 id);
    Q_INVOKABLE void cancelAll();
    Q_INVOKABLE void remove(quint64 id); // from the list; the file stays
    Q_INVOKABLE void clear(bool all); // or only what is done
    Q_INVOKABLE void see(quint64 id); // makes the small picture
    Q_INVOKABLE void open(quint64 id) const;
    Q_INVOKABLE void show(quint64 id) const; // in its folder
    Q_INVOKABLE void openResults() const;
    Q_INVOKABLE void lookAgain() { m_engines.look(); }
    Q_INVOKABLE QString size(qint64 bytes) const;
    Q_INVOKABLE QString package(const QString &tool) const { return Engines::package(tool); }
    Q_INVOKABLE bool has(const QString &tool) const;
    Q_INVOKABLE QString local(const QUrl &url) const { return url.toLocalFile(); }
    Q_INVOKABLE QUrl url(const QString &path) const { return QUrl::fromLocalFile(path); }
    Q_INVOKABLE bool canWrite(const QString &folder) const;
    QString pathAt(int row, bool result) const;
    static inline int atOnce = 0; // at the same time, for the tests; 0 follows the processor

Q_SIGNALS:
    void changed();
    void moved();
    void groupsChanged();
    void folderChanged();
    void ended(int good, int bad, bool stopped); // the last one of a start
    void refused(int files); // that aren't of a kind that can be converted

private:
    struct Row {
        quint64 id = 0;
        QString path;
        Formats::Info info;
        State state = Looking;
        Formats::Want want; // as it was when it started
        QString problem, detail, warning, result, small;
        qint64 bytes = 0;
        double part = 0, cost = 1;
        int threads = 1, memory = 0;
        bool copied = false, seen = false, counted = false; // counted: in the run that goes on
        QElapsedTimer clock;
        Look *look = nullptr;
        Work *work = nullptr;
    };
    int rowOf(quint64 id) const;
    Row *find(quint64 id);
    void touch(quint64 id);
    void append(const QStringList &files);
    void lookNext();
    void looked(quint64 id, Look *look);
    void settle(int row); // to the others of its kind
    void begin(Row &row);
    void next();
    void finished(quint64 id);
    void tally();
    void regroup();
    void measure();
    double units(const Row &row) const;
    Formats::Want wantOf(const Formats::Info &info) const;
    QString facts(const Formats::Info &info) const;
    QString toFolder(const Row &row) const;

    Engines m_engines;
    std::vector<std::unique_ptr<Row>> m_rows;
    QHash<int, Formats::Want> m_wants;
    QVariantMap m_groups;
    QStringList m_lacking;
    QString m_folder;
    quint64 m_last = 0;
    int m_ready = 0, m_failed = 0, m_done = 0, m_left = 0, m_looks = 0, m_smalls = 0;
    bool m_looking = false, m_stopped = false;
    double m_part = 0, m_seconds = -1, m_rate = 0, m_before = 0;
    QHash<QString, double> m_scale; // how long it takes here, against what was expected
    QTimer m_tick, m_soon;
    QElapsedTimer m_since;
    std::unique_ptr<Tracker> m_tracker;
    const int m_threads;
    const qint64 m_memory; // megabytes
};
