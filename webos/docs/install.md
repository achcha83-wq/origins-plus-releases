# Install Origins+ on an LG TV

Download the `tv.stremioorigin.iptv` IPK from the [latest release](https://github.com/achcha83-wq/origins-plus-releases/releases/latest). Use a computer on the same network as your TV.

1. **On the TV, open the LG Content Store**, search for **Developer Mode**, and install it.
2. **Open Developer Mode** and sign in with an LG developer account. It is free: you can make one on the [webOS TV developer site](https://webostv.developer.lge.com/).
3. **Turn Dev Mode Status on.** The TV restarts. Open Developer Mode again and **turn Key Server on**. It now shows the TV's **IP address** and a **passphrase**. Keep this screen open.
4. **On the computer, install [Device Manager for webOS](https://github.com/webosbrew/dev-manager-desktop/releases)** and open it.
5. **Add the TV:** choose **Add Device**, type the TV's IP address and the passphrase.
6. **Install the file:** choose the `.ipk` you downloaded and install it.
7. **On the TV, open Origins+** and sign in with your Stremio account.

## Good to know
- Developer Mode runs out after a while, and the apps installed this way are removed when it does. Open the Developer Mode app and press **Extend** to keep it on.
- To update, install the newer Origins+ IPK over your current installation using Device Manager.
