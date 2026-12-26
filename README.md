<div align="center">

<img src="Docs/Images/Icon.png" width="128" alt="Lumen's icon: light bent into the shape of a play button">

# Lumen

**A media player made of Liquid Glass, for Windows.**

[Features](Docs/Features.md) · [Building](Docs/Building.md) · [Glassier](https://github.com/JeanxPereira/Glassier)

<img src="Docs/Images/Player.png" width="860" alt="A film playing in Lumen, with glass controls over the amphitheatre of Pompeii">

</div>

Lumen plays your films in a window that looks and moves as macOS's do. The glass is real: every control bends the picture behind it, frame
by frame, on the graphics card. It is written in C++ over [Glassier](https://github.com/JeanxPereira/Glassier), with no
web view anywhere.

## Two sets of controls

<table>
<tr>
<td width="50%"><img src="Docs/Images/Smoke.png" alt="The band in the smoke, under AVKit's controls"></td>
<td width="50%"><img src="Docs/Images/TV.png" alt="Cymbals in the amphitheatre, under the TV app's controls"></td>
</tr>
<tr>
<td align="center"><b>AVKit</b>, as QuickTime Player</td>
<td align="center"><b>TV</b>, as the Apple TV app</td>
</tr>
</table>

<kbd>Tab</kbd> goes from one to the other while the film plays. Rest the pointer on the timeline to see the picture at that moment.

## It remembers where you were

<div align="center">
<img src="Docs/Images/Stage.png" width="860" alt="The start screen, with the film left in the middle filling the window">
</div>

Open Lumen and the last film fills the window, ready to go on from the same second, with the same sound track and subtitles.

- **Library.** Your folders become shelves of films and shows, with the posters and stories Kodi and Jellyfin keep beside the files.
- **Episodes.** Skip Intro finds the opening by its sound, and the next episode is offered when the credits begin.
- **Add-ons.** Servers that speak Stremio's protocol bring catalogues, streams and subtitles. Torrents are there too, off until you turn
  them on. Play what you have the right to.

## What it plays

| | |
|---|---|
| **Files** | MKV, MP4, MOV, AVI, WebM, TS, M2TS, WMV and more; MP3, AAC, FLAC, Opus and WAV |
| **From** | A file, a folder, an add-on, a magnet link or a `.torrent` file |
| **Decoding** | FFmpeg, on the graphics card when it has the codec |
| **HDR** | HDR10 and HLG, tone mapped to a standard display as macOS does it |
| **Subtitles** | Text and picture tracks and `.srt` files beside the film, in macOS's caption styles |

Not yet: HDR displays, Dolby Vision, the styling of ASS subtitles, and sound on Linux. [Features](Docs/Features.md) has the whole list.

## How a picture gets to the glass

<div align="center">
<img src="Docs/Images/Pipeline.svg" width="860" alt="The file is read by FFmpeg; the graphics card decodes the picture into a surface shared with Glassier, which draws the glass over it; the sound goes to the system and its clock paces the pictures">
</div>

On Windows, a picture the card can decode never passes through the computer's memory: decoder, video processor and glass share it on the
card. The sound is the clock, and the pictures follow it.

## Shortcuts

| Key | |
|---|---|
| <kbd>Space</kbd> | Play or pause |
| <kbd>←</kbd> <kbd>→</kbd> | Back or forward ten seconds (TV) |
| <kbd>↑</kbd> <kbd>↓</kbd> | Volume (AVKit) |
| <kbd>Home</kbd> <kbd>End</kbd> | Start or end of the film (AVKit) |
| <kbd>Tab</kbd> | Change the controls |
| <kbd>Return</kbd> | Skip Intro, or play the next episode |
| <kbd>Ctrl</kbd> <kbd>O</kbd> | Open a file |
| <kbd>Ctrl</kbd> <kbd>V</kbd> | Open a copied magnet link |
| <kbd>Ctrl</kbd> <kbd>F</kbd> | Search the library |
| <kbd>Ctrl</kbd> <kbd>,</kbd> | Settings |

The secondary button opens a menu with everything else.

## Download

Get the zip from the [latest release](https://github.com/JeanxPereira/Lumen/releases/latest), extract all of it and open `Lumen.exe`. It is made
and tested on 64-bit Windows 11, with a graphics card that has Vulkan. Windows may say that it does not know the program, because it is not signed: **More info**, then **Run anyway**.

The first time, Lumen asks to download the fonts and symbols it draws with, from Apple's own server to your computer (48 MB). None of them come with
Lumen. They are Apple's, and macOS's license allows their use on Apple's computers.

## Build

You need Clang, the Vulkan SDK and Glassier's source beside this folder, with the macOS files Glassier draws from: `Shard Fetch Tools/Shard/Maps/26B131.shard Assets`, run in its folder, downloads them from Apple (140 MB).

```
cmake --preset windows
cmake --build --preset windows-release
```

`Lumen.exe` is then in `%LOCALAPPDATA%\Glassier\Apps`. [Building](Docs/Building.md) has the tests, the icon and where the libraries come from.

## License

Lumen's code is under the [Mozilla Public License 2.0](LICENSE): use it, change it and pass it on, and what you change in its files stays open.
Glassier, which is inside the program, is not open source for now, so building Lumen needs access to it. FFmpeg and the other libraries keep their own
licenses, which come with each release.

---

<div align="center">
<sub>Made by <a href="https://github.com/JeanxPereira">JeanxPereira</a>. The pictures show <i>Pink Floyd at Pompeii: MCMLXXII</i> and <i>Sintel</i>, which belong to their owners.</sub>
</div>
