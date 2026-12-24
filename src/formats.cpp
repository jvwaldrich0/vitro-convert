// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats.h"
#include "confine.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <cmath>

using namespace Qt::StringLiterals;

namespace Formats
{
// FFmpeg reads only these. The ones that are lists of other files (hls, concat, dash, image2...) aren't here.
const char Demuxers[] = "3gp,aac,ac3,aiff,amr,ape,apng,asf,au,avi,caf,dsf,dts,dtshd,dv,eac3,flac,flv,gif,h264,hevc,ivf,jpegxl_anim,m4v,matroska,mov,mp3,mp4,mpc,mpc8,mpeg,mpegts,mpegvideo,mxf,obu,ogg,rm,tak,truehd,tta,voc,w64,wav,webm,webp_anim,wv";

static const QString In = QString::fromLatin1(Confine::InputPath);
static const QString Movie = u"file:"_s + In;

static bool has(const QStringList &list, const QString &one) { return list.contains(one); }

static QString coder(const Info &info) { return (info.type == "raw"_L1 ? u"dng"_s : info.type == "apng"_L1 ? u"png"_s : info.type) + u':'; } // of ImageMagick

// ---- What it is

static const QHash<QString, std::pair<Kind, QString>> &known()
{
    static const QHash<QString, std::pair<Kind, QString>> all{
        {u"image/jpeg"_s, {Picture, u"jpeg"_s}}, {u"image/png"_s, {Picture, u"png"_s}}, {u"image/apng"_s, {Animation, u"apng"_s}}, {u"image/webp"_s, {Picture, u"webp"_s}}, {u"image/gif"_s, {Picture, u"gif"_s}},
        {u"image/avif"_s, {Picture, u"avif"_s}}, {u"image/avif-sequence"_s, {Animation, u"avif"_s}}, {u"image/heif"_s, {Picture, u"heic"_s}}, {u"image/heic"_s, {Picture, u"heic"_s}}, {u"image/jxl"_s, {Picture, u"jxl"_s}}, {u"image/tiff"_s, {Picture, u"tiff"_s}}, {u"image/bmp"_s, {Picture, u"bmp"_s}},
        {u"image/vnd.microsoft.icon"_s, {Picture, u"ico"_s}}, {u"image/svg+xml"_s, {Picture, u"svg"_s}}, {u"image/svg+xml-compressed"_s, {Picture, u"svg"_s}}, {u"image/jp2"_s, {Picture, u"jp2"_s}}, {u"image/vnd.adobe.photoshop"_s, {Picture, u"psd"_s}},
        {u"image/x-exr"_s, {Picture, u"exr"_s}}, {u"image/vnd.radiance"_s, {Picture, u"hdr"_s}}, {u"image/x-tga"_s, {Picture, u"tga"_s}}, {u"image/qoi"_s, {Picture, u"qoi"_s}}, {u"image/x-xcf"_s, {Picture, u"xcf"_s}}, {u"image/vnd.ms-dds"_s, {Picture, u"dds"_s}},
        {u"image/x-portable-pixmap"_s, {Picture, u"pnm"_s}}, {u"image/x-portable-graymap"_s, {Picture, u"pnm"_s}}, {u"image/x-portable-bitmap"_s, {Picture, u"pnm"_s}}, {u"image/x-portable-anymap"_s, {Picture, u"pnm"_s}},
        {u"image/x-adobe-dng"_s, {Picture, u"raw"_s}}, {u"image/x-canon-cr2"_s, {Picture, u"raw"_s}}, {u"image/x-canon-cr3"_s, {Picture, u"raw"_s}}, {u"image/x-canon-crw"_s, {Picture, u"raw"_s}}, {u"image/x-nikon-nef"_s, {Picture, u"raw"_s}}, {u"image/x-nikon-nrw"_s, {Picture, u"raw"_s}},
        {u"image/x-sony-arw"_s, {Picture, u"raw"_s}}, {u"image/x-sony-sr2"_s, {Picture, u"raw"_s}}, {u"image/x-sony-srf"_s, {Picture, u"raw"_s}}, {u"image/x-olympus-orf"_s, {Picture, u"raw"_s}}, {u"image/x-fuji-raf"_s, {Picture, u"raw"_s}}, {u"image/x-panasonic-rw2"_s, {Picture, u"raw"_s}}, {u"image/x-pentax-pef"_s, {Picture, u"raw"_s}},
        {u"application/pdf"_s, {Pdf, u"pdf"_s}}, {u"application/postscript"_s, {Pdf, u"ps"_s}}, {u"image/x-eps"_s, {Pdf, u"eps"_s}},
        {u"application/vnd.oasis.opendocument.text"_s, {Text, u"odt"_s}}, {u"application/vnd.openxmlformats-officedocument.wordprocessingml.document"_s, {Text, u"docx"_s}}, {u"application/msword"_s, {Text, u"doc"_s}}, {u"application/rtf"_s, {Text, u"rtf"_s}}, {u"text/rtf"_s, {Text, u"rtf"_s}},
        {u"text/plain"_s, {Text, u"txt"_s}}, {u"text/markdown"_s, {Text, u"md"_s}}, {u"text/html"_s, {Text, u"html"_s}}, {u"application/xhtml+xml"_s, {Text, u"html"_s}}, {u"application/epub+zip"_s, {Text, u"epub"_s}}, {u"text/x-rst"_s, {Text, u"rst"_s}}, {u"text/x-tex"_s, {Text, u"tex"_s}}, {u"text/org"_s, {Text, u"org"_s}},
        {u"application/vnd.oasis.opendocument.spreadsheet"_s, {Sheet, u"ods"_s}}, {u"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"_s, {Sheet, u"xlsx"_s}}, {u"application/vnd.ms-excel"_s, {Sheet, u"xls"_s}}, {u"text/csv"_s, {Sheet, u"csv"_s}},
        {u"application/vnd.oasis.opendocument.presentation"_s, {Slides, u"odp"_s}}, {u"application/vnd.openxmlformats-officedocument.presentationml.presentation"_s, {Slides, u"pptx"_s}}, {u"application/vnd.ms-powerpoint"_s, {Slides, u"ppt"_s}},
        {u"application/ogg"_s, {Video, u"ogg"_s}}, {u"application/x-matroska"_s, {Video, u"mkv"_s}}, {u"application/vnd.rn-realmedia"_s, {Video, u"rm"_s}}, {u"application/mxf"_s, {Video, u"mxf"_s}}, {u"application/vnd.ms-asf"_s, {Video, u"asf"_s}},
    };
    return all;
}

static bool moving(const QByteArray &head) // a PNG with an animation says so before its picture
{
    const qsizetype at = head.indexOf("acTL"), data = head.indexOf("IDAT");
    return head.startsWith("\x89PNG") && at > 0 && (data < 0 || at < data);
}

Info recognize(const QString &path)
{
    Info info;
    QFile file(path);
    if (!file.open(QFile::ReadOnly))
        return info;
    info.bytes = file.size();
    const QByteArray head = file.read(1 << 16);
    static const QMimeDatabase base;
    const QMimeType inside = base.mimeTypeForData(head);
    // The name only decides where the content leaves it open: a docx is a zip inside, a csv is a text
    QMimeType type = inside;
    for (const QMimeType &named : base.mimeTypesForFileName(path))
        if (inside.isDefault() || named.inherits(inside.name()) || (inside.name() == "application/x-ole-storage"_L1 && (named.name().startsWith("application/vnd.ms-"_L1) || named.name() == "application/msword"_L1))
            || (inside.inherits(u"text/plain"_s) && named.inherits(u"text/plain"_s) && !inside.inherits(u"image/svg+xml"_s))) {
            type = named;
            break;
        }
    if (info.bytes == 0)
        return info;
    const QString name = type.name();
    static const QStringList lists{u"audio/x-mpegurl"_s, u"audio/x-scpls"_s, u"application/vnd.apple.mpegurl"_s, u"video/vnd.mpegurl"_s, u"audio/x-ms-asx"_s, u"audio/midi"_s};
    QStringList names{name};
    names += type.allAncestors();
    if (names.contains(u"image/vnd.djvu"_s))
        return info;
    for (const QString &one : std::as_const(names)) {
        if (lists.contains(one))
            return info;
        if (const auto it = known().constFind(one); it != known().cend()) {
            if (it->second == "txt"_L1 && one != name && !name.startsWith("text/x-readme"_L1) && !name.startsWith("text/x-log"_L1))
                return info; // sources, scripts and data aren't documents
            info.kind = it->first;
            info.type = it->second;
            break;
        }
        if (one.startsWith("video/"_L1) || one.startsWith("audio/"_L1)) {
            info.kind = one.startsWith("video/"_L1) ? Video : Audio;
            info.type = type.preferredSuffix();
            break;
        }
    }
    if (info.type == "png"_L1 && moving(head)) {
        info.kind = Animation;
        info.type = u"apng"_s;
    }
    return info;
}

QStringList probe(const Info &info, const Tools &tools, QString *program)
{
    if (info.kind == Pdf) {
        *program = info.type == "pdf"_L1 ? tools.pdfinfo : QString();
        return {In};
    }
    if (info.kind == Video || info.kind == Audio || info.kind == Animation) {
        *program = tools.ffprobe;
        return {u"-v"_s, u"error"_s, u"-protocol_whitelist"_s, u"file"_s, u"-format_whitelist"_s, QString::fromLatin1(Demuxers), u"-show_format"_s, u"-show_streams"_s, u"-of"_s, u"json"_s, Movie};
    }
    if (info.kind == Picture && info.type != "svg"_L1) {
        *program = tools.magick;
        // in a WebP the quick look doesn't see the profiles
        return (info.type == "webp"_L1 ? QStringList{u"identify"_s} : QStringList{u"identify"_s, u"-ping"_s}) + QStringList{u"-format"_s, u"%w|%h|%n|%A|%z|%[colorspace]|%[orientation]|%[heic:cicp]|%[icc:description]|%T|%[profiles]\\n"_s, coder(info) + In};
    }
    program->clear();
    return {};
}

static bool understandMovie(Info *info, const QByteArray &said)
{
    const QJsonObject all = QJsonDocument::fromJson(said).object(), format = all["format"_L1].toObject();
    const auto number = [](const QJsonValue &value) { return value.isString() ? value.toString().toDouble() : value.toDouble(); };
    const auto rateOf = [](const QString &text) {
        const double above = text.section(u'/', 0, 0).toDouble(), below = text.section(u'/', 1, 1).toDouble();
        return below > 0 ? above / below : 0;
    };
    info->seconds = qMax(0.0, number(format["duration"_L1]));
    const QJsonArray streams = all["streams"_L1].toArray();
    for (const QJsonValue &one : streams) {
        const QJsonObject s = one.toObject(), role = s["disposition"_L1].toObject();
        const QString type = s["codec_type"_L1].toString(), codec = s["codec_name"_L1].toString();
        const int index = s["index"_L1].toInt();
        if (type == "video"_L1 && role["attached_pic"_L1].toInt()) {
            info->cover = index;
            info->coverCodec = codec;
        } else if (type == "video"_L1) {
            if (info->videos++)
                continue;
            info->stream = index;
            info->codec = codec;
            info->width = s["width"_L1].toInt();
            info->height = s["height"_L1].toInt();
            info->rate = rateOf(s["avg_frame_rate"_L1].toString());
            for (const QJsonValue &side : s["side_data_list"_L1].toArray())
                if (const QJsonObject o = side.toObject(); o.contains("rotation"_L1))
                    info->turned = (int(std::lround(o["rotation"_L1].toDouble())) % 360 + 360) % 360;
            if (info->turned == 90 || info->turned == 270)
                std::swap(info->width, info->height);
            const QString pixels = s["pix_fmt"_L1].toString(), transfer = s["color_transfer"_L1].toString(), field = s["field_order"_L1].toString();
            static const QRegularExpression deep(u"(9|10|12|14|16)(le|be)?$"_s), clear(u"^(yuva|rgba|argb|bgra|abgr|gbrap|ya\\d|pal8)"_s);
            if (const auto found = deep.match(pixels); found.hasMatch() && !pixels.startsWith("nv"_L1) && !pixels.startsWith("yuv410"_L1))
                info->depth = found.captured(1).toInt();
            const QJsonObject tags = s["tags"_L1].toObject();
            info->alpha = (clear.match(pixels).hasMatch() && info->codec != "webp_anim"_L1) || tags["alpha_mode"_L1].toString() == "1"_L1 || tags["ALPHA_MODE"_L1].toString() == "1"_L1;
            info->hdr = transfer == "smpte2084"_L1 ? 16 : transfer == "arib-std-b67"_L1 ? 18 : 0;
            info->interlaced = has({u"tt"_s, u"bb"_s, u"tb"_s, u"bt"_s}, field);
        } else if (type == "audio"_L1) {
            const int bits = int(number(s["bits_per_raw_sample"_L1]));
            info->sounds.append({index, codec, s["channels"_L1].toInt(), int(number(s["sample_rate"_L1])), bits ? bits : s["bits_per_sample"_L1].toInt(), role["default"_L1].toInt() == 1});
        } else if (type == "subtitle"_L1)
            info->texts.append({index, codec});
        else if (type == "attachment"_L1)
            info->attachments++;
    }
    if (format["format_name"_L1].toString() == "ogg"_L1)
        info->type = u"ogg"_s; // its tags are somewhere else
    if (info->kind != Animation && (info->videos || !info->sounds.isEmpty()))
        info->kind = info->videos ? Video : Audio;
    return info->kind == Audio ? !info->sounds.isEmpty() : info->videos > 0 && info->width > 0 && info->height > 0;
}

bool understand(Info *info, const QByteArray &said)
{
    if (info->kind == Pdf) {
        static const QRegularExpression pages(u"^Pages:\\s+(\\d+)"_s, QRegularExpression::MultilineOption), size(u"^Page size:\\s+([\\d.]+) x ([\\d.]+)"_s, QRegularExpression::MultilineOption);
        const QString text = QString::fromUtf8(said);
        info->count = pages.match(text).captured(1).toInt();
        const auto page = size.match(text);
        info->width = int(std::ceil(page.captured(1).toDouble())); // points
        info->height = int(std::ceil(page.captured(2).toDouble()));
        return info->count > 0;
    }
    if (info->kind != Picture)
        return understandMovie(info, said);
    const QList<QByteArray> lines = said.trimmed().split('\n');
    int most = 0;
    double hundredths = 0;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QList<QByteArray> w = lines[i].split('|');
        if (w.size() < 11)
            return false;
        hundredths += w[9].toDouble() / (info->type == "webp"_L1 ? 10 : 1); // a WebP counts in thousandths
        if (i && (info->type != "ico"_L1 || w[0].toInt() <= most))
            continue;
        most = info->width = w[0].toInt();
        info->height = w[1].toInt();
        info->pick = int(i);
        info->count = qMax(1, w[2].toInt());
        info->alpha = w[3] != "Undefined" && w[3] != "False";
        info->depth = qBound(1, w[4].toInt(), 32);
        info->cmyk = w[5] == "CMYK";
        info->turned = w[6].endsWith("Top") && w[6] != "TopLeft" && w[6] != "TopRight" ? 90 : w[6].endsWith("Bottom") && !w[6].startsWith("Bottom") ? 270 : 0;
        info->hdr = has({u"16"_s, u"18"_s}, QString::fromLatin1(w[7].split('/').value(1))) ? w[7].split('/')[1].toInt() : 0;
        info->profile = !w[8].isEmpty();
        info->exif = w[10].contains("exif");
    }
    if (info->turned)
        std::swap(info->width, info->height); // the picture is turned when it is converted
    if (info->type == "exr"_L1 || info->type == "hdr"_L1)
        info->hdr = 1;
    if (info->count > 1 && has({u"gif"_s, u"webp"_s, u"jxl"_s}, info->type)) {
        info->kind = Animation;
        info->videos = 1;
        info->stream = 0;
        info->seconds = hundredths / 100;
    } else if (info->type != "tiff"_L1)
        info->count = 1; // layers, sizes and thumbnails aren't pages
    return info->width > 0 && info->height > 0;
}

QStringList opaque(const Info &info)
{
    return {coder(info) + In + u"[%1]"_s.arg(info.pick), u"-quiet"_s, u"-format"_s, u"%[opaque]"_s, u"info:"_s};
}

// ---- What it can become

QString extensionOf(const QString &type)
{
    return type == "jpeg"_L1 ? u"jpg"_s : type == "tiff"_L1 ? u"tif"_s : type == "apng"_L1 ? u"png"_s : type;
}

static const QStringList Sounds{u"mp3"_s, u"m4a"_s, u"opus"_s, u"ogg"_s, u"flac"_s, u"wav"_s};
static const QStringList Movies{u"mp4"_s, u"mkv"_s, u"webm"_s, u"mov"_s};
static const QStringList Moving{u"gif"_s, u"webp"_s, u"apng"_s};

static bool canSound(const QString &to, const Tools &t)
{
    return !t.ffmpeg.isEmpty() && (to == "mp3"_L1 ? t.encoders.contains(u"libmp3lame"_s) : to == "opus"_L1 ? t.encoders.contains(u"libopus"_s) : to == "ogg"_L1 ? t.encoders.contains(u"libvorbis"_s) : true);
}

QStringList codecs(const QString &to, const Tools &t)
{
    QStringList all;
    const auto add = [&](const QString &name, std::initializer_list<const char *> encoders) {
        for (const char *one : encoders)
            if (t.encoders.contains(QLatin1StringView(one)))
                return all.append(name);
    };
    if (to == "webm"_L1)
        add(u"vp9"_s, {"libvpx-vp9"});
    else if (has(Movies, to)) {
        add(u"h264"_s, {"libx264"});
        add(u"hevc"_s, {"libx265"});
    }
    if (to == "mp4"_L1 || to == "mkv"_L1 || to == "webm"_L1)
        add(u"av1"_s, {"libsvtav1"});
    return all;
}

static bool canMovie(const QString &to, const Tools &t)
{
    return !t.ffmpeg.isEmpty() && !codecs(to, t).isEmpty() && (to != "webm"_L1 || t.encoders.contains(u"libopus"_s));
}

static bool canMove(const QString &to, const Tools &t)
{
    return !t.ffmpeg.isEmpty() && (to != "webp"_L1 || t.encoders.contains(u"libwebp_anim"_s));
}

static const QStringList Office{u"odt"_s, u"docx"_s, u"doc"_s, u"rtf"_s, u"txt"_s};
static const QStringList Markup{u"md"_s, u"html"_s, u"docx"_s, u"odt"_s, u"epub"_s, u"rst"_s, u"tex"_s, u"org"_s, u"rtf"_s};

static QStringList textEngine(const QString &from, const QString &to, const Tools &t) // the programs, in their order
{
    const bool office = !t.office.isEmpty() && has(Office, from), pandoc = !t.pandoc.isEmpty() && has(Markup, from);
    if (to == "pdf"_L1)
        return office ? QStringList{u"office"_s} : pandoc && !t.office.isEmpty() ? QStringList{u"pandoc"_s, u"office"_s} : QStringList();
    if (office && has({u"docx"_s, u"odt"_s, u"rtf"_s, u"txt"_s}, to))
        return {u"office"_s};
    if (pandoc && to != "rtf"_L1)
        return {u"pandoc"_s};
    return {};
}

QStringList targets(const Info &info, const Tools &t)
{
    QStringList all;
    const auto add = [&](const QStringList &some, const auto &good) {
        for (const QString &one : some)
            if (good(one))
                all.append(one);
    };
    switch (info.kind) {
    case Picture:
        if (t.magick.isEmpty() || (info.type == "svg"_L1 && t.rsvg.isEmpty()))
            break;
        add({u"jpeg"_s, u"png"_s, u"webp"_s, u"avif"_s, u"jxl"_s, u"heic"_s, u"tiff"_s, u"gif"_s, u"bmp"_s, u"ico"_s, u"pdf"_s}, [&](const QString &one) { return t.writes.contains(one.toUpper()); });
        break;
    case Animation:
        add({u"gif"_s, u"webp"_s, u"apng"_s}, [&](const QString &one) { return canMove(one, t); });
        add({u"mp4"_s, u"webm"_s}, [&](const QString &one) { return canMovie(one, t); });
        if (!t.magick.isEmpty() && info.type != "avif"_L1)
            all += {u"jpeg"_s, u"png"_s};
        break;
    case Video:
        add(Movies, [&](const QString &one) { return canMovie(one, t); });
        add({u"gif"_s, u"webp"_s}, [&](const QString &one) { return canMove(one, t); });
        [[fallthrough]];
    case Audio:
        add(Sounds, [&](const QString &one) { return canSound(one, t); });
        break;
    case Pdf:
        if (!t.pdftoppm.isEmpty() && (info.type == "pdf"_L1 || !t.gs.isEmpty()))
            all += {u"jpeg"_s, u"png"_s};
        if (!t.gs.isEmpty())
            all.append(u"pdf"_s);
        if (!t.pdftotext.isEmpty() && info.type == "pdf"_L1)
            all.append(u"txt"_s);
        break;
    case Text:
        for (const QString &one : {u"pdf"_s, u"docx"_s, u"odt"_s, u"rtf"_s, u"txt"_s, u"md"_s, u"html"_s, u"epub"_s})
            if (one != info.type && !textEngine(info.type, one, t).isEmpty())
                all.append(one);
        break;
    case Sheet:
    case Slides:
        if (!t.office.isEmpty())
            for (const QString &one : info.kind == Sheet ? QStringList{u"pdf"_s, u"xlsx"_s, u"ods"_s, u"csv"_s} : QStringList{u"pdf"_s, u"pptx"_s, u"odp"_s})
                if (one != info.type)
                    all.append(one);
        break;
    case Unknown:
        break;
    }
    return all;
}

QString missing(const Info &info, const Tools &t)
{
    switch (info.kind) {
    case Picture:
        return t.magick.isEmpty() ? u"magick"_s : info.type == "svg"_L1 && t.rsvg.isEmpty() ? u"rsvg"_s : QString();
    case Animation:
    case Video:
    case Audio:
        return t.ffmpeg.isEmpty() || t.ffprobe.isEmpty() ? u"ffmpeg"_s : QString();
    case Pdf:
        return info.type != "pdf"_L1 && t.gs.isEmpty() ? u"gs"_s : t.pdfinfo.isEmpty() ? u"poppler"_s : QString();
    case Text:
        if (has(Office, info.type) ? t.office.isEmpty() && (t.pandoc.isEmpty() || !has(Markup, info.type)) : t.pandoc.isEmpty())
            return has(Office, info.type) ? u"office"_s : u"pandoc"_s;
        return {};
    case Sheet:
    case Slides:
        return t.office.isEmpty() ? u"office"_s : QString();
    case Unknown:
        break;
    }
    return {};
}

QList<int> qualities(const QString &to)
{
    if (has(Movies, to))
        return {Keep, High, Balanced, Small};
    if (has({u"jxl"_s, u"webp"_s}, to))
        return {Keep, High, Balanced, Small};
    if (has({u"jpeg"_s, u"avif"_s, u"heic"_s, u"pdf"_s, u"gif"_s, u"mp3"_s, u"m4a"_s, u"opus"_s, u"ogg"_s}, to))
        return {High, Balanced, Small};
    return {};
}

// ---- How

static QString even(int value) { return QString::number(qMax(2, value / 2 * 2)); }

static Step ffmpeg(const Tools &tools, const Info &info, const QStringList &arguments)
{
    QStringList all{u"-hide_banner"_s, u"-nostdin"_s, u"-y"_s, u"-v"_s, u"error"_s, u"-nostats"_s, u"-progress"_s, u"pipe:1"_s, u"-protocol_whitelist"_s, u"file"_s, u"-format_whitelist"_s, QString::fromLatin1(Demuxers)};
    if (info.videos)
        all += {u"-max_pixels"_s, u"268435456"_s};
    if (info.alpha && has({u"vp8"_s, u"vp9"_s}, info.codec)) // the other decoder leaves the transparency out
        all += {u"-c:v"_s, info.codec == "vp8"_L1 ? u"libvpx"_s : u"libvpx-vp9"_s};
    if (has({u"avi"_s}, info.type))
        all += {u"-fflags"_s, u"+genpts"_s};
    return {Step::Time, tools.ffmpeg, all + arguments, true, false, 100, 0};
}

static int channelsOf(const Info &info, int at) { return at < info.sounds.size() ? qMax(1, info.sounds[at].channels) : 2; }

// Sound number "at" of the result, encoded; "stream" is ":a:0", or ":a" when there is only one
static QStringList encodeSound(const QString &how, int quality, int channels, const QString &stream)
{
    const int step = quality == Small ? 0 : quality == High ? 2 : 1;
    const auto rate = [&](int low, int middle, int high) { return QString::number(std::array{low, middle, high}[size_t(step)] * qMin(8, channels) / 2) + u'k'; };
    if (how == "mp3"_L1)
        return {u"-c"_s + stream, u"libmp3lame"_s, u"-q"_s + stream, std::array{u"5"_s, u"2"_s, u"0"_s}[size_t(step)], u"-ac"_s + stream, QString::number(qMin(2, channels))};
    if (how == "opus"_L1) // it takes some layouts only
        return {u"-c"_s + stream, u"libopus"_s, u"-b"_s + stream, rate(80, 128, 192), u"-filter"_s + stream, u"aformat=channel_layouts=7.1|5.1|quad|3.0|stereo|mono"_s};
    if (how == "ogg"_L1)
        return {u"-c"_s + stream, u"libvorbis"_s, u"-q"_s + stream, std::array{u"3"_s, u"5"_s, u"8"_s}[size_t(step)]};
    return {u"-c"_s + stream, u"aac"_s, u"-b"_s + stream, rate(96, 160, 256)};
}

QStringList soundArguments(const QString &to, int quality) { return encodeSound(to, quality, 2, u":a"_s); }

static int mainSound(const Info &info)
{
    for (int i = 0; i < info.sounds.size(); ++i)
        if (info.sounds[i].first)
            return i;
    return 0;
}

static QStringList tags(const Info &info, bool strip, int sound)
{
    if (strip)
        return {u"-map_metadata"_s, u"-1"_s, u"-map_chapters"_s, u"-1"_s};
    if (info.type == "ogg"_L1 && sound >= 0 && !info.videos)
        return {u"-map_metadata"_s, u"0:s:%1"_s.arg(info.sounds[sound].index)};
    return {u"-map_metadata"_s, u"0"_s};
}

static Plan planSound(const Info &info, const Want &want, const Tools &tools)
{
    Plan plan;
    if (info.sounds.isEmpty())
        return {.problem = u"silent"_s};
    const int at = mainSound(info), channels = channelsOf(info, at);
    const Track &sound = info.sounds[at];
    plan.extension = want.to;
    plan.result = u"out."_s + want.to;
    QStringList a{u"-i"_s, Movie, u"-map"_s, u"0:%1"_s.arg(sound.index)};
    const bool holds = has({u"mp3"_s, u"m4a"_s, u"flac"_s}, want.to);
    if (info.cover >= 0 && holds && !want.strip) {
        a += {u"-map"_s, u"0:%1"_s.arg(info.cover), u"-c:v"_s, has({u"mjpeg"_s, u"png"_s}, info.coverCodec) ? u"copy"_s : u"mjpeg"_s, u"-disposition:v:0"_s, u"attached_pic"_s};
        if (want.to == "mp3"_L1)
            a += {u"-metadata:s:v:0"_s, u"comment=Cover (front)"_s};
    } else if (info.cover >= 0 && !want.strip)
        plan.lost.append(u"cover"_s);
    a += tags(info, want.strip, at);
    // the same sound in another box
    const bool same = info.kind == Video && want.quality != Small && !want.never && ((want.to == "m4a"_L1 && sound.codec == "aac"_L1) || (want.to == "mp3"_L1 && sound.codec == "mp3"_L1) || (want.to == "opus"_L1 && sound.codec == "opus"_L1) || (want.to == "ogg"_L1 && sound.codec == "vorbis"_L1));
    const bool deep = sound.bits > 16;
    if (same)
        a += {u"-c:a"_s, u"copy"_s};
    else if (want.to == "flac"_L1)
        a += QStringList{u"-c:a"_s, u"flac"_s} + (deep ? QStringList{u"-sample_fmt"_s, u"s32"_s, u"-bits_per_raw_sample"_s, u"24"_s} : QStringList{u"-sample_fmt"_s, u"s16"_s});
    else if (want.to == "wav"_L1)
        a += {u"-c:a"_s, deep ? u"pcm_s24le"_s : u"pcm_s16le"_s, u"-rf64"_s, u"auto"_s};
    else
        a += encodeSound(want.to, want.quality, channels, u":a"_s);
    if (want.to == "mp3"_L1)
        a += {u"-id3v2_version"_s, u"3"_s};
    if (want.to == "m4a"_L1)
        a += {u"-movflags"_s, u"+faststart"_s, u"-f"_s, u"ipod"_s};
    plan.copied = same;
    if (info.sounds.size() > 1)
        plan.lost.append(u"sounds"_s);
    if (channels > 2 && want.to == "mp3"_L1)
        plan.lost.append(u"stereo"_s);
    Step step = ffmpeg(tools, info, a + QStringList{u"file:"_s + plan.result});
    step.memory = 2048;
    plan.steps.append(step);
    plan.cost = 0.2 + info.seconds * (same ? 0.0005 : 0.01);
    return plan;
}

static QSize fitted(const Info &info, int lines) // "1080" is the shorter side, however it is held
{
    const int shorter = qMin(info.width, info.height);
    if (!lines || shorter <= lines)
        return {info.width, info.height};
    return {int(std::lround(double(info.width) * lines / shorter)), int(std::lround(double(info.height) * lines / shorter))};
}

static QStringList prepared(const Info &info, const Tools &tools, bool flat, Plan *plan) // the filters that come first
{
    QStringList all;
    if (info.interlaced)
        all.append(u"bwdif=mode=send_frame:deint=interlaced"_s);
    if (info.hdr && flat) {
        plan->lost.append(u"hdr"_s);
        if (tools.filters.contains(u"zscale"_s) && tools.filters.contains(u"tonemap"_s))
            all.append(u"zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=hable:desat=0,zscale=t=bt709:m=bt709:r=tv"_s);
    }
    return all;
}

static const char White[] = "format=rgba,split[p][q];[p]drawbox=c=white:t=fill:replace=1[w];[w][q]overlay=format=auto";

static Plan planMovie(const Info &info, const Want &want, const Tools &tools)
{
    Plan plan;
    const QStringList can = codecs(want.to, tools);
    const QString codec = has(can, want.codec) ? want.codec : can.value(0);
    static const QHash<QString, QStringList> videos{{u"mp4"_s, {u"h264"_s, u"hevc"_s, u"av1"_s}}, {u"mov"_s, {u"h264"_s, u"hevc"_s, u"prores"_s}}, {u"webm"_s, {u"vp8"_s, u"vp9"_s, u"av1"_s}}, {u"mkv"_s, {u"h264"_s, u"hevc"_s, u"av1"_s, u"vp8"_s, u"vp9"_s, u"mpeg4"_s, u"mpeg2video"_s, u"prores"_s, u"ffv1"_s, u"theora"_s}}},
        audios{{u"mp4"_s, {u"aac"_s, u"mp3"_s, u"ac3"_s, u"eac3"_s}}, {u"mov"_s, {u"aac"_s, u"mp3"_s, u"ac3"_s, u"alac"_s, u"pcm_s16le"_s, u"pcm_s24le"_s}}, {u"webm"_s, {u"opus"_s, u"vorbis"_s}}, {u"mkv"_s, {u"aac"_s, u"mp3"_s, u"ac3"_s, u"eac3"_s, u"dts"_s, u"truehd"_s, u"flac"_s, u"alac"_s, u"opus"_s, u"vorbis"_s, u"pcm_s16le"_s, u"pcm_s24le"_s}}};
    static const QStringList written{u"subrip"_s, u"srt"_s, u"ass"_s, u"ssa"_s, u"webvtt"_s, u"mov_text"_s, u"text"_s};
    const QSize size = fitted(info, want.size);
    const bool smaller = size.width() < info.width;
    plan.copied = info.kind == Video && want.quality == Keep && !want.never && !smaller && has(videos[want.to], info.codec) && !(want.to == "webm"_L1 && info.turned);
    plan.extension = want.to;
    plan.result = u"out."_s + want.to;
    plan.size = plan.copied ? QSize(info.width, info.height) : QSize(even(size.width()).toInt(), even(size.height()).toInt());

    const bool gpu = !plan.copied && want.gpu && !want.encoder.isEmpty() && !want.never && has({u"h264"_s, u"hevc"_s}, codec) && want.to != "webm"_L1, vaapi = gpu && want.encoder.endsWith("vaapi"_L1);
    QStringList a;
    if (vaapi)
        a += {u"-vaapi_device"_s, u"/dev/dri/renderD128"_s};
    a += {u"-i"_s, Movie, u"-map"_s, u"0:%1"_s.arg(info.stream)};
    for (const Track &sound : info.sounds)
        a += {u"-map"_s, u"0:%1"_s.arg(sound.index)};
    QStringList texts;
    bool drawn = false;
    for (const Track &text : info.texts) {
        const bool words = has(written, text.codec);
        if (!words && want.to != "mkv"_L1) {
            drawn = true;
            continue;
        }
        a += {u"-map"_s, u"0:%1"_s.arg(text.index)};
        const QString how = want.to == "webm"_L1 ? u"webvtt"_s : want.to == "mkv"_L1 ? (text.codec == "mov_text"_L1 ? u"srt"_s : u"copy"_s) : u"mov_text"_s;
        texts += {u"-c:s:%1"_s.arg(texts.size() / 2), how};
    }
    if (drawn)
        plan.lost.append(u"texts"_s);
    if (info.attachments) {
        if (want.to == "mkv"_L1)
            a += {u"-map"_s, u"0:t?"_s, u"-c:t"_s, u"copy"_s};
        else if (!info.texts.isEmpty())
            plan.lost.append(u"fonts"_s);
    }
    if (info.cover >= 0)
        plan.lost.append(u"cover"_s);
    if (info.videos > 1)
        plan.lost.append(u"videos"_s);
    a += tags(info, want.strip, -1);

    const int quality = want.quality == Keep ? Balanced : want.quality, step = quality == Small ? 0 : quality == High ? 2 : 1, threads = qMax(1, want.threads);
    const auto pick = [&](const char *low, const char *middle, const char *high) { return QString::fromLatin1(std::array{low, middle, high}[size_t(step)]); };
    double factor = 1;
    if (plan.copied) {
        a += {u"-c:v"_s, u"copy"_s};
        if (info.codec == "hevc"_L1 && want.to != "mkv"_L1)
            a += {u"-tag:v"_s, u"hvc1"_s};
    } else {
        const bool deep = codec != "h264"_L1 && info.depth > 8;
        const bool clear = info.alpha && codec == "vp9"_L1;
        if (info.alpha && !clear)
            plan.lost.append(u"alpha"_s);
        QStringList filters = prepared(info, tools, codec == "h264"_L1, &plan);
        if (info.kind == Animation) // its pictures stay for as long as each one says, and a video would drop the time of the last
            filters.prepend(u"fps=%1"_s.arg(qBound(50.0, info.rate, 120.0)));
        if (info.depth > 8 && !deep && !info.hdr)
            plan.lost.append(u"depth"_s);
        if (info.alpha && !clear)
            filters.append(QString::fromLatin1(White));
        filters.append(u"scale=%1:%2:flags=lanczos"_s.arg(even(size.width()), even(size.height())));
        filters.append(vaapi ? (deep ? u"format=p010,hwupload"_s : u"format=nv12,hwupload"_s) : clear ? u"format=yuva420p"_s : gpu && deep ? u"format=p010"_s : deep ? u"format=yuv420p10"_s : u"format=yuv420p"_s);
        a += {u"-filter:v:0"_s, filters.join(u',')};
        if (gpu) {
            a += {u"-c:v"_s, codec + want.encoder.sliced(want.encoder.lastIndexOf(u'_'))};
            a += vaapi ? QStringList{u"-rc_mode"_s, u"CQP"_s, u"-qp"_s, pick("30", "24", "19")} : QStringList{u"-preset"_s, u"p5"_s, u"-rc"_s, u"vbr"_s, u"-cq"_s, pick("31", "25", "20"), u"-b:v"_s, u"0"_s};
            factor = 0.12;
        } else if (codec == "h264"_L1)
            a += {u"-c:v"_s, u"libx264"_s, u"-preset"_s, u"medium"_s, u"-crf"_s, pick("28", "22", "18"), u"-threads:v"_s, QString::number(threads)};
        else if (codec == "hevc"_L1) {
            a += {u"-c:v"_s, u"libx265"_s, u"-preset"_s, u"medium"_s, u"-crf"_s, pick("30", "25", "20"), u"-x265-params"_s, u"log-level=error:pools=%1"_s.arg(threads)};
            factor = 3;
        } else if (codec == "av1"_L1) {
            a += {u"-c:v"_s, u"libsvtav1"_s, u"-preset"_s, u"8"_s, u"-crf"_s, pick("42", "32", "24"), u"-svtav1-params"_s, u"lp=%1"_s.arg(qBound(1, threads / 2, 6))};
            factor = 1.5;
        } else {
            a += {u"-c:v"_s, u"libvpx-vp9"_s, u"-crf"_s, pick("40", "32", "24"), u"-b:v"_s, u"0"_s, u"-deadline"_s, u"good"_s, u"-cpu-used"_s, u"4"_s, u"-row-mt"_s, u"1"_s, u"-threads:v"_s, QString::number(threads)};
            if (clear)
                a += {u"-auto-alt-ref"_s, u"0"_s};
            factor = 5;
        }
        if (codec == "hevc"_L1 && want.to != "mkv"_L1)
            a += {u"-tag:v"_s, u"hvc1"_s};
    }
    for (int i = 0; i < info.sounds.size(); ++i) {
        const QString stream = u":a:%1"_s.arg(i);
        if (has(audios[want.to], info.sounds[i].codec) && want.quality != Small && !want.never)
            a += {u"-c"_s + stream, u"copy"_s};
        else
            a += encodeSound(want.to == "webm"_L1 ? u"opus"_s : u"m4a"_s, quality, channelsOf(info, i), stream);
    }
    a += texts;
    if (want.to == "mp4"_L1 || want.to == "mov"_L1)
        a += {u"-movflags"_s, u"+faststart"_s};
    a += {u"-max_muxing_queue_size"_s, u"4096"_s};
    Step run = ffmpeg(tools, info, a + QStringList{u"file:"_s + plan.result});
    run.gpu = gpu;
    const double pixels = double(size.width()) * size.height();
    plan.memory = plan.copied ? 200 : int(300 + pixels / 2073600 * 900);
    run.memory = plan.copied ? 2048 : 16384;
    plan.steps.append(run);
    plan.threads = plan.copied ? 1 : gpu ? 2 : threads;
    const double frames = qMax(1.0, info.seconds) * (info.rate > 0 ? qMin(info.rate, 240.0) : 25);
    plan.cost = plan.copied ? 0.2 + double(info.bytes) / 400e6 : 0.5 + frames * pixels / 2073600 / 120 * factor;
    return plan;
}

static Plan planMoving(const Info &info, const Want &want, const Tools &tools) // gif, webp and apng
{
    Plan plan;
    const bool video = info.kind == Video;
    const int step = want.quality == Small ? 0 : want.quality == Balanced ? 1 : 2;
    const int longest = want.size ? want.size : video ? std::array{320, 480, 720}[size_t(step)] : 100000, side = qMax(info.width, info.height);
    const double part = side > longest ? double(longest) / side : 1;
    plan.size = QSize(qMax(1, int(std::lround(info.width * part))), qMax(1, int(std::lround(info.height * part))));
    plan.extension = extensionOf(want.to);
    plan.result = u"out."_s + plan.extension;
    if (!info.sounds.isEmpty())
        plan.lost.append(u"sound"_s);
    QStringList filters = prepared(info, tools, true, &plan);
    const double rate = std::array{10, 15, 25}[size_t(step)];
    if (video && (info.rate > rate || info.rate <= 0))
        filters.append(u"fps=%1"_s.arg(rate));
    if (part < 1)
        filters.append(u"scale=%1:%2:flags=lanczos"_s.arg(plan.size.width()).arg(plan.size.height()));
    const QStringList first{u"-i"_s, Movie, u"-map"_s, u"0:%1"_s.arg(info.stream)};
    const QStringList about = tags(info, want.strip, -1);
    const auto filter = [&](const QString &last) { return QStringList{u"-vf"_s, (filters + (last.isEmpty() ? QStringList() : QStringList{last})).join(u',')}; };
    const QStringList own = video ? QStringList() : QStringList{u"-fps_mode"_s, u"passthrough"_s};
    if (want.to == "gif"_L1) {
        // the colors first, then the pictures: at the same time it would keep the whole video in memory
        Step colors = ffmpeg(tools, info, first + filter(u"palettegen=stats_mode=%1"_s.arg(step == 2 ? u"full"_s : u"diff"_s)) + QStringList{u"-frames:v"_s, u"1"_s, u"-update"_s, u"1"_s, u"file:palette.png"_s});
        colors.part = 45;
        const QString chain = (filters.isEmpty() ? u"[0:%1]null"_s.arg(info.stream) : u"[0:%1]"_s.arg(info.stream) + filters.join(u',')) + u"[v];[v][1:v]paletteuse=dither=%1"_s.arg(step == 0 ? u"bayer:bayer_scale=4"_s : u"sierra2_4a"_s);
        Step draw = ffmpeg(tools, info, QStringList{u"-i"_s, Movie, u"-f"_s, u"image2"_s, u"-i"_s, u"file:palette.png"_s, u"-filter_complex"_s, chain} + own + about + QStringList{u"-loop"_s, u"0"_s, u"file:"_s + plan.result});
        draw.part = 55;
        plan.steps = {colors, draw};
    } else if (want.to == "webp"_L1)
        plan.steps = {ffmpeg(tools, info, first + (filters.isEmpty() ? QStringList() : filter({})) + own + about + QStringList{u"-c:v"_s, u"libwebp_anim"_s, u"-lossless"_s, want.quality == Keep ? u"1"_s : u"0"_s, u"-quality"_s, std::array{u"60"_s, u"75"_s, u"88"_s}[size_t(step)], u"-loop"_s, u"0"_s, u"-f"_s, u"webp"_s, u"file:"_s + plan.result})};
    else
        plan.steps = {ffmpeg(tools, info, first + (filters.isEmpty() ? QStringList() : filter({})) + own + about + QStringList{u"-c:v"_s, u"apng"_s, u"-plays"_s, u"0"_s, u"-f"_s, u"apng"_s, u"file:"_s + plan.result})};
    for (Step &one : plan.steps)
        one.memory = 4096;
    plan.memory = 600;
    plan.threads = 2;
    plan.cost = 0.3 + qMax(1.0, info.seconds) * (video ? qMin(rate, 25.0) : 15) * plan.size.width() * plan.size.height() / 25e6;
    return plan;
}

static Plan planPicture(const Info &info, const Want &want, const Tools &tools)
{
    Plan plan;
    const bool vector = info.type == "svg"_L1;
    const int longest = qMax(info.width, info.height);
    const int limit = want.to == "webp"_L1 ? 16383 : want.to == "heic"_L1 || want.to == "avif"_L1 ? 16384 : 65000;
    const int side = want.size && (vector || want.size < longest) ? want.size : 0;
    if (!vector && (side ? side : longest) > limit)
        return {.problem = u"large"_s};
    if (!vector)
        plan.size = side ? QSize(int(std::lround(double(info.width) * side / longest)), int(std::lround(double(info.height) * side / longest))).expandedTo({1, 1}) : QSize(info.width, info.height);
    plan.extension = extensionOf(want.to);
    const bool pages = info.count > 1 && info.type == "tiff"_L1, many = pages && want.to != "pdf"_L1 && want.to != "tiff"_L1;
    plan.folder = many;
    plan.result = many ? u"pages"_s : u"out."_s + plan.extension;
    if (many)
        plan.extension.clear();

    QString source = coder(info) + In + (pages ? QString() : u"[%1]"_s.arg(info.kind == Animation ? 0 : info.pick));
    if (vector) { // drawn at the size that is wanted, without a way to open other files
        QStringList a{u"--format"_s, u"png"_s, u"--output"_s, u"drawn.png"_s, u"--keep-aspect-ratio"_s};
        if (side)
            a += {u"--width"_s, QString::number(side), u"--height"_s, QString::number(side)};
        plan.steps.append({Step::Nothing, tools.rsvg, a + QStringList{In}, true, false, 50, 4096});
        source = u"png:drawn.png"_s;
    }
    int depth = info.depth;
    if (info.hdr >= 16 && !has({u"avif"_s, u"heic"_s}, want.to) && !tools.ffmpeg.isEmpty() && tools.filters.contains(u"zscale"_s)) {
        // the picture as it is, then its light as a normal screen shows it
        plan.steps.append({Step::Nothing, tools.magick, {source, u"-auto-orient"_s, u"-background"_s, u"#000"_s, u"-alpha"_s, u"remove"_s, u"-alpha"_s, u"off"_s, u"-depth"_s, u"16"_s, u"-define"_s, u"png:color-type=2"_s, u"png:bright.png"_s}, true, false, 40, 8192});
        plan.steps.append({Step::Nothing, tools.ffmpeg, {u"-hide_banner"_s, u"-nostdin"_s, u"-y"_s, u"-v"_s, u"error"_s, u"-f"_s, u"image2"_s, u"-i"_s, u"file:bright.png"_s, u"-vf"_s,
            u"setparams=color_primaries=bt2020:color_trc=%1:colorspace=gbr:range=pc,zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=hable:desat=0,zscale=t=iec61966-2-1:r=pc,format=rgb48"_s.arg(info.hdr == 16 ? u"smpte2084"_s : u"arib-std-b67"_s), u"file:drawn.png"_s}, false, false, 20, 8192});
        source = u"png:drawn.png"_s;
        depth = 16;
        plan.lost.append(u"hdr"_s);
        if (info.alpha && want.to != "jpeg"_L1 && want.to != "bmp"_L1)
            plan.lost.append(u"alpha"_s);
    } else if (info.hdr == 1)
        plan.lost.append(u"hdr"_s);

    QStringList a{source, u"-auto-orient"_s};
    if (info.type == "xcf"_L1)
        a += {u"-background"_s, u"none"_s, u"-layers"_s, u"merge"_s, u"+repage"_s};
    if (info.kind == Animation)
        a += {u"-background"_s, u"none"_s, u"-coalesce"_s};
    const bool plain = has({u"gif"_s, u"bmp"_s, u"ico"_s, u"pdf"_s}, want.to); // no color profile in them
    if (info.cmyk && !info.profile)
        a += {u"-colorspace"_s, u"sRGB"_s};
    else if ((info.profile || info.type == "jxl"_L1) && (info.cmyk || plain)) // a quick look may not see the one of that
        a += {u"-profile"_s, u"srgb.icc"_s};
    if (side)
        a += {u"-resize"_s, u"%1x%1>"_s.arg(side)};
    if (want.to == "jpeg"_L1 || want.to == "bmp"_L1) {
        a += {u"-background"_s, u"white"_s, u"-alpha"_s, u"remove"_s, u"-alpha"_s, u"off"_s};
        if (info.alpha)
            plan.lost.append(u"alpha"_s);
    } else if (want.to == "gif"_L1 && info.alpha && !plan.lost.contains(u"alpha"_s))
        plan.lost.append(u"edges"_s);
    if (info.exif && !want.strip && (plain || want.to == "tiff"_L1))
        plan.lost.append(u"data"_s);
    if (want.strip)
        a += {u"+profile"_s, u"!icc,*"_s, u"+set"_s, u"comment"_s, u"-define"_s, u"png:exclude-chunks=date,time,text,exif"_s};
    const int most = has({u"png"_s, u"tiff"_s, u"jxl"_s}, want.to) ? 16 : want.to == "avif"_L1 ? 12 : want.to == "heic"_L1 ? 10 : 8;
    if (depth > 8 && most == 8 && !info.hdr)
        plan.lost.append(u"depth"_s);
    a += {u"-depth"_s, QString::number(depth <= 8 ? 8 : qMin(depth, most))};
    const int step = want.quality == Small ? 0 : want.quality == Balanced ? 1 : 2;
    const auto pick = [&](const char *low, const char *middle, const char *high) { return QString::fromLatin1(std::array{low, middle, high}[size_t(step)]); };
    double factor = 0.03;
    if (want.to == "jpeg"_L1)
        a += {u"-quality"_s, pick("72", "86", "94"), u"-sampling-factor"_s, step == 2 ? u"1x1"_s : u"2x2"_s};
    else if (want.to == "webp"_L1) {
        a += want.quality == Keep ? QStringList{u"-define"_s, u"webp:lossless=true"_s, u"-quality"_s, u"100"_s} /* with less than 100 ImageMagick loses a little anyway */ : QStringList{u"-quality"_s, pick("65", "80", "90")};
        factor = 0.12;
    } else if (want.to == "jxl"_L1) {
        a += {u"-quality"_s, want.quality == Keep ? u"100"_s : pick("70", "85", "93")};
        factor = 0.1;
    } else if (want.to == "avif"_L1 || want.to == "heic"_L1) {
        a += {u"-quality"_s, pick("45", "60", "75")};
        if (want.to == "avif"_L1)
            a += {u"-define"_s, u"heic:speed=6"_s};
        factor = 0.15;
    } else if (want.to == "png"_L1) {
        a += {u"-define"_s, u"png:compression-level=6"_s};
        factor = 0.15;
    } else if (want.to == "tiff"_L1)
        a += {u"-compress"_s, u"zip"_s};
    else if (want.to == "ico"_L1) {
        a += {u"-background"_s, u"none"_s, u"-resize"_s, u"256x256>"_s, u"-gravity"_s, u"center"_s, u"-extent"_s, u"%1x%1"_s.arg(vector ? 256 : qMin(256, longest)), u"-define"_s, u"icon:auto-resize=256,128,64,48,32,16"_s};
        plan.size = {};
    } else if (want.to == "pdf"_L1) { // on a page as long as an A4
        a += {u"-quality"_s, pick("72", "86", "94"), u"-units"_s, u"PixelsPerInch"_s, u"-density"_s, QString::number(qMax(1, int(std::lround((side ? side : qMax(1, longest)) / 11.69))))};
        if (vector)
            a.last() = u"96"_s;
        plan.size = {};
    }
    if (info.kind == Animation)
        plan.lost.append(u"animation"_s);
    // the coder is said before the name, so that the name says nothing
    if (many)
        a += {u"-scene"_s, u"1"_s};
    a.append(want.to + u':' + (many ? u"pages/p-%03d."_s + extensionOf(want.to) : plan.result));
    const double pixels = double(qMax(1, info.width)) * qMax(1, info.height) * (pages ? info.count : 1);
    plan.memory = int(qMin(6000.0, 60 + pixels * 40 / 1e6));
    plan.steps.append({Step::Nothing, tools.magick, a, !source.startsWith("png:drawn"_L1), false, 100, 8192});
    int left = 100;
    for (qsizetype i = 0; i + 1 < plan.steps.size(); ++i)
        left -= plan.steps[i].part;
    plan.steps.last().part = left;
    plan.cost = 0.08 + pixels / 1e6 * (0.03 + factor) * double(plan.steps.size());
    plan.threads = has({u"avif"_s, u"heic"_s, u"jxl"_s}, want.to) ? 4 : 1;
    return plan;
}

static Plan planPdf(const Info &info, const Want &want, const Tools &tools)
{
    Plan plan;
    if (info.locked)
        return {.problem = u"locked"_s};
    QString source = In;
    const bool print = info.type != "pdf"_L1;
    const int step = want.quality == Small ? 0 : want.quality == Balanced ? 1 : 2;
    if (print || want.to == "pdf"_L1) {
        const QString name = want.to == "pdf"_L1 ? u"out.pdf"_s : u"printed.pdf"_s;
        QStringList a{u"-dSAFER"_s, u"-dBATCH"_s, u"-dNOPAUSE"_s, u"-sDEVICE=pdfwrite"_s, u"-dCompatibilityLevel=1.7"_s, u"-dAutoRotatePages=/None"_s, u"-dPDFSETTINGS="_s + std::array{u"/screen"_s, u"/ebook"_s, u"/printer"_s}[size_t(print ? 2 : step)]};
        if (info.type == "eps"_L1)
            a.append(u"-dEPSCrop"_s);
        plan.steps.append({Step::Pages, tools.gs, a + QStringList{u"-sOutputFile="_s + name, u"-f"_s, In}, true, false, want.to == "pdf"_L1 ? 100 : 50, 4096});
        source = name;
    }
    if (want.to == "txt"_L1)
        plan.steps.append({Step::Nothing, tools.pdftotext, {u"-enc"_s, u"UTF-8"_s, source, u"out.txt"_s}, true, false, 100, 2048});
    else if (want.to != "pdf"_L1) {
        double dots = want.size ? want.size : 150;
        if (const int longest = qMax(info.width, info.height); longest * dots / 72 > 15000) // a poster
            dots = std::floor(15000 * 72.0 / longest);
        plan.folder = info.count > 1 || print; // how many pages a PostScript has isn't known before
        QStringList a{u"-r"_s, QString::number(int(dots)), want.to == "png"_L1 ? u"-png"_s : u"-jpeg"_s, u"-progress"_s};
        if (want.to == "jpeg"_L1)
            a += {u"-jpegopt"_s, u"quality=%1"_s.arg(std::array{72, 86, 94}[size_t(step)])};
        a += plan.folder ? QStringList{source, u"pages/p"_s} : QStringList{u"-singlefile"_s, source, u"out"_s};
        plan.steps.append({Step::Pages, tools.pdftoppm, a, source == In, false, plan.steps.isEmpty() ? 100 : 50, 4096});
    }
    plan.extension = plan.folder ? QString() : extensionOf(want.to);
    plan.result = plan.folder ? u"pages"_s : u"out."_s + plan.extension;
    plan.memory = 400;
    plan.cost = 0.2 + info.count * (want.to == "txt"_L1 ? 0.01 : 0.25);
    return plan;
}

static Plan planDocument(const Info &info, const Want &want, const Tools &tools)
{
    Plan plan;
    QStringList engines = info.kind == Text ? textEngine(info.type, want.to, tools) : QStringList{u"office"_s};
    QString from = info.type, source = u"in."_s + info.type;
    plan.input = source;
    for (const QString &engine : std::as_const(engines)) {
        const QString to = &engine == &engines.last() ? want.to : u"odt"_s;
        if (engine == "office"_L1) {
            const QString filter = to == "txt"_L1 ? u"txt:Text (encoded):UTF8"_s : to == "csv"_L1 ? u"csv:Text - txt - csv (StarCalc):44,34,76,1"_s : to;
            plan.steps.append({Step::Nothing, tools.office, {u"-env:UserInstallation=file:///proc/self/cwd/office"_s, u"--headless"_s, u"--norestore"_s, u"--nologo"_s, u"--nodefault"_s, u"--nolockcheck"_s, u"--convert-to"_s, filter, source}, false, false, 100, 4096});
            plan.result = source.section(u'.', 0, -2) + u'.' + to;
        } else {
            static const QHash<QString, QString> names{{u"md"_s, u"markdown"_s}, {u"tex"_s, u"latex"_s}, {u"txt"_s, u"plain"_s}};
            // not its own --sandbox: many builds can't find their own files then. It is shut in like the others
            QStringList a{u"--standalone"_s, u"--from="_s + names.value(from, from), u"--to="_s + (to == "md"_L1 ? u"gfm"_s : names.value(to, to)), u"--output=made."_s + to, source, u"+RTS"_s, u"-M3000M"_s, u"-RTS"_s};
            if (to == "html"_L1 && has({u"docx"_s, u"odt"_s, u"epub"_s, u"rtf"_s}, from)) // these carry their pictures
                a.prepend(u"--embed-resources"_s);
            plan.steps.append({Step::Nothing, tools.pandoc, a, false, false, 100, 0});
            plan.result = u"made."_s + to;
        }
        from = to;
        source = plan.result;
    }
    if (engines.size() == 2)
        plan.steps[0].part = plan.steps[1].part = 50;
    // the ones beside the text can't be read from in there
    if (engines.first() == "pandoc"_L1 && (has({u"md"_s, u"txt"_s}, want.to) || has({u"md"_s, u"html"_s, u"rst"_s, u"tex"_s, u"org"_s}, info.type)))
        plan.lost.append(u"pictures"_s);
    if (want.to == "csv"_L1)
        plan.lost.append(u"sheets"_s);
    plan.extension = want.to;
    plan.memory = 700;
    plan.threads = 2;
    plan.cost = 4;
    return plan;
}

Plan plan(const Info &info, const Want &want, const Tools &tools)
{
    if (!targets(info, tools).contains(want.to))
        return {.problem = u"target"_s};
    switch (info.kind) {
    case Picture:
        return planPicture(info, want, tools);
    case Animation:
    case Video:
        if (has(Sounds, want.to))
            return planSound(info, want, tools);
        if (has(Movies, want.to))
            return planMovie(info, want, tools);
        return has(Moving, want.to) ? planMoving(info, want, tools) : planPicture(info, want, tools);
    case Audio:
        return planSound(info, want, tools);
    case Pdf:
        return planPdf(info, want, tools);
    default:
        return planDocument(info, want, tools);
    }
}
}
