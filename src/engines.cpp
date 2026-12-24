// SPDX-License-Identifier: GPL-3.0-or-later
#include "engines.h"
#include "run.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

Engines::Engines(QObject *parent)
    : QObject(parent)
{
}

QString Engines::scratch()
{
    static const QTemporaryDir folder;
    return folder.path();
}

QString Engines::package(const QString &tool)
{
    static const QString system = [] {
        QFile file(u"/etc/os-release"_s);
        QString all = file.open(QFile::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        QStringList ids;
        for (const QString &line : all.split(u'\n'))
            if (line.startsWith("ID="_L1) || line.startsWith("ID_LIKE="_L1))
                ids.append(line.section(u'=', 1).remove(u'"'));
        all = ids.join(u' ');
        return all.contains("arch"_L1) ? u"arch"_s : all.contains("fedora"_L1) ? u"fedora"_s : u"debian"_s;
    }();
    static const QHash<QString, QHash<QString, QString>> names{
        {u"arch"_s, {{u"ffmpeg"_s, u"ffmpeg"_s}, {u"magick"_s, u"imagemagick"_s}, {u"gs"_s, u"ghostscript"_s}, {u"poppler"_s, u"poppler"_s}, {u"rsvg"_s, u"librsvg"_s}, {u"office"_s, u"libreoffice-fresh"_s}, {u"pandoc"_s, u"pandoc-cli"_s}}},
        {u"fedora"_s, {{u"ffmpeg"_s, u"ffmpeg"_s}, {u"magick"_s, u"ImageMagick"_s}, {u"gs"_s, u"ghostscript"_s}, {u"poppler"_s, u"poppler-utils"_s}, {u"rsvg"_s, u"librsvg2-tools"_s}, {u"office"_s, u"libreoffice"_s}, {u"pandoc"_s, u"pandoc-cli"_s}}},
        {u"debian"_s, {{u"ffmpeg"_s, u"ffmpeg"_s}, {u"magick"_s, u"imagemagick"_s}, {u"gs"_s, u"ghostscript"_s}, {u"poppler"_s, u"poppler-utils"_s}, {u"rsvg"_s, u"librsvg2-bin"_s}, {u"office"_s, u"libreoffice"_s}, {u"pandoc"_s, u"pandoc"_s}}},
    };
    return names[system].value(tool);
}

void Engines::look()
{
    if (m_waiting)
        return;
    const auto find = [](const char *name) { return QStandardPaths::findExecutable(QString::fromLatin1(name), where); };
    Formats::Tools now;
    now.ffmpeg = find("ffmpeg");
    now.ffprobe = find("ffprobe");
    now.magick = find("magick");
    now.gs = find("gs");
    now.pdftoppm = find("pdftoppm");
    now.pdftotext = find("pdftotext");
    now.pdfinfo = find("pdfinfo");
    now.rsvg = find("rsvg-convert");
    now.pandoc = find("pandoc");
    // the program itself: the script around it wants more than it gets here
    if (const QString office = find("soffice"); !office.isEmpty())
        if (const QString own = QFileInfo(QFileInfo(office).canonicalFilePath()).path() + u"/soffice.bin"_s; QFileInfo(own).isExecutable())
            now.office = own;
    const auto same = [](const Formats::Tools &a, const Formats::Tools &b) {
        return a.ffmpeg == b.ffmpeg && a.ffprobe == b.ffprobe && a.magick == b.magick && a.gs == b.gs && a.pdftoppm == b.pdftoppm && a.pdftotext == b.pdftotext && a.pdfinfo == b.pdfinfo && a.rsvg == b.rsvg && a.pandoc == b.pandoc && a.office == b.office;
    };
    if (m_tools.asked && same(now, m_tools))
        return;
    m_next = now;
    const auto ask = [this](const QString &program, const QStringList &arguments, const std::function<void(const QByteArray &)> &take) {
        if (program.isEmpty())
            return;
        ++m_waiting;
        auto *run = new Run({.program = program, .arguments = arguments, .work = scratch(), .memory = 2048, .seconds = 20, .silence = 30}, this);
        connect(run, &Run::ended, this, [this, run, take] {
            take(run->output);
            run->deleteLater();
            --m_waiting;
            answered();
        });
        run->start();
    };
    const auto second = [](const QByteArray &said, QSet<QString> *into) { // " V....D libx264   H.264..."
        for (const QByteArray &line : said.split('\n'))
            if (const QList<QByteArray> w = line.simplified().split(' '); w.size() > 1)
                into->insert(QString::fromLatin1(w[1]));
    };
    ++m_waiting; // until all are asked
    ask(now.ffmpeg, {u"-hide_banner"_s, u"-encoders"_s}, [=, this](const QByteArray &said) { second(said, &m_next.encoders); });
    ask(now.ffmpeg, {u"-hide_banner"_s, u"-filters"_s}, [=, this](const QByteArray &said) { second(said, &m_next.filters); });
    ask(now.magick, {u"-list"_s, u"format"_s}, [this](const QByteArray &said) { // "  WEBP* WEBP   rw+   WebP..."
        for (const QByteArray &line : said.split('\n'))
            if (const QList<QByteArray> w = line.simplified().split(' '); w.size() > 2 && (w[1].startsWith("rw") || w[2].startsWith("rw")))
                m_next.writes.insert(QString::fromLatin1(w[0]).remove(u'*'));
    });
    --m_waiting;
    answered();
}

void Engines::answered()
{
    if (m_waiting)
        return;
    m_next.asked = true;
    m_next.encoder = m_tools.encoder;
    m_tools = m_next;
    Q_EMIT changed();
}

void Engines::lookForGpu()
{
    if (!m_tools.asked || m_tools.ffmpeg.isEmpty() || std::exchange(m_triedGpu, true))
        return;
    QStringList all;
    for (const char *one : {"h264_nvenc", "h264_vaapi"})
        if (m_tools.encoders.contains(QLatin1StringView(one)))
            all.append(QLatin1StringView(one));
    tryGpu(all);
}

void Engines::tryGpu(const QStringList &encoders) // that it is in the list says nothing about the card
{
    if (encoders.isEmpty())
        return;
    const QString one = encoders.constFirst();
    const bool vaapi = one.endsWith("vaapi"_L1);
    QStringList a{u"-v"_s, u"error"_s, u"-nostdin"_s};
    if (vaapi)
        a += {u"-vaapi_device"_s, u"/dev/dri/renderD128"_s};
    a += {u"-f"_s, u"lavfi"_s, u"-i"_s, u"testsrc2=size=640x360:rate=25:duration=0.4"_s, u"-vf"_s, vaapi ? u"format=nv12,hwupload"_s : u"format=yuv420p"_s, u"-c:v"_s, one, u"-f"_s, u"null"_s, u"-"_s};
    auto *run = new Run({.program = m_tools.ffmpeg, .arguments = a, .work = scratch(), .seconds = 20, .silence = 20, .gpu = true}, this);
    connect(run, &Run::ended, this, [this, run, encoders](Run::End how) {
        run->deleteLater();
        if (how != Run::Good)
            return tryGpu(encoders.sliced(1));
        m_tools.encoder = encoders.constFirst();
        Q_EMIT changed();
    });
    run->start();
}
