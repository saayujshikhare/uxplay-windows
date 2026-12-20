```diff
+ 29 july 2026
+ new build system seems to be working great for both x64 and arm64.
+ I'd like to understand if it's possible for me to codesign uxplay-windows before making a new release
```

# FREE AirPlay to your Windows PC
Free as both in "freedom" and "free beer"!

## Installation
Download the latest version of uxplay-windows from [**releases**](https://github.com/leapbtw/uxplay-windows/releases/latest).

After installing, control uxplay-windows from its [tray icon](https://www.odu.edu/sites/default/files/documents/win10-system-tray.pdf)! Left-click the tray icon to show or hide the window, or right-click it for **Open dashboard**, **Settings**, and **Quit**. \
You can also set it to run automatically when your PC starts.

### Dashboard

Open the window from the tray icon. It uses a soft neumorphic style with dark mode by default.

- **Now playing:** shows the connected AirPlay device or Spotify device, the current song, volume, song progress, and a cover image. If the sender or Spotify does not provide usable cover art, the app looks the song up online (iTunes Search) and caches the image locally.
- **Controls:** pause/play, next, previous, rewind, fast forward, volume, and a seek bar. Spotify playback control needs Spotify Premium. AirPlay controls need a sender that supports DACP remote control (for example iPhone Music); metadata-only AirPlay senders show song info read-only.
- **Album and search:** when Spotify plays a track, its full album track list is loaded. Pick any track in the album to play it in album context; if loading fails, select **Reload album**. Use the search box to choose a new song directly from the dashboard; if no Spotify device is active, the app asks Spotify to use the first available device.
- **Theme:** select **Settings → Appearance → Light mode** to switch to the pale lavender light theme. The choice is saved.

### Speakers

**Settings → Speakers** sets two independent audio routes. Select **Apply speakers** after connecting new devices.

- **Windows default output → Automatic (Headphones):** finds a headphones/headset endpoint and makes it the Windows default when the app starts and when you apply settings.
- **UxPlay stream output → Automatic (Monitor Speaker):** starts UxPlay with `-as wasapisink device="<endpoint id>"` for the Monitor Speaker endpoint, so AirPlay audio plays on the monitor speakers while Windows uses the headphones.
- Both lists also let you pick a fixed device. For Windows you can choose **Do not change Windows default**; for UxPlay you can choose **Default output**. The app restarts UxPlay when the stream output changes.
- Devices are matched by friendly name: "Headphones", "Headset", "Earbuds", or "AirPods" for Windows, and "Monitor Speaker" or "Monitor" for UxPlay. If no matching device exists, Windows default is left unchanged and UxPlay uses its default output.
- Speaker routing needs Windows 10 or 11. It uses the undocumented `IPolicyConfig` Windows audio interface to change the default endpoint, so some audio drivers may refuse the change; the status line reports any error.
- The dashboard manages UxPlay's `-as`, `-md`, `-ca`, and `-dacp` options. Other options in `arguments.txt` still apply. Receiver session files live in `%APPDATA%\leapbtw\uxplay-windows\session`.

### Spotify setup

1. Create an app in the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) (development mode / Personal tier is enough for personal use).
2. Add the Redirect URI `http://127.0.0.1:8000/callback` exactly in the app settings and save.
3. In uxplay-windows open **Settings → Spotify**, paste the app's **Client ID** (no client secret is used), and select **Connect Spotify**. The browser signs in with OAuth 2.0 Authorization Code + PKCE and returns to a temporary listener on `127.0.0.1`; during PKCE sign-in Spotify accepts any loopback port as long as the `/callback` path matches the registered URI.
4. Development-mode notes: the app owner needs Spotify Premium; add your Spotify account under **User Management**; new apps are limited to a small number of users and certain Web API endpoints; refresh tokens expire after about 6 months. Playback controls (pause, skip, seek, volume) also require Spotify Premium.
5. The Client ID, refresh token, and the Client ID the token belongs to are saved in Windows settings (`QSettings`) on this PC. The access token is kept in memory only. Use **Sign out** to remove the saved refresh token.

### Update checker

uxplay-windows checks GitHub for a newer stable release shortly after it starts. The startup check is silent when no update exists or when you are offline.

- Select **Check for updates** in **Settings → Maintenance** or in the tray menu to check at any time. A dialog shows the result.
- When a newer release exists, the button changes to **Download update (v...)**. The startup check also shows a tray notification, while a manual check opens a dialog.
- Select **Download update** to open the GitHub release page in your browser. uxplay-windows does not download or run the installer for you.

## WIKI (FAQ / Troubleshooting / Help)
Please take a look at the [Wiki](https://github.com/leapbtw/uxplay-windows/wiki), it should contain everything you're looking for

> [!IMPORTANT]
> *Why is Windows Defender complaining during installation?*
> 
> ![alt text](https://raw.githubusercontent.com/leapbtw/uxplay-windows/refs/heads/x64/stuff/defender.png "defender")
>
> Just click on `More info` and it will let you install. It complains because the executable is not signed. If you don't trust this software you can always build it yourself! See below.
>
> If prompted by Windows Firewall, please **allow** uxplay-windows to ensure it functions properly.

<br>
<details>
<summary><strong>Building</strong></summary>

*How do I build this software myself?*
 
Please see [BUILDING.md](./docs/BUILDING.md)
<br>
</details>

<details>
<summary><strong>Advanced configuration</strong></summary>

<br>

UxPlay arguments are read from `arguments.txt`.

Configuration precedence:

1. `%ProgramData%\uxplay-windows\arguments.txt`
2. `%APPDATA%\leapbtw\uxplay-windows\arguments.txt`
3. built-in default: `-n uxplay-windows -nh`

The machine-wide file takes precedence when it exists, allowing administrators
to enforce a shared configuration. When it is absent, each user can maintain
their own configuration under `%APPDATA%`.

Environment variables are expanded when the app starts. For example:

```text
-n %COMPUTERNAME% -nh
```

</details>

<details>
<summary><strong>Debugging with uxplay.exe</strong></summary>

<br>

The portable ZIP and the installer include `uxplay.exe`, the console version of the UxPlay engine. Use it to test UxPlay options or read the engine output directly in a terminal. When `uxplay.exe` runs from the installed folder, it uses the included GStreamer files automatically.

`uxplay.exe` does not read `arguments.txt` or the settings from the app window. Pass the options directly on the command line.

Quit uxplay-windows from the tray icon before you start `uxplay.exe`, because both use the same AirPlay ports. Open a terminal in the folder that contains the bundled files (usually `C:\Program Files\uxplay-windows`) and run:

```powershell
.\uxplay.exe -h
.\uxplay.exe -v
.\uxplay.exe -n uxplay-windows -nh -d
```

</details>

<details>
<summary><strong>Local development (x64 and ARM64)</strong></summary>

<br>

After installing MSYS2, the complete local build is one PowerShell command:

```powershell
.\build.ps1 package -Architecture x64
.\build.ps1 package -Architecture arm64
```

Each command builds `uxplay-windows.exe` and the console `uxplay.exe`, verifies
the bundle, and produces a portable ZIP and MSI under `out\<architecture>\artifacts`.
See the [developer guide](./docs/DEVELOPERS-GUIDE.md) for prerequisites and
additional commands.

</details>

<details>
<summary><strong>TODO</strong></summary>

<br>

- ~~make an update checker~~
- ~~include uxplay.exe for debugging purposes~~
- ~~pass arguments from uxplay-windows.exe to uxplay~~ or maybe not

</details>

<details>
<summary><strong>Known Issues</strong></summary>

<br>

~~uxplay bugs out when waking PC from Sleep~~
~~you can fix this by killing uxplay-windows.exe and restarting Bonjour Service, and restarting uxplay.exe. Also restarting your PC might fix this.~~  \
Apparently moving from Bonjour PS to mDNSResponder fixed it? :)

- Sometimes just after connecting the iPhone to uxplay-windows, the stream appears but frozen. Reconnecting a second time fixes this. Probably an upstream issue maybe already fixed in the newer UxPlay version. I need to investigate further

</details>

## Reporting Issues
Please report issues related to the build system created with GitHub Actions in this repository. For issues related to other parts of this software, report them in their respective repositories.

## License
Please take a look at the [LICENSE](./docs/LICENSE.rtf).
