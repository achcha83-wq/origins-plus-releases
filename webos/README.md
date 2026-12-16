<p align="center">
  <img src="assets/logo.png" width="120" alt="Origins+" align="middle">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="docs/platform-lg.svg" height="72" alt="LG" align="middle">
</p>

<h1 align="center">Origins+ for LG webOS</h1>

<p align="center">A native app for Stremio add-ons and Xtream Codes live TV, written in C.</p>

<p align="center"><em>Stremio™ is a trademark of its owner. Origins+ is independent and unofficial, and is not affiliated with, endorsed by or sponsored by Stremio. LG is a trademark of its owner; its logo only shows which platform this is for.</em></p>

<p align="center">The app ships without channels or credentials. Connect your own IPTV provider or sign in to Stremio to use your add-ons.</p>

[Origins+ downloads](https://github.com/achcha83-wq/origins-plus-releases/releases/latest)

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
- Play a link or magnet from Search, or send one from the phone page; a Torrent server setting for a Stremio service on another computer
- Real country flags, and a short guide for people who update
- Chapters, skip intro and recap, and a next-episode card in two sizes
- Auto-play next episode, and a trailer behind Home
- Spoilers blurred for episodes you haven't watched, and upcoming episodes on Home
- A viewer notice as a film starts: an age and its reasons, from IMDb's Parents Guide
- A row for every catalog, with artwork, logos, trailers, people, reviews and ratings
- Titles and descriptions in your language
- Library, watched state and Continue Watching synced with your Stremio account
- Accent colour, a 12 or 24 hour clock and interface sounds
- Dolby Vision on TVs that support it
- DTS sound converted on the TV
- Torrents, with an optional USB drive
- Picture size: original, fill or zoom
- The app's own screen saver
- The pointer hides when idle, and OK presses what you point at
- 28 languages, Arabic included (right to left), optional private diagnostics and package updates on GitHub

## Install on LG webOS

With the webOS build dependencies installed, run `SB_RELEASE=1 bash tools/package.sh` from this directory. In webOS Dev Manager select your paired TV, choose **Install** and open the ARM IPK from `dist/`. The package uses `tv.stremioorigin.iptv` so an existing upstream Stremio Origin installation can stay installed. Upstream releases do not include the changes in this fork.

## Loading trivia on LG webOS

When a film or episode loads, the player can show up to five short production facts, one at a time. Facts rotate every 7.5 seconds. The player starts as soon as it is ready. Errors, progress details and other important status messages keep priority. The original loading messages still work when a lookup fails, is slow or has no results.

Opening a title prefetches facts for that title and the selected, resumed or first unwatched episode. Resting on a different episode for two seconds fetches its credits. Direct play and Continue Watching trigger the same lookup. With autoplay enabled, the player checks the next episode at 80% progress. Scrolling Home or Discover, live channels and trailers do not trigger these lookups.

The feature supports English and Greek interfaces and titles with IMDb identifiers. Episode lookups require a matching season and episode number. Existing loading messages remain available for other languages and unsupported identifiers. The app uses structured credits, filming locations, adaptations, reported budgets and air dates. It does not display plot summaries, character names or reviews.

The TV requests public title and episode metadata directly, then caches facts locally for up to seven days. Only public identifiers and episode numbers are used for lookups. No account credentials, stream URLs or viewing history are included. The app uses [Wikidata](https://www.wikidata.org/wiki/Wikidata:Licensing), [Cinemeta](https://v3-cinemeta.strem.io/manifest.json) or [TVmaze](https://www.tvmaze.com/api). Episode facts adapted from TVmaze credits and air dates are shared under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).

Run `bash tests/trivia/run.sh` and `bash tests/waitlines/run.sh` from this directory to check lookups and the original fallback behaviour.

## Xtream Codes

Choose **Live TV** after **Library** in the top menu to open the guide. Press **Back** to return to the previous screen. For setup, press **Blue** on the sign-in screen or open **Settings → Live TV → Xtream Codes**. Enter your provider’s server URL, username and password, then choose **Connect**. Reconnect to refresh the list. Use **Remove account** to erase the saved login.

**All channels** includes the full live TV lineup by default. Choose **Channels → UK + Greece** in the Xtream Codes screen and select **Connect** to limit this device. The filter uses provider categories and station tags. Empty event placeholders, section headings and likely radio stations are hidden. In mixed categories, untagged channels without logos or programme data may also be hidden. Other Stremio add-ons are independent.

Use **Left / Right** on the guide to change time, **OK** to watch, **Green** for favourites, **Red** to search and **Blue** for tiles. **Yellow** reopens the guide over playback. Programme coverage and stream availability depend on the provider.

Run `bash tests/xtream/run.sh` to check filtering, sign-in responses, guide parsing and playback URLs with local fixtures.

## Compatibility
Developed and tested on webOS 4.4, and reported working by users on webOS 3 to 26. [More](docs/compatibility.md).

## Privacy
- Xtream credentials are stored in a private, unencrypted file on the TV. The client contacts your provider directly. Prefer HTTPS and be aware that some providers redirect playback to unencrypted HTTP addresses containing credentials.
- Sign-in goes directly to Stremio. Your account stays on the TV.
- Send an encrypted diagnostic report in **Settings → About → Report a problem**. The app asks you to confirm. Share the resulting OP reference if you need help. [How reports work](../README.md#private-problem-reports)
- Automatic crash and freeze reports are off by default. Reports contain fixed numeric fields and stay in the inbox for 30 days. Raw logs, IPTV credentials, profiles and viewing history are excluded.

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

## Licence
GPL-3.0, see [LICENSE](LICENSE). Third-party components and their licences: [third_party/licenses/README.txt](third_party/licenses/README.txt).

Provided as is, for personal use on devices you own.
