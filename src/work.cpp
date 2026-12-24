// SPDX-License-Identifier: GPL-3.0-or-later
#include "work.h"
#include "confine.h"
#include "engines.h"
#include "stage.h"

#include <QColorSpace>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QtConcurrentRun>
#include <cmath>
#include <sys/stat.h>

using namespace Qt::StringLiterals;
using namespace Formats;

template<typename Function, typename Then>
static void away(QObject *owner, Function &&work, Then &&then) // a disk may be slow, or be a network
{
    using Result = std::invoke_result_t<Function>;
    auto *watcher = new QFutureWatcher<Result>(owner);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner, [watcher, then] {
        watcher->deleteLater();
        then(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(std::forward<Function>(work)));
}

static QString wordFor(Run::End how)
{
    switch (how) {
    case Run::Good:
        return {};
    case Run::Cancelled:
        return u"cancelled"_s;
    case Run::Stuck:
    case Run::TooLong:
        return u"stuck"_s;
    case Run::TooBig:
        return u"toobig"_s;
    case Run::NoMemory:
        return u"memory"_s;
    case Run::Unconfined:
        return u"unconfined"_s;
    case Run::Unreadable:
        return u"unreadable"_s;
    case Run::Missing:
        return u"engine"_s;
    case Run::Failed:
        break;
    }
    return u"failed"_s;
}

// ---- Look

Look::Look(const QString &path, const Tools &tools, QObject *parent)
    : QObject(parent)
    , m_path(path)
    , m_tools(tools)
{
}

void Look::start()
{
    struct Found {
        Info info;
        QString problem;
    };
    away(this, [path = m_path]() -> Found {
        const QFileInfo about(path);
        if (!about.exists())
            return {{}, u"gone"_s};
        if (!about.isFile())
            return {{}, u"unknown"_s};
        if (!about.isReadable())
            return {{}, u"unreadable"_s};
        if (!about.size())
            return {{}, u"empty"_s};
        const Info info = recognize(path);
        return {info, info.kind == Unknown ? u"unknown"_s : QString()};
    }, [this](const Found &found) {
        info = found.info;
        if (!found.problem.isEmpty())
            return end(found.problem);
        Q_EMIT recognized();
        if (const QString tool = missing(info, m_tools); !tool.isEmpty())
            return end(u"missing:"_s + tool);
        ask();
    });
}

void Look::ask()
{
    QString program;
    const QStringList arguments = probe(info, m_tools, &program);
    if (program.isEmpty())
        return end({});
    auto *run = new Run({.program = program, .arguments = arguments, .input = m_path, .work = Engines::scratch(), .memory = 4096, .seconds = 60, .silence = 90}, this);
    connect(run, &Run::ended, this, [this, run](Run::End how) {
        run->deleteLater();
        if (how == Run::Failed && info.kind == Pdf && run->errors.contains("assword")) {
            info.locked = true;
            return end(u"locked"_s);
        }
        if (how != Run::Good)
            return end(how == Run::Failed ? u"damaged"_s : wordFor(how));
        if (!understand(&info, run->output))
            return end(u"damaged"_s);
        if (info.kind == Picture && info.alpha && double(info.width) * info.height < 80e6)
            return askOpaque();
        end({});
    });
    run->start();
}

void Look::askOpaque()
{
    auto *run = new Run({.program = m_tools.magick, .arguments = opaque(info), .input = m_path, .work = Engines::scratch(), .memory = 4096, .seconds = 60, .silence = 90}, this);
    connect(run, &Run::ended, this, [this, run](Run::End) {
        run->deleteLater();
        info.alpha = !run->output.startsWith("True");
        end({});
    });
    run->start();
}

void Look::end(const QString &what)
{
    problem = what;
    Q_EMIT done();
}

// ---- Work

Work::Work(const Order &order, const Tools &tools, QObject *parent)
    : QObject(parent)
    , order(order)
    , m_tools(tools)
    , m_want(order.want)
{
    m_scale.setInterval(2000);
    connect(&m_scale, &QTimer::timeout, this, [this] { // the limit of a file says nothing about a thousand pages
        if (plan.folder && m_run)
            away(this, [stage = m_stage] { return stage->used(); }, [this](qint64 used) {
                if (used > m_limit && m_run)
                    m_run->cancel(Run::TooBig);
            });
    });
}

Work::~Work() = default;

static QString signOf(const QString &path) // to see that nobody changed it
{
    struct stat about;
    if (stat(QFile::encodeName(path).constData(), &about))
        return {};
    return u"%1 %2 %3.%4"_s.arg(quint64(about.st_ino)).arg(about.st_size).arg(about.st_mtim.tv_sec).arg(about.st_mtim.tv_nsec);
}

void Work::start()
{
    begin();
}

void Work::cancel()
{
    *m_cancelled = true;
    if (m_run)
        m_run->cancel();
}

void Work::begin()
{
    plan = Formats::plan(order.info, m_want, m_tools);
    if (!plan.problem.isEmpty())
        return end(plan.problem);
    copied = plan.copied;
    m_step = 0;
    m_before = 0;
    m_said.clear();
    Q_EMIT progress(-1);
    struct Made {
        std::shared_ptr<Stage> stage;
        QString sign, problem;
        qint64 room;
    };
    away(this, [folder = order.folder, path = order.path, input = plan.input, pages = plan.folder, colors = plan.steps.last().arguments.contains("srgb.icc"_L1)]() -> Made {
        Made made{std::make_shared<Stage>(folder), signOf(path), {}, 0};
        if (!made.stage->good()) {
            made.problem = made.stage->error() == ENOSPC || made.stage->error() == EDQUOT ? u"nospace"_s : made.stage->error() == ENOENT || made.stage->error() == ENOTDIR ? u"nofolder"_s : u"readonly"_s;
            return made;
        }
        made.room = made.stage->room();
        if (pages)
            QDir(made.stage->path()).mkdir(u"pages"_s);
        if (colors) {
            QFile file(made.stage->file(u"srgb.icc"_s));
            if (!file.open(QFile::WriteOnly) || file.write(QColorSpace(QColorSpace::SRgb).iccProfile()) <= 0)
                made.problem = u"nospace"_s;
        }
        if (!input.isEmpty() && (QFileInfo(path).size() > made.room || !QFile::copy(path, made.stage->file(input))))
            made.problem = QFileInfo(path).size() > made.room ? u"nospace"_s : u"unreadable"_s;
        return made;
    }, [this](const Made &made) {
        m_stage = made.stage;
        m_sign = made.sign;
        if (*m_cancelled)
            return end(u"cancelled"_s);
        if (!made.problem.isEmpty())
            return end(made.problem);
        if (made.room < 1 << 20)
            return end(u"nospace"_s);
        // what is made can be larger than the original, but not without an end
        m_limit = qMin(made.room, qMax<qint64>(8ll << 30, order.info.bytes * 60));
        m_scale.start();
        step();
    });
}

void Work::step()
{
    if (m_step >= plan.steps.size())
        return check();
    const Step &now = plan.steps[m_step];
    m_run = new Run({.program = now.program, .arguments = now.arguments, .input = now.reads ? order.path : QString(), .work = m_stage->path(), .most = m_limit, .memory = now.memory, .seconds = now.says == Step::Time ? 0 : 1800, .silence = now.says == Step::Nothing ? 1800 : 300, .gpu = now.gpu}, this);
    if (now.says != Step::Nothing)
        m_run->line = [this](const QByteArray &line) { heard(line); };
    connect(m_run, &Run::ended, this, &Work::ran);
    m_run->start();
}

void Work::heard(const QByteArray &line)
{
    const Step &now = plan.steps[m_step];
    double part = -1;
    if (now.says == Step::Time) {
        if (!line.startsWith("out_time_us=") || order.info.seconds <= 0)
            return;
        bool number = false;
        const double at = line.sliced(12).toDouble(&number) / 1e6;
        if (!number || at <= 0)
            return;
        part = at / order.info.seconds;
    } else {
        static const QRegularExpression page(u"^(?:Page )?(\\d+)(?: (\\d+) .*)?$"_s); // Ghostscript, and pdftoppm
        const auto found = page.match(QString::fromLatin1(line));
        if (!found.hasMatch())
            return;
        const int all = found.hasCaptured(2) ? found.captured(2).toInt() : order.info.count;
        part = all > 0 ? found.captured(1).toDouble() / all : -1;
    }
    if (part >= 0)
        Q_EMIT progress(qMin(0.99, (m_before + now.part * qBound(0.0, part, 1.0)) / 100));
}

void Work::ran(Run::End how)
{
    m_said += m_run->errors;
    m_run->deleteLater();
    m_run = nullptr;
    if (*m_cancelled)
        return end(u"cancelled"_s);
    if (how != Run::Good) {
        const bool full = m_said.contains("No space left") || m_said.contains("Disk quota exceeded") || (how == Run::TooBig && m_limit < qMax<qint64>(8ll << 30, order.info.bytes * 60));
        if ((how == Run::Failed || how == Run::Stuck) && !full && again())
            return;
        return end(full ? u"nospace"_s : m_said.contains("cache resources exhausted") || m_said.contains("Cannot allocate memory") || m_said.contains("bad_alloc") ? u"memory"_s : m_said.contains("exceeds limit") ? u"large"_s : wordFor(how));
    }
    m_before += plan.steps[m_step].part;
    ++m_step;
    if (m_step < plan.steps.size() && m_before < 100)
        Q_EMIT progress(m_before / 100.0);
    step();
}

bool Work::again()
{
    if (m_want.gpu && !m_want.encoder.isEmpty() && !m_want.never && !plan.copied && plan.steps.constFirst().gpu)
        m_want.gpu = false; // the graphics card didn't take it
    else if (plan.copied && !m_want.never)
        m_want.never = true;
    else
        return false;
    m_scale.stop();
    m_stage.reset();
    begin();
    return true;
}

// The result is opened again and has to be what was asked for
void Work::check()
{
    const QString path = m_stage->file(plan.result);
    if (plan.folder) {
        const QStringList files = QDir(path).entryList(QDir::Files);
        if (files.isEmpty() || (order.info.count > 1 && files.size() != order.info.count))
            return end(u"failed"_s);
        return put();
    }
    if (!QFileInfo(path).isFile() || !QFileInfo(path).size())
        return end(u"failed"_s);
    m_look = new Look(path, m_tools, this);
    connect(m_look, &Look::done, this, [this] {
        const Info made = m_look->info;
        const QString wrong = m_look->problem;
        m_look->deleteLater();
        m_look = nullptr;
        if (*m_cancelled)
            return end(u"cancelled"_s);
        const bool text = order.info.kind >= Pdf && m_want.to != "pdf"_L1;
        bool good = text || wrong.isEmpty();
        if (text && order.info.kind == Pdf && m_want.to == "txt"_L1) {
            QFile file(m_stage->file(plan.result));
            if (file.open(QFile::ReadOnly) && file.read(1 << 20).simplified().isEmpty())
                return end(u"notext"_s);
        }
        if (good && !text && plan.size.isValid() && !plan.size.isEmpty())
            good = std::abs(made.width - plan.size.width()) <= 2 && std::abs(made.height - plan.size.height()) <= 2;
        if (good && plan.copied)
            good = made.sounds.size() == (made.kind == Audio ? 1 : order.info.sounds.size());
        if (good && order.info.kind == Pdf && order.info.count > 1 && m_want.to == "pdf"_L1)
            good = made.count == order.info.count;
        if (!good) {
            if (again())
                return;
            return end(u"failed"_s);
        }
        const double lack = order.info.seconds - made.seconds;
        if (made.seconds > 0 && order.info.kind != Animation && lack > qMax(1.5, order.info.seconds * 0.02))
            warning = u"short"_s;
        put();
    });
    m_look->start();
}

void Work::put()
{
    static const QRegularExpression broken(u"premature end|truncated|corrupt|unexpected end|not enough image data|premature eof"_s, QRegularExpression::CaseInsensitiveOption);
    if (warning.isEmpty() && order.info.kind != Video && order.info.kind != Audio && broken.match(QString::fromUtf8(m_said)).hasMatch())
        warning = u"damaged"_s;
    struct Put {
        QString name, problem;
        qint64 bytes;
    };
    const QFileInfo original(order.path);
    const QString name = original.completeBaseName().isEmpty() ? original.fileName() : original.completeBaseName();
    away(this, [name, stage = m_stage, plan = plan, was = m_sign, path = order.path, cancelled = m_cancelled]() -> Put {
        if (*cancelled)
            return {{}, u"cancelled"_s, 0};
        if (signOf(path) != was)
            return {{}, u"changed"_s, 0};
        QString from = plan.result, extension = plan.extension;
        if (plan.folder) {
            QDir pages(stage->file(from));
            const QStringList files = pages.entryList(QDir::Files);
            if (files.size() == 1) { // one page needs no folder
                extension = files[0].section(u'.', -1);
                from += u'/' + files[0];
            } else
                for (const QString &file : files) {
                    QString start = name;
                    while (QFile::encodeName(start).size() > 200)
                        start.chop(start.back().isLowSurrogate() ? 2 : 1);
                    pages.rename(file, start + file.sliced(1)); // "p-01.jpg"
                }
        }
        const qint64 bytes = plan.folder ? stage->used() : QFileInfo(stage->file(from)).size();
        int error = 0;
        const QString given = stage->place(from, name, extension, &error);
        return {given, error == ENOSPC || error == EDQUOT ? u"nospace"_s : given.isEmpty() ? u"write"_s : QString(), bytes};
    }, [this](const Put &put) {
        if (put.problem.isEmpty()) {
            result = QDir(order.folder).absoluteFilePath(put.name);
            bytes = put.bytes;
        }
        end(put.problem);
    });
}

void Work::end(const QString &what)
{
    if (std::exchange(m_ended, true))
        return;
    m_scale.stop();
    problem = what;
    if (!problem.isEmpty() && problem != "cancelled"_L1)
        detail = QString::fromUtf8(m_said.trimmed().last(qMin<qsizetype>(1500, m_said.trimmed().size())));
    // what was not finished goes away before anyone hears of it
    away(this, [stage = std::exchange(m_stage, {})]() mutable {
        stage.reset();
        return true;
    }, [this](bool) { Q_EMIT done(); });
}
