# Building Lumen

The source tree of [Glassier](https://github.com/JeanxPereira/Glassier) is expected beside this one (`../Glassier`), or named by `GLASSIER_DIR`. The compiler is Clang, as Glassier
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

`pwsh Tools/Release.ps1` builds and tests Lumen and puts its zip in the build tree's `Package` folder; with `-Draft` it also makes a draft release on
GitHub, which only the repository's owners see until it is published there.
