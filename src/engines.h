// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats.h"

#include <QObject>

// Finds the programs that do the work, asks them what they can do, and knows which package brings the ones that are missing.
class Engines : public QObject
{
    Q_OBJECT

public:
    explicit Engines(QObject *parent = nullptr);
    void look(); // again, which is quick; answers with changed()
    void lookForGpu(); // tries a small video on the graphics card
    const Formats::Tools &tools() const { return m_tools; }
    static QString package(const QString &tool); // ffmpeg, magick, gs, poppler, rsvg, office, pandoc
    static QString scratch(); // a folder for runs that make nothing
    static inline QStringList where{QStringLiteral("/usr/local/bin"), QStringLiteral("/usr/bin"), QStringLiteral("/bin")}; // never the home folder: what is there isn't the system's

Q_SIGNALS:
    void changed();

private:
    void tryGpu(const QStringList &encoders);
    void answered();
    Formats::Tools m_tools, m_next;
    int m_waiting = 0;
    bool m_triedGpu = false;
};
