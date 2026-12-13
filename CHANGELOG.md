# Changelog

## 0.3.1 (unreleased)

User notes: [docs/release/0.3.1-notes.md](docs/release/0.3.1-notes.md).

### Fixes

- Keyboard: F13-F15 and F17-F19 reach macOS as themselves. QEMU's USB keyboard reported
  F13-F15 as F17-F19 and dropped F16-F19; each key now goes as the QEMU key code that lands on
  its own USB key. The Menu key is sent as the PC Application key instead of being dropped
  (L-601). F16 and F20-F24 cannot be sent through QEMU's USB keyboard and are not sent.

## 0.3.0 (unreleased)

First Hermit release: a fork of WSM 0.2.6 that runs macOS in QEMU with WHPX and shows Mac apps
in their own Windows windows. User notes: [docs/release/0.3.0-notes.md](docs/release/0.3.0-notes.md).

### Features

- Runs beside WSM with its own names, folders and ports: `hermitd.exe`, `HermitManager.exe`,
  `hermitlaunch.exe`, `hermitdbg.exe`; API port 17621, WebDAV 17622, SSH 2422; default macOS
  instance `hermit-default`; `HERMIT_ROOT`.
- `hmt.exe`, a WSL-style command line on the user PATH: run macOS commands in the matching
  folder, `--cd`, `--status`, `--shutdown`, `--terminate`, `--version`; `hmt --help` lists the rest.
- Path mapping with `hmtpath`, `/Volumes/<share>` links and guest helpers set up from Windows.
- Localhost port forwarding from macOS to Windows, with excluded ports and manual port rules.
- Interop from macOS: `code` and `explorer.exe`; `HERMITENV` and the Windows PATH append.
- `hmt --integrate`: a Windows Terminal profile and a VS Code Remote-SSH host (`ssh hermit`).
- Settings in `%USERPROFILE%\.hermitconfig` and in the Settings window; a boot command in
  `/etc/hermit.conf` inside macOS.
- macOS instances: list, set the default, export, import and unregister.
- macOS Tahoe 26, Sequoia 15 and Sonoma 14.
- Storage move, disk grow, and memory and CPU changes, from `hmt` or Settings.
- Developer tools: the Xcode Command Line Tools and MacPorts, Xcode install, codesign keychain
  import, Git credentials shared from Windows, and the iOS Simulator through `hmt-sim`.
- USB passthrough; JTAG debugging with OpenOCD and GDB (experimental).
- GPU fallback, NVIDIA Pascal (GTX 10-series) support and a GPU choice in Settings.

### Security

- Every local API route needs a per-install bearer token, stored with DPAPI; macOS is kept off
  the host API.
- One shared folder (`Hermit-share`) by default; whole drives only by opt-in, with a prompt before
  read-write; `C:` is never shared automatically.
- WebDAV never serves Hermit's own folders, tokens or keys, also through junctions.
- Interop runs only a Microsoft-signed VS Code and Explorer, on checked paths.
- File access for `hmt` is a switch the user turns on in macOS; Hermit never writes the macOS
  privacy database.
