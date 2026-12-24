// SPDX-License-Identifier: GPL-3.0-or-later
// What is decided without running anything: what a file is, what it can become, and what gets lost.
#include "formats.h"

#include <QFile>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

using namespace Qt::StringLiterals;
using namespace Formats;

class TestFormats : public QObject
{
    Q_OBJECT

    static Tools all()
    {
        Tools t{.ffmpeg = u"ffmpeg"_s, .ffprobe = u"ffprobe"_s, .magick = u"magick"_s, .gs = u"gs"_s, .pdftoppm = u"pdftoppm"_s, .pdftotext = u"pdftotext"_s, .pdfinfo = u"pdfinfo"_s, .rsvg = u"rsvg-convert"_s};
        t.encoders = {u"libx264"_s, u"libx265"_s, u"libsvtav1"_s, u"libvpx-vp9"_s, u"libopus"_s, u"libmp3lame"_s, u"libvorbis"_s, u"libwebp_anim"_s};
        t.filters = {u"zscale"_s, u"tonemap"_s};
        t.writes = {u"JPEG"_s, u"PNG"_s, u"WEBP"_s, u"AVIF"_s, u"JXL"_s, u"HEIC"_s, u"TIFF"_s, u"GIF"_s, u"BMP"_s, u"ICO"_s, u"PDF"_s};
        t.asked = true;
        return t;
    }
    QTemporaryDir m_folder;
    Info of(const QString &name, const QByteArray &data)
    {
        const QString path = m_folder.filePath(name);
        QFile file(path);
        if (!file.open(QFile::WriteOnly))
            return {};
        file.write(data);
        file.close();
        return recognize(path);
    }

private Q_SLOTS:
    void content() // goes before the name
    {
        const QByteArray png("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16), gif("GIF89a\1\0\1\0\0\0\0", 13);
        QCOMPARE(of(u"a.jpg"_s, png).type, u"png"_s);
        QCOMPARE(of(u"b.mp4"_s, gif).kind, Picture);
        QCOMPARE(of(u"c.jpg"_s, "#EXTM3U\n#EXT-X-TARGETDURATION:1\n/etc/passwd\n").kind, Unknown);
        QCOMPARE(of(u"d.mp4"_s, "#EXTM3U\n#EXT-X-TARGETDURATION:1\n/etc/passwd\n").kind, Unknown);
        QCOMPARE(of(u"e.m3u8"_s, "#EXTM3U\n/etc/passwd\n").kind, Unknown);
        QCOMPARE(of(u"f.png"_s, "").kind, Unknown);
        QCOMPARE(of(u"g.sh"_s, "#!/bin/sh\necho hi\n").kind, Unknown); // sources aren't documents
        QCOMPARE(of(u"h.cpp"_s, "int main() { return 0; }\n").kind, Unknown);
        QCOMPARE(of(u"i.json"_s, "{\"a\": 1}\n").kind, Unknown);
        QCOMPARE(of(u"j.csv"_s, "a,b\n1,2\n").kind, Sheet);
        QCOMPARE(of(u"k.md"_s, "# Hi\n\nthere\n").type, u"md"_s);
        QCOMPARE(of(u"l.txt"_s, "hi there\n").type, u"txt"_s);
        QCOMPARE(of(u"m.svg"_s, "<svg xmlns=\"http://www.w3.org/2000/svg\"/>").type, u"svg"_s);
        QCOMPARE(of(u"n.pdf"_s, "%PDF-1.7\n").kind, Pdf);
        QCOMPARE(of(u"o"_s, "%PDF-1.7\n").kind, Pdf); // without a name for it
        QCOMPARE_NE(of(u"p.mvg"_s, "push graphic-context\nviewbox 0 0 9 9\nimage over 0,0 0,0 '/etc/passwd'\npop graphic-context\n").kind, Picture); // a text, never a drawing
        QCOMPARE(recognize(u"/nowhere/at all"_s).kind, Unknown);
    }
    void onlyWhatCanRun()
    {
        Info picture{.kind = Picture, .type = u"png"_s, .width = 100, .height = 100}, video{.kind = Video, .type = u"mp4"_s}, text{.kind = Text, .type = u"docx"_s};
        Tools t = all();
        QVERIFY(targets(picture, t).contains(u"avif"_s));
        t.writes.remove(u"AVIF"_s);
        QVERIFY(!targets(picture, t).contains(u"avif"_s));
        t.encoders.remove(u"libx264"_s);
        t.encoders.remove(u"libx265"_s);
        QVERIFY(!targets(video, t).contains(u"mov"_s));
        QCOMPARE(targets(text, t), QStringList());
        QCOMPARE(missing(text, t), u"office"_s);
        t.pandoc = u"pandoc"_s;
        QCOMPARE(missing(text, t), QString());
        QVERIFY(!targets(text, t).contains(u"pdf"_s)); // Pandoc alone makes no PDF
        QVERIFY(targets(text, t).contains(u"md"_s));
        t.office = u"soffice.bin"_s;
        QVERIFY(targets(text, t).contains(u"pdf"_s));
        QCOMPARE(plan(text, {.to = u"mp4"_s}, t).problem, u"target"_s);
        QCOMPARE(targets(picture, {}), QStringList());
        QCOMPARE(targets(video, {}), QStringList());
        QCOMPARE(missing(video, {}), u"ffmpeg"_s);
        QCOMPARE(missing(picture, {}), u"magick"_s);
    }
    void copies() // only the container changes when that is enough
    {
        const Tools t = all();
        Info film{.kind = Video, .type = u"mkv"_s, .width = 1920, .height = 1080, .seconds = 10, .rate = 25, .codec = u"h264"_s, .stream = 0, .videos = 1, .sounds = {{1, u"aac"_s, 2, 48000}, {2, u"ac3"_s, 6, 48000}}, .texts = {{3, u"subrip"_s}, {4, u"hdmv_pgs_subtitle"_s}}};
        Plan p = plan(film, {.to = u"mp4"_s, .quality = Keep}, t);
        QVERIFY(p.copied);
        QCOMPARE(p.lost, QStringList{u"texts"_s}); // the drawn ones
        const QString said = p.steps[0].arguments.join(u' ');
        QVERIFY(said.contains(u"-c:v copy"_s) && said.contains(u"-c:a:0 copy"_s) && said.contains(u"-c:a:1 copy"_s) && said.contains(u"-c:s:0 mov_text"_s) && !said.contains(u"0:4"_s));
        QVERIFY(plan(film, {.to = u"mkv"_s, .quality = Keep}, t).lost.isEmpty());
        p = plan(film, {.to = u"webm"_s, .quality = Keep}, t);
        QVERIFY(!p.copied); // it can't hold H.264
        QVERIFY(!plan(film, {.to = u"mp4"_s, .quality = Keep, .size = 720}, t).copied);
        QCOMPARE(plan(film, {.to = u"mp4"_s, .quality = Keep, .size = 720}, t).size, QSize(1280, 720));
        QVERIFY(!plan(film, {.to = u"mp4"_s, .quality = Balanced}, t).copied);
        p = plan(film, {.to = u"mp3"_s}, t);
        QCOMPARE(p.lost, QStringList{u"sounds"_s});
        QVERIFY(plan(film, {.to = u"m4a"_s, .quality = Balanced}, t).copied);
    }
    void neverTheName() // no command has a name in it that comes from outside, and ffmpeg reads only plain files
    {
        const Tools t = all();
        const Info film{.kind = Video, .type = u"mp4"_s, .width = 64, .height = 64, .seconds = 1, .codec = u"h264"_s, .stream = 0, .videos = 1};
        for (const QString &to : targets(film, t))
            for (const Step &one : plan(film, {.to = to}, t).steps)
                if (one.program == "ffmpeg"_L1) {
                    QVERIFY(one.arguments.indexOf(u"-protocol_whitelist"_s) < one.arguments.indexOf(u"-i"_s));
                    QCOMPARE(one.arguments[one.arguments.indexOf(u"-protocol_whitelist"_s) + 1], u"file"_s);
                    QVERIFY(one.arguments.contains(u"-format_whitelist"_s));
                }
        for (const char *list : {"hls", "concat", "dash", "image2", "sdp", "rtsp", "lavfi", "tedcaptions", "imf"})
            QVERIFY(!QString::fromLatin1(Demuxers).split(u',').contains(QLatin1StringView(list)));
    }
    void menus() // Dolphin offers the entry only for types that are really converted
    {
        const QMimeDatabase base;
        int types = 0;
        for (const char *name : {"menu-files.desktop.in", "menu-documents.desktop.in"}) {
            QFile file(QStringLiteral(MENUS) + u'/' + QLatin1StringView(name));
            QVERIFY(file.open(QFile::ReadOnly));
            const QString text = QString::fromUtf8(file.readAll());
            const QStringList list = QRegularExpression(u"^MimeType=(.*)$"_s, QRegularExpression::MultilineOption).match(text).captured(1).split(u';', Qt::SkipEmptyParts);
            QVERIFY(!list.isEmpty());
            for (const QString &type : list) {
                ++types;
                QVERIFY2(!type.contains(u"m3u"_s) && !type.contains(u"directory"_s) && type != "application/octet-stream"_L1, qPrintable(type));
            }
        }
        QVERIFY(types > 30);
        QFile app(QStringLiteral(MENUS "/vitro-convert.desktop.in"));
        QVERIFY(app.open(QFile::ReadOnly));
        QVERIFY(!app.readAll().contains("\nMimeType=")); // it never becomes the program that opens a file
    }
};

QTEST_GUILESS_MAIN(TestFormats)
#include "tst_formats.moc"
