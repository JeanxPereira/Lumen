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

The icon is a formula, the light of a caustic (`Icon/Caustic.py`): `python Icon/MakeIcon.py` writes `Icon/Lumen.icon`, Icon Composer's document,
at any resolution, and with `--ico` the program's `Icon/Lumen.ico` (NumPy, Pillow and Icon-Composer's `icserver`).

`ctest --preset windows-release` runs the tests; those of the add-ons over the network need Node, and `-LE internet` leaves out what asks
servers that are not the test's own. The key in `Tests/TestAddon` is of a certificate made to be refused: it protects nothing.

On Windows FFmpeg is a pinned LGPL build downloaded at configure (`CMake/FFmpeg.cmake`); on Linux it is the system's. There
too is libtorrent, from its pinned sources with Boost's headers (`CMake/Torrent.cmake`), and on Linux the system's `libtorrent-rasterbar`.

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
- Photon, the add-ons (`Source/Photon`): servers that answer Stremio's protocol; none of their code runs here. Settings has them in the
  person's order, each on or off, and adds one by its address, which is shown nowhere since it can hold a key. Cinemeta is there from the
  start, off; a show whose episodes no add-on tells of offers to turn it on.
  A title they list plays when one of them has a stream of it at an address: the likeliest are tried in order until one opens. The film is
  read ahead of the playing, waits when the network is late, and pauses with the reason when it is lost; Play tries again.
  Versions, beside Play and over the cards of the episodes and of Continue Watching, lists every stream they have of it, by add-on, with its
  sharpness, its size and what the add-on says of it, and the one last played before the others; the one chosen is the only one tried.
  The list may be narrowed to those of one sharpness, which is kept for the next film that has some.
  Such a film is taken up where it was left too, from the start screens, Continue Watching and its page: it is kept by its ids and not by its
  address, the add-ons are asked again, and the same file is chosen when it is still there (its tracks come back then), else one of the same
  group. A show goes on with the next episode that is out, in the version of the last one;
  left alone for two hours, it stops once more than three have begun by themselves.
  The subtitles they have for the film join its own in the subtitles menu, by language, those of the system's languages before the others, and in
  a language the one made for a release like the one playing is first. One is fetched when it is chosen; it is shown again the next time, and the
  next episode shows one in its language. The add-ons are sent what the stream says of its file (its name, size and hash), by which they find the
  ones that fit.
  What they list follows the folders' shelves in the library, and their answers and pictures are kept in `%LOCALAPPDATA%\Glassier\Lumen\Answers`.
  Search (Ctrl+F in the library) looks through the folders by name and asks every add-on that can be searched for the words typed, once they
  stand for a moment; it shows the first page each one gives.
  While Cinemeta is on, it is sent the names of the films and shows in the folders, for the posters and stories their files lack.
- Torrents (`Source/Photon/Torrents.h`, by libtorrent), off until Settings, Add-ons turns them on: the streams of add-ons that are one, a magnet
  link copied (Ctrl+V, or the menu) and a `.torrent` file opened or dropped on the window. The film a link names plays, else the largest in it,
  while it arrives: what is read next is asked for first, a seek changes that, and no more than 1 GB ahead comes. What arrived stays in
  `%LOCALAPPDATA%\Glassier\Lumen\Torrents`, up to 10 GB or half of what the disk has free; the farthest from the playing goes, then the oldest
  films, and Settings clears it. Others are sent 512 KB a second at most, and nothing once the film is closed. While one plays those who share it see
  this computer's IP address. Trackers at https are left out on Windows, and the timeline has no pictures of such a film. Play what you have the
  right to.
- After an episode comes the next: a card over the credits offers it (from the chapter that names them, else from the
  music another episode of the season ends with too, else for the last half minute), Return plays it, Escape puts it away, and it begins by itself when the film ends, unless the settings say not to. It is the next file of the show
  in its folder or its next season's, or what an add-on tells follows; it keeps the speed and the window.
  In the TV style it is a page, as the TV app's: the film goes on small in a corner, and the next one begins once a countdown of ten seconds is over;
  a click on the film, or Escape, goes back to it.
- Skip Intro, over an episode's opening (Return presses it): from the chapters that name it, or a recap, else from the sound the episode has in
  common with the others of its season in its folder. The beginnings of the files are read behind everything else, and what they sound like is
  kept in `%LOCALAPPDATA%\Glassier\Lumen\Sounds`. An add-on's episodes have it by their chapters alone.
- Each film is taken up where it was left, with its sound track and subtitles; not at its start or its credits.
- The graphics card decodes when it has the codec. On Windows the decoder works on the window's own Direct3D device: the card's
  video processor converts each picture into a surface Direct3D and Vulkan share, at no more than the size it is shown at, and
  nothing passes through memory. On Linux (VA-API) and for a codec the card lacks, the picture goes up from memory and a compute
  kernel converts it; pictures that are not 8-bit 4:2:0 are converted on the CPU first there.
- The pointer over the timeline, or the knob it holds, shows the film's picture there and its time. From a server a picture is asked for where the
  pointer rests, by a second connection, which is let go when it is not used; none are of a playlist's film, or where the server refuses.
- Two styles of controls, AVKit's and the TV app's (Tab changes), with seeking, the sound and subtitle tracks, the speed and the
  chapters; the secondary button opens a menu with the same.
- Subtitles: the file's own tracks, text or pictures, and the files beside it (`Film.srt`, `Film.pt-BR.srt`), drawn as macOS draws
  them with the caption style chosen in the subtitles menu (Transparent Background, Large Text, Classic, Outline Text). An ASS track shows its text alone, without its styles and places.
- HDR10 and HLG films on a standard display, tone mapped as macOS does it. No output to an HDR display, no Dolby Vision.
- No rotation from the file's metadata, no sound on Linux.
