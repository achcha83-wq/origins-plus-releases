<p align="center"><img src="androidtv/androidtv/app/src/main/res/drawable-xhdpi/banner.png" width="320" alt="Origins+"></p>

# Origins+

Watch your Stremio add-ons and browse live TV with your own Xtream Codes account. Origins+ includes a programme guide, channel search, favourites, and trivia about the movie or episode while it loads.

## Download 1.2.30

| Device | Installer | Setup |
| --- | --- | --- |
| LG TV with webOS | [LG webOS IPK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.30/tv.stremioorigin.iptv_1.2.30_arm.ipk) | [LG instructions](webos/docs/install.md) |
| Samsung TV with Tizen | [Samsung TPK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.30-samsung/Origins-Plus-1.2.30-Samsung-TV.tpk) | [Sign and install for your TV](tizen/docs/install.md) |
| Android TV, Fire TV or Fire TV Stick | [TV APK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.30/Origins-Plus-1.2.30-Android-TV.apk) | [TV instructions](androidtv/docs/install.md) |
| Android phone or tablet, 64-bit ARM | [Mobile APK · arm64-v8a](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.30/Origins-Plus-1.2.30-Mobile-arm64-v8a.apk) | [Mobile instructions](android-phone/docs/install.md) |
| Android phone or tablet, 32-bit ARM | [Mobile APK · armeabi-v7a](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.30/Origins-Plus-1.2.30-Mobile-armeabi-v7a.apk) | [Mobile instructions](android-phone/docs/install.md) |

[Latest release](https://github.com/achcha83-wq/origins-plus-releases/releases/latest) · [SHA-256 checksums](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.30/Origins-Plus-1.2.30-SHA256.txt)

Samsung owners can use [Apps2Samsung](https://github.com/Apps2Samsung/Apps2Samsung) to sign the portable TPK for their TV in Developer Mode. Keep the author certificate for updates.

## First launch

A new installation starts without accounts, profiles, personal settings, playlists or subscriptions. Sign in with your own Stremio account. For IPTV, open **Live TV** and enter the server URL, username and password from your provider. Guide coverage depends on the provider.

**All channels** is the default. To limit the guide on one device, choose **Channels → UK + Greece** in the Xtream Codes setup and select **Connect**. Other devices keep their own choice.

The app stores IPTV credentials separately on your device. Restoring an encrypted IPTV login from your account is separate from syncing your profiles. Use **Remove account** to clear it. Keep your device data private and leave credentials, login codes and personal screenshots out of public issues.

## Trailer Surf

Browse personalised, full-screen trailers that play one after another. On TV or Mac, open **What can I watch tonight? → Trailer Surf** beside **Surprise Me**. On Android phones and tablets, tap **Trailer Surf** beside **For you**. You can also hold Home in the app’s navigation bar.

| Action | TV or Mac | Phone or tablet |
| --- | --- | --- |
| Next or previous | Down or Up | Swipe up or down |
| Save to watchlist | Right | Swipe right |
| Not interested | Left | Swipe left |
| Pause or resume | OK | Tap the picture |
| Options | Hold OK | Hold the picture or tap Options |
| Leave | Back | Back |

Open **Options** for Watch now, Like, Love, More like this, Details, a runtime limit or Watch Together. You can undo your last dislike during the current visit. Watch Together uses the selected viewers’ Likes and Loves and excludes anyone’s dislikes. New ratings and saves belong to the active profile.

The feed ranks titles on your device. Finishing a trailer nudges similar picks up. Moving on within three seconds nudges them down. Trailer history stays out of Continue Watching. With cloud sync enabled, your profile remembers the most recent 1,000 trailer titles across devices. No paid recommendation service is required.

The player prepares the next two trailers in advance. It skips unavailable clips and checks series trailer labels for later seasons and episode spoilers. Labels can be incomplete, so some titles may be skipped and spoiler filtering is best effort.

## Playback and profile switching

If a movie or episode makes no playback progress for **30 seconds**, Origins+ looks for another stream of the same video and resumes from your position when possible. It keeps your first choice, respects the stream language filter and tries up to three alternatives. Direct streams stay on direct sources. Pausing, seeking and leaving the app suspend the timer. Live TV retains its own reconnect behaviour.

Switching profiles refreshes Home, Continue Watching and the featured title, including the remaining time when two people are watching the same film.

## For you on Android

On phones and tablets, **For you** can use titles from your visible Home catalogues when TMDB recommendations are unavailable. This works without a key and with cached catalogues offline. New profiles see a mix of movies and series. Ratings, watch history and available genres help rank picks as you watch. The row appears when it has something to show.

## Offline downloads on Android

On phones and tablets, the episode list, movie page and Downloads show the download status. Look for the percentage while a transfer is in progress and the days left once it finishes. Expand a season in Downloads to check individual episodes.

Origins+ automatically deletes each offline movie or episode 30 days after the download finishes, even if you never watch it. Playing it again won't reset the timer. Older downloads use the file's last modification date, so copies already 30 days old can be removed the first time you open the update.

Cleanup works offline. If Android delays the background job, Origins+ also checks for expired downloads when you open the app and while it's running.

## Cloud sync

Sign in with the same Stremio account on each device. Once your account has a backup, you can restore it with the other devices off. No approval code or shared Wi-Fi is required.

- **Sync account with the cloud** restores profiles and preferences. With automatic sync enabled, changes made on any signed-in device travel both ways. Each profile keeps its own library, watch progress, Continue Watching dismissals, ratings, Live TV favourites, recent channels, guide order and supported preferences.
- A dismissed title stays hidden across devices until you watch or mark it again or a newer episode comes out. Open the updated app on a device that still has your dismissals to sync them for the first time.
- Edits trigger uploads. Rapid edits are grouped together. There is no periodic profile check while the app is open. Other devices catch up on sign-in, launch, resume or manual sync. A screen left open may show older information until then. Offline edits can take longer. Each device keeps its own active viewer, downloaded files, playback links, storage paths and local caches.
- **Sync IPTV** restores the encrypted provider login separately. The app checks the login with the provider before saving it and keeps the device’s channel filter. Removing the local login leaves the backup in place.

On Android phones and tablets, find both actions under **Settings → Account**. At sign-in, **Sync profiles and settings** starts on and **Sync IPTV** starts off. Leave profile sync enabled for two-way updates. If you skipped it, select **Sync account with the cloud** in Settings to turn it on. Turning on IPTV requests a single restore. To use either button later, install the update over your existing app and stay signed in.

On LG, Fire TV, Android TV and Mac, use **Settings → Profiles**. A locked main profile retains its access controls.

Anyone with access to the signed-in Stremio account can recover its backed-up data, including an IPTV login if one was backed up. Protect the account and only sign in on trusted devices. The encrypted backups and separate random factors use private Stremio library records. A Cloudflare service receives a random digest to help unlock each backup. The apps send it no Stremio login, IPTV credentials or profile data. Recovery needs access to both services.

The installers contain no accounts or provider details. Profile sync is automatic once enabled. Entering a login in Live TV saves it locally. If your provider changes, the account owner must refresh the encrypted backup before other devices can download the new login.

## Stream languages

On LG, Android TV, Fire TV and the local Mac build, open **Settings → Playback → Stream languages** to choose from 62 audio languages for movies and series. A fresh installation starts with all languages enabled.

- Press OK or click to tick individual languages. Use **All languages** to clear or select the whole list, Left or Right to page through it, and Back to save. Closing an empty list keeps your previous choices.
- Selected languages appear first when you reopen the list. On supported devices, language selections sync with the current profile.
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

Origins+ is an independent, unofficial fork of Stremio Origin for [LG webOS](https://github.com/stremio-origin/webos), [Samsung Tizen](https://github.com/stremio-origin/tizen), [Android TV](https://github.com/stremio-origin/androidtv) and [Android mobile](https://github.com/stremio-origin/android-phone). It is unaffiliated with Stremio. Changes include native Xtream Codes support, a TV guide, loading trivia and separate app identities.

See [webOS](webos/), [Samsung Tizen](tizen/), [Android TV](androidtv/) and [Android mobile](android-phone/) for platform code, credits and third-party notices. The corresponding source for each release is tagged with its version. [GPL-3.0](LICENSE).
