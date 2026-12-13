# Changelog

## 1.0.0

User notes: [docs/release/1.0.0-notes.md](docs/release/1.0.0-notes.md).

Hermit 1.0.0 is the first stable release.

### Changes

- Updates now offer stable releases only: Settings > General > **Include pre-releases** is off by
  default (`runtime\config\update-prereleases-on` turns it on; a 0.3.x `update-prereleases-off`
  marker is ignored). Turn it on for test versions.

### Features

- Setup and Settings > Developer: **Install Xcode for iOS development** (off by default) from the
  user's own Xcode `.xip`. hermitd checks it first (`POST /api/xcode/check`: a xar archive, Xcode
  26 or earlier by Apple's file name, free space on the runtime drive). A choice made before macOS
  is set up waits in `<instance config>\xcode-pending` and starts once the runtime is ready
  (`/api/xcode/install`, `/api/xcode/status`, `/api/xcode/cancel`). Root (`hermit-xcode-root.sh`,
  sent inline to `/bin/sh` under `env -i`) unpacks the .xip into a root-only stage, checks the
  whole bundle with `codesign --deep` there, runs xcodebuild's licence and first-launch steps from
  there, and moves Xcode into `/Applications` last. A .xip on another computer is refused, and a
  waiting choice is checked again when it starts. Cancel stops only that job's xip, copy and iOS
  platform download.
- Xcode from a `.dmg` or `.zip` (Manager drop-in) takes the same root path as a `.xip`: root's own
  copy of the file, the app copied into the root-only stage, Apple's signature, licence and first
  launch there, `/Applications` last. It no longer uses the macOS user's sudo or runs xcodebuild
  from `/Applications`. `hmt --xcode-install` goes through hermitd's Xcode check
  (`/api/xcode/install`) and refuses a .xip on another computer before it opens it.

### Fixes

- Keyboard: Volume Up and Volume Down work in macOS. QEMU's USB keyboard sent them on the
  keyboard page (0x80/0x81), which macOS ignores; the new `qemu-hid-consumer-volume.patch` gives
  it a second HID interface, Consumer Control, that sends Volume Increment/Decrement. The boot
  keyboard interface keeps its descriptors and reports. QEMU is re-pinned.
- Keyboard: a key held while macOS starts (setup's Cmd+R for Recovery) no longer stays held
  afterwards. QEMU's USB keyboard queued every repeat of a held key, so its queue filled and the
  release was dropped; `qemu-hid-held-keys.patch` queues a held key's down only once.

## 0.3.3

User notes: [docs/release/0.3.3-notes.md](docs/release/0.3.3-notes.md).

### Security

- Hermit's own privileged login (security review L-4.1/L-9.1): the hidden account `_hermit` (UID
  450-499, IsHidden, no usable password), SSH with Hermit's key only (`restrict,pty`, and an sshd
  `Match User _hermit` block allowing only public keys, checked with `sshd -t`), passwordless sudo
  for it alone (`/etc/sudoers.d/hermit`). Root commands run in a clean environment (`env -i`, root's
  HOME, `zsh -f`); root scripts come on stdin, never from the user's folders, and the steps that
  touch the user's files run as the user (review round 11, H-27.1, M-27.2). The first-boot setup
  makes it; an existing runtime gets it at its next start over the old way in
  (`hermit-privileged.sh`), and hermitd uses it only after it checked that it works. Every root
  command hermitd sends goes over it: guest setup, app installs, developer tools, Xcode's first
  launch, runtime profile, disk grow and shrink, password change, `hmt -u <other user>`, app launch
  (`launchctl asuser`), clock fix, shutdown and restart, and the first-boot setup's own root steps.
- New `[user] passwordlessSudo` (default true), also a switch on Settings > Interop: writes or
  removes `/etc/sudoers.d/wsm` (checked with `visudo`, one rename). Off is refused until the
  privileged login works, and the guest script removes the rule only over that login.
- `hmt-raise` requests (L-4.1/L-9.1): hermitd writes `raise.req` as root, over the privileged
  login, into `/var/run/hermit` (root:wheel, 755; the file 644, written whole and renamed).
  `hmt-raise` reads requests only from there and refuses a request folder or file that is not
  root's or is writable by group or others, so no other process of the macOS user can make it raise
  or close a window. `raise.out` stays in the user's cache folder, with the per-request nonce.

### Fixes

- Keyboard input (L-602): at every connect hermitd reads macOS's current input source (HIToolbox
  prefs, as the macOS user). While it is Unicode Hex Input, every character of the Windows layout
  is sent as Option + 4 hex digits, so non-U.S. layouts and dead keys type in Mac apps; with the
  U.S. source (the default) typing is unchanged. There is no automatic switch, because macOS undoes
  a source set from outside the session; the user guide describes the one-time step.
- `hmt.exe` embeds `hermit.manifest` (longPathAware, UTF-8 code page) like hermitd, HermitManager,
  hermitlaunch and hermitdbg; it had no manifest. A ctest checks every Hermit exe for it.
- Window streamer: `stop()` terminates both guest shells (the user's and the root shell) under
  `handle_mu_` (it read the handles without a lock while `quick()` could replace them), and no new
  shell starts after `stop()`. The wait for detached helpers at destruction is bounded (60 s):
  past it Hermit logs the count to `logs\runtime.log` and exits instead of freeing the streamer
  under them.
- Typing now reaches the Mac window that is in front on Windows when the app's windows are stacked
  exactly on top of each other in macOS (for example Terminal restoring saved windows). Hermit
  brings that window to the front with its helper `hmt-raise`, which needs a one-time
  Accessibility permission in macOS; without it, Hermit raises the app as before and shows a
  hint once. Switching quickly between two windows of the same app raises both.
- Close works for a Mac window stacked exactly under another window of the same app (L-604).
  Hermit closes that very window through its helper `hmt-raise`. Without the Accessibility
  permission for `hmt-raise`, Hermit raises the app and clicks the red button as before.

### Build

- `packaging\release-local.ps1`: `-ReimsSource`, `-InnoDir`, `-Strip` and `-Bash` have no
  machine-specific default any more; each is required and checked before `-OutDir` is created.
- The release workflow checks `Hermit-Setup-<version>.exe` itself. It installs the Setup exe for
  the runner's user into a temp folder, checks that it put exactly the zip's files there (plus
  `setup\user-path.ps1` and Inno's uninstaller), scans them for secrets and uninstalls it.
  Earlier releases skipped the installer check. `packaging/verify-release.ps1` takes the install
  folder as `-InstalledDir` and never runs the installer; on CI it fails without one.
- The release workflow's sign job accepts the `HERMIT_RELEASE_SIGNING_KEY` secret with CRs,
  padded or blank lines, or as base64 of the whole PEM (v0.3.2's job failed with "Could not read
  private key"). It checks the key with `openssl pkey` first and fails with "is not a valid PEM
  private key" without printing it.

## 0.3.2

User notes: [docs/release/0.3.2-notes.md](docs/release/0.3.2-notes.md).

### Features

- Update checks: at start and then once a day (or from Settings), Hermit reads the release list of
  github.com/xzZero/Hermit, pre-releases included by default, and offers a newer version with a
  tray notice and a banner (View notes, Install, Skip this version). Settings can turn the daily
  check and pre-releases off. No other data is sent; offline the check is silent.

### Security

- Updates install only on the user's click. `SHA256SUMS-<version>.txt` must carry a valid Ed25519
  signature (`SHA256SUMS-<version>.txt.sig`, made by the release workflow's `release-signing`
  job) from the release key built into Hermit, and the installer must match its checksum; else
  nothing runs and the download is deleted. The installer then runs interactively, started
  directly (no command shell). Silent automatic installs and the winget path are removed.

### Build

- `reims-ctl.exe` and `reims-util.exe` are built from their pinned sources on GitHub's runner,
  bit-identical across two builds and pinned by SHA-256, instead of being copied from WSM 0.2.6
  (L-810). `reims-ctl --version` now names the reims-vgpu commit it was built from, and Hermit
  checks the whole line. The GPU option ROM and kexts are reims-vgpu's own prebuilt files at the
  same commit (unchanged bytes). The release build no longer downloads anything from WSM.

## 0.3.1

User notes: [docs/release/0.3.1-notes.md](docs/release/0.3.1-notes.md).

### Build

- `qemu-usbdk-backend.patch` has neutral wording in its one code comment. The QEMU built with it
  is bit-identical to the 0.3.0 pin (two runner builds); only the patch's SHA-256 in
  `packaging/qemu-manifest.json` and the GPL source bundle change.

### Fixes

- Fullscreen restore near the screen's edges: a left edge at x 0 is pressed after a real pointer
  move, an edge left short by up to 40 points (Terminal's text rows) gets one more drag, drags the
  app stops short end after 400 ms still instead of 1.5 s, and a newer placement of the same
  window stops the one in progress (L-325).
- A second press within the Windows double-click time on the same covered window no longer ends
  the first press's hold; it follows the first at once.
- A Mac window that changes in macOS by more than 20 points without a drag of Hermit's own is
  logged, with the left button as last sent to macOS (L-610 diagnostics).
- Keyboard: F13-F24 reach macOS as themselves (L-601). QEMU's USB keyboard mapped F13-F15 to
  F17-F19 and dropped F16-F24 and Menu; the new `qemu-hid-fkeys.patch` corrects those 13 entries
  of its key table, and QEMU is re-pinned. The Menu key is sent as the PC Application key.
- Paths over MAX_PATH (260) work where the LongPathsEnabled policy is off (L-113): the WebDAV
  share, share checks, storage move and the export file use `\\?\` paths (`wsm::core::long_path`);
  `windows_to_guest` and `hmtpath` map `\\?\C:\...`. An export stages in a folder above a deep
  target; import into a folder too deep for tar and QEMU is refused.
- `--import` and `--import-in-place` leave a `needs-repair` marker in the instance's config
  folder; a successful repair (or unregister) removes it. While it is there, `/api/vm/start`
  answers 409 at once, so `hmt <command>` fails with the repair hint instead of a 10-minute wait.

## 0.3.0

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
