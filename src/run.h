// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>

// One run of an engine, confined (see confine.h).
class Run : public QObject
{
    Q_OBJECT

public:
    struct Order {
        QString program; // its path
        QStringList arguments;
        QString input; // the path of the file; may be empty
        QString work;
        qint64 most = 0; // bytes that a file may get
        int memory = 0; // megabytes
        int seconds = 0; // of the processor
        int silence = 300; // seconds without a sign of life
        bool gpu = false;
    };
    enum End { Good, Failed, Cancelled, Stuck, TooBig, TooLong, NoMemory, Unconfined, Unreadable, Missing };

    explicit Run(const Order &order, QObject *parent = nullptr);
    ~Run() override;
    void start();
    void cancel(End why = Cancelled);
    void alive() { m_quiet.restart(); }
    QByteArray output; // what it said, unless "line" takes it
    QByteArray errors; // the end of it
    std::function<void(const QByteArray &line)> line;

    static QString policy(); // the folder with the rules for ImageMagick
    static inline QString helper; // for the tests; this program when it is empty

Q_SIGNALS:
    void ended(Run::End how);

private:
    void finish(End how);
    bool office() const { return m_order.program.endsWith(QLatin1StringView("/soffice.bin")); }
    const Order m_order;
    QProcess m_process;
    QTimer m_watch;
    QElapsedTimer m_quiet;
    End m_why = Good;
    bool m_done = false, m_again = false;
};
