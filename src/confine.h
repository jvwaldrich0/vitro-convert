// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The files come from anywhere, and the engines that read them are large programs in C. So each run of an engine goes
// through this: the same program, started with "--confined", limits itself and then becomes the engine. What an engine
// can do is read the system's programs and the one file, on descriptor 10 and never by its name, and write in the work
// folder. No network, no other files, no signals to other programs, and limits of memory, time and size.
namespace Confine
{
constexpr int Input = 10;
inline constexpr char InputPath[] = "/proc/self/fd/10";

// vitro-convert --confined INPUT WORK CONFIG MEGABYTES BYTES SECONDS gpu|- PROGRAM ARGUMENTS...
// INPUT may be empty; 0 is no limit. Only comes back when it fails: 121 is that it can't be confined, 122 that the file
// can't be read, 123 the work folder, 124 the program.
enum Failure { Unconfined = 121, NoInput, NoWork, NoProgram };
int run(int argc, char **argv);

bool possible(); // does this kernel have what it takes? Without it nothing is converted
}
