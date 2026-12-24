// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats.h"
#include "run.h"

#include <QFutureWatcher>
#include <QObject>
#include <QTimer>
#include <atomic>
#include <memory>

class Stage;

// Looks at a file: its size, its length, its tracks. "problem" is empty, or a word: unknown, unreadable, damaged, locked,
// empty, missing:<tool>, unconfined.
class Look : public QObject
{
    Q_OBJECT

public:
    Look(const QString &path, const Formats::Tools &tools, QObject *parent = nullptr);
    void start();
    Formats::Info info;
    QString problem;

Q_SIGNALS:
    void recognized(); // the kind is known, the rest is still asked
    void done();

private:
    void ask();
    void askOpaque();
    void end(const QString &problem);
    const QString m_path;
    const Formats::Tools m_tools;
};

// One conversion, from the first command to the moment when the result gets its name. The original is only ever read.
class Work : public QObject
{
    Q_OBJECT

public:
    struct Order {
        QString path;
        QString folder; // where the result goes
        Formats::Info info;
        Formats::Want want;
    };
    Work(const Order &order, const Formats::Tools &tools, QObject *parent = nullptr);
    ~Work() override;
    void start();
    void cancel();

    const Order order;
    QString problem; // empty when it is done; "cancelled"
    QString detail; // what the engine said
    QString result; // the path
    qint64 bytes = 0;
    QString warning; // "damaged", "short" or nothing
    bool copied = false;
    Formats::Plan plan;

Q_SIGNALS:
    void progress(double part); // 0 to 1, or -1 when it isn't known
    void done();

private:
    void begin();
    void step();
    void heard(const QByteArray &line);
    void ran(Run::End how);
    void check();
    void put();
    void end(const QString &problem);
    bool again(); // another way, when there is one

    const Formats::Tools m_tools;
    Formats::Want m_want;
    std::shared_ptr<Stage> m_stage;
    Run *m_run = nullptr;
    Look *m_look = nullptr;
    qsizetype m_step = 0;
    int m_before = 0; // percent, of the steps that are done
    qint64 m_limit = 0;
    QTimer m_scale;
    QString m_sign;
    QByteArray m_said;
    std::shared_ptr<std::atomic_bool> m_cancelled = std::make_shared<std::atomic_bool>(false); // other threads look at it
    bool m_ended = false;
};
