// SPDX-License-Identifier: GPL-3.0-or-later
#include "stage.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

Fd::~Fd()
{
    if (m_fd >= 0)
        close(m_fd);
}

// The list has a line for each folder that is in use, written before the folder is made: one that was killed at any
// moment is found. The names are random, so nobody else has made a folder that is in the list.
static void changeLedger(const std::function<void(QList<QByteArray> &)> &change, const std::function<void()> &then = {})
{
    QDir().mkpath(QFileInfo(Stage::ledger).path());
    QLockFile lock(Stage::ledger + u".lock"_s);
    if (!Stage::ledger.isEmpty() && lock.tryLock(3000)) {
        QFile file(Stage::ledger);
        QList<QByteArray> lines = file.open(QFile::ReadOnly) ? file.readAll().split('\n') : QList<QByteArray>();
        file.close();
        lines.removeAll(QByteArray());
        const auto before = lines;
        change(lines);
        QSaveFile out(Stage::ledger);
        if (lines != before && out.open(QFile::WriteOnly)) {
            for (const QByteArray &line : std::as_const(lines))
                out.write(line + '\n');
            out.commit();
        }
    }
    if (then) // while no other program can change the list
        then();
}

static const QByteArray mark = ".vitro-convert-";

// Never through a link, and only in the folder that is held open
static void eachIn(int folder, const std::function<void(const char *name, const struct stat &about)> &act)
{
    const int other = openat(folder, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *dir = other < 0 ? nullptr : fdopendir(other);
    if (!dir)
        return;
    while (const dirent *one = readdir(dir)) {
        struct stat about;
        if (strcmp(one->d_name, ".") && strcmp(one->d_name, "..") && !fstatat(folder, one->d_name, &about, AT_SYMLINK_NOFOLLOW))
            act(one->d_name, about);
    }
    closedir(dir);
}

static void empty(int folder)
{
    eachIn(folder, [folder](const char *name, const struct stat &about) {
        if (S_ISDIR(about.st_mode))
            if (const Fd inner(openat(folder, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)); inner >= 0)
                empty(inner);
        unlinkat(folder, name, S_ISDIR(about.st_mode) ? AT_REMOVEDIR : 0);
    });
}

static qint64 weigh(int folder)
{
    qint64 all = 0;
    eachIn(folder, [&](const char *name, const struct stat &about) {
        if (S_ISREG(about.st_mode))
            all += about.st_size;
        else if (S_ISDIR(about.st_mode))
            if (const Fd inner(openat(folder, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)); inner >= 0)
                all += weigh(inner);
    });
    return all;
}

Stage::Stage(const QString &folder)
    : m_parent(open(QFile::encodeName(folder).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC))
    , m_name(mark + QByteArray::number(QRandomGenerator::system()->generate64(), 36))
    , m_path(QDir(folder).absoluteFilePath(QString::fromLatin1(m_name)))
{
    m_note = QFile::encodeName(m_path).toPercentEncoding("/");
    if (m_parent < 0 || faccessat(m_parent, ".", W_OK | X_OK, 0)) {
        m_error = errno;
        return;
    }
    changeLedger([this](auto &lines) { lines.append(m_note); }, [this] {
        if (!mkdirat(m_parent, m_name.constData(), 0700))
            m_fd = Fd(openat(m_parent, m_name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        m_error = m_fd < 0 ? errno : 0;
        flock(m_fd, LOCK_EX | LOCK_NB);
    });
}

Stage::~Stage()
{
    if (m_fd >= 0) {
        empty(m_fd);
        struct stat ours, there;
        if (!fstat(m_fd, &ours) && !fstatat(m_parent, m_name.constData(), &there, AT_SYMLINK_NOFOLLOW) && ours.st_ino == there.st_ino && ours.st_dev == there.st_dev)
            unlinkat(m_parent, m_name.constData(), AT_REMOVEDIR);
    }
    changeLedger([this](auto &lines) { lines.removeAll(m_note); });
}

void Stage::sweep()
{
    if (!QFileInfo::exists(ledger))
        return;
    changeLedger([](QList<QByteArray> &lines) {
        lines.removeIf([](const QByteArray &line) {
            const QByteArray path = QByteArray::fromPercentEncoding(line);
            if (!path.startsWith('/') || !path.sliced(path.lastIndexOf('/') + 1).startsWith(mark))
                return true;
            const Fd fd(open(path.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
            struct stat about;
            if (fd < 0)
                return errno == ENOENT && QFileInfo::exists(QFileInfo(QFile::decodeName(path)).path()); // its disk may only be away
            if (fstat(fd, &about) || about.st_uid != getuid())
                return true;
            if (flock(fd, LOCK_EX | LOCK_NB))
                return false; // in use
            empty(fd);
            rmdir(path.constData());
            return true;
        });
    });
}

qint64 Stage::used() const
{
    return weigh(m_fd);
}

qint64 Stage::room() const
{
    struct statvfs disk;
    if (fstatvfs(m_fd, &disk))
        return 0;
    const qint64 all = qint64(disk.f_blocks) * qint64(disk.f_frsize), free = qint64(disk.f_bavail) * qint64(disk.f_frsize);
    return qMax<qint64>(0, free - qMin<qint64>(all / 50, 1ll << 30));
}

// 0 or the error; EEXIST when the name is taken. It never replaces anything.
static int move(int from, const char *name, int to, const char *as, bool folder)
{
    if (!renameat2(from, name, to, as, RENAME_NOREPLACE))
        return 0;
    if (errno != EINVAL && errno != ENOSYS)
        return errno;
    // a file system that can't promise that: a folder or an empty file of ours takes the name first, which only works
    // when nobody has it
    if (folder) {
        if (mkdirat(to, as, 0777))
            return errno;
    } else {
        if (!linkat(from, name, to, as, 0))
            return unlinkat(from, name, 0) ? errno : 0;
        if (errno != EPERM && errno != EOPNOTSUPP && errno != ENOSYS && errno != EINVAL)
            return errno;
        const Fd first(openat(to, as, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (first < 0)
            return errno;
    }
    if (!renameat(from, name, to, as))
        return 0;
    const int error = errno;
    unlinkat(to, as, folder ? AT_REMOVEDIR : 0);
    return error;
}

QString Stage::place(const QString &from, const QString &name, const QString &extension, int *error)
{
    const QByteArray source = QFile::encodeName(from);
    struct stat about;
    if (fstatat(m_fd, source.constData(), &about, AT_SYMLINK_NOFOLLOW) || (!S_ISREG(about.st_mode) && !S_ISDIR(about.st_mode))) {
        *error = ENOENT;
        return {};
    }
    const bool folder = S_ISDIR(about.st_mode);
    // on the disk before it has its name, so that a power cut leaves the whole of it or nothing
    const auto settle = [error](int in, const char *file) {
        const Fd fd(openat(in, file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
        if (fd < 0 || (fsync(fd) && errno != EINVAL && errno != EROFS))
            *error = errno;
    };
    *error = 0;
    if (folder) {
        const Fd inner(openat(m_fd, source.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        eachIn(inner, [&](const char *file, const struct stat &) { settle(inner, file); });
    } else
        settle(m_fd, source.constData());
    if (*error)
        return {};

    QSet<QString> taken; // in any letter case, or photo.JPG and photo.jpg would be side by side
    if (DIR *dir = fdopendir(openat(m_parent, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC))) {
        while (const dirent *one = readdir(dir))
            taken.insert(QFile::decodeName(one->d_name).toCaseFolded());
        closedir(dir);
    }
    QString base = name;
    for (int i = 1; i < 100000; ++i) {
        const QString end = (i > 1 ? u" (%1)"_s.arg(i) : QString()) + (extension.isEmpty() ? QString() : u'.' + extension);
        QString start = base;
        while (QFile::encodeName(start + end).size() > 255)
            start.chop(start.back().isLowSurrogate() ? 2 : 1);
        const QString as = start + end;
        if (taken.contains(as.toCaseFolded()))
            continue;
        *error = move(m_fd, source.constData(), m_parent, QFile::encodeName(as).constData(), folder);
        if (!*error) {
            fsync(m_parent);
            return as;
        }
        if (*error == EINVAL && base == name) { // a disk of Windows takes fewer letters
            for (QChar &c : base)
                if (c < u' ' || u"<>:\"/\\|?*"_s.contains(c))
                    c = u'_';
            if (base != name) {
                i = 0;
                continue;
            }
        }
        if (*error != EEXIST)
            return {};
    }
    return {};
}
