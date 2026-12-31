What Lumen is made of, and under what terms

Lumen's own code is under the Mozilla Public License 2.0 (Lumen.txt). Its source: https://github.com/JeanxPereira/Lumen

Glassier, the interface's library, is inside Lumen.exe. It is by the same author and under the same license, the Mozilla Public License 2.0
(Lumen.txt). Its source: https://github.com/JeanxPereira/Glassier

FFmpeg (the av*.dll and sw*.dll files) is under the GNU Lesser General Public License 3.0 (FFmpeg.txt), which adds to the GNU General Public
License 3.0 (GPL-3.0.txt). They are the unchanged libraries of https://github.com/BtbN/FFmpeg-Builds (@FFMPEG@), whose
page has the scripts that build them; FFmpeg's source is at https://github.com/FFmpeg/FFmpeg. You may replace these files with a build of
your own of the same version.

libtorrent, Boost, FreeType, HarfBuzz, volk, the Vulkan Memory Allocator and LZFSE are inside Lumen.exe, each under the terms in the file of its name.
Portions of this software are copyright (c) The FreeType Project (https://freetype.org). All rights reserved.

The msvcp140*.dll and vcruntime140*.dll files are Microsoft's Visual C++ runtime, passed on as its redistribution terms allow.

Nothing of Apple's is in this folder. Lumen asks before it downloads the fonts and symbols it draws with, from Apple's own server to your computer.
They are Apple's, and macOS's license, which covers them, allows their use on Apple's computers.
