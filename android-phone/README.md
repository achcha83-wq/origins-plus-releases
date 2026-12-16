<p align="center">
  <img src="assets/logo.png" width="120" alt="Origins+" align="middle">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/platform-android-phone.svg" height="72" alt="Android" align="middle">
</p>

<h1 align="center">Origins+ for Android phones and tablets</h1>

<p align="center">A native app for Stremio addons, written in C.</p>

<p align="center"><em>Stremio™ is a trademark of its owner. Origins+ is independent and unofficial, and is not affiliated with, endorsed by or sponsored by Stremio. Android is a trademark of its owner; its logo only shows which platform this is for.</em></p>

<p align="center">You bring your own Stremio account and your own addons. The app ships empty and plays only the stream links your addons return.</p>

[Origins+ downloads](https://github.com/achcha83-wq/origins-plus-releases/releases/latest)

## Features
- Seek previews: a picture of the film on the seek bar, for debrid, direct and torrent links
- Trakt: link with a code, scrobbling, rows on Home, watched marks and Continue Watching from Trakt
- Home, Discover, Library and Search, with the addons from your Stremio account
- Profiles: up to five people per account, with faces and an optional lock. They follow your Stremio account, and addons can be on or off per profile
- Taste: Love, Like or Not for me, and a For you row on Home
- Arrange rows on Home, and Search plays a pasted link or magnet
- Film collections in order, in the Library too, and the next film after the credits
- Live TV and sports from your addons, with All channels, Favorites, Recent and a preview as you browse
- The best stream picked in one press, and a sources tray with a tab for each addon
- Styled subtitles as the film made them, with fonts (Arabic too), size, colour, position, brightness and sync
- Forced-only subtitles; each show remembers its subtitles and audio, original language by default
- Skip intro and recap, and at the credits a choice of watching them or starting the next episode
- Auto-play next episode, and playback speed from 0.5× to 2×
- Spoilers blurred for episodes you haven't watched, and upcoming episodes on Home
- A viewer notice as a film starts: an age and its reasons, from IMDb's Parents Guide
- A row for every catalog, with artwork, logos, trailers, people, reviews and ratings
- Titles and descriptions in your language
- Library, watched state and Continue Watching synced with your Stremio account
- Accent colour, taken from the artwork or the logo
- Downloads to watch offline: torrents and direct links, a whole season or collection at once, kept in the app, a folder or on an SD card
- Watch a download while it is still downloading, torrent or direct link
- Cast to a TV running Origins+: the TV plays and the phone is the full remote, with play, pause and seek, subtitles and audio tracks, and subtitle styling and sync
- Casting a downloaded film brings its seek previews to the TV, and a profile switch on the phone switches the TV too
- Subtitle sizes up to 300%, a format tag on every track (ASS, PGS, VobSub), picture subtitles drawn by the app, and real country flags
- Torrents through a bundled engine, for playing and for downloads
- Picture in picture when you leave the app (Android 8.0 and later), with its subtitles
- DTS and TrueHD sound decoded in the app, and HDR10 where your phone supports it; Dolby Vision files play as their HDR10 or SDR layer
- Pinch to zoom, and a wider layout on tablets
- Play in the built-in player or send a stream to an external player
- 28 languages, Arabic included (right to left), optional private diagnostics and package updates on GitHub

## Install
Download a **Mobile** APK for your phone or tablet, choosing `arm64-v8a` for 64-bit ARM or `armeabi-v7a` for 32-bit ARM from [Origins+ releases](https://github.com/achcha83-wq/origins-plus-releases/releases/latest). [Installation steps](docs/install.md).

## Compatibility
Android 7.0 or later. Developed and tested on Android 14. [More](docs/compatibility.md).

## Privacy
- Sign-in goes directly to Stremio. Your account stays on the phone.
- Send an encrypted diagnostic report in **Settings → About → Report a problem**. The app asks you to confirm. Share the resulting OP reference if you need help. [How reports work](../README.md#private-problem-reports)
- Automatic crash and freeze reports are off by default. Reports contain fixed numeric fields and stay in the inbox for 30 days. Raw logs, IPTV credentials, profiles and viewing history are excluded.
- Casting talks only to TVs on your own network.

## Trakt
Trakt is optional. You link it with a code and the sign-in stays on the phone. While it is linked, what you watch is added to your Trakt history. The app also reads your Trakt name and stats, history, watchlist, recommendations, watched marks and paused positions, only to show them in the app. Unlink any time: Settings > Trakt > Disconnect Trakt.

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
- Video: libVLC (LGPL-2.1 or later). Downloads: Gopeed's HTTP downloader (GPL-3.0). The full list is in `third_party/licenses/README.txt`.

## Licence
GPL-3.0, see [LICENSE](LICENSE). Third-party components and their licences: [third_party/licenses/README.txt](third_party/licenses/README.txt).

Provided as is, for personal use on devices you own.
