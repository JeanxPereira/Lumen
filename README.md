# Lumen

LumenPlayer, by its public name; in this repository it is Lumen.

A media player whose window and interface are Glassier's (Liquid Glass as macOS draws it, in C++). Windows first, Linux second.

FFmpeg reads and decodes the file. Each picture's Y'CbCr planes go to the GPU as they are and a compute kernel writes the layer's
texture from them; the sound goes to the system's output and its play head is the clock the pictures follow.

## Build

Glassier's source tree is expected beside this one (`../Glassier`), or named by `GLASSIER_DIR`. The compiler is Clang, as Glassier
requires, and the Vulkan SDK must be installed.

```
cmake --preset windows
cmake --build --preset windows-release
```

`Lumen.exe <file>` is then in `%LOCALAPPDATA%\Glassier\Apps`, with the programs of Glassier; the build tree is
`%LOCALAPPDATA%\LumenBuild`.

On Windows FFmpeg is a pinned LGPL build downloaded at configure (`CMake/FFmpeg.cmake`); on Linux it is the system's.

## State

- Plays a file given on the command line; Space pauses and plays.
- The graphics card decodes when it has the codec. On Windows the decoder works on the window's own Direct3D device: the card's
  video processor converts each picture into a surface Direct3D and Vulkan share, at no more than the size it is shown at, and
  nothing passes through memory. On Linux (VA-API) and for a codec the card lacks, the picture goes up from memory and a compute
  kernel converts it; pictures that are not 8-bit 4:2:0 are converted on the CPU first there.
- No controls on the picture yet: they are being read from AVKit before they are drawn.
- No seeking, no subtitles, no rotation from the file's metadata, no HDR tone mapping, no sound on Linux.
