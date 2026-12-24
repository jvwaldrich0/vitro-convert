// SPDX-License-Identifier: GPL-3.0-or-later
// Real conversions with the engines of this computer. The samples are made here, by FFmpeg and ImageMagick. What needs an
// engine that isn't installed is skipped and says so.
#include "confine.h"
#include "engines.h"
#include "queue.h"
#include "stage.h"
#include "work.h"

#include <QColorSpace>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QApplication>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace Qt::StringLiterals;
using namespace Formats;

#define NEED(tool) if (tools().tool.isEmpty()) QSKIP("not installed: " #tool)

class TestConvert : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    Engines m_engines;
    const Tools &tools() const { return m_engines.tools(); }
    QString at(const QString &name) const { return m_folder->filePath(name); }
    QStringList names() const { return QDir(m_folder->path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name); }

    struct Ran {
        int code;
        QByteArray out, err;
    };
    Ran run(const QString &program, const QStringList &arguments) const
    {
        QProcess p;
        p.setWorkingDirectory(m_folder->path());
        p.setStandardInputFile(QProcess::nullDevice());
        p.start(program, arguments);
        p.waitForFinished(60000);
        return {p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1, p.readAllStandardOutput(), p.readAllStandardError()};
    }
    bool ffmpeg(const QStringList &a) const
    {
        const Ran r = run(tools().ffmpeg, QStringList{u"-v"_s, u"error"_s, u"-nostdin"_s, u"-y"_s} + a);
        if (r.code)
            qWarning() << r.err;
        return !r.code;
    }
    bool magick(const QStringList &a) const
    {
        const Ran r = run(tools().magick, a);
        if (r.code)
            qWarning() << r.err;
        return !r.code;
    }
    QByteArray asked(const QString &file, const QString &what) const { return run(tools().magick, {u"identify"_s, u"-format"_s, what, at(file)}).out; }
    QByteArray probed(const QString &file, const QString &what) const { return run(tools().ffprobe, {u"-v"_s, u"error"_s, u"-show_entries"_s, what, u"-of"_s, u"csv=p=0"_s, u"file:"_s + at(file)}).out.trimmed(); }
    bool write(const QString &name, const QByteArray &data) const
    {
        QFile file(at(name));
        return file.open(QFile::WriteOnly) && file.write(data) == data.size();
    }
    QByteArray read(const QString &name) const
    {
        QFile file(at(name));
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    }
    static QByteArray sign(const QString &path)
    {
        QFile file(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        struct stat s{};
        return file.open(QFile::ReadOnly) && hash.addData(&file) && !lstat(QFile::encodeName(path).constData(), &s) ? hash.result().toHex() + ' ' + QByteArray::number(qint64(s.st_mtim.tv_nsec)) + ' ' + QByteArray::number(quint64(s.st_ino)) : QByteArray();
    }
    Info look(const QString &path, QString *problem = nullptr)
    {
        Look one(path, tools());
        QSignalSpy done(&one, &Look::done);
        one.start();
        if (done.isEmpty() && !done.wait(60000))
            qWarning() << "no answer about" << path;
        if (problem)
            *problem = one.problem;
        return one.info;
    }
    struct Done {
        QString problem, name, warning, detail;
        QStringList lost;
        bool copied = false;
        Info was, is;
    };
    // Each conversion also proves that the original is the same file as before, and that nothing is left beside the result
    Done convert(const QString &name, Want want, const QString &folder = {})
    {
        Done all;
        all.was = look(at(name), &all.problem);
        if (!all.problem.isEmpty())
            return all;
        const QByteArray before = sign(at(name));
        const QStringList there = names();
        want.threads = 2;
        Work work({at(name), folder.isEmpty() ? m_folder->path() : folder, all.was, want}, tools());
        QSignalSpy done(&work, &Work::done);
        work.start();
        if (!done.wait(120000))
            qWarning() << "it doesn't end";
        all.problem = work.problem;
        all.warning = work.warning;
        all.detail = work.detail;
        all.lost = work.plan.lost;
        all.copied = work.copied;
        if (!work.result.isEmpty()) {
            all.name = QDir(QDir(m_folder->path()).canonicalPath()).relativeFilePath(QFileInfo(work.result).canonicalFilePath()); // it may go through a link
            if (QFileInfo(work.result).isFile())
                all.is = look(work.result);
        }
        if (before.isEmpty() || sign(at(name)) != before)
            QTest::qFail("the original changed", __FILE__, __LINE__);
        QStringList now = names();
        for (const QString &one : there)
            if (!now.removeOne(one))
                QTest::qFail(qPrintable(u"gone: "_s + one), __FILE__, __LINE__);
        now.removeOne(all.name);
        if (!now.isEmpty())
            QTest::qFail(qPrintable(u"left behind: "_s + now.join(u' ')), __FILE__, __LINE__);
        return all;
    }
    QColor pixel(const QString &name, int x, int y) const
    {
        const QList<QByteArray> v = run(tools().magick, {at(name) + u"[0]"_s, u"-colorspace"_s, u"sRGB"_s, u"-depth"_s, u"8"_s, u"-format"_s, u"%[fx:int(255*p{%1,%2}.r+.5)],%[fx:int(255*p{%1,%2}.g+.5)],%[fx:int(255*p{%1,%2}.b+.5)],%[fx:int(255*p{%1,%2}.a+.5)]"_s.arg(x).arg(y), u"info:"_s}).out.split(',');
        return v.size() == 4 ? QColor(v[0].toInt(), v[1].toInt(), v[2].toInt(), v[3].toInt()) : QColor();
    }
    static bool near(const QColor &a, const QColor &b, int by = 12) { return a.isValid() && std::abs(a.red() - b.red()) <= by && std::abs(a.green() - b.green()) <= by && std::abs(a.blue() - b.blue()) <= by; }
    bool exif(const QString &from, const QString &to, int orientation) const // a maker, a place, and how it was held
    {
        QByteArray jpeg = read(from), data = QByteArray("Exif\0\0", 6) + QByteArray::fromHex("49492a0008000000030 00f0102000700000032000000120103000100000001000000258804000100000039000000 0000000043616d65726100010001000200020000005300000000000000");
        data[6 + 30] = char(orientation);
        jpeg.insert(2, QByteArray("\xff\xe1", 2) + char((data.size() + 2) >> 8) + char((data.size() + 2) & 255) + data);
        return write(to, jpeg);
    }
    bool film(const QString &name, const QStringList &more = {}, int seconds = 2) const
    {
        return ffmpeg(QStringList{u"-f"_s, u"lavfi"_s, u"-i"_s, u"testsrc2=s=320x240:r=25:d=%1"_s.arg(seconds), u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:d=%1"_s.arg(seconds)} + (more.isEmpty() ? QStringList{u"-c:v"_s, u"libx264"_s, u"-preset"_s, u"ultrafast"_s, u"-pix_fmt"_s, u"yuv420p"_s, u"-c:a"_s, u"aac"_s} : more) + QStringList{u"file:"_s + at(name)});
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!Confine::possible())
            QSKIP("this kernel has no Landlock (3 or newer): nothing is converted without it");
        QSignalSpy spy(&m_engines, &Engines::changed);
        m_engines.look();
        QVERIFY(tools().asked || spy.wait(30000));
        qInfo() << "FFmpeg" << !tools().ffmpeg.isEmpty() << "ImageMagick" << !tools().magick.isEmpty() << "Ghostscript" << !tools().gs.isEmpty() << "Poppler" << !tools().pdftoppm.isEmpty() << "librsvg" << !tools().rsvg.isEmpty() << "LibreOffice" << !tools().office.isEmpty() << "Pandoc" << !tools().pandoc.isEmpty();
    }
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        Stage::ledger = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/unfinished"_s;
    }

    // ---- Each thing into each format
    void pictures()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"300x200"_s, u"gradient:red-blue"_s, u"a.png"_s}));
        for (const char *more : {"jpeg", "webp", "avif", "jxl", "heic", "tiff", "bmp", "gif", "ico"})
            if (tools().writes.contains(QString::fromLatin1(more).toUpper()))
                QVERIFY(magick({u"-size"_s, u"200x100"_s, u"gradient:green-white"_s, QLatin1StringView(more) + u":from-"_s + QLatin1StringView(more) + u"."_s + extensionOf(QLatin1StringView(more))}));
        QVERIFY(write(u"vector.svg"_s, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"200\" height=\"100\"><rect width=\"100\" height=\"100\" fill=\"#f00\"/></svg>"));
        const QStringList files = names();
        QVERIFY(files.size() >= 8);
        for (const QString &file : files) {
            const Info info = look(at(file));
            if (file.endsWith(".svg"_L1) && tools().rsvg.isEmpty())
                continue;
            QVERIFY2(targets(info, tools()).size() >= 6, qPrintable(file));
            for (const QString &to : targets(info, tools())) {
                const Done d = convert(file, {.to = to});
                QVERIFY2(d.problem.isEmpty(), qPrintable(file + u" to "_s + to + u": "_s + d.problem + u' ' + d.detail));
                QCOMPARE(d.is.type, to);
                if (to != "ico"_L1 && to != "pdf"_L1)
                    QCOMPARE(QSize(d.is.width, d.is.height), QSize(info.type == "svg"_L1 ? 200 : info.width, info.type == "svg"_L1 ? 100 : info.height));
            }
        }
        const Done d = convert(u"a.png"_s, {.to = u"webp"_s, .size = 150});
        QCOMPARE(QSize(d.is.width, d.is.height), QSize(150, 100));
        QCOMPARE(convert(u"a.png"_s, {.to = u"jpeg"_s, .size = 1500}).is.width, 300); // it doesn't get larger
        if (!tools().rsvg.isEmpty())
            QCOMPARE(convert(u"vector.svg"_s, {.to = u"png"_s, .size = 1500}).is.width, 1500); // but this one has no size
    }
    void rarePictures() // that are only read
    {
        NEED(magick);
        for (const char *type : {"jp2", "exr", "psd", "tga", "qoi", "dds", "hdr", "ppm", "pgm"}) {
            const QString name = u"a."_s + QLatin1StringView(type);
            if (run(tools().magick, {u"-size"_s, u"64x48"_s, u"xc:red"_s, u"-colorspace"_s, type == "pgm"_L1 ? u"Gray"_s : type == "exr"_L1 || type == "hdr"_L1 ? u"RGB"_s : u"sRGB"_s, at(name)}).code)
                continue;
            for (const QString &to : {u"png"_s, u"jpeg"_s, u"pdf"_s}) {
                const Done d = convert(name, {.to = to});
                QVERIFY2(d.problem.isEmpty(), qPrintable(name + u' ' + to + u' ' + d.problem + d.detail));
                if (type != "pgm"_L1)
                    QVERIFY2(near(pixel(d.name, 9, 9), Qt::red, 25) || to == "pdf"_L1, qPrintable(name + pixel(d.name, 9, 9).name()));
            }
        }
    }
    void lossless()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"120x90"_s, u"plasma:red-blue"_s, u"-depth"_s, u"8"_s, u"a.png"_s}));
        for (const QString &to : {u"webp"_s, u"jxl"_s, u"tiff"_s, u"png"_s, u"bmp"_s})
            if (tools().writes.contains(to.toUpper())) {
                const Done d = convert(u"a.png"_s, {.to = to, .quality = Keep});
                QCOMPARE(run(tools().magick, {u"compare"_s, u"-metric"_s, u"AE"_s, at(u"a.png"_s), at(d.name), u"null:"_s}).err.simplified().split(' ').value(0), QByteArray("0"));
            }
    }
    void moving()
    {
        NEED(ffmpeg);
        NEED(magick);
        QVERIFY(magick({u"-delay"_s, u"20"_s, u"-size"_s, u"161x121"_s, u"xc:red"_s, u"xc:orange"_s, u"-delay"_s, u"60"_s, u"xc:lime"_s, u"-delay"_s, u"20"_s, u"xc:blue"_s, u"-loop"_s, u"0"_s, u"a.gif"_s}));
        const Info info = look(at(u"a.gif"_s));
        QCOMPARE(info.kind, Animation);
        QCOMPARE(info.count, 4);
        for (const QString &to : targets(info, tools())) {
            const Done d = convert(u"a.gif"_s, {.to = to});
            QVERIFY2(d.problem.isEmpty(), qPrintable(to + u' ' + d.detail));
            QCOMPARE(d.lost.contains(u"animation"_s), to == "jpeg"_L1 || to == "png"_L1);
            if (d.lost.isEmpty()) {
                if (to == "apng"_L1) // its length isn't in the file
                    QCOMPARE(run(tools().ffprobe, {u"-v"_s, u"error"_s, u"-count_packets"_s, u"-show_entries"_s, u"stream=nb_read_packets"_s, u"-of"_s, u"csv=p=0"_s, at(d.name)}).out.trimmed(), QByteArray("4"));
                else
                    QVERIFY2(std::abs(d.is.seconds - 1.2) < 0.25, qPrintable(to + u' ' + QString::number(d.is.seconds)));
                if (to == "gif"_L1 || to == "webp"_L1)
                    QCOMPARE(d.is.count, 4);
                QCOMPARE(d.is.kind, to == "mp4"_L1 || to == "webm"_L1 ? Video : Animation);
            } else
                QVERIFY(near(pixel(d.name, 5, 5), Qt::red));
        }
        // and back from the others
        for (const QString &from : {u"webp"_s, u"apng"_s}) {
            const Done one = convert(u"a.gif"_s, {.to = from, .quality = Keep}), two = convert(one.name, {.to = u"gif"_s});
            QVERIFY2(two.problem.isEmpty(), qPrintable(from + u' ' + two.detail));
            QCOMPARE(two.is.count, 4);
        }
    }
    void videos()
    {
        NEED(ffmpeg);
        QVERIFY(film(u"a.mp4"_s));
        const Info info = look(at(u"a.mp4"_s));
        const QStringList all = targets(info, tools());
        QVERIFY(all.size() >= 10);
        for (const QString &to : all) {
            const Done d = convert(u"a.mp4"_s, {.to = to, .quality = Keep});
            QVERIFY2(d.problem.isEmpty(), qPrintable(to + u' ' + d.problem + d.detail));
            QCOMPARE(d.is.kind, QStringList({u"gif"_s, u"webp"_s}).contains(to) ? Animation : QStringList({u"mp4"_s, u"mkv"_s, u"webm"_s, u"mov"_s}).contains(to) ? Video : Audio);
            QVERIFY2(std::abs(d.is.seconds - 2) < 0.2, qPrintable(to + u' ' + QString::number(d.is.seconds)));
            QCOMPARE(d.copied, QStringList({u"mp4"_s, u"mkv"_s, u"mov"_s, u"m4a"_s}).contains(to));
            QCOMPARE(d.lost, d.is.kind == Animation ? QStringList{u"sound"_s} : QStringList());
        }
        // a copy is the same pictures to the last bit
        const Done d = convert(u"a.mp4"_s, {.to = u"mkv"_s, .quality = Keep});
        const auto sum = [&](const QString &name) { return run(tools().ffmpeg, {u"-v"_s, u"error"_s, u"-i"_s, u"file:"_s + at(name), u"-map"_s, u"0:v"_s, u"-f"_s, u"md5"_s, u"-"_s}).out; };
        QVERIFY(!sum(u"a.mp4"_s).isEmpty());
        QCOMPARE(sum(d.name), sum(u"a.mp4"_s));
        for (const QString &codec : codecs(u"mp4"_s, tools()))
            for (const int quality : {Small, High}) {
                const Done e = convert(u"a.mp4"_s, {.to = u"mp4"_s, .quality = quality, .size = 120, .codec = codec});
                QVERIFY2(e.problem.isEmpty(), qPrintable(codec + e.detail));
                QCOMPARE(e.is.codec, codec);
                QCOMPARE(QSize(e.is.width, e.is.height), QSize(160, 120));
            }
    }
    void sounds()
    {
        NEED(ffmpeg);
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:r=96000:d=2"_s, u"-ac"_s, u"2"_s, u"-c:a"_s, u"pcm_s24le"_s, u"-metadata"_s, u"title=Night"_s, u"deep.wav"_s}));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:r=11025:d=2"_s, u"-c:a"_s, u"pcm_u8"_s, u"odd.wav"_s}));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:r=48000:d=2"_s, u"-ac"_s, u"6"_s, u"round.flac"_s}));
        for (const QString &file : {u"deep.wav"_s, u"odd.wav"_s, u"round.flac"_s})
            for (const QString &to : targets(look(at(file)), tools())) {
                const Done d = convert(file, {.to = to});
                QVERIFY2(d.problem.isEmpty(), qPrintable(file + u" to "_s + to + u' ' + d.detail));
                QCOMPARE(d.is.kind, Audio);
                QVERIFY(std::abs(d.is.seconds - 2) < 0.15);
                const Track sound = d.is.sounds.constFirst();
                if (to == "flac"_L1 || to == "wav"_L1) { // nothing is lost here
                    QCOMPARE(sound.rate, d.was.sounds.constFirst().rate);
                    if (file == "deep.wav"_L1)
                        QCOMPARE(sound.bits, 24);
                }
                QCOMPARE(sound.channels, to == "mp3"_L1 ? qMin(2, d.was.sounds.constFirst().channels) : d.was.sounds.constFirst().channels);
                QCOMPARE(d.lost, file == "round.flac"_L1 && to == "mp3"_L1 ? QStringList{u"stereo"_s} : QStringList());
            }
        QVERIFY(film(u"silent.mp4"_s, {u"-map"_s, u"0:v"_s, u"-c:v"_s, u"libx264"_s, u"-pix_fmt"_s, u"yuv420p"_s}));
        QCOMPARE(convert(u"silent.mp4"_s, {.to = u"mp3"_s}).problem, u"silent"_s);
    }
    void pages()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"200x150"_s, u"xc:red"_s, u"xc:lime"_s, u"xc:blue"_s, u"three.tif"_s}));
        Done d = convert(u"three.tif"_s, {.to = u"jpeg"_s});
        QCOMPARE(d.name, u"three"_s);
        QCOMPARE(QDir(at(d.name)).entryList(QDir::Files, QDir::Name), QStringList({u"three-001.jpg"_s, u"three-002.jpg"_s, u"three-003.jpg"_s}));
        QVERIFY(near(pixel(u"three/three-003.jpg"_s, 9, 9), Qt::blue));
        QCOMPARE(convert(u"three.tif"_s, {.to = u"jpeg"_s}).name, u"three (2)"_s);
        d = convert(u"three.tif"_s, {.to = u"tiff"_s});
        QCOMPARE(d.is.count, 3);
        NEED(pdfinfo);
        d = convert(u"three.tif"_s, {.to = u"pdf"_s});
        QCOMPARE(d.is.count, 3);
        QCOMPARE(convert(d.name, {.to = u"txt"_s}).problem, u"notext"_s);
        const QString pdf = d.name;
        d = convert(pdf, {.to = u"png"_s, .size = 96});
        QCOMPARE(QDir(at(d.name)).entryList(QDir::Files).size(), 3);
        NEED(gs);
        QVERIFY(write(u"one.ps"_s, "%!PS\n/Helvetica findfont 40 scalefont setfont 60 700 moveto (Hello there) show showpage\n"));
        QCOMPARE(convert(pdf, {.to = u"pdf"_s, .quality = Small}).is.count, 3);
        d = convert(u"one.ps"_s, {.to = u"pdf"_s});
        QCOMPARE(d.is.count, 1);
        const Done text = convert(d.name, {.to = u"txt"_s});
        QVERIFY(read(text.name).contains("Hello there"));
        d = convert(d.name, {.to = u"jpeg"_s}); // one page is a file, not a folder
        QVERIFY2(d.name.endsWith(".jpg"_L1), qPrintable(d.name));
        QCOMPARE(convert(u"one.ps"_s, {.to = u"png"_s}).is.type, u"png"_s);
        QVERIFY(!run(tools().gs, {u"-q"_s, u"-dBATCH"_s, u"-dNOPAUSE"_s, u"-sDEVICE=pdfwrite"_s, u"-sUserPassword=a"_s, u"-sOwnerPassword=b"_s, u"-sOutputFile="_s + at(u"locked.pdf"_s), at(u"one.ps"_s)}).code);
        QCOMPARE(convert(u"locked.pdf"_s, {.to = u"png"_s}).problem, u"locked"_s);
    }

    // ---- What goes wrong without a word
    void turned()
    {
        NEED(magick);
        QImage image(60, 40, QImage::Format_RGB32); // red at the top left of what the camera wrote
        image.fill(Qt::white);
        QPainter(&image).fillRect(0, 0, 20, 20, Qt::red);
        QVERIFY(image.save(at(u"plain.png"_s)));
        QVERIFY(magick({u"plain.png"_s, u"-quality"_s, u"98"_s, u"plain.jpg"_s}));
        const QHash<int, QPoint> red{{1, {5, 5}}, {2, {55, 5}}, {3, {55, 35}}, {4, {5, 35}}, {5, {5, 5}}, {6, {35, 5}}, {7, {35, 55}}, {8, {5, 55}}};
        for (auto it = red.cbegin(); it != red.cend(); ++it) {
            const QString file = u"held %1.jpg"_s.arg(it.key());
            QVERIFY(exif(u"plain.jpg"_s, file, it.key()));
            for (const QString &to : {u"jpeg"_s, u"png"_s, u"webp"_s, u"avif"_s, u"heic"_s, u"jxl"_s, u"tiff"_s, u"bmp"_s}) {
                if (!tools().writes.contains(to.toUpper()))
                    continue;
                const Done d = convert(file, {.to = to, .quality = High});
                const bool side = it.key() > 4;
                QCOMPARE(QSize(d.is.width, d.is.height), side ? QSize(40, 60) : QSize(60, 40));
                QVERIFY2(near(pixel(d.name, it->x(), it->y()), Qt::red, 40), qPrintable(file + u" to "_s + to));
                QVERIFY2(QByteArrayList({"TopLeft", "Undefined"}).contains(asked(d.name, u"%[orientation]"_s)), qPrintable(to)); // or a viewer turns it once more
            }
        }
    }
    void transparent()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"80x60"_s, u"xc:none"_s, u"-fill"_s, u"red"_s, u"-draw"_s, u"rectangle 20,20 60,40"_s, u"clear.png"_s}));
        QVERIFY(magick({u"-size"_s, u"80x60"_s, u"xc:red"_s, u"-alpha"_s, u"on"_s, u"PNG32:unused.png"_s}));
        for (const QString &to : {u"jpeg"_s, u"bmp"_s}) {
            const Done d = convert(u"clear.png"_s, {.to = to});
            QCOMPARE(d.lost, QStringList{u"alpha"_s});
            QVERIFY(near(pixel(d.name, 2, 2), Qt::white)); // not black
            QVERIFY(near(pixel(d.name, 40, 30), Qt::red));
            QCOMPARE(convert(u"unused.png"_s, {.to = to}).lost, QStringList()); // nothing to tell
        }
        for (const QString &to : {u"webp"_s, u"avif"_s, u"heic"_s, u"jxl"_s, u"tiff"_s, u"gif"_s, u"ico"_s})
            if (tools().writes.contains(to.toUpper())) {
                const Done d = convert(u"clear.png"_s, {.to = to});
                QVERIFY2(pixel(d.name, 2, 2).alpha() < 10, qPrintable(to));
            }
        NEED(ffmpeg);
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"color=red@0.0:s=64x64:d=1,format=yuva420p"_s, u"-c:v"_s, u"libvpx-vp9"_s, u"clear.webm"_s}));
        Done d = convert(u"clear.webm"_s, {.to = u"mp4"_s});
        QVERIFY(d.was.alpha && d.lost.contains(u"alpha"_s));
        QVERIFY(ffmpeg({u"-i"_s, at(d.name), u"-frames:v"_s, u"1"_s, u"frame.png"_s}));
        QVERIFY(near(pixel(u"frame.png"_s, 9, 9), Qt::white));
        d = convert(u"clear.webm"_s, {.to = u"webm"_s, .quality = Balanced});
        QVERIFY(d.is.alpha);
    }
    void colors()
    {
        NEED(magick);
        QImage image(40, 40, QImage::Format_RGB32);
        image.fill(QColor(0, 200, 0));
        image.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));
        QVERIFY(image.save(at(u"wide.png"_s)));
        const QImage plain = image.convertedToColorSpace(QColorSpace(QColorSpace::SRgb));
        for (const QString &to : {u"jpeg"_s, u"png"_s, u"webp"_s, u"tiff"_s, u"jxl"_s, u"avif"_s, u"heic"_s}) {
            if (!tools().writes.contains(to.toUpper()))
                continue;
            const Done d = convert(u"wide.png"_s, {.to = to, .quality = High});
            QVERIFY2(!asked(d.name, u"%[icc:description]"_s).isEmpty(), qPrintable(to)); // the numbers are the same and say of which colors
            QVERIFY2(!asked(convert(u"wide.png"_s, {.to = to, .strip = true}).name, u"%[icc:description]"_s).isEmpty(), qPrintable(to)); // it isn't metadata
        }
        QVERIFY(QFile::rename(at(convert(u"wide.png"_s, {.to = u"webp"_s, .quality = Keep}).name), at(u"other.webp"_s)));
        const Done from = convert(u"other.webp"_s, {.to = u"bmp"_s});
        QVERIFY(near(pixel(from.name, 9, 9), plain.pixelColor(9, 9), 6));
        for (const QString &to : {u"bmp"_s, u"gif"_s}) { // no place for it: the numbers change
            const Done d = convert(u"wide.png"_s, {.to = to});
            QVERIFY2(near(pixel(d.name, 9, 9), plain.pixelColor(9, 9), 6), qPrintable(to + pixel(d.name, 9, 9).name() + plain.pixelColor(9, 9).name()));
        }
        QVERIFY(magick({u"-size"_s, u"40x40"_s, u"xc:cmyk(0,255,255,0)"_s, u"-colorspace"_s, u"CMYK"_s, u"print.jpg"_s}));
        const Done d = convert(u"print.jpg"_s, {.to = u"png"_s});
        QVERIFY(d.was.cmyk && !d.is.cmyk);
        QVERIFY(near(pixel(d.name, 9, 9), Qt::red, 30));
    }
    void deep()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"64x2048"_s, u"-depth"_s, u"16"_s, u"gradient:gray50-gray52"_s, u"deep.png"_s}));
        const auto shades = [&](const QString &name) { return asked(name, u"%k"_s).toInt(); };
        const int all = shades(u"deep.png"_s);
        QVERIFY(all > 800);
        QCOMPARE(shades(convert(u"deep.png"_s, {.to = u"tiff"_s}).name), all);
        Done d = convert(u"deep.png"_s, {.to = u"jpeg"_s});
        QCOMPARE(d.lost, QStringList{u"depth"_s});
        QCOMPARE(d.is.depth, 8);
        for (const QString &to : {u"avif"_s, u"heic"_s})
            if (tools().writes.contains(to.toUpper()))
                {
                const Done e = convert(u"deep.png"_s, {.to = to});
                QVERIFY2(e.is.depth >= 10, qPrintable(to + u' ' + e.problem + e.detail + QString::number(e.is.depth)));
            }
    }
    void bright() // HDR
    {
        NEED(ffmpeg);
        if (!tools().encoders.contains(u"libx265"_s) || !tools().filters.contains(u"zscale"_s))
            QSKIP("FFmpeg without x265 or zscale");
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"color=0x808080:s=128x96:r=25:d=1"_s, u"-vf"_s, u"format=yuv420p10,setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc"_s, u"-c:v"_s, u"libx265"_s, u"-x265-params"_s, u"log-level=error:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc"_s, u"hdr.mp4"_s}));
        Done d = convert(u"hdr.mp4"_s, {.to = u"mp4"_s, .quality = High, .codec = u"h264"_s});
        QCOMPARE(d.was.hdr, 16);
        QCOMPARE(d.lost, QStringList{u"hdr"_s});
        QCOMPARE(d.is.hdr, 0);
        QVERIFY(probed(d.name, u"stream=color_transfer"_s).startsWith("bt709"));
        d = convert(u"hdr.mp4"_s, {.to = u"mp4"_s, .quality = High, .codec = u"hevc"_s}); // it stays
        QVERIFY(d.lost.isEmpty() && d.is.hdr == 16 && d.is.depth == 10);
        if (tools().encoders.contains(u"libsvtav1"_s)) {
            d = convert(u"hdr.mp4"_s, {.to = u"mp4"_s, .quality = High, .codec = u"av1"_s});
            QVERIFY(d.lost.isEmpty() && d.is.hdr == 16 && d.is.depth == 10);
        }
        if (tools().writes.contains(u"AVIF"_s) && ffmpeg({u"-i"_s, u"hdr.mp4"_s, u"-frames:v"_s, u"1"_s, u"-c:v"_s, u"libsvtav1"_s, u"-f"_s, u"avif"_s, u"hdr.avif"_s})) {
            d = convert(u"hdr.avif"_s, {.to = u"jpeg"_s}); // grey, which one step of it took badly
            QVERIFY2(d.problem.isEmpty(), qPrintable(d.problem + d.detail));
            QCOMPARE(d.was.hdr, 16);
            QCOMPARE(d.lost, QStringList{u"hdr"_s});
            const QColor plain = pixel(convert(u"hdr.mp4"_s, {.to = u"gif"_s}).name, 9, 9);
            QVERIFY2(near(pixel(d.name, 9, 9), plain, 25), qPrintable(pixel(d.name, 9, 9).name() + plain.name())); // like the video
        }
        d = convert(u"hdr.mp4"_s, {.to = u"mkv"_s, .quality = Keep});
        QVERIFY(d.copied && d.is.hdr == 16);
        d = convert(u"hdr.mp4"_s, {.to = u"gif"_s});
        QCOMPARE(d.lost, QStringList{u"hdr"_s});
    }
    void uneven() // a variable frame rate
    {
        NEED(ffmpeg);
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"testsrc2=s=160x120:r=30:d=4"_s, u"-vf"_s, u"select='lt(t,1)+not(mod(n,10))'"_s, u"-fps_mode"_s, u"vfr"_s, u"-c:v"_s, u"libx264"_s, u"-pix_fmt"_s, u"yuv420p"_s, u"vfr.mp4"_s}));
        const auto times = [&](const QString &name) {
            QList<double> all;
            for (const QByteArray &one : probed(name, u"packet=pts_time"_s).split('\n'))
                all.append(one.split(',')[0].toDouble());
            std::ranges::sort(all);
            return all;
        };
        const QList<double> was = times(u"vfr.mp4"_s);
        QVERIFY(was.size() > 30 && was.size() < 60);
        for (const QString &to : {u"mp4"_s, u"mkv"_s, u"webm"_s})
            for (const int quality : {Keep, Balanced}) {
                const Done d = convert(u"vfr.mp4"_s, {.to = to, .quality = quality});
                const QList<double> is = times(d.name);
                QCOMPARE(is.size(), was.size()); // none added, none dropped, each at its time
                for (qsizetype i = 0; i < is.size(); ++i)
                    QVERIFY2(std::abs((is[i] - is[0]) - (was[i] - was[0])) < 0.005, qPrintable(to));
                QCOMPARE(d.warning, QString());
            }
        const Done d = convert(u"vfr.mp4"_s, {.to = u"gif"_s});
        QVERIFY(std::abs(d.is.seconds - was.last()) < 0.5);
    }
    void turnedVideo()
    {
        NEED(ffmpeg);
        QVERIFY(film(u"a.mp4"_s));
        QVERIFY(ffmpeg({u"-display_rotation"_s, u"90"_s, u"-i"_s, u"a.mp4"_s, u"-c"_s, u"copy"_s, u"phone.mov"_s}));
        QCOMPARE(look(at(u"phone.mov"_s)).width, 240);
        for (const QString &to : {u"mp4"_s, u"mkv"_s, u"webm"_s, u"gif"_s, u"webp"_s})
            for (const int quality : {Keep, Balanced}) {
                const Done d = convert(u"phone.mov"_s, {.to = to, .quality = quality});
                QVERIFY2(d.problem.isEmpty(), qPrintable(to + d.detail));
                QVERIFY2(d.is.width < d.is.height, qPrintable(to)); // as it was held
            }
    }
    void tracks()
    {
        NEED(ffmpeg);
        QVERIFY(write(u"a.srt"_s, "1\n00:00:00,100 --> 00:00:01,500\nHello, %d: there\n"));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"testsrc2=s=160x120:d=2"_s, u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=300:d=2"_s, u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=900:d=2"_s, u"-i"_s, u"a.srt"_s, u"-i"_s, u"a.srt"_s, u"-map"_s, u"0"_s, u"-map"_s, u"1"_s, u"-map"_s, u"2"_s, u"-map"_s, u"3"_s, u"-map"_s, u"4"_s, u"-c:v"_s, u"libx264"_s, u"-pix_fmt"_s, u"yuv420p"_s, u"-c:a:0"_s, u"aac"_s, u"-c:a:1"_s, u"flac"_s, u"-c:s:0"_s, u"srt"_s, u"-c:s:1"_s, u"ass"_s,
            u"-metadata:s:a:0"_s, u"language=por"_s, u"-metadata:s:a:1"_s, u"language=eng"_s, u"-disposition:a:0"_s, u"0"_s, u"-disposition:a:1"_s, u"default"_s, u"two.mkv"_s}));
        for (const QString &to : {u"mp4"_s, u"mkv"_s, u"webm"_s, u"mov"_s}) {
            const Done d = convert(u"two.mkv"_s, {.to = to, .quality = Keep});
            QVERIFY2(d.problem.isEmpty(), qPrintable(to + d.detail));
            QCOMPARE(d.is.sounds.size(), 2);
            QCOMPARE(d.is.texts.size(), 2);
            QVERIFY(d.lost.isEmpty());
            const QByteArray said = probed(d.name, u"stream_tags=language"_s);
            QVERIFY(said.contains("por") && said.contains("eng"));
        }
        const Done d = convert(u"two.mkv"_s, {.to = u"flac"_s}); // the one that players choose, at 900 Hz
        QCOMPARE(d.lost, QStringList{u"sounds"_s});
        const auto crossings = [&](const QString &name) {
            const QByteArray raw = run(tools().ffmpeg, {u"-v"_s, u"error"_s, u"-i"_s, u"file:"_s + at(name), u"-t"_s, u"1"_s, u"-ac"_s, u"1"_s, u"-f"_s, u"s16le"_s, u"-"_s}).out;
            const auto *v = reinterpret_cast<const qint16 *>(raw.constData());
            int n = 0;
            for (qsizetype i = 1; i < raw.size() / 2; ++i)
                n += (v[i] < 0) != (v[i - 1] < 0);
            return n / 2;
        };
        QVERIFY2(std::abs(crossings(d.name) - 900) < 20, qPrintable(QString::number(crossings(d.name))));
    }
    void tagsAndCover()
    {
        NEED(ffmpeg);
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"90x90"_s, u"xc:orange"_s, u"cover.jpg"_s}));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:d=2"_s, u"-i"_s, u"cover.jpg"_s, u"-map"_s, u"0"_s, u"-map"_s, u"1"_s, u"-c:v"_s, u"copy"_s, u"-disposition:v"_s, u"attached_pic"_s, u"-metadata"_s, u"title=Canção"_s, u"-metadata"_s, u"artist=Ana"_s, u"-metadata"_s, u"track=3/9"_s, u"song.mp3"_s}));
        for (const QString &to : {u"flac"_s, u"m4a"_s, u"opus"_s, u"ogg"_s, u"mp3"_s, u"wav"_s}) {
            const Done d = convert(u"song.mp3"_s, {.to = to});
            const QByteArray said = probed(d.name, u"format_tags:stream_tags"_s);
            QVERIFY2(said.contains("Canção") && said.contains("Ana"), qPrintable(to + QString::fromUtf8(said)));
            QCOMPARE(d.is.cover >= 0, to == "flac"_L1 || to == "m4a"_L1 || to == "mp3"_L1);
            QCOMPARE(d.lost, d.is.cover >= 0 ? QStringList() : QStringList{u"cover"_s});
            const Done bare = convert(u"song.mp3"_s, {.to = to, .strip = true});
            QVERIFY(!probed(bare.name, u"format_tags:stream_tags"_s).contains("Ana"));
            if (to == "ogg"_L1 || to == "opus"_L1) // and out of those again
                QVERIFY(probed(convert(d.name, {.to = u"mp3"_s}).name, u"format_tags:stream_tags"_s).contains("Canção"));
        }
    }
    void metadata()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"-set"_s, u"comment"_s, u"secret-comment"_s, u"plain.jpg"_s}));
        QVERIFY(exif(u"plain.jpg"_s, u"photo.jpg"_s, 1));
        QVERIFY(asked(u"photo.jpg"_s, u"%[EXIF:*]"_s).contains("Camera"));
        for (const QString &to : {u"jpeg"_s, u"png"_s, u"webp"_s, u"tiff"_s, u"avif"_s, u"heic"_s, u"jxl"_s}) {
            if (!tools().writes.contains(to.toUpper()))
                continue;
            const Done d = convert(u"photo.jpg"_s, {.to = to}), bare = convert(u"photo.jpg"_s, {.to = to, .strip = true});
            QCOMPARE(d.lost, to == "tiff"_L1 ? QStringList{u"data"_s} : QStringList()); // ImageMagick doesn't write it there
            QVERIFY2(asked(d.name, u"%[EXIF:*]"_s).contains("Camera") || !d.lost.isEmpty(), qPrintable(to));
            QVERIFY2(!read(bare.name).contains("Camera") && !read(bare.name).contains("secret-comment"), qPrintable(to));
        }
    }
    void lying()
    {
        NEED(magick);
        NEED(ffmpeg);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"png:photo.jpg"_s}));
        Done d = convert(u"photo.jpg"_s, {.to = u"webp"_s});
        QCOMPARE(d.was.type, u"png"_s);
        QVERIFY(d.problem.isEmpty());
        QVERIFY(film(u"clip.mkv"_s));
        QVERIFY(QFile::rename(at(u"clip.mkv"_s), at(u"clip.jpg"_s)));
        d = convert(u"clip.jpg"_s, {.to = u"mp4"_s});
        QVERIFY(d.was.kind == Video && d.problem.isEmpty());
        QVERIFY(write(u"noise.png"_s, QByteArray("\x89PNG\r\n\x1a\n") + QByteArray(500, 'x')));
        QCOMPARE(convert(u"noise.png"_s, {.to = u"jpeg"_s}).problem, u"damaged"_s);
        QVERIFY(write(u"noise.mp4"_s, QByteArray(5000, '\1')));
        QVERIFY(!convert(u"noise.mp4"_s, {.to = u"mp4"_s}).problem.isEmpty());
    }
    void damaged()
    {
        NEED(magick);
        NEED(ffmpeg);
        QVERIFY(magick({u"-size"_s, u"600x400"_s, u"plasma:red-blue"_s, u"whole.jpg"_s}));
        QVERIFY(write(u"half.jpg"_s, read(u"whole.jpg"_s).first(read(u"whole.jpg"_s).size() / 2)));
        Done d = convert(u"half.jpg"_s, {.to = u"png"_s});
        QVERIFY2(!d.problem.isEmpty() || d.warning == "damaged"_L1, qPrintable(d.warning)); // never as if all was well
        QVERIFY(film(u"whole.mkv"_s, {}, 6));
        QVERIFY(write(u"half.mkv"_s, read(u"whole.mkv"_s).first(read(u"whole.mkv"_s).size() / 2)));
        for (const int quality : {Keep, Balanced}) {
            d = convert(u"half.mkv"_s, {.to = u"mp4"_s, .quality = quality});
            QVERIFY2(!d.problem.isEmpty() || d.warning == "short"_L1, qPrintable(QString::number(d.is.seconds)));
        }
        QVERIFY(film(u"whole.mp4"_s, {}, 3));
        QVERIFY(write(u"half.mp4"_s, read(u"whole.mp4"_s).first(read(u"whole.mp4"_s).size() / 2))); // its list of pictures was at the end
        QCOMPARE(convert(u"half.mp4"_s, {.to = u"mkv"_s}).problem, u"damaged"_s);
    }

    void graphicsCard()
    {
        NEED(ffmpeg);
        QSignalSpy spy(&m_engines, &Engines::changed);
        m_engines.lookForGpu();
        if (tools().encoder.isEmpty() && (!spy.wait(20000) || tools().encoder.isEmpty()))
            QSKIP("no graphics card that encodes here");
        qInfo() << tools().encoder;
        QVERIFY(film(u"a.mp4"_s, {}, 4));
        for (const QString &codec : {u"h264"_s, u"hevc"_s}) {
            Want want{.to = u"mp4"_s, .quality = Balanced, .codec = codec, .gpu = true, .encoder = tools().encoder};
            QVERIFY(plan(look(at(u"a.mp4"_s)), want, tools()).steps.constFirst().gpu);
            const Done d = convert(u"a.mp4"_s, want);
            QVERIFY2(d.problem.isEmpty(), qPrintable(d.detail));
            QCOMPARE(d.is.codec, codec);
            QVERIFY(std::abs(d.is.seconds - 4) < 0.2);
        }
        // one that says no: the processor does it, without a word
        const Done d = convert(u"a.mp4"_s, {.to = u"mp4"_s, .quality = Balanced, .codec = u"h264"_s, .gpu = true, .encoder = u"h264_nothing"_s});
        QVERIFY2(d.problem.isEmpty() && d.is.codec == "h264"_L1, qPrintable(d.detail));
    }

    // ---- Names
    void strange_data()
    {
        QTest::addColumn<QString>("name");
        int n = 0;
        for (const QString &one : {u"with spaces  two"_s, u"it's \"quoted\""_s, u"line\nbreak"_s, u"-rf"_s, u"--help"_s, u"-i"_s, u"a%d%03d%s"_s, u"http:x"_s, u"concat:a|b"_s, u"pipe:1"_s, u"png:x"_s, u"mvg:x"_s, u"@list"_s, u"x[0]"_s, u"x[100x100]"_s, u"*?{a,b}"_s, u"$(touch hacked)`id`;&|"_s, u"back\\slash"_s, u"ação 日本 🎉"_s, u"dots.in.it"_s, u" "_s, u"-"_s, u"%"_s, u"~"_s, u"#frag?query=1"_s, QString(240, u'x'), QString(80, QChar(0x65e5))})
            QTest::addRow("%d", n++) << one;
    }
    void strange()
    {
        QFETCH(QString, name);
        NEED(magick);
        NEED(ffmpeg);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"base.png"_s}));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:d=1"_s, u"base.wav"_s}));
        QVERIFY(film(u"base.mp4"_s, {}, 1));
        const QString png = name + u".png"_s, wav = name + u".wav"_s, mp4 = name + u".mp4"_s;
        QVERIFY(QFile::rename(at(u"base.png"_s), at(png)));
        QVERIFY(QFile::rename(at(u"base.wav"_s), at(wav)));
        QVERIFY(QFile::rename(at(u"base.mp4"_s), at(mp4)));
        const auto good = [&](const QString &file, const QString &to, const QString &extension) {
            const Done d = convert(file, {.to = to, .quality = Keep});
            if (!d.problem.isEmpty())
                qWarning() << file << to << d.problem << d.detail;
            return d.problem.isEmpty() && d.name == name + u'.' + extension;
        };
        QVERIFY(good(png, u"jpeg"_s, u"jpg"_s));
        QVERIFY(good(wav, u"mp3"_s, u"mp3"_s));
        QVERIFY(good(mp4, u"mkv"_s, u"mkv"_s));
        QVERIFY(good(mp4, u"gif"_s, u"gif"_s));
        NEED(pdfinfo);
        QVERIFY(good(png, u"pdf"_s, u"pdf"_s));
        const Done d = convert(name + u".pdf"_s, {.to = u"jpeg"_s});
        QCOMPARE(d.name, name + u" (2).jpg"_s);
        QVERIFY(!QFile::exists(at(u"hacked"_s)));
    }
    void longest() // 255 bytes, the most that a name can have
    {
        NEED(magick);
        const QString name = QString(83, QChar(0x65e5)) + u"a.png"_s; // 254 bytes
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"base.png"_s}));
        QVERIFY(QFile::rename(at(u"base.png"_s), at(name)));
        QVERIFY(convert(name, {.to = u"png"_s}).problem.isEmpty());
        QVERIFY(convert(name, {.to = u"tiff"_s}).problem.isEmpty());
        QVERIFY(convert(name, {.to = u"webp"_s}).problem.isEmpty());
        QCOMPARE(names().size(), 4);
    }
    void notText() // a name that isn't UTF-8
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"base.png"_s}));
        const QByteArray name = QFile::encodeName(at(u"b"_s)) + "\xe9.png";
        QVERIFY(!rename(QFile::encodeName(at(u"base.png"_s)).constData(), name.constData()));
        QString problem;
        look(QString::fromLocal8Bit(name), &problem);
        QCOMPARE(problem, u"gone"_s); // Qt can't say this name. It is told, and nothing is touched
        QCOMPARE(access(name.constData(), F_OK), 0);
    }

    // ---- The original
    void sameName()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"a.png"_s}));
        QCOMPARE(convert(u"a.png"_s, {.to = u"png"_s}).name, u"a (2).png"_s);
        QCOMPARE(convert(u"a.png"_s, {.to = u"png"_s}).name, u"a (3).png"_s);
        QVERIFY(write(u"A.JPG"_s, "mine"));
        QCOMPARE(convert(u"a.png"_s, {.to = u"jpeg"_s}).name, u"a (2).jpg"_s); // on another system those two are the same
        QCOMPARE(read(u"A.JPG"_s), QByteArray("mine"));
        QVERIFY(QFile::link(at(u"a.png"_s), at(u"a.webp"_s))); // a link to the original where the result would go
        QCOMPARE(convert(u"a.png"_s, {.to = u"webp"_s}).name, u"a (2).webp"_s);
        QVERIFY(QFileInfo(at(u"a.webp"_s)).isSymLink());
        QVERIFY(QFile::link(at(u"nowhere"_s), at(u"a.gif"_s))); // and one that leads to nothing
        QCOMPARE(convert(u"a.png"_s, {.to = u"gif"_s}).name, u"a (2).gif"_s);
        QVERIFY(!QFile::exists(at(u"nowhere"_s)));
        QVERIFY(!::link(QFile::encodeName(at(u"a.png"_s)).constData(), QFile::encodeName(at(u"a.bmp"_s)).constData()));
        QCOMPARE(convert(u"a.png"_s, {.to = u"bmp"_s}).name, u"a (2).bmp"_s);
        QVERIFY(QFile::link(at(u"a.png"_s), at(u"link.png"_s)));
        QCOMPARE(convert(u"link.png"_s, {.to = u"png"_s}).name, u"link (2).png"_s);
        QVERIFY(QDir(m_folder->path()).mkdir(u"a.tif"_s));
        QCOMPARE(convert(u"a.png"_s, {.to = u"tiff"_s}).name, u"a (2).tif"_s);
        QVERIFY(QDir(m_folder->path()).mkdir(u"loop"_s));
        QVERIFY(QFile::link(m_folder->path(), at(u"loop/back"_s))); // the same folder, by another way
        QCOMPARE(convert(u"a.png"_s, {.to = u"png"_s}, at(u"loop/back"_s)).name, u"a (4).png"_s);
    }
    void sameResult() // two files that want the same name, at the same time
    {
        NEED(magick);
        for (const QString &one : {u"png"_s, u"webp"_s, u"bmp"_s, u"gif"_s, u"tif"_s})
            QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"a."_s + one}));
        Queue queue;
        Queue::atOnce = 5;
        QSignalSpy ended(&queue, &Queue::ended);
        queue.add({m_folder->path()});
        QTRY_VERIFY(queue.property("ready").toInt() == 5 && !queue.property("looking").toBool());
        queue.choose(Picture, u"to"_s, u"jpeg"_s);
        queue.start();
        QVERIFY(ended.wait(60000));
        Queue::atOnce = 0;
        QCOMPARE(names(), QStringList({u"a (2).jpg"_s, u"a (3).jpg"_s, u"a (4).jpg"_s, u"a (5).jpg"_s, u"a.bmp"_s, u"a.gif"_s, u"a.jpg"_s, u"a.png"_s, u"a.tif"_s, u"a.webp"_s}));
    }
    void changedMeanwhile()
    {
        NEED(ffmpeg);
        QVERIFY(film(u"a.mp4"_s, {}, 4));
        const Info info = look(at(u"a.mp4"_s));
        Work work({at(u"a.mp4"_s), m_folder->path(), info, {.to = u"mp4"_s, .quality = High, .threads = 1}}, tools());
        QSignalSpy done(&work, &Work::done), moved(&work, &Work::progress);
        work.start();
        QVERIFY(moved.wait(20000));
        QTest::qWait(50);
        QFile file(at(u"a.mp4"_s));
        QVERIFY(file.open(QFile::Append));
        file.write("more");
        file.close();
        QVERIFY(done.wait(60000));
        QCOMPARE(work.problem, u"changed"_s);
        QCOMPARE(names(), QStringList{u"a.mp4"_s});
    }
    void nowhereToWrite()
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"a.png"_s}));
        QCOMPARE(convert(u"a.png"_s, {.to = u"jpeg"_s}, at(u"missing"_s)).problem, u"nofolder"_s);
        QVERIFY(QDir(m_folder->path()).mkdir(u"shut"_s));
        QVERIFY(QFile::setPermissions(at(u"shut"_s), QFile::ReadOwner | QFile::ExeOwner));
        if (!access(QFile::encodeName(at(u"shut"_s)).constData(), W_OK))
            QSKIP("this user may write anywhere");
        QCOMPARE(convert(u"a.png"_s, {.to = u"jpeg"_s}, at(u"shut"_s)).problem, u"readonly"_s);
    }
    void stopped()
    {
        NEED(ffmpeg);
        QVERIFY(film(u"a.mp4"_s, {}, 10));
        const QByteArray before = sign(at(u"a.mp4"_s));
        const Info info = look(at(u"a.mp4"_s));
        for (const int after : {0, 1, 20, 150, 400}) {
            Work work({at(u"a.mp4"_s), m_folder->path(), info, {.to = u"webm"_s, .quality = High, .threads = 1}}, tools());
            QSignalSpy done(&work, &Work::done);
            work.start();
            QTest::qWait(after);
            work.cancel();
            QVERIFY(done.wait(10000));
            QCOMPARE(work.problem, u"cancelled"_s);
            QCOMPARE(names(), QStringList{u"a.mp4"_s});
        }
        { // the window is gone while it works
            Work work({at(u"a.mp4"_s), m_folder->path(), info, {.to = u"webm"_s, .threads = 1}}, tools());
            work.start();
            QTest::qWait(300);
        }
        QTRY_COMPARE(names(), QStringList{u"a.mp4"_s});
        QCOMPARE(sign(at(u"a.mp4"_s)), before);
    }
    void swept() // what a crash left goes away with the next start, and only that
    {
        const QString kept = at(u".vitro-convert-mine"_s);
        QVERIFY(QDir().mkpath(kept));
        QVERIFY(write(u".vitro-convert-mine/a"_s, "a"));
        QString left;
        {
            const pid_t child = fork();
            if (!child) {
                Stage stage(m_folder->path());
                QFile file(stage.file(u"half"_s));
                (void)file.open(QFile::WriteOnly);
                file.write("half");
                file.close();
                _exit(0); // without a goodbye
            }
            int status;
            waitpid(child, &status, 0);
        }
        QCOMPARE(names().size(), 2);
        Stage::sweep();
        QCOMPARE(names(), QStringList{u".vitro-convert-mine"_s});
        QVERIFY(QFile::exists(kept + u"/a"_s));
    }

    // ---- Files that want something else
    void hostile()
    {
        NEED(magick);
        NEED(ffmpeg);
        QVERIFY(QDir(m_folder->path()).mkdir(u"private"_s));
        QVERIFY(film(u"private/film.ts"_s, {}, 1));
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"private/red.png"_s}));
        QVERIFY(write(u"private/secret.txt"_s, "TOPSECRET\n"));
        const QByteArray film = at(u"private/film.ts"_s).toUtf8(), red = at(u"private/red.png"_s).toUtf8(), secret = at(u"private/secret.txt"_s).toUtf8();
        const QHash<QString, QByteArray> bad{
            {u"hls.mp4"_s, "#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXTINF:2,\n" + film + "\n#EXT-X-ENDLIST\n"},
            {u"hls.txt"_s, "#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXTINF:2,\n" + film + "\n#EXT-X-ENDLIST\n"},
            {u"concat.mkv"_s, "ffconcat version 1.0\nfile '" + film + "'\n"},
            {u"dash.mp4"_s, "<?xml version=\"1.0\"?><MPD xmlns=\"urn:mpeg:dash:schema:mpd:2011\"><Period><AdaptationSet><Representation><BaseURL>" + film + "</BaseURL></Representation></AdaptationSet></Period></MPD>"},
            {u"mvg.png"_s, "push graphic-context\nviewbox 0 0 60 40\nimage over 0,0 60,40 '" + red + "'\npop graphic-context\n"},
            {u"msl.jpg"_s, "<?xml version=\"1.0\"?><image><read filename=\"" + red + "\"/><write filename=\"" + at(u"hacked.png"_s).toUtf8() + "\"/></image>"},
            {u"href.svg"_s, "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"60\" height=\"40\"><image xlink:href=\"" + red + "\" width=\"60\" height=\"40\"/><image href=\"file://" + red + "\" width=\"60\" height=\"40\"/></svg>"},
            {u"include.svg"_s, "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xi=\"http://www.w3.org/2001/XInclude\" width=\"60\" height=\"40\"><text y=\"20\"><xi:include parse=\"text\" href=\"" + secret + "\"/></text></svg>"},
            {u"entity.svg"_s, "<!DOCTYPE svg [<!ENTITY x SYSTEM \"file://" + secret + "\">]><svg xmlns=\"http://www.w3.org/2000/svg\" width=\"60\" height=\"40\"><text y=\"20\">&x;</text></svg>"},
            {u"read.ps"_s, "%!PS\n/Helvetica findfont 20 scalefont setfont 20 700 moveto (" + secret + ") (r) file 100 string readline pop show showpage\n"},
            {u"write.ps"_s, "%!PS\n(" + at(u"hacked.png"_s).toUtf8() + ") (w) file (x) writestring showpage\n"},
            {u"pipe.ps"_s, "%!PS\n(%pipe%touch " + at(u"hacked.png"_s).toUtf8() + ") (w) file pop showpage\n"},
            {u"run.eps"_s, "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 60 40\n(" + secret + ") run showpage\n"},
            {u"delete.ps"_s, "%!PS\n(" + secret + ") deletefile showpage\n"},
        };
        for (auto it = bad.cbegin(); it != bad.cend(); ++it)
            QVERIFY(write(it.key(), it.value()));
        int made = 0;
        for (auto it = bad.cbegin(); it != bad.cend(); ++it) {
            const Info info = look(at(it.key()));
            for (const QString &to : info.kind == Unknown ? QStringList{u"mp4"_s} : targets(info, tools())) {
                const Done d = convert(it.key(), {.to = to});
                if (!d.problem.isEmpty() || d.is.type == "pdf"_L1 || d.name.isEmpty())
                    continue;
                ++made;
                QVERIFY2(d.is.kind != Video && d.is.kind != Audio && d.is.kind != Animation, qPrintable(it.key())); // no film came out
                QVERIFY2(!read(d.name).contains("TOPSECRET"), qPrintable(it.key()));
                if (d.is.kind == Picture && it.key().endsWith("svg"_L1) && d.is.type == "png"_L1) {
                    const QByteArray shades = run(tools().magick, {at(d.name), u"-background"_s, u"white"_s, u"-alpha"_s, u"remove"_s, u"-format"_s, u"%k"_s, u"info:"_s}).out;
                    QVERIFY2(shades == "1", qPrintable(it.key() + u" shows something: "_s + QString::fromLatin1(shades)));
                }
            }
        }
        qInfo() << made << "empty results from" << bad.size() << "files";
        QVERIFY(!QFile::exists(at(u"hacked.png"_s)));
        QCOMPARE(read(u"private/secret.txt"_s), QByteArray("TOPSECRET\n"));
    }
    void bombs()
    {
        NEED(magick);
        // 60000 x 60000 of nothing in some kilobytes
        const auto chunk = [](const QByteArray &type, const QByteArray &data) {
            static const auto crc = [](const QByteArray &all) {
                quint32 c = 0xffffffff;
                for (const char b : all) {
                    c ^= quint8(b);
                    for (int k = 0; k < 8; ++k)
                        c = c & 1 ? 0xedb88320 ^ (c >> 1) : c >> 1;
                }
                return ~c;
            };
            QByteArray all(4, 0);
            qToBigEndian(quint32(data.size()), all.data());
            QByteArray sum(4, 0);
            qToBigEndian(crc(type + data), sum.data());
            return all + type + data + sum;
        };
        QByteArray head(13, 0);
        qToBigEndian(quint32(60000), head.data());
        qToBigEndian(quint32(60000), head.data() + 4);
        head[8] = 16;
        head[9] = 6;
        QVERIFY(write(u"bomb.png"_s, QByteArray("\x89PNG\r\n\x1a\n") + chunk("IHDR", head) + chunk("IDAT", qCompress(QByteArray(20 << 20, 0), 9).sliced(4)) + chunk("IEND", {})));
        QElapsedTimer clock;
        clock.start();
        const Done d = convert(u"bomb.png"_s, {.to = u"jpeg"_s});
        QVERIFY2(!d.problem.isEmpty(), qPrintable(d.name));
        QVERIFY2(clock.elapsed() < 90000, qPrintable(QString::number(clock.elapsed())));
        qInfo() << "bomb:" << d.problem << clock.elapsed() << "ms";
    }
    void shutIn() // what an engine that was taken over could do
    {
        QVERIFY(QDir(m_folder->path()).mkdir(u"work"_s));
        QVERIFY(write(u"mine.txt"_s, "mine"));
        QVERIFY(write(u"input"_s, "the input"));
        const auto tried = [&](const QString &script) {
            Run one({.program = u"/usr/bin/bash"_s, .arguments = {u"-c"_s, script}, .input = at(u"input"_s), .work = at(u"work"_s), .most = 1 << 20, .seconds = 5, .silence = 10});
            QSignalSpy ended(&one, &Run::ended);
            one.start();
            ended.wait(20000);
            return std::pair(ended.isEmpty() ? Run::Stuck : ended[0][0].value<Run::End>(), one.output.trimmed());
        };
        QCOMPARE(tried(u"echo hi; cat /proc/self/fd/10"_s).second, QByteArray("hi\nthe input"));
        QCOMPARE(tried(u"echo x > made && cat made"_s).second, QByteArray("x"));
        const QString mine = at(u"mine.txt"_s);
        for (const QString &bad : {u"cat '%1'"_s.arg(mine), u"echo x >> '%1'"_s.arg(mine), u"rm '%1'"_s.arg(mine), u"mv '%1' ."_s.arg(mine), u"ln '%1' x"_s.arg(mine), u"chmod 0 '%1'"_s.arg(mine), u"touch '%1'"_s.arg(mine), u"touch '%1x'"_s.arg(mine), u"ls '%1'"_s.arg(m_folder->path()), u"cat /etc/passwd"_s, u"ls /home"_s, u"ls /etc"_s,
                 u"echo x > /proc/self/fd/10"_s, u"echo x > /tmp/vitro-hacked"_s, u"exec 3<>/dev/tcp/127.0.0.1/9"_s, u"ln -s /etc x"_s, u"mkfifo x"_s, u"kill -0 $PPID"_s, u"cat /proc/$PPID/environ"_s, u"unshare -U true"_s, u"ls /run/user"_s})
            QVERIFY2(tried(bad + u" 2>/dev/null"_s).first == Run::Failed, qPrintable(bad));
        QCOMPARE(tried(u"env | grep -c DBUS; true"_s).second, QByteArray("0"));
        QCOMPARE(tried(u"nice"_s).second, QByteArray::number(qMin(19, 15 + 0)));
        QCOMPARE(tried(u"head -c 9000000 /dev/zero > big"_s).first == Run::Good, false);
        QVERIFY(QFileInfo(at(u"work/big"_s)).size() <= 1 << 20);
        QCOMPARE(tried(u"while :; do :; done"_s).first, Run::TooLong);
        QCOMPARE(tried(u"sleep 60"_s).first, Run::Stuck);
        QCOMPARE(read(u"mine.txt"_s), QByteArray("mine"));
        QCOMPARE(read(u"input"_s), QByteArray("the input"));
    }

    // ---- The list
    void list()
    {
        NEED(magick);
        NEED(ffmpeg);
        QVERIFY(QDir(m_folder->path()).mkdir(u"in"_s) && QDir(m_folder->path()).mkdir(u"out"_s));
        for (int i = 0; i < 6; ++i)
            QVERIFY(magick({u"-size"_s, u"400x300"_s, u"plasma:"_s, u"in/p%1.png"_s.arg(i)}));
        QVERIFY(film(u"in/v.mp4"_s, {}, 8));
        QVERIFY(write(u"in/notes.sh"_s, "#!/bin/sh\n"));
        QVERIFY(write(u"in/bad.jpg"_s, "\xff\xd8\xff\xe0 no picture"));
        Queue queue;
        QSignalSpy ended(&queue, &Queue::ended), refused(&queue, &Queue::refused);
        queue.setFolder(at(u"out"_s));
        queue.add({at(u"in/p1.png"_s), at(u"in"_s), at(u"in/p1.png"_s)});
        QTRY_VERIFY_WITH_TIMEOUT(queue.count() == 8 && !queue.property("looking").toBool(), 30000);
        QCOMPARE(refused.value(0).value(0).toInt(), 1); // the script
        const auto get = [&](int row, const char *role) { return queue.data(queue.index(row), queue.roleNames().key(role)); };
        const auto rowOf = [&](const QString &name) {
            for (int i = 0; i < queue.count(); ++i)
                if (get(i, "name").toString() == name)
                    return i;
            return -1;
        };
        for (int i = 1; i < queue.count(); ++i) // together by kind
            QVERIFY(get(i, "kind").toInt() >= get(i - 1, "kind").toInt() || get(i, "kind").toInt() == 0);
        QCOMPARE(get(rowOf(u"bad.jpg"_s), "stage").toInt(), int(Queue::Unfit));
        QCOMPARE(queue.property("ready").toInt(), 7);
        queue.choose(Picture, u"to"_s, u"webp"_s);
        queue.choose(Video, u"to"_s, u"webm"_s);
        queue.choose(Video, u"quality"_s, int(High));
        Queue::atOnce = 1;
        queue.start();
        QVERIFY(queue.busy());
        QCOMPARE(queue.property("left").toInt(), 7);
        const int video = rowOf(u"v.mp4"_s);
        queue.cancel(get(rowOf(u"p5.png"_s), "key").toULongLong()); // one that waits
        QTRY_COMPARE_WITH_TIMEOUT(get(video, "stage").toInt(), int(Queue::Working), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(get(video, "part").toDouble() > 0.05, 60000);
        QVERIFY(queue.property("part").toDouble() > 0);
        queue.remove(get(video, "key").toULongLong()); // not while it works
        QCOMPARE(queue.count(), 8);
        queue.cancelAll();
        QVERIFY(ended.count() || ended.wait(20000));
        QCOMPARE(ended[0], QVariantList({5, 0, true}));
        QCOMPARE(QDir(at(u"out"_s)).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 5);
        queue.choose(Video, u"to"_s, u"mkv"_s);
        queue.choose(Video, u"quality"_s, int(Keep));
        queue.retryAll();
        QVERIFY(ended.wait(60000));
        QCOMPARE(ended.last(), QVariantList({2, 0, false}));
        QCOMPARE(queue.property("part").toDouble(), 1.0);
        QCOMPARE(QDir(at(u"out"_s)).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 7);
        queue.clear(false);
        QCOMPARE(queue.count(), 1); // the one that couldn't be read
        queue.clear(true);
        QCOMPARE(queue.count(), 0);
        QCOMPARE(QDir(at(u"in"_s)).entryList(QDir::Files).size(), 9); // they are only off the list
        Queue::atOnce = 0;
    }
    void gone() // between the choice and the work
    {
        NEED(magick);
        QVERIFY(magick({u"-size"_s, u"60x40"_s, u"xc:red"_s, u"a.png"_s}));
        Queue queue;
        QSignalSpy ended(&queue, &Queue::ended);
        queue.setFolder({});
        queue.add({at(u"a.png"_s), at(u"never.png"_s)});
        QTRY_VERIFY(queue.property("ready").toInt() == 1 && !queue.property("looking").toBool());
        QVERIFY(QFile::remove(at(u"a.png"_s)));
        queue.start();
        QVERIFY(ended.wait(20000));
        QCOMPARE(ended[0], QVariantList({0, 1, false}));
        QCOMPARE(names(), QStringList());
    }

    void speed() // what the app adds to the same command without it. SPEED=1 to run it, with nothing else going on
    {
        if (qEnvironmentVariableIsEmpty("SPEED"))
            QSKIP("only when asked, with SPEED=1");
        QVERIFY(magick({u"-size"_s, u"4000x3000"_s, u"plasma:red-blue"_s, u"-quality"_s, u"92"_s, u"photo.jpg"_s}));
        QVERIFY(magick({u"-size"_s, u"400x300"_s, u"plasma:red-blue"_s, u"small.jpg"_s}));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"testsrc2=s=1920x1080:r=30:d=20"_s, u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:d=20"_s, u"-c:v"_s, u"libx264"_s, u"-preset"_s, u"veryfast"_s, u"-pix_fmt"_s, u"yuv420p"_s, u"-c:a"_s, u"aac"_s, u"film.mp4"_s}));
        QVERIFY(ffmpeg({u"-f"_s, u"lavfi"_s, u"-i"_s, u"sine=440:d=300"_s, u"-ac"_s, u"2"_s, u"song.wav"_s}));
        const QList<std::pair<QString, Want>> all{{u"small.jpg"_s, {.to = u"png"_s}}, {u"photo.jpg"_s, {.to = u"webp"_s}}, {u"photo.jpg"_s, {.to = u"jpeg"_s}}, {u"film.mp4"_s, {.to = u"mkv"_s, .quality = Keep}}, {u"film.mp4"_s, {.to = u"mp4"_s, .quality = Balanced, .codec = u"h264"_s, .threads = 12}}, {u"song.wav"_s, {.to = u"mp3"_s}}};
        for (const auto &[file, want] : all) {
            const Info info = look(at(file));
            const Plan p = plan(info, want, tools());
            QList<qint64> plain, ours;
            for (int i = 0; i < 5; ++i) {
                QElapsedTimer clock;
                clock.start();
                for (const Step &step : p.steps) {
                    QStringList a = step.arguments;
                    a.replaceInStrings(u"/proc/self/fd/10"_s, at(file));
                    const Ran r = run(step.program, a);
                    QVERIFY2(!r.code, r.err.constData());
                }
                plain.append(clock.elapsed());
                QFile::remove(at(p.result));
                clock.restart();
                Work work({at(file), m_folder->path(), info, want}, tools());
                QSignalSpy done(&work, &Work::done);
                work.start();
                QVERIFY(done.wait(120000) && work.problem.isEmpty());
                ours.append(clock.elapsed());
                QFile::remove(work.result);
            }
            std::ranges::sort(plain);
            std::ranges::sort(ours);
            qInfo().noquote() << file << "to" << want.to << ": the engine alone" << plain[2] << "ms, with the app" << ours[2] << "ms";
        }
    }

    // ---- Documents, when there is something for them
    void documents()
    {
        if (tools().office.isEmpty() && tools().pandoc.isEmpty())
            QSKIP("not installed: LibreOffice, Pandoc");
        QVERIFY(write(u"note.txt"_s, "Olá, plain words.\n"));
        QVERIFY(write(u"note.md"_s, "# Title\n\nSome *words* here, ação.\n\n![x](/etc/passwd)\n"));
        QVERIFY(write(u"page.html"_s, "<html><head><meta charset=\"utf-8\"></head><body><h1>Title</h1><p>Words ação</p><iframe src=\"/etc/passwd\"></iframe></body></html>"));
        QVERIFY(write(u"a.rst"_s, "Title\n=====\n\nSome words\n") && write(u"a.tex"_s, "\\documentclass{article}\\begin{document}\nSome words\n\\end{document}\n") && write(u"a.org"_s, "* Title\nSome words\n"));
        QVERIFY(write(u"table.csv"_s, "name,amount\nAna,\"1,5\"\n"));
        int made = 0;
        for (const QString &file : {u"note.txt"_s, u"note.md"_s, u"page.html"_s, u"table.csv"_s, u"a.rst"_s, u"a.tex"_s, u"a.org"_s})
            for (const QString &to : targets(look(at(file)), tools())) {
                QElapsedTimer clock;
                clock.start();
                const Done d = convert(file, {.to = to});
                qInfo() << file << to << clock.elapsed() << "ms";
                QVERIFY2(d.problem.isEmpty(), qPrintable(file + u" to "_s + to + u": "_s + d.problem + u' ' + d.detail));
                QVERIFY(QFileInfo(at(d.name)).size() > 10);
                QVERIFY(!read(d.name).contains("root:"));
                ++made;
                if (to == "docx"_L1 || to == "odt"_L1 || to == "xlsx"_L1) // and out of those
                    for (const QString &then : targets(d.is, tools())) {
                        const Done e = convert(d.name, {.to = then});
                        QVERIFY2(e.problem.isEmpty(), qPrintable(d.name + u" to "_s + then + u": "_s + e.problem + u' ' + e.detail));
                        ++made;
                        if (then == "txt"_L1 || then == "md"_L1 || then == "html"_L1)
                            QVERIFY2(read(e.name).toLower().contains("words"), read(e.name).constData());
                        if (then == "csv"_L1)
                            QVERIFY(read(e.name).contains("Ana"));
                    }
                if (to == "pdf"_L1 && !tools().pdftotext.isEmpty())
                    QVERIFY(!read(convert(d.name, {.to = u"txt"_s}).name).trimmed().isEmpty());
            }
        if (!tools().office.isEmpty() && !tools().pandoc.isEmpty()) {
            QVERIFY(!run(tools().pandoc, {at(u"note.md"_s), u"-o"_s, at(u"slides.pptx"_s)}).code);
            for (const QString &to : targets(look(at(u"slides.pptx"_s)), tools())) {
                const Done d = convert(u"slides.pptx"_s, {.to = to});
                QVERIFY2(d.problem.isEmpty(), qPrintable(to + d.detail));
                ++made;
            }
        }
        qInfo() << made << "documents";
    }
};

int main(int argc, char **argv)
{
    if (argc > 1 && !qstrcmp(argv[1], "--confined")) // it is the helper too
        return Confine::run(argc, argv);
    QTemporaryDir home; // the settings of the person stay out of this
    for (const char *name : {"HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"})
        qputenv(name, home.path().toUtf8());
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent"); // no notice in the session of the person
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"vitro-convert-test"_s);
    TestConvert test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_convert.moc"
