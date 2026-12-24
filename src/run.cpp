// SPDX-License-Identifier: GPL-3.0-or-later
#include "run.h"
#include "confine.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <signal.h>

using namespace Qt::StringLiterals;

// ImageMagick opens only these formats, starts no other program, reads no list of files and keeps to some memory.
static constexpr char Policy[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<policymap>
  <policy domain="delegate" rights="none" pattern="*"/>
  <policy domain="filter" rights="none" pattern="*"/>
  <policy domain="path" rights="none" pattern="@*"/>
  <policy domain="coder" rights="none" pattern="*"/>
  <policy domain="coder" rights="read | write" pattern="{PNG,JPEG,WEBP,AVIF,HEIC,JXL,TIFF,GIF,BMP,BMP3,ICO,PDF,JP2,EXR,PSD,TGA,QOI,PNM,PPM,PGM,PBM,XCF,DDS,HDR,DNG,CR2,CR3,CRW,NEF,NRW,ARW,SR2,SRF,ORF,RAF,RW2,PEF}"/>
  <policy domain="coder" rights="read | write" pattern="{ICON,RGB,RGBA,META,ICC,INFO}"/>
  <policy domain="resource" name="width" value="64KP"/>
  <policy domain="resource" name="height" value="64KP"/>
  <policy domain="resource" name="list-length" value="4096"/>
  <policy domain="resource" name="memory" value="3GiB"/>
  <policy domain="resource" name="map" value="4GiB"/>
  <policy domain="resource" name="disk" value="4GiB"/>
  <policy domain="resource" name="thread" value="2"/>
</policymap>
)";

QString Run::policy()
{
    static const QTemporaryDir folder;
    static const bool written = [] {
        QFile file(folder.filePath(u"policy.xml"_s));
        return file.open(QFile::WriteOnly) && file.write(Policy) == qint64(sizeof Policy) - 1;
    }();
    return written ? folder.path() : QString();
}

Run::Run(const Order &order, QObject *parent)
    : QObject(parent)
    , m_order(order)
{
    m_watch.setInterval(1000);
    connect(&m_watch, &QTimer::timeout, this, [this] {
        if (m_order.silence && m_quiet.elapsed() > m_order.silence * 1000ll)
            cancel(Stuck);
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_quiet.restart();
        if (!line) {
            output += m_process.readAllStandardOutput();
            if (output.size() > 32 << 20)
                cancel(Failed);
            return;
        }
        while (m_process.canReadLine())
            line(m_process.readLine().trimmed());
    });
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        errors += m_process.readAllStandardError();
        errors = errors.last(qMin<qsizetype>(8000, errors.size()));
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(Missing);
    });
    connect(&m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_why != Good)
            return finish(m_why);
        if (status == QProcess::CrashExit)
            return finish(code == SIGXFSZ ? TooBig : code == SIGXCPU ? TooLong : code == SIGKILL ? NoMemory : Failed);
        if (code == 81 && office() && !std::exchange(m_again, true)) // LibreOffice made its settings and wants to begin again
            return m_process.start();
        finish(!code ? Good : code == Confine::Unconfined ? Unconfined : code == Confine::NoInput ? Unreadable : code == Confine::NoProgram ? Missing : Failed);
    });
}

Run::~Run()
{
    m_done = true;
    if (m_process.state() != QProcess::NotRunning) {
        cancel();
        m_process.waitForFinished(5000);
    }
}

void Run::start()
{
    m_process.setProgram(helper.isEmpty() ? QCoreApplication::applicationFilePath() : helper);
    m_process.setArguments(QStringList{u"--confined"_s, m_order.input, m_order.work, policy(), QString::number(m_order.memory), QString::number(m_order.most), QString::number(m_order.seconds), m_order.gpu ? u"gpu"_s : office() ? u"pipe"_s : u"-"_s, m_order.program} + m_order.arguments);
    m_process.setStandardInputFile(QProcess::nullDevice());
    m_quiet.start();
    m_watch.start();
    m_process.start();
}

void Run::cancel(End why)
{
    if (m_why == Good)
        m_why = why;
    if (const qint64 pid = m_process.processId()) {
        ::kill(-pid_t(pid), SIGKILL); // its group; it isn't there yet in the first moment
        m_process.kill();
    }
}

void Run::finish(End how)
{
    m_watch.stop();
    if (std::exchange(m_done, true))
        return;
    if (!line)
        output += m_process.readAllStandardOutput();
    Q_EMIT ended(how);
}
