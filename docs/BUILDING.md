## Building from source

The x64 and ARM64 builds are fully automated by one GitHub Actions workflow.
Each run builds the GUI app (including the neumorphic dashboard, Spotify client,
AirPlay metadata monitor, and Windows speaker routing), the console `uxplay.exe`
engine, and the Bluetooth beacon. It also verifies the runtime bundle and
creates the portable ZIP and MSI. The dashboard needs no extra bundled DLLs
beyond Qt's image format plugins and the existing `dnssd.dll`.

1. [Fork the repository](https://github.com/leapbtw/uxplay-windows/fork).
2. Open the **Actions** tab.
3. Select **build uxplay-windows** and run it.
4. Download `uxplay-windows-x64` or `uxplay-windows-arm64`. Each download
   contains the portable ZIP and the MSI. Both include `uxplay.exe` for debugging.

For local development, see [DEVELOPERS-GUIDE.md](./DEVELOPERS-GUIDE.md).
