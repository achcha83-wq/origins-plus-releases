<p align="center">
  <img src="assets/logo.png" width="120" alt="Origins+" align="middle">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/platform-samsung.svg" height="44" alt="Samsung" align="middle">
</p>

<h1 align="center">Origins+ for Samsung TVs</h1>

<p align="center">A native app for Stremio addons, written in C.</p>

<p align="center"><em>Stremio™ is a trademark of its owner. Origins+ is independent and unofficial, and is not affiliated with, endorsed by or sponsored by Stremio. Samsung is a trademark of its owner; its logo only shows which platform this is for.</em></p>

<p align="center">You bring your own Stremio account and your own addons. The app ships empty and plays only the stream links your addons return.</p>

## Origins+ on Tizen

Connect your own Xtream Codes account in Live TV. The guide supports search, channel
health, favourites, category ordering and automatic reconnection. Profiles keep
watch activity and preferences separate. Try Watch Together, mood filters,
Hidden Gems, Convince Me, Smart Discovery and Trailer Surf from the TV interface.
Voice input and playback formats depend on the TV.

## Features
- Seek previews: a picture of the film on the seek bar, for debrid and direct links
- Trakt: link with a code, scrobbling, rows on Home, watched marks and Continue Watching from Trakt
- Home, Discover, Library and Search, with the addons from your Stremio account
- Profiles: up to five people per account, with faces and an optional lock. They follow your Stremio account, and addons can be on or off per profile
- Home Studio: three Home layouts (Classic, Cinema, Unfold), Arrange rows, trailers in the poster, and Play from Home
- Player Studio: try the player's settings on a playing sample
- Taste: Love, Like or Not for me, and a For you shelf with mood pills on Discover
- Film collections in order, in the Library too, and the next film after the credits
- Live TV and sports from your addons, with All channels, Favorites, Recent and a preview as you browse
- The best stream picked in one press, and a sources tray with a tab for each addon
- Styled subtitles as the film made them, with fonts (Arabic too), size, colour, position, brightness and sync
- Forced-only subtitles; each show remembers its subtitles and audio, original language by default
- Subtitle sizes up to 300%, a format tag on every track (ASS, PGS, VobSub), and picture subtitles (PGS, VobSub, DVB) drawn by the app
- Speed from 0.5x to 2x; if a stream is refused, the next best one starts by itself
- Play a link or magnet from Search, or send one from the phone page
- Real country flags, and a short guide for people who update
- The CH key does the green key's work on the Samsung remote
- Chapters, skip intro and recap, and a next-episode card in two sizes
- Auto-play next episode, and a trailer behind Home
- Spoilers blurred for episodes you haven't watched, and upcoming episodes on Home
- A viewer notice as a film starts: an age and its reasons, from IMDb's Parents Guide
- A row for every catalog, with artwork, logos, trailers, people, reviews and ratings
- Titles and descriptions in your language
- Library, watched state and Continue Watching synced with your Stremio account
- Accent colour, a 12 or 24 hour clock and interface sounds
- DTS sound converted on the TV when it can't play it
- Torrents, with an optional USB drive
- Picture size: original, fill or zoom
- The app's own screen saver
- Samsung remotes, the Smart Remote's play and pause key included
- 28 languages, Arabic included (right to left)

## Install

Download **Samsung TV (.tpk)** from [Origins+ downloads](https://github.com/achcha83-wq/origins-plus-releases).
Follow the [installation guide](docs/install.md) to sign it for your TV.
Check [compatibility](docs/compatibility.md) before installing.

## Building

Use Zig 0.17.0 with the ARM sysroot described in `tools/build-tizen-tpk.sh`.
Set `ZIG`, `SDK` and a clean `ORIGIN_BUILD` with SDL2-2.30.12.tar.gz and
zlib-1.3.1.tar.gz under `src/`. Install CMake 3, Ninja and Python 3.
Run `SB_RELEASE=1 bash tools/build-tizen-tpk.sh`. Download the upstream
[Tizen host release](https://github.com/stremio-origin/tizen/releases/tag/v1.2.0)
and pass its TPK to `python3 -B tools/pack-origins.py /path/to/stremio-origin-tizen-1.2.0.tpk`.
The packer verifies the upstream digest, copies only the host and media adapters
and packages the rebuilt native app and assets under `dist/`.

## Privacy

Sign in with your own account and use your own add-ons. A fresh installation
contains no profiles, private keys or IPTV login. Account sync and restoring
the IPTV login are separate actions. Private problem reports require confirmation.
Automatic crash reports are optional and start disabled. Keep personal details
and codes out of public issues.

## Trakt
Trakt is optional. You link it with a code and the sign-in stays on the TV. While it is linked, what you watch is added to your Trakt history. The app also reads your Trakt name and stats, history, watchlist, recommendations, watched marks and paused positions, only to show them in the app. Unlink any time: Settings > Trakt > Disconnect Trakt.

Origins+ uses Trakt but is not endorsed or certified by Trakt.

## Support
- <img src="docs/heart.svg" height="18" align="top"> Support the project / Request a feature: [Ko-fi](https://ko-fi.com/simussu) <img src="docs/heart.svg" height="18" align="top">
- <img src="docs/discord.svg" height="18" align="top"> [Discord](https://discord.gg/SJEtyV3kW6)
- [Report an Origins+ issue](https://github.com/achcha83-wq/origins-plus-releases/issues)

## Credits
- Interface sounds: [Interface Sounds](https://kenney.nl/assets/interface-sounds) by Kenney (CC0).
- The glass look: [liquid-glass-react](https://github.com/rdev/liquid-glass-react) by rdev; the app ships a modified version.
- Torrents: [Nuvio Engine](https://github.com/NuvioMedia/nuvio-engine) (GPL-3.0); the app ships a modified version.
- Country flags: [Twemoji](https://github.com/jdecked/twemoji) by Twitter, Inc. and other contributors (CC-BY 4.0).
- The host for 2018 to 2020 TVs: adapted from [Nuvio Legacy](https://github.com/iqui27/nuvio-native-legacy) (GPL-3.0); the app ships a modified version.
- Sound conversion: [FFmpeg](https://ffmpeg.org) (LGPL-2.1).

## Licence
GPL-3.0, see [LICENSE](LICENSE). Third-party components and their licences: [third_party/licenses/README.txt](third_party/licenses/README.txt).

Provided as is, for personal use on devices you own.
