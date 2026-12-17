# Origins+ on Apple Silicon

This local macOS build uses the TV interface and the shared Mac AVFoundation player. The build applies the desktop changes to a temporary copy of the sources. It leaves the webOS and Android packages alone.

On the Mac with the existing native build tools, set ORIGIN_BUILD to the external toolchain directory. Put CMake 3.24 or newer and Ninja on PATH. Use a dedicated engine build directory because the engine build script resets its source checkout. The app links SDL2 statically and uses the local FFmpeg and FFprobe installations for compatible formats outside AVFoundation.

```sh
bash webos/tools/build-engine.sh mac
bash macos/build.sh
open "webos/build/desktop/Origins+.app"
```

Set MAC_BUILD_DIR to choose a different absolute build directory. The output is signed locally for this Mac. It is outside the GitHub release workflow and does not update itself. The private reporting service only recognizes the three published platforms, so this build disables report submission.

Use the mouse or arrow keys and Return. Esc or a right click takes you back. The green window control or F11 toggles full screen. Click Live TV on the sign-in screen to enter a provider. Enter the complete address including the scheme. Command-V pastes into the active text field. Choose Connect to save.

The account and settings live under `~/Library/Application Support/Origins+`. Provider credentials stay in the separate owner-only `xtream.json` in that directory. They are stored in plain text. Keep this directory private.

## Private profile sync

Paired Origins+ installations exchange encrypted profile records through the signed-in Stremio account. The app checks for updates at launch, on resume and during idle use. The sync action in Settings also requests a refresh. The profile list, supported per-profile preferences and secondary movie and series library changes use this channel. Each device keeps its own active profile, player configuration, Xtream login and channel filter.

A pairing uses the same private `profile-sync.key` in each installation's data directory. Its binary contents are the four bytes `OPK1`, the SHA-256 digest of the Stremio user ID and 32 random bytes. The file must belong to the app user with mode 0600. On webOS an initial transfer from the developer account can use mode 0640 and the app's group. The app claims that file on first launch. Builds with a built-in sync secret skip local pairing.

Keep the key out of packages, Git, logs and support reports. A fresh installation needs the original key and a matching login. Generating another key creates a separate set of encrypted entries. Losing every copy prevents recovery of the paired entries. The standard Stremio client does not interpret them as profiles.

## Live TV startup check

With FFmpeg and libx264 installed, run `python3 macos/tests/live_start.py "/path/to/Origins+.app"` from the repository root. Leave the test window alone during playback. It uses a temporary home, a generated test pattern and a local provider that counts connections. It checks selection before and during preview, a busy provider and a persistent failure.
