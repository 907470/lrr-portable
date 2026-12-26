# iOS port: what changed and why

[Project overview](../README.md) · [Roadmap](ios-roadmap.md) · [Build and run](building.md#ios) · [Divergences](divergences.md)

This is the log of the iPhone and iPad work on the `ios-port` branch of
[907470/lrr-portable](https://github.com/907470/lrr-portable), newest first
inside each group. Commits follow Conventional Commits; the short hashes are
the real ones.

## Getting it onto a phone

1. Run the **ios** workflow (Actions tab, or push to `ios-port`). It builds
   `LegoRR.app` on a Mac runner and uploads an unsigned `.ipa`.
2. Sign and install the `.ipa` with your own signer. If the folder picker will
   not open, sign with the signer's "fix file picker" option; the game needs
   it to choose the game data folder.
3. Start the app and pick the folder that holds the **installed** game (the
   one with `LegoRR0.wad` and `LegoRR1.wad` and `Data`), not a disc image.
4. The app writes a log file and says on screen when the game data is
   missing.

## Touch and screen

| Commit | Change |
|---|---|
| `5666565` | A pinch zooms by wheel notches, so zoom keeps up with the fingers instead of feeling sluggish. |
| `8cace32` | Two fingers pan with a middle-button drag instead of parking the pointer, which made the pointer jump. |
| `955c287` | The picture is fitted inside the screen's safe area (rounded corners, home bar). Done as `patches/miniwin/0053`. |
| `a1551d3` | The game runs full screen on iOS, so the picture is fitted to the display and nothing is clipped. |

## Building and packaging

| Commit | Change |
|---|---|
| `5efda16` | `LegoRR.app` and an unsigned IPA for iPhone and iPad, following isle-portable's iOS port. |
| `b382bd0` | A minimal LGPL FFmpeg is bundled so the original `.avi` movies play. |
| `ccb3eb3`, `fa3aa3e` | Fixes the FFmpeg build needed (no assembly) and an Objective-C declaration scope. |
| `f7eac62` | The app says when the game data is missing and keeps a log file. |
| `9c4bcbe` | The miniwin pin is back on its upstream commit. An earlier commit had moved it to a commit that only existed on one machine, which made the CI bootstrap fail. |

## Movies

`b3f8b23` lets a replacement MP4 play in place of an original movie
([divergence `mp4-movies`](divergences.md)):

- `movie_load` looks for `<name>.mp4` beside the movie, then in
  `MM/media/movies/`, then in `Data/MM/media/movies/`. With none, or an MP4
  that will not open, the original plays.
- On iOS the MP4 is decoded by AVFoundation (`src/library/video_avfoundation.mm`):
  H.264 video and AAC audio, which the minimal FFmpeg build cannot decode.
- Keep the original `.avi` beside the MP4: the game checks that the original
  exists before it plays a movie.

The Manic Miners cutscenes pair with the original movies like this (rename the
MP4 to the original name):

| Manic Miners | Original | | Manic Miners | Original |
|---|---|---|---|---|
| INTRO | `intro` | | ROCK1, ROCK2 | `rock1`, `rock2` |
| BATS | `mbats` | | OUTRO1, OUTRO2 | `outro1`, `outro2` |
| SLUGS1 to 3 | `slugs1` to `slugs3` | | LAVAJUG1, 2 | `lavajug1`, `lavajug2` |
| SLIDE | `landslid` | | LAVACH1, 2 | `lavacha1`, `lavacha2` |
| WATER | `waterfal` | | | |

## Manic Miners assets

The Manic Miners team gave permission to use its textures, videos and sounds.
The assets are **not** in this repository and not in the app; you add them to
the app's folder yourself. They are unpacked on the phone by
[Pak Tool](https://github.com/907470/pak-tool-ios), which reads the game's
Unreal `.pak` file and writes an `MM` folder:

```
MM/textures/   PNG pictures (DXT1, DXT5, BC5, grayscale and BGRA textures)
MM/sound/      Ogg Vorbis, or WAV when the audio is plain PCM
MM/meshes/     3D models (raw Unreal files for now)
MM/media/movies/   the MP4 cutscenes, renamed as in the table above
MM/raw/        everything else, and Unreal files with no picture or audio
```

lrr-portable already loads `.ogg` sounds, so converted sounds can be used as
they are.

## Logo

The drill logo is `docs/images/logo.png` for this README, and the iOS app icon
is made from `packaging/icons/logo-1024.png` by
`packaging/icons/ios-from-logo.py` (Pillow). The desktop icons still come from
`packaging/icons/regenerate.py` and the original SVG.

## Full-resolution picture

On an iPhone the system counts the screen in points, three to a pixel on the
iPhone 14 Pro. The window did not ask for its full pixel density, so the game
drew the 3D view at 852x393, the screen's size in points, and the system
enlarged it threefold. The window now asks for the full density
(`patches/miniwin` 0054), so the 3D view is drawn at the screen's 2556x1179.
The menus, the HUD and all text are still the game's 640x480 art, enlarged to
fit, so they stay soft; see the roadmap.

## Courier Prime text

If `MM/fonts/CourierPrime-Bold.ttf` is in the game folder (Pak Tool writes it
when it unpacks the Manic Miners pak), the game redraws its font sheets in that
font when it loads them: letters, digits and punctuation, set on one width
like a typewriter. Without the file the original sheets are used. The font is
not shipped with the game or this repository. Details in
[divergences.md](divergences.md), section 5.

## Saves

Saves live in `Documents/Saves`, apart from the game's files. Saves from
before this (`0.sav`, `0.osf`, `0.dat`, and so on in `Documents`) are moved
there when the app starts. Details in [divergences.md](divergences.md),
section 9.

## Manic Miners music

When `MM/sound/Music` exists, the game shuffles the audio files in it (any
names, any folders, `.ogg`, `.flac`, `.mp3`, `.wav`) together with the files in
`Music`, and plays the next one each time it starts a track. Add a
`playlist.txt` to `MM/sound/Music` to use only some of its files: one file or
folder per line, for example `LRR-Original`. The log lists what it found and
which file starts each time. Details in [divergences.md](divergences.md),
section 8.

## Wide movies

A replacement MP4 wider than 4:3 (the fan intro, say) plays in its own shape
at full screen width, black above and below or at the sides, instead of being
squashed into the 4:3 frame. The original 4:3 movies are unchanged. Details in
[divergences.md](divergences.md), section 6.

## Seeing what the game loads

Each launch writes an `[assets]` section to `LegoRR.log` (in the app's folder
in the Files app): the game folder, the WADs, the Music folder and its tracks,
the `MM` folder with a file count per sub-folder, and one line for each
replacement movie or font sheet the game asked for, saying what it used or
where it looked. Use it to check that the `MM` folder from Pak Tool is where
the game looks. See [divergences.md](divergences.md), section 7.

## Known limits

- The iOS build has been tried on an iPhone 14 Pro only. The MP4 player works
  there with the Manic Miners cutscenes.
- Menu animations (`.flh` files and the small menu `.avi` files) are not
  touched by the MP4 change.
- The game's own HUD and menus are still drawn into the 640 x 480 picture, so
  Courier Prime text is only as sharp as that picture; see the
  [roadmap](ios-roadmap.md).

## Sharper text

With Courier Prime installed, the game's text is now drawn from a copy of each font sheet that is 4 times larger with smooth edges, so menus and in-game text are no longer blocky. Layout is unchanged. See divergence 11 in `divergences.md`.

## Mods and the launcher

Put a mod in `Documents/Mods/<name>/` with its WADs (for Baz's Mod: its `LegoRR0.wad` and `LegoRR1.wad`). The next start shows a launcher with a button for the original game and one for each mod. The game's own WADs stay where they are; the mod's files take priority over them. Each mod has its own saves in `Documents/Saves/<name>/`. Remove the `Mods` folder to get rid of the launcher.
