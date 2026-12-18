<p align="center"><img src="androidtv/androidtv/app/src/main/res/drawable-xhdpi/banner.png" width="320" alt="Origins+"></p>

# Origins+

Watch your Stremio add-ons and browse live TV with your own Xtream Codes account. Origins+ includes a programme guide, channel search, favourites, and trivia about the movie or episode while it loads.

## Download 1.2.23

| Device | Installer | Setup |
| --- | --- | --- |
| LG TV with webOS | [LG webOS IPK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.23/tv.stremioorigin.iptv_1.2.23_arm.ipk) | [LG instructions](webos/docs/install.md) |
| Android TV, Fire TV or Fire TV Stick | [TV APK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.23/Origins-Plus-1.2.23-Android-TV.apk) | [TV instructions](androidtv/docs/install.md) |
| Android phone or tablet, 64-bit ARM | [Mobile APK · arm64-v8a](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.23/Origins-Plus-1.2.23-Mobile-arm64-v8a.apk) | [Mobile instructions](android-phone/docs/install.md) |
| Android phone or tablet, 32-bit ARM | [Mobile APK · armeabi-v7a](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.23/Origins-Plus-1.2.23-Mobile-armeabi-v7a.apk) | [Mobile instructions](android-phone/docs/install.md) |

[Latest release](https://github.com/achcha83-wq/origins-plus-releases/releases/latest) · [SHA-256 checksums](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.23/Origins-Plus-1.2.23-SHA256.txt)

## First launch

A new installation starts without accounts, profiles, personal settings, playlists or subscriptions. Sign in with your own Stremio account. For IPTV, open **Live TV** and enter the server URL, username and password from your provider. Guide coverage depends on the provider.

**All channels** is the default. To limit the guide on one device, choose **Channels → UK + Greece** in the Xtream Codes setup and select **Connect**. Other devices keep their own choice.

The app stores IPTV credentials in a separate local file on your device. Use **Remove account** to clear it. Keep your device data private and leave credentials, login codes and personal screenshots out of public issues.

## Encrypted profile sync

Paired LG webOS, Android TV, Fire TV and Mac installations can sync profiles, supported preferences and secondary movie and series libraries through the same Stremio account. The app merges the profile list before applying preferences.

Trusted devices use a matching private `profile-sync.key` bound to the account. Keep this file private and back it up securely.

### Android phones and tablets

On the sign-in screen, choose what this device should sync. You can change either item separately later in **Settings → Account**.

- **Sync profiles and settings** starts on. After one approval, this device reads profiles, supported preferences and secondary libraries from the encrypted backup at startup and during normal background refreshes. **Sync from cloud** refreshes them on demand. Mobile changes to these profile records stay local. A refresh can replace local values with cloud values. Your active profile, device-specific options and ordinary Stremio library keep their existing behaviour.
- **Sync IPTV login** starts off. Switch it on for a one-time local transfer, or use the separate **Sync IPTV login** button whenever credentials change. Confirm before replacing a saved login. The app checks the new login with the provider first and keeps your channel filter. IPTV credentials stay outside the profile backup.

For approval, use Origins+ 1.2.23 or later on both devices. Sign in to the same Stremio account and connect both devices to the same Wi-Fi. On a trusted Mac or TV, open **Settings → Profiles → Approve Android**. For profiles, use a device already paired with your encrypted profile backup. For IPTV, use a device with a working provider login. Only continue if the codes match and the request is yours. Choose **Codes match** on Android and **Approve** on the other screen. Requests expire after two minutes. If you picked both options, reopen **Approve Android** for the second request.

Installing over the previous Android package keeps your local app data. If you're already signed in, you can use **Settings → Account** without signing out. The installers contain no accounts or pairing keys.

## Stream languages

On LG, Android TV, Fire TV and the local Mac build, open **Settings → Playback → Stream languages** to choose from 62 audio languages for movies and series. A fresh installation starts with all languages enabled.

- Press OK or click to tick individual languages. Use **All languages** to clear or select the whole list, Left or Right to page through it, and Back to save. Closing an empty list keeps your previous choices.
- Selected languages appear first when you reopen the list. Each device keeps its own choices for all profiles.
- A multilingual stream qualifies when it lists any selected audio language. Enable **Hide unlabelled streams** to exclude streams with no recognised audio label. Results depend on add-on metadata.
- The filter applies to manual selection, automatic playback, next episodes and resume. Live TV and subtitle settings are unchanged.

## Tonight on TV

Open **Tonight → For you ▾** on LG, Android TV, Fire TV or the local Mac build. The new choices share one menu.

- **Watch Together** asks who’s watching. Tick two or more available profiles. Likes and Loves guide the recommendations, with extra weight for Loves. A thumbs-down from any selected viewer excludes that title. The last confirmed group stays on this device for the active profile. Other locked profiles remain private. Use **Like** or **Love** on a few titles if there are no favourites yet.
- **Smart Discovery** takes a request in English. Try “A British crime series like Broadchurch” or “A feel-good movie under 2 hours”. Scan the code on the TV and use your phone keyboard’s microphone. Android TV also offers speech input where supported. On Mac, use keyboard dictation or type. Review the text before choosing **Find suggestions**.
- **Choose a mood** for seven ways to narrow down the evening. **Hidden Gems** looks for less popular titles rated at least 7.2 on IMDb.
- **Convince Me** gives each viewer in **Watch Together** a separate explanation with up to three titles they liked or loved and the genres those titles share with the suggestion. The panel uses the confirmed group, flags missing matches and keeps other locked profiles private. Everyone in the room can see the examples while the panel is open. Single-viewer explanations stay the same. Press Down on a highlighted title or open it from the menu. Choose **All recommendations** to clear a selection.
- **Smart Home** is off by default. Enable it in **Settings → Playback** to adapt Home to the time of day and day of the week. Switching it off restores your saved layout.

Matching runs on your device without a paid AI service or API key. The app uses online catalogues for titles, genres and metadata. Your device or keyboard provider handles speech recognition. On TV the phone link sends text over the local network, so use a trusted Wi-Fi network.

Choose **For you**, **Movies**, **Series** or **Because you watched**. The last option appears when the profile has a recent watch. **Surprise Me** highlights one suggestion, and OK opens its details.

- Open **Tonight** on LG, Android TV, Fire TV or the local Mac build. Press Up from any category or click **Any time** in the top right.
- Choose 15, 30, 45, 60, 90 or 120 minutes. The limit applies to every category and **Surprise Me**. Reopening Tonight restores **Any time**.
- Unfinished titles use the time remaining. Series use the current or next unwatched episode. **About** marks estimates based on the usual episode length or progress. Titles with no usable duration stay out of timed results.

## Live TV

- **Rearrange categories** by highlighting one and holding **OK** or the centre button until the arrows appear. Press **Left** or **Right** to move it, **OK** to save or **Back** to cancel. A short press works as before. Each profile keeps its own order. With cloud sync enabled, category IDs sync in the encrypted profile preferences. IPTV credentials stay on the device.

- Fire TV can take over a channel that is still loading in the preview. The player retries a failed first connection and reconnects after temporary interruptions.
- A saved guide opens from this device. Listings refresh after 10 minutes and expire after two hours. The channel list refreshes after 15 minutes and its saved copy expires after six hours. Removing or changing the account clears saved listings.
- Search by number, words in any order, and Greek or Latin spellings. Exact matches come first.
- Green means recently played, amber means tuning, and red means a recent failure. Untried channels stay unmarked. These indicators use real playback and preview results.
- The player explains confirmed subscription, connection limit and channel availability problems. Press Back to stop retries.

## Private problem reports

Use **Settings → About → Report a problem**, choose a category and select **Send report**. Give the maintainer the resulting **OP-XXXX-XXXX** reference. The reference cannot open a report. The optional GitHub issue is public. Leave credentials, logs, screenshots and identifying details out of it.

**Send crash and freeze reports** starts off. If you enable it, the next start can send a crash category and an app-relative fault location for the same version. Turn it off in About at any time. There is no daily device report. Upgrade from earlier versions before using this feature.

The app sends encrypted numeric diagnostics to the Origins+ maintainer. These cover app version, platform and problem type. Manual reports can include screen type, connection type, performance ranges, video format, stream status, retries and guide errors. Reports exclude raw logs, text, device identifiers, account details, addresses, IPTV codes, profiles, channel names and viewing history.

Cloudflare handles the connection and uses the network address for rate limiting. The inbox stores a random reference, an issue grouping hash, receipt time and encrypted data. Only the owner's Mac holds the decryption key. Reports disappear from the inbox after 30 days. Hourly cleanup removes expired records from the active database. Provider recovery backups can persist for a further period. When the free service reaches its limits, sending can fail. Playback is independent of reporting.

## Updates and source

The [Apple Silicon build and pairing notes](macos/README.md) describe the local Mac build. There is no macOS installer in the release.

Install the newer package for the same platform over your existing copy to keep its local settings. New builds appear on [Releases](https://github.com/achcha83-wq/origins-plus-releases/releases). You choose when to install them.

Origins+ is an independent, unofficial fork of Stremio Origin for [LG webOS](https://github.com/stremio-origin/webos), [Android TV](https://github.com/stremio-origin/androidtv) and [Android mobile](https://github.com/stremio-origin/android-phone). It is unaffiliated with Stremio. Changes include native Xtream Codes support, a TV guide, loading trivia and separate app identities.

See [webOS](webos/), [Android TV](androidtv/) and [Android mobile](android-phone/) for platform code, credits and third-party notices. The corresponding source for each release is tagged with its version. [GPL-3.0](LICENSE).
