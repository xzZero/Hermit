<p align="center">
  <img src="assets/brand/hermit-banner.png" alt="Hermit: macOS apps in their own Windows windows" width="840">
</p>

Hermit runs macOS in a virtual machine on your Windows PC and shows each Mac app in its own window, next to your Windows apps. Mac apps get Start menu entries and taskbar buttons, share the clipboard with Windows and can open files from shared Windows folders. The `hmt` command runs macOS commands from a Windows terminal, in the style of WSL. Hermit does not include macOS: setup downloads it from Apple. Hermit is a fork of [WSM](https://github.com/mxhm11cr/WSM).

**Status: early release.** Expect rough edges. Please report problems at <https://github.com/xzZero/Hermit/issues>.

## Screenshots

<p align="center">
  <img src="assets/screenshots/hermit-manager.png" alt="The Hermit window on Windows, listing Mac apps such as Safari, App Store and Xcode" width="760">
</p>

<p align="center">
  <img src="assets/screenshots/hermit-calculator.png" alt="The macOS Calculator app in its own window on Windows" width="150">
</p>

The Hermit window (top) lists your Mac apps. Each Mac app, such as Calculator, opens in its own window on the Windows desktop.

## Features

- **Mac apps as Windows windows.** Each Mac app window is its own Windows window, with a taskbar button.
- **Start menu and taskbar.** Installed Mac apps get Start menu and desktop shortcuts. You can pin them to the taskbar.
- **Clipboard.** Text copy and paste works both ways. Text that Windows password managers mark as private stays on Windows.
- **Keyboard.** Ctrl acts as Command by default, or choose a Mac-style layout. Each modifier key can be remapped. F13 to F24 and the Menu key reach macOS.
- **Shared folders.** Windows folders appear in macOS under `~/Windows`. A `Hermit-share` folder is shared by default. Paths longer than 260 characters work, also when Windows' long-path setting is off.
- **Terminal.** `hmt` runs macOS commands from PowerShell or Command Prompt, or opens a macOS shell, like `wsl`. `hmt --integrate` adds a **Hermit (macOS)** Windows Terminal profile and an `ssh hermit` entry. `hmt` also converts paths and manages, exports, snapshots and resizes instances. `hmt --import-in-place` uses an existing VM folder where it is.
- **macOS versions.** macOS Tahoe is supported and is what the setup window installs. Sonoma and Sequoia can be installed with `hmt --install --version` and are experimental.
- **Developer tools.** `hmt --devtools` installs the Xcode Command Line Tools and MacPorts. `hmt --xcode-install` installs Xcode from Apple's `.xip`.
- **iOS Simulator (experimental).** The `hmt-sim` command in macOS drives the iOS Simulator once Xcode is installed.
- **USB devices (experimental).** iPhone, iPad, USB Bluetooth adapters and USB serial devices can be connected to macOS.
- **JTAG debugging (experimental).** OpenOCD and GDB work in macOS after `reset halt`.
- **Runs beside WSM.** Hermit uses its own names, folders and settings, so it can be installed next to WSM.

Inside macOS, Hermit needs one optional permission: Accessibility for its helper `hmt-raise`, so that typing reaches the right window when an app's windows are stacked exactly on top of each other. Turn it on once in System Settings > Privacy & Security > Accessibility; Hermit shows a hint the first time it is needed.

## Requirements

- Windows 10 or 11, x64. Hermit has been tested on Windows 10 22H2.
- A CPU with virtualization turned on in the firmware (Intel VT-x or AMD SVM), and the Windows features **Windows Hypervisor Platform** and **Virtual Machine Platform**. Setup checks this and tells you what to turn on.
- A GPU with a Vulkan driver.
- Free memory for macOS: it uses about 5 GB by default. Setup checks that Windows can give it this memory.
- Disk: about 40 GB free during setup, about 20 GB afterwards, plus space for your apps. An SSD is strongly recommended.
- Internet access for the macOS download (about 20 GB for Tahoe).

## Download and install

1. Open the [Releases page](https://github.com/xzZero/Hermit/releases) and download:
   - `Hermit-Setup-<version>.exe` (the installer), and
   - `SHA256SUMS-<version>.txt` (the checksums).
2. Check the download. In PowerShell, in the folder with the files:

   ```powershell
   (Get-FileHash .\Hermit-Setup-<version>.exe -Algorithm SHA256).Hash.ToLower()
   Get-Content .\SHA256SUMS-<version>.txt
   ```

   The hash must match the line for `Hermit-Setup-<version>.exe`. If it does not match, do not run the file.
3. Run the installer. It installs for your user only and does not need administrator rights.

The installer is **not code-signed** yet, so Windows SmartScreen may warn you:

- If SmartScreen says "Windows protected your PC", select **More info**. Check that the file name is the one you verified, then select **Run anyway**.
- If your browser blocks the download, keep it from the browser's downloads list.

Only run a file whose hash matches the published `SHA256SUMS` file.

## Quick start

1. Start **Hermit** from the Start menu. The setup window opens.
2. Check the requirements it shows, read Apple's licence, and select **Install**. Setup downloads macOS from Apple and installs it. This takes about 75 minutes on an SSD. You can keep using your PC.
3. When setup has finished, Mac apps appear in the Start menu. Open one, such as Safari or Calculator.
4. In PowerShell or Command Prompt, try `hmt sw_vers` to run a command in macOS, or `hmt` for a macOS shell. Run `hmt --integrate` to add a **Hermit (macOS)** profile to Windows Terminal.

Read the [user guide](docs/USER-GUIDE.md) for everything else: keyboard, shared folders, settings, USB, backups, uninstalling and troubleshooting.

## Known limitations

- The installer is unsigned, and there are no automatic updates. Install new versions by hand.
- Sonoma, Sequoia, the iOS Simulator, USB passthrough and JTAG debugging are experimental.
- Clipboard sharing is text only.
- macOS must use the U.S. input source, or some keys type the wrong characters.
- No GPU compute and no mirrored networking. macOS versions newer than Tahoe are not supported.
- Hermit needs a lot of memory and disk space, and a Vulkan GPU driver. Some GPUs are refused; Settings > Resources > Graphics lets you pick another GPU.

## Reporting bugs

Report bugs at <https://github.com/xzZero/Hermit/issues>. Please include:

- your Windows version, CPU, GPU and RAM,
- what you did, what you expected and what happened,
- a diagnostic report (Hermit Settings > Developer > Diagnostic report > Save).

Check the report for personal data before you attach it. Report security problems privately, as described in [SECURITY.md](SECURITY.md).

## Building from source

Needs Visual Studio 2022 Build Tools (C++ workload, Windows SDK), CMake 3.25 or newer and PowerShell. From the repository root:

```powershell
scripts/fetch-webview2.ps1
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

`scripts/fetch-webview2.ps1` downloads WebView2 SDK 1.0.4370.26 to `third_party/webview2` and checks its SHA-256. CI runs a subset of the headless tests; it cannot boot macOS. See [CONTRIBUTING.md](CONTRIBUTING.md), [SUPPORT.md](SUPPORT.md), [SECURITY.md](SECURITY.md) and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## Credit

Hermit is built on WSM by its author, mxhm11cr, and WSM contributors. WSM is licensed under Apache-2.0. Upstream is <https://github.com/mxhm11cr/WSM>. Hermit is not affiliated with or endorsed by the WSM project. See [NOTICE](NOTICE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

macOS is not included and is never redistributed by Hermit. During setup your PC downloads macOS directly from Apple. You are responsible for complying with Apple's licence. Hermit is not affiliated with, authorized by, sponsored by or endorsed by Apple Inc. or Microsoft Corporation. See [docs/LEGAL.md](docs/LEGAL.md).

## License

Original WSM and Hermit code and documentation: [Apache-2.0](LICENSE), unless a file states otherwise. Third-party components keep their own licenses: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Each release includes `Hermit-<version>-gpl-sources.zip` with the corresponding sources of the GPL, LGPL and MPL components. macOS, Apple, Windows and other names are trademarks of their owners; see [docs/LEGAL.md](docs/LEGAL.md).
