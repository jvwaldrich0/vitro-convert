<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Vitro Convert

**Drop files, choose what they become. Pictures, videos, sound, PDF and documents. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="Four pictures turned into WebP with how much smaller they got, and a video at work with its progress, in dark glass" width="860">
<img src="docs/light.webp" alt="Pictures and a video ready to be converted, with the format, the quality and the size of each kind, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The files in the pictures are invented.

- **Everything in one list**, together by kind. Each kind has one choice of format, quality and size.
- **The original stays.** It is only read. Nothing is ever replaced: when a name is taken, the result gets another.
- **It says what gets lost** before you start: transparency, HDR, a second sound track, subtitles, the cover.
- **No needless encoding.** When only the container changes, the video and the sound are copied as they are.
- **In the menu of Dolphin**, for the files that it can convert, and only for them.
- **All your files at the same time**, as many as the processor takes, and after everything else that you do. Stop one or all, and try again.
- **Close the window** and it goes on, if you like. A notice tells when it is done.
- **On this computer.** No upload, no account, no network.

## What becomes what

| From | To |
|---|---|
| **Pictures**: JPEG, PNG, WebP, AVIF, HEIC, JPEG XL, TIFF, GIF, BMP, ICO, SVG, PSD, XCF, JPEG 2000, EXR, HDR, TGA, QOI, DDS, PNM, camera raw | JPEG, PNG, WebP, AVIF, JPEG XL, HEIC, TIFF, GIF, BMP, ICO, PDF |
| **Animations**: GIF, WebP, animated PNG | GIF, WebP, animated PNG, MP4, WebM, or the first picture |
| **Videos**: what FFmpeg reads | MP4, MKV, WebM, MOV with H.264, H.265, AV1 or VP9; GIF, WebP; or only the sound |
| **Sound**: what FFmpeg reads | MP3, M4A, Opus, Ogg Vorbis, FLAC, WAV |
| **PDF**, PostScript, EPS | JPEG or PNG of each page, a smaller PDF, plain text |
| **Documents**: ODT, DOCX, DOC, RTF, text, Markdown, HTML, EPUB, reStructuredText, LaTeX, Org | PDF, DOCX, ODT, RTF, text, Markdown, HTML, EPUB |
| **Sheets and slides**: ODS, XLSX, XLS, CSV; ODP, PPTX, PPT | PDF and each other |

What a file is comes from what is in it, not from its name. A format appears only when a program here can make it: documents need LibreOffice or Pandoc, and the window tells which package is missing. A file with several pages becomes a folder with one file for each.

### The details that go wrong elsewhere

- Photos and videos are turned the way they were held, once.
- Transparency becomes white in a format without it, not black.
- Color profiles go along, also without the other metadata. In a format that has no place for them, the colors are changed to sRGB.
- HDR stays in H.265 and AV1. In H.264, a GIF or a JPEG it becomes normal light, instead of a gray picture.
- Videos with an uneven frame rate keep each picture at its time. All sound tracks and subtitles go along where the format takes them.
- Tags and covers of songs go along, also into and out of Ogg.
- "No loss" is: the pixels are the same.

## What keeps it safe

**Your files.** Each result is made in a folder of its own beside its place, opened again and compared with what was asked for. Only then it gets its name, in one step that can't replace anything. After a stop, a crash or a full disk there is no half file; what a crash leaves is cleaned up at the next start.

**You, from files of others.** A picture or a video from the internet can be made to attack the program that opens it. So each engine is shut in by the kernel (Landlock and seccomp): it can read that one file and the programs of the system, write only in its own folder, and reach no network, no other file of yours and no other program. Memory, time and size have limits. FFmpeg reads no playlists that lead to other files, ImageMagick starts nothing and opens only known formats, and Ghostscript runs with `-dSAFER`. If the kernel can't do this, nothing is converted, and the window says so.

## How fast, how light

On 16 threads, without a graphics card. Each number is the middle one of five:

| | The engine alone | With Vitro Convert |
|---|---|---|
| A small JPEG to PNG | 31 ms | 95 ms |
| A photo of 12 megapixels to WebP | 819 ms | 1004 ms |
| 20 s of 1080p, MP4 to MKV, copied | 52 ms | 144 ms |
| 20 s of 1080p to H.264 | 3838 ms | 3952 ms |
| 5 min of WAV to MP3 | 1128 ms | 1208 ms |

- It adds about a tenth of a second to a file, to shut the engine in and to look at the result. With many files it is faster: 200 pictures took 3.1 s, and 6.7 s one after the other with ImageMagick alone.
- The window shows up in 0.11 s and takes 44 MB (PSS), 68 MB with 200 pictures. Converseen: 0.11 to 0.13 s and 59 MB. At rest it uses no processor.

## Dynamic Island

With [Dynamic Island](https://github.com/jvwaldrich0/dynamic-island) the progress shows there, with a button to stop, and a click on the notice opens the result. Files dropped on the island can be converted from its shelf. Without it, Plasma shows the progress in its own notices.

## Not here

Choosing the format for each file by itself, trimming, turning, cropping, joining several files into one, renaming by a pattern, bitrates and other fine settings, watermarks, text from scanned pages (OCR), downloading videos, converting on a server, and watching a folder. PDF to DOCX isn't here either: what comes out is rarely good.

## Install

You need Linux 6.2 or later with Landlock, Qt 6.9 or later, KWindowSystem 6, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kwindowsystem ffmpeg imagemagick libheif libjxl librsvg ghostscript poppler
sudo pacman -S --needed libreoffice-fresh pandoc-cli   # for documents, if you like
git clone https://github.com/jvwaldrich0/vitro-convert
cd vitro-convert
./install.sh
```

It installs for your user only, in `~/.local`. It doesn't become the default app for anything. If you install LibreOffice or Pandoc later, run `./install.sh` again for the entry in Dolphin; the window finds them by itself. `./install.sh --remove` takes it out.

```sh
vitro-convert ~/Pictures/Trip      # a folder, or files
```

## Keyboard

| Keys | |
|---|---|
| `Ctrl+O`, `Ctrl+Shift+O` | Add files, a folder |
| `Ctrl+Enter` | Convert |
| `Ctrl+.` | Stop all |
| `Ctrl+R` | Try the failed again |
| `Ctrl+D` | Where the results go |
| `Up`, `Down`, `Delete` | Go through the list, take one off it |
| `Enter` | Open the result |
| `Ctrl+L` | Clear what is done |
| `Tab`, `Space` | Reach and change each choice |
| `F10` | The menu |
| `Ctrl+W` | Close |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12, FFmpeg 9.1, ImageMagick 7.1.

- The tests make their own samples and convert each kind into each format, with the checksum of every original before and after. They try 27 kinds of difficult names, links to the original in the place of the result, stops at any moment, files that lie about what they are, damaged ones, and hostile ones that try to read, write or call something else. They pass in three locales, and with the address and undefined behaviour checks of the compiler.
- Documents were tested with LibreOffice 26.8 and Pandoc 3.11. The graphics card was tested with VAAPI and NVENC, with short videos.
- Tested on X11 and on Wayland (KWin), in virtual screens, with a real Dolphin.
- Not tried: real photos of a phone or raw files of a camera, GIMP pictures (XCF), real HDR films (only samples made by FFmpeg), subtitles that are pictures, other systems than Arch Linux, a screen reader.
- ImageMagick writes no camera data into TIFF. The window says so.
- A file name that isn't valid UTF-8 can't be opened.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target tst_formats tst_convert && ctest --test-dir build`. They show nothing, and don't touch your files. What needs an engine that isn't installed is skipped.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS).
