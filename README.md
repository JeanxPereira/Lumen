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
`%LOCALAPPDATA%\LumenBuild`. `LumenCheck <file>`, which stays there, looks at the player: pictures of it with no window, a script of clicks,
times (`Source/Check.cpp` lists what it takes).

On Windows FFmpeg is a pinned LGPL build downloaded at configure (`CMake/FFmpeg.cmake`); on Linux it is the system's.

## State

- Plays a file given on the command line, chosen in the system's dialog (Ctrl+O, or the menu), dropped on the window or taken from the
  menu's recent ones; another film takes the place of the one playing. Space pauses and plays.
- Without a film it shows those left in the middle, in one of three start screens chosen in Settings: Stage (the last one fills the
  window), Shelf (a grid) or Light (one at a time, in a room lit by its colours); the arrows, Return and the pointer choose.
- The library (a button of the start screen, or the menu): films and shows from the folders chosen there, told apart by their names
  (`Title (2019)`, `Title S01E02`), in shelves and grids laid out as the TV app's; a title's page plays it, goes on with it or starts it
  again, and a show's holds its episodes, all seasons in one row. Settings forgets a folder.
- Posters, backdrops, logos and what is told of a title come from the files beside it, named as Kodi and Jellyfin name them:
  `Film-poster.jpg`, `Film-fanart.jpg`, `Film-clearlogo.png` and `Film.nfo`; in a folder of its own `poster.jpg`, `fanart.jpg`,
  `clearlogo.png`, `movie.nfo` or `tvshow.nfo`; `Episode-thumb.jpg` and `Episode.nfo`. Without them the pictures are the film's own.
- Each film is taken up where it was left, with its sound track and subtitles; not at its start or its credits.
- The graphics card decodes when it has the codec. On Windows the decoder works on the window's own Direct3D device: the card's
  video processor converts each picture into a surface Direct3D and Vulkan share, at no more than the size it is shown at, and
  nothing passes through memory. On Linux (VA-API) and for a codec the card lacks, the picture goes up from memory and a compute
  kernel converts it; pictures that are not 8-bit 4:2:0 are converted on the CPU first there.
- Two styles of controls, AVKit's and the TV app's (Tab changes), with seeking, the sound and subtitle tracks, the speed and the
  chapters; the secondary button opens a menu with the same.
- Subtitles: the file's own tracks, text or pictures, and the files beside it (`Film.srt`, `Film.pt-BR.srt`), drawn as macOS draws
  them with the caption style chosen in the subtitles menu (Transparent Background, Large Text, Classic, Outline Text). An ASS track shows its text alone, without its styles and places.
- HDR10 and HLG films on a standard display, tone mapped as macOS does it. No output to an HDR display, no Dolby Vision.
- No rotation from the file's metadata, no sound on Linux.
