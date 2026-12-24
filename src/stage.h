// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <utility>

class Fd
{
public:
    explicit Fd(int fd = -1) : m_fd(fd) {}
    Fd(Fd &&other) noexcept : m_fd(std::exchange(other.m_fd, -1)) {}
    Fd &operator=(Fd &&other) noexcept
    {
        std::swap(m_fd, other.m_fd);
        return *this;
    }
    ~Fd();
    operator int() const { return m_fd; }

private:
    int m_fd;
};

// A private folder beside the place where a result goes. The engines write in it, and what is whole and was checked is
// moved out in one step that never replaces anything. It goes away with all that is in it, also after a crash: there is
// a list of the ones in use, and the next start cleans up what was left.
class Stage
{
public:
    explicit Stage(const QString &folder);
    ~Stage();
    Stage(const Stage &) = delete;
    Stage &operator=(const Stage &) = delete;
    bool good() const { return m_fd >= 0; }
    int error() const { return m_error; }
    QString path() const { return m_path; }
    QString file(const QString &name) const { return m_path + u'/' + name; }
    qint64 used() const; // bytes in it
    qint64 room() const; // free on the disk, less what it needs to stay usable
    // Gives "from" (a file or folder in here) a name in the folder: "name.ext", or "name (2).ext" when that is taken in
    // any letter case. The name, or nothing and the error.
    QString place(const QString &from, const QString &name, const QString &extension, int *error);

    static void sweep();
    static inline QString ledger; // where that list is

private:
    Fd m_parent, m_fd;
    QByteArray m_name, m_note;
    QString m_path;
    int m_error = 0;
};
