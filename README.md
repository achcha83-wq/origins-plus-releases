<p align="center"><img src="androidtv/androidtv/app/src/main/res/drawable-xhdpi/banner.png" width="320" alt="Origins+"></p>

# Origins+

Watch your Stremio add-ons and browse live TV with your own Xtream Codes account. Origins+ includes a programme guide, channel search, favourites, and trivia about the movie or episode while it loads.

## Download 1.2.13

| Device | Installer | Setup |
| --- | --- | --- |
| LG TV with webOS | [LG webOS IPK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.13/tv.stremioorigin.iptv_1.2.13_arm.ipk) | [LG instructions](webos/docs/install.md) |
| Android TV, Fire TV or Fire TV Stick | [TV APK](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.13/Origins-Plus-1.2.13-Android-TV.apk) | [TV instructions](androidtv/docs/install.md) |
| Android phone or tablet, 64-bit ARM | [Mobile APK · arm64-v8a](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.13/Origins-Plus-1.2.13-Mobile-arm64-v8a.apk) | [Mobile instructions](android-phone/docs/install.md) |
| Android phone or tablet, 32-bit ARM | [Mobile APK · armeabi-v7a](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.13/Origins-Plus-1.2.13-Mobile-armeabi-v7a.apk) | [Mobile instructions](android-phone/docs/install.md) |

[Latest release](https://github.com/achcha83-wq/origins-plus-releases/releases/latest) · [SHA-256 checksums](https://github.com/achcha83-wq/origins-plus-releases/releases/download/v1.2.13/Origins-Plus-1.2.13-SHA256.txt)

## First launch

A new installation starts without accounts, profiles, personal settings, playlists or subscriptions. Sign in with your own Stremio account. For IPTV, open **Live TV** and enter the server URL, username and password from your provider. Guide coverage depends on the provider.

**All channels** is the default. To limit the guide on one device, choose **Channels → UK + Greece** in the Xtream Codes setup and select **Connect**. Other devices keep their own choice.

The app stores IPTV credentials in a separate local file on your device. Use **Remove account** to clear it. Keep your device data private and leave credentials, login codes and personal screenshots out of public issues.

## Updates and source

Install the newer package for the same platform over your existing copy to keep its local settings. New builds appear on [Releases](https://github.com/achcha83-wq/origins-plus-releases/releases). You choose when to install them.

Origins+ is an independent, unofficial fork of Stremio Origin for [LG webOS](https://github.com/stremio-origin/webos), [Android TV](https://github.com/stremio-origin/androidtv) and [Android mobile](https://github.com/stremio-origin/android-phone). It is unaffiliated with Stremio. Changes include native Xtream Codes support, a TV guide, loading trivia and separate app identities.

See [webOS](webos/), [Android TV](androidtv/) and [Android mobile](android-phone/) for platform code, credits and third-party notices. The corresponding source for each release is tagged with its version. [GPL-3.0](LICENSE).
