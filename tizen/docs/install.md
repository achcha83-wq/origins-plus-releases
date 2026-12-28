# Install Origins+ on a Samsung TV

Download the **Samsung TV .tpk** from [Origins+ downloads](https://github.com/achcha83-wq/origins-plus-releases).
The file is unsigned so it can be signed for your own TV. Check [compatibility](compatibility.md) first.

1. Install [Apps2Samsung](https://github.com/Apps2Samsung/Apps2Samsung) on a computer on the same network as the TV. Note the computer’s local IP address.
2. On the TV, open **Apps**, enter **12345** with the remote and enable **Developer Mode**. Enter the computer’s IP address, confirm and restart the TV.
3. In Apps2Samsung select your TV, choose the downloaded local **.tpk** file and select **Install**. Sign in to Samsung when prompted so the installer can create a [TV certificate](https://developer.samsung.com/smarttv/develop/tools/additional-tools/vscode/creating-certificates.html).
4. Open **Origins+** from Apps and sign in to your own Stremio account. To use Live TV, connect your own IPTV provider.

The computer can be switched off after installation. For updates, repeat step 3 with the new package and the same author certificate. Keep that certificate private. If Samsung reports an author mismatch, recover the previous certificate before trying again. Removing the app deletes its local data.
