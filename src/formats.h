// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>

// What a file is, what it can become, and the commands for that. Nothing here runs anything.
namespace Formats
{
enum Kind { Unknown, Picture, Animation, Video, Audio, Pdf, Text, Sheet, Slides };

struct Track {
    int index = 0; // in the file
    QString codec;
    int channels = 0, rate = 0, bits = 0;
    bool first = false; // the one that players choose
};

struct Info {
    Kind kind = Unknown;
    QString type; // "jpeg", "svg", "docx"...; for videos the container
    qint64 bytes = 0;
    int width = 0, height = 0; // as it is seen, after it is turned
    int turned = 0; // degrees
    bool alpha = false, cmyk = false;
    int hdr = 0; // 0, 16 (PQ) or 18 (HLG)
    int depth = 8;
    int count = 1; // pictures in it, or pages
    int pick = 0; // the largest picture of an icon
    bool profile = false; // has its own colors
    bool exif = false; // the camera, the date and the place
    bool locked = false; // with a password
    double seconds = 0, rate = 0;
    bool interlaced = false;
    QString codec; // of the video
    int stream = -1; // the video's index
    int videos = 0, cover = -1, attachments = 0;
    QString coverCodec;
    QList<Track> sounds, texts;
};

enum Quality { Small, Balanced, High, Keep };

struct Want {
    QString to; // "jpeg", "mp4"...
    int quality = Balanced;
    int size = 0; // the longest side of a picture, the lines of a video, the dots per inch of a page; 0 is as it is
    bool strip = false; // leave out the metadata
    QString codec; // of a video: h264, hevc, av1 or vp9
    bool gpu = false;
    QString encoder; // the one of the graphics card, when there is one
    bool never = false; // copying didn't work: encode it
    int threads = 0;
};

// The programs of this computer
struct Tools {
    QString ffmpeg, ffprobe, magick, gs, pdftoppm, pdftotext, pdfinfo, rsvg, office, pandoc;
    QSet<QString> encoders, filters; // of ffmpeg
    QSet<QString> writes; // formats of ImageMagick, in capitals
    QString encoder; // for h264 on the graphics card: h264_nvenc, h264_vaapi or none; hevc is the same with another name
    bool asked = false; // the lists are there
};

struct Step {
    enum Says { Nothing, Time, Pages } says = Nothing; // how it tells its progress
    QString program;
    QStringList arguments;
    bool reads = true; // the original
    bool gpu = false;
    int part = 100; // of the work
    int memory = 0; // megabytes, the most that it may take
};

struct Plan {
    QString problem; // why it can't be done: a word for the window
    QList<Step> steps;
    QString result; // the file or folder that is made in the work folder
    QString extension; // empty for a folder
    bool folder = false; // one file for each page
    bool copied = false; // the video isn't encoded again
    QStringList lost; // words for the window: alpha, sounds, texts, cover, animation, hdr, depth, data...
    QSize size; // what is expected, when it is known
    int threads = 1; // that it keeps busy
    int memory = 200; // megabytes, about
    double cost = 1; // seconds, about
    QString input; // the name of a copy of the original, for programs that go by the name
};

Info recognize(const QString &path); // the kind and type, from what is in it more than from its name
QStringList targets(const Info &info, const Tools &tools);
QString missing(const Info &info, const Tools &tools); // the tool without which this file can't be converted: ffmpeg, magick, office...
Plan plan(const Info &info, const Want &want, const Tools &tools);

QStringList probe(const Info &info, const Tools &tools, QString *program); // the command that tells the rest
bool understand(Info *info, const QByteArray &said); // its answer
QStringList soundArguments(const QString &to, int quality);
QStringList opaque(const Info &info); // asks ImageMagick if the transparency is used at all
QString extensionOf(const QString &type);
QList<int> qualities(const QString &to); // that make sense for it
QStringList codecs(const QString &to, const Tools &tools);
extern const char Demuxers[];
}
