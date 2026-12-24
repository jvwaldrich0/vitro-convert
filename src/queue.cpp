// SPDX-License-Identifier: GPL-3.0-or-later
#include "queue.h"
#include "confine.h"
#include "run.h"
#include "tracker.h"
#include "work.h"

#include <QBuffer>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QSettings>
#include <QtConcurrentRun>
#include <unistd.h>

using namespace Qt::StringLiterals;
using namespace Formats;

static constexpr int Side = 96;

Queue::Queue(QObject *parent)
    : QAbstractListModel(parent)
    , m_threads(qMax(1, int(sysconf(_SC_NPROCESSORS_ONLN)) * 3 / 4)) // the rest is for the person
    , m_memory(qMax<qint64>(1000, sysconf(_SC_PHYS_PAGES) / 1024 * sysconf(_SC_PAGESIZE) / 1024 / 3))
{
    const QSettings kept;
    const QHash<int, QString> first{{Picture, u"jpeg"_s}, {Animation, u"mp4"_s}, {Video, u"mp4"_s}, {Audio, u"mp3"_s}, {Pdf, u"jpeg"_s}, {Text, u"pdf"_s}, {Sheet, u"pdf"_s}, {Slides, u"pdf"_s}};
    for (auto it = first.cbegin(); it != first.cend(); ++it) {
        const QString key = QString::number(it.key()) + u'/';
        Want want;
        want.to = kept.value(key + u"to"_s, it.value()).toString();
        want.quality = kept.value(key + u"quality"_s, it.key() == Video ? Keep : Balanced).toInt();
        want.size = kept.value(key + u"size"_s, 0).toInt();
        want.strip = kept.value(key + u"strip"_s, false).toBool();
        want.codec = kept.value(key + u"codec"_s).toString();
        want.gpu = kept.value(key + u"gpu"_s, false).toBool();
        m_wants[it.key()] = want;
    }
    m_folder = kept.value(u"folder"_s).toString();
    m_soon.setSingleShot(true); // many at once are counted once
    m_soon.setInterval(60);
    connect(&m_soon, &QTimer::timeout, this, &Queue::regroup);
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, &Queue::measure);
    connect(&m_engines, &Engines::changed, this, [this] {
        for (const auto &row : m_rows)
            if (row->state == Unfit && row->problem.startsWith("missing:"_L1)) {
                row->state = Looking;
                row->problem.clear();
                touch(row->id);
            }
        lookNext();
        regroup();
    });
    m_engines.look();
}

Queue::~Queue() = default;

bool Queue::confined() const
{
    return Confine::possible();
}

QHash<int, QByteArray> Queue::roleNames() const
{
    return {{Qt::UserRole, "key"}, {Qt::UserRole + 1, "name"}, {Qt::UserRole + 2, "place"}, {Qt::UserRole + 3, "kind"}, {Qt::UserRole + 4, "stage"}, {Qt::UserRole + 5, "part"}, {Qt::UserRole + 6, "facts"}, {Qt::UserRole + 7, "lost"},
            {Qt::UserRole + 8, "problem"}, {Qt::UserRole + 9, "detail"}, {Qt::UserRole + 10, "warning"}, {Qt::UserRole + 11, "made"}, {Qt::UserRole + 12, "bytes"}, {Qt::UserRole + 13, "before"}, {Qt::UserRole + 14, "copied"}, {Qt::UserRole + 15, "small"}};
}

QVariant Queue::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= int(m_rows.size()))
        return {};
    const Row &row = *m_rows[size_t(index.row())];
    switch (role - Qt::UserRole) {
    case 0:
        return row.id;
    case 1:
        return QFileInfo(row.path).fileName();
    case 2:
        return QFileInfo(row.path).path();
    case 3:
        return QString::number(row.info.kind); // sections are texts
    case 4:
        return row.state;
    case 5:
        return row.part;
    case 6:
        return row.state == Looking ? QString() : facts(row.info);
    case 7: {
        if (row.state != Ready && row.state != Waiting && row.state != Working && row.state != Done)
            return QStringList();
        return Formats::plan(row.info, row.state == Ready ? wantOf(row.info) : row.want, m_engines.tools()).lost;
    }
    case 8:
        return row.state == Ready ? Formats::plan(row.info, wantOf(row.info), m_engines.tools()).problem : row.problem;
    case 9:
        return row.detail;
    case 10:
        return row.warning;
    case 11:
        return QFileInfo(row.result).fileName();
    case 12:
        return row.bytes;
    case 13:
        return row.info.bytes;
    case 14:
        return row.state == Ready ? Formats::plan(row.info, wantOf(row.info), m_engines.tools()).copied : row.copied;
    case 15:
        return row.small;
    default:
        return {};
    }
}

QString Queue::size(qint64 bytes) const
{
    return QLocale().formattedDataSize(bytes, bytes < 10000000 ? 1 : 0, QLocale::DataSizeSIFormat);
}

static QString length(double seconds)
{
    const int all = qRound(seconds);
    return all >= 3600 ? u"%1:%2:%3"_s.arg(all / 3600).arg(all / 60 % 60, 2, 10, u'0').arg(all % 60, 2, 10, u'0') : u"%1:%2"_s.arg(all / 60).arg(all % 60, 2, 10, u'0');
}

QString Queue::facts(const Info &info) const
{
    QStringList all;
    if (info.type == "svg"_L1)
        all.append(tr("vector"));
    else if (info.kind == Pdf && info.count > 0 && info.type == "pdf"_L1)
        all.append(tr("%n page(s)", "", info.count));
    else if (info.width && info.kind != Pdf)
        all.append(u"%1 × %2"_s.arg(info.width).arg(info.height));
    if (info.kind == Picture && info.count > 1)
        all.append(tr("%n page(s)", "", info.count));
    if (info.seconds > 0)
        all.append(info.seconds < 10 ? tr("%1 s").arg(QLocale().toString(info.seconds, 'f', 1)) : length(info.seconds));
    static const QHash<QString, QString> names{{u"h264"_s, u"H.264"_s}, {u"hevc"_s, u"H.265"_s}, {u"av1"_s, u"AV1"_s}, {u"vp9"_s, u"VP9"_s}, {u"vp8"_s, u"VP8"_s}, {u"mpeg2video"_s, u"MPEG-2"_s}, {u"mpeg4"_s, u"MPEG-4"_s}, {u"prores"_s, u"ProRes"_s}, {u"jpeg"_s, u"JPEG"_s}, {u"tiff"_s, u"TIFF"_s}, {u"mp3float"_s, u"MP3"_s}};
    const QString type = info.kind == Video ? info.codec : info.kind == Audio && !info.sounds.isEmpty() ? info.sounds.constFirst().codec : info.type;
    if (!type.isEmpty())
        all.append(type.startsWith("pcm_"_L1) ? u"PCM"_s : names.value(type, type.toUpper().remove(u"FLOAT"_s)));
    if (info.sounds.size() > 1)
        all.append(tr("%n sound track(s)", "", int(info.sounds.size())));
    if (info.hdr)
        all.append(u"HDR"_s);
    else if (info.kind == Picture && info.depth > 8)
        all.append(tr("%1 bits").arg(info.depth));
    if (info.bytes)
        all.append(size(info.bytes));
    return all.join(u"  ·  "_s);
}

int Queue::rowOf(quint64 id) const
{
    for (size_t i = 0; i < m_rows.size(); ++i)
        if (m_rows[i]->id == id)
            return int(i);
    return -1;
}

Queue::Row *Queue::find(quint64 id)
{
    const int row = rowOf(id);
    return row < 0 ? nullptr : m_rows[size_t(row)].get();
}

void Queue::touch(quint64 id)
{
    if (const int row = rowOf(id); row >= 0)
        Q_EMIT dataChanged(index(row), index(row));
}

QString Queue::pathAt(int row, bool result) const
{
    return row < 0 || row >= count() ? QString() : result ? m_rows[size_t(row)]->result : m_rows[size_t(row)]->path;
}

// ---- Files come in

void Queue::addUrls(const QList<QUrl> &urls)
{
    QStringList paths;
    for (const QUrl &url : urls)
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    if (paths.size() < urls.size())
        Q_EMIT refused(int(urls.size() - paths.size()));
    add(paths);
}

void Queue::add(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    struct Found {
        QStringList files;
        int strange = 0;
    };
    auto *watcher = new QFutureWatcher<Found>(this);
    connect(watcher, &QFutureWatcher<Found>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const Found found = watcher->result();
        append(found.files);
        if (found.strange)
            Q_EMIT refused(found.strange);
    });
    watcher->setFuture(QtConcurrent::run([paths] {
        Found found;
        for (const QString &path : paths) {
            if (!QFileInfo(path).isDir()) {
                found.files.append(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
                continue;
            }
            QStringList inside;
            QDirIterator all(path, QDir::Files | QDir::Readable, QDirIterator::Subdirectories); // not through links
            while (all.hasNext() && inside.size() < 10000) {
                const QString file = all.next();
                if (recognize(file).kind != Unknown)
                    inside.append(file);
                else
                    ++found.strange;
            }
            inside.sort();
            found.files += inside;
        }
        return found;
    }));
}

void Queue::append(const QStringList &files)
{
    QSet<QString> have;
    for (const auto &row : m_rows)
        have.insert(row->path);
    std::vector<std::unique_ptr<Row>> fresh;
    for (const QString &path : files) {
        if (have.contains(path))
            continue;
        have.insert(path);
        auto row = std::make_unique<Row>();
        row->id = ++m_last;
        row->path = path;
        fresh.push_back(std::move(row));
    }
    if (fresh.empty())
        return;
    beginInsertRows({}, count(), count() + int(fresh.size()) - 1);
    std::ranges::move(fresh, std::back_inserter(m_rows));
    endInsertRows();
    m_looking = true;
    lookNext();
    m_soon.start();
}

void Queue::lookNext()
{
    if (!m_engines.tools().asked)
        return;
    for (const auto &row : m_rows) {
        if (m_looks >= qBound(1, m_threads / 2, 6))
            return;
        if (row->state != Looking || row->look)
            continue;
        ++m_looks;
        row->look = new Look(row->path, m_engines.tools(), this);
        connect(row->look, &Look::done, this, [this, id = row->id, look = row->look] { looked(id, look); });
        row->look->start();
    }
}

void Queue::looked(quint64 id, Look *look)
{
    --m_looks;
    look->deleteLater();
    if (Row *row = find(id)) { // it may have been taken off the list meanwhile
        row->info = look->info;
        row->problem = look->problem;
        row->state = row->problem.isEmpty() ? Ready : Unfit;
        row->look = nullptr;
        settle(rowOf(id));
        touch(id);
        if (row->info.kind == Video)
            m_engines.lookForGpu();
    }
    lookNext();
    m_soon.start();
}

void Queue::settle(int row)
{
    const auto rank = [](const Row &one) { return one.state == Looking ? 99 : one.info.kind == Unknown ? 90 : int(one.info.kind); };
    int to = 0;
    const int mine = rank(*m_rows[size_t(row)]);
    for (int i = 0; i < count(); ++i)
        if (i != row && (rank(*m_rows[size_t(i)]) < mine || (rank(*m_rows[size_t(i)]) == mine && m_rows[size_t(i)]->id < m_rows[size_t(row)]->id)))
            to = i + 1;
    if (to == row || to == row + 1)
        return;
    beginMoveRows({}, row, row, {}, to);
    auto one = std::move(m_rows[size_t(row)]);
    m_rows.erase(m_rows.begin() + row);
    m_rows.insert(m_rows.begin() + (to > row ? to - 1 : to), std::move(one));
    endMoveRows();
}

// ---- What they become

Want Queue::wantOf(const Info &info) const
{
    Want want = m_wants.value(info.kind);
    want.encoder = m_engines.tools().encoder;
    want.threads = m_threads;
    return want;
}

void Queue::choose(int kind, const QString &what, const QVariant &value)
{
    Want &want = m_wants[kind];
    if (what == "to"_L1)
        want.to = value.toString();
    else if (what == "quality"_L1)
        want.quality = value.toInt();
    else if (what == "size"_L1)
        want.size = value.toInt();
    else if (what == "strip"_L1)
        want.strip = value.toBool();
    else if (what == "codec"_L1)
        want.codec = value.toString();
    else if (what == "gpu"_L1)
        want.gpu = value.toBool();
    QSettings().setValue(QString::number(kind) + u'/' + what, value);
    // when all of them are done, another choice is for doing them again
    if (std::ranges::none_of(m_rows, [kind](const auto &row) { return row->info.kind == kind && row->state != Done && row->state != Unfit; }))
        for (const auto &row : m_rows)
            if (row->info.kind == kind && row->state == Done) {
                row->state = Ready;
                row->warning.clear();
            }
    regroup();
    if (count())
        Q_EMIT dataChanged(index(0), index(count() - 1));
}

void Queue::regroup()
{
    const Tools &tools = m_engines.tools();
    QHash<int, QStringList> targets;
    QHash<int, int> ready;
    QStringList lacking;
    bool looking = false;
    for (const auto &row : m_rows) {
        looking |= row->state == Looking;
        if (row->problem.startsWith("missing:"_L1) && !lacking.contains(row->problem.sliced(8)))
            lacking.append(row->problem.sliced(8));
        if (row->state == Looking || row->state == Unfit)
            continue;
        QStringList &all = targets[row->info.kind];
        for (const QString &one : Formats::targets(row->info, tools))
            if (!all.contains(one))
                all.append(one);
        ready[row->info.kind] += row->state == Ready;
    }
    m_groups.clear();
    for (auto it = targets.cbegin(); it != targets.cend(); ++it) {
        if (it.value().isEmpty())
            continue;
        Want &want = m_wants[it.key()];
        if (!it.value().contains(want.to)) // not saved: it comes back when it can be done
            want.to = it.value().constFirst();
        const bool movie = QStringList{u"mp4"_s, u"mkv"_s, u"webm"_s, u"mov"_s}.contains(want.to), sound = QStringList{u"mp3"_s, u"m4a"_s, u"opus"_s, u"ogg"_s, u"flac"_s, u"wav"_s}.contains(want.to);
        const QList<int> qualities = Formats::qualities(want.to);
        if (!qualities.isEmpty() && !qualities.contains(want.quality))
            want.quality = Balanced;
        const QStringList codecs = movie ? Formats::codecs(want.to, tools) : QStringList();
        if (!codecs.isEmpty() && !codecs.contains(want.codec))
            want.codec = codecs.constFirst();
        QVariantList levels, sizes;
        for (const int one : qualities)
            levels.append(one);
        if (movie)
            sizes = {0, 2160, 1440, 1080, 720, 480};
        else if (it.key() == Pdf && (want.to == "jpeg"_L1 || want.to == "png"_L1))
            sizes = {96, 0, 300, 600}; // 0 is 150
        else if ((it.key() == Picture && want.to != "ico"_L1) || (!sound && (it.key() == Animation || it.key() == Video)))
            sizes = it.key() == Picture ? QVariantList{0, 3840, 2560, 1920, 1280, 800} : QVariantList{0, 1280, 800, 640, 480, 320};
        if (!sizes.contains(want.size))
            want.size = 0;
        m_groups[QString::number(it.key())] = QVariantMap{{u"to"_s, want.to}, {u"targets"_s, it.value()}, {u"quality"_s, want.quality}, {u"qualities"_s, levels}, {u"size"_s, want.size}, {u"sizes"_s, sizes}, {u"unit"_s, movie ? u"lines"_s : it.key() == Pdf ? u"dots"_s : it.key() == Video ? u"auto"_s : u"side"_s},
            {u"codec"_s, want.codec}, {u"codecs"_s, codecs}, {u"strip"_s, want.strip}, {u"strips"_s, it.key() <= Audio}, {u"gpu"_s, want.gpu}, {u"gpus"_s, gpu() && movie && want.to != "webm"_L1 && want.codec != "av1"_L1}, {u"ready"_s, ready.value(it.key())}};
    }
    m_lacking = lacking;
    m_looking = looking;
    Q_EMIT groupsChanged();
    tally();
}

void Queue::tally()
{
    m_ready = m_failed = m_done = m_left = 0;
    for (const auto &row : m_rows) {
        m_ready += row->state == Ready && Formats::plan(row->info, wantOf(row->info), m_engines.tools()).problem.isEmpty();
        m_failed += row->state == Failed || row->state == Stopped;
        m_done += row->state == Done;
        m_left += row->state == Waiting || row->state == Working;
    }
    Q_EMIT changed();
}

void Queue::setFolder(const QString &folder)
{
    m_folder = folder;
    QSettings().setValue(u"folder"_s, folder);
    Q_EMIT folderChanged();
}

bool Queue::canWrite(const QString &folder) const
{
    return QFileInfo(folder).isDir() && !access(QFile::encodeName(folder).constData(), W_OK | X_OK);
}

QString Queue::toFolder(const Row &row) const
{
    return m_folder.isEmpty() ? QFileInfo(row.path).path() : m_folder;
}

// ---- The work

void Queue::begin(Row &row)
{
    const Plan plan = Formats::plan(row.info, wantOf(row.info), m_engines.tools());
    if (!plan.problem.isEmpty())
        return;
    row.want = wantOf(row.info);
    row.state = Waiting;
    row.part = 0;
    row.cost = plan.cost;
    row.threads = plan.threads;
    row.memory = plan.memory;
    row.copied = plan.copied;
    row.problem.clear();
    row.detail.clear();
    row.warning.clear();
    row.result.clear();
    row.counted = true;
    touch(row.id);
}

void Queue::start()
{
    for (const auto &row : m_rows)
        if (row->state == Ready)
            begin(*row);
    next();
}

void Queue::retry(quint64 id)
{
    if (Row *row = find(id); row && (row->state == Failed || row->state == Stopped)) {
        begin(*row);
        next();
    }
}

void Queue::retryAll()
{
    for (const auto &row : m_rows)
        if (row->state == Failed || row->state == Stopped)
            begin(*row);
    next();
}

void Queue::again(quint64 id)
{
    if (Row *row = find(id); row && (row->state == Done || row->state == Failed || row->state == Stopped)) {
        row->state = Ready;
        row->problem.clear();
        row->warning.clear();
        touch(id);
        regroup();
    }
}

void Queue::next()
{
    int threads = 0;
    qint64 memory = 0;
    int works = 0;
    for (const auto &row : m_rows)
        if (row->state == Working) {
            threads += row->threads;
            memory += row->memory;
            ++works;
        }
    std::vector<Row *> waiting;
    for (const auto &row : m_rows)
        if (row->state == Waiting)
            waiting.push_back(row.get());
    std::ranges::sort(waiting, {}, &Row::id);
    if (!m_tick.isActive() && !waiting.empty()) {
        m_stopped = false;
        m_part = m_before = m_rate = 0;
        m_seconds = -1;
        m_since.start();
        m_tick.start();
        const Row &first = *waiting.front();
        m_tracker = std::make_unique<Tracker>(u"convert"_s, tr("Converting"), waiting.size() == 1 ? first.path : tr("%n file(s)", "", int(waiting.size())), toFolder(first) + (waiting.size() == 1 ? u'/' + QFileInfo(first.path).fileName() : QString()), this);
        connect(m_tracker.get(), &Tracker::cancelled, this, &Queue::cancelAll);
    }
    for (Row *row : waiting) {
        if (atOnce ? works >= atOnce : works && (threads + row->threads > m_threads || memory + row->memory > m_memory))
            continue; // a smaller one may still fit
        threads += row->threads;
        memory += row->memory;
        ++works;
        row->state = Working;
        row->part = -1;
        row->clock.start();
        row->work = new Work({row->path, toFolder(*row), row->info, row->want}, m_engines.tools(), this);
        connect(row->work, &Work::progress, this, [this, id = row->id](double part) {
            if (Row *one = find(id)) {
                one->part = part;
                touch(id);
            }
        });
        connect(row->work, &Work::done, this, [this, id = row->id] { finished(id); });
        touch(row->id);
        row->work->start();
    }
    tally();
}

void Queue::finished(quint64 id)
{
    Row *row = find(id);
    if (!row || !row->work)
        return;
    Work *work = std::exchange(row->work, nullptr);
    work->deleteLater();
    row->problem = work->problem;
    row->detail = work->detail;
    row->warning = work->warning;
    row->result = work->result;
    row->bytes = work->bytes;
    row->copied = work->copied;
    row->state = work->problem.isEmpty() ? Done : work->problem == "cancelled"_L1 ? Stopped : Failed;
    row->part = 1;
    if (row->state == Done) {
        const double real = double(row->clock.elapsed()) / 1000 / qMax(0.01, row->cost), before = m_scale.value(row->want.to, 1);
        m_scale[row->want.to] = m_scale.contains(row->want.to) ? before * 0.7 + real * 0.3 : real;
    }
    touch(id);
    next();
    if (m_left)
        return;
    m_tick.stop();
    int good = 0, bad = 0;
    QStringList made;
    for (const auto &one : m_rows)
        if (std::exchange(one->counted, false)) {
            good += one->state == Done;
            bad += one->state == Failed;
            if (one->state == Done)
                made.append(one->result);
        }
    m_part = 1;
    m_seconds = -1;
    Q_EMIT moved();
    const bool stopped = std::exchange(m_stopped, false);
    m_tracker->finish(stopped ? 1 : bad ? 100 : 0, bad ? (good ? tr("%n file(s) couldn't be converted", "", bad) : tr("It couldn't be converted")) : QString(), made.size() == 1 ? made[0] : made.isEmpty() ? QString() : QFileInfo(made[0]).path());
    m_tracker.reset();
    regroup();
    Q_EMIT ended(good, bad, stopped);
}

void Queue::cancel(quint64 id)
{
    Row *row = find(id);
    if (!row)
        return;
    if (row->work)
        row->work->cancel();
    else if (row->state == Waiting) {
        row->state = Stopped;
        row->problem = u"cancelled"_s;
        touch(id);
        tally();
    }
}

void Queue::cancelAll()
{
    m_stopped = true;
    for (const auto &row : m_rows)
        if (row->state == Waiting) {
            row->state = Stopped;
            row->problem = u"cancelled"_s;
            touch(row->id);
        }
    for (const auto &row : m_rows)
        if (row->work)
            row->work->cancel();
    tally();
}

void Queue::remove(quint64 id)
{
    const int at = rowOf(id);
    if (at < 0 || m_rows[size_t(at)]->work || m_rows[size_t(at)]->state == Waiting)
        return;
    beginRemoveRows({}, at, at);
    m_rows.erase(m_rows.begin() + at);
    endRemoveRows();
    lookNext();
    m_soon.start();
}

void Queue::clear(bool all)
{
    std::vector<quint64> gone;
    for (const auto &row : m_rows)
        if (row->state == Done || (all && row->state != Waiting && row->state != Working))
            gone.push_back(row->id);
    for (const quint64 id : gone)
        remove(id);
}

bool Queue::has(const QString &tool) const
{
    const Tools &t = m_engines.tools();
    return !(tool == "ffmpeg"_L1 ? t.ffmpeg : tool == "magick"_L1 ? t.magick : tool == "gs"_L1 ? t.gs : tool == "poppler"_L1 ? t.pdftoppm : tool == "rsvg"_L1 ? t.rsvg : tool == "office"_L1 ? t.office : t.pandoc).isEmpty();
}

double Queue::units(const Row &row) const
{
    return row.cost * m_scale.value(row.want.to, 1);
}

void Queue::measure()
{
    double all = 0, done = 0, bytes = 0;
    for (const auto &row : m_rows) {
        if (!row->counted || row->state == Stopped)
            continue;
        const double one = units(*row);
        // of the ones that don't tell how far they are, the time that they took says something
        const double part = row->state == Waiting ? 0 : row->state != Working ? 1 : row->part >= 0 ? row->part : qMin(0.9, double(row->clock.elapsed()) / 1000 / qMax(0.05, one));
        all += one;
        done += one * part;
        bytes += double(qMax<qint64>(1, row->info.bytes));
    }
    if (all <= 0)
        return;
    const double now = double(m_since.elapsed()) / 1000, speed = qMax(0.0, done - m_before) / (double(m_tick.interval()) / 1000);
    m_before = done;
    m_rate = m_rate > 0 ? m_rate * 0.93 + speed * 0.07 : now > 1 ? done / now : 0;
    m_part = qBound(m_part, done / all, 0.99);
    m_seconds = now < 3 || m_rate <= 0 || done / all < 0.01 ? -1 : (all - done) / m_rate;
    m_tracker->progress(qint64(bytes * m_part), qint64(bytes), m_seconds);
    Q_EMIT moved();
}

// ---- Small pictures. The engine gives plain pixels, so nothing here has to understand a file.

void Queue::see(quint64 id)
{
    Row *row = find(id);
    const Tools &tools = m_engines.tools();
    if (!row || row->seen || row->state == Looking || row->state == Unfit || m_smalls >= 2 || double(row->info.width) * row->info.height > 60e6)
        return;
    const QString in = QString::fromLatin1(Confine::InputPath), square = u"%1x%1"_s.arg(Side);
    QString program;
    QStringList a;
    if (row->info.kind == Picture && row->info.type != "svg"_L1 && row->info.type != "raw"_L1) {
        program = tools.magick;
        a = {u"-define"_s, u"jpeg:size=%1x%1"_s.arg(Side * 2), row->info.type + u':' + in + u"[%1]"_s.arg(row->info.pick), u"-auto-orient"_s, u"-colorspace"_s, u"sRGB"_s, u"-thumbnail"_s, square + u'^', u"-gravity"_s, u"center"_s, u"-background"_s, u"none"_s, u"-extent"_s, square, u"-depth"_s, u"8"_s, u"rgba:-"_s};
    } else if (row->info.kind == Video || row->info.kind == Animation) {
        program = tools.ffmpeg;
        a = {u"-v"_s, u"error"_s, u"-nostdin"_s, u"-protocol_whitelist"_s, u"file"_s, u"-format_whitelist"_s, QString::fromLatin1(Demuxers)};
        if (row->info.kind == Video && row->info.seconds > 2)
            a += {u"-ss"_s, QString::number(qMin(60.0, row->info.seconds / 4), 'f', 2)};
        a += {u"-i"_s, u"file:"_s + in, u"-map"_s, u"0:%1"_s.arg(row->info.stream), u"-frames:v"_s, u"1"_s, u"-vf"_s, u"scale=%1:%1:force_original_aspect_ratio=increase,crop=%1:%1"_s.arg(Side), u"-pix_fmt"_s, u"rgba"_s, u"-f"_s, u"rawvideo"_s, u"-"_s};
    }
    if (program.isEmpty())
        return;
    row->seen = true;
    ++m_smalls;
    auto *run = new Run({.program = program, .arguments = a, .input = row->path, .work = Engines::scratch(), .memory = 4096, .seconds = 30, .silence = 60}, this);
    connect(run, &Run::ended, this, [this, run, id](Run::End how) {
        run->deleteLater();
        --m_smalls;
        Row *one = find(id);
        if (one && how == Run::Good && run->output.size() == Side * Side * 4) {
            QImage image(Side, Side, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QImage(reinterpret_cast<const uchar *>(run->output.constData()), Side, Side, QImage::Format_RGBA8888));
            painter.drawRoundedRect(image.rect(), 20, 20);
            painter.end();
            QByteArray png;
            QBuffer buffer(&png);
            if (buffer.open(QBuffer::WriteOnly) && image.save(&buffer, "PNG"))
                one->small = u"data:image/png;base64,"_s + QString::fromLatin1(png.toBase64());
        }
        touch(id); // the others ask again when they hear of any change
        Q_EMIT changed();
    });
    run->start();
}

// ---- Outside

void Queue::open(quint64 id) const
{
    if (const int row = rowOf(id); row >= 0 && !m_rows[size_t(row)]->result.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_rows[size_t(row)]->result));
}

void Queue::show(quint64 id) const
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    const Row &one = *m_rows[size_t(row)];
    auto call = QDBusMessage::createMethodCall(u"org.freedesktop.FileManager1"_s, u"/org/freedesktop/FileManager1"_s, u"org.freedesktop.FileManager1"_s, u"ShowItems"_s);
    call << QStringList{QUrl::fromLocalFile(one.result.isEmpty() ? one.path : one.result).toString(QUrl::FullyEncoded)} << QString();
    QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
}

void Queue::openResults() const
{
    QStringList made;
    for (const auto &row : m_rows)
        if (row->state == Done)
            made.append(row->result);
    if (!made.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(made.size() == 1 ? made[0] : QFileInfo(made[0]).path()));
}
