# Hermit user guide

Hermit runs macOS in a virtual machine on Windows and shows each Mac app in its own Windows window. This guide covers installing Hermit, using Mac apps, the `hmt` command, settings and troubleshooting.

Some features are marked experimental: they may not work on every PC.

## Contents

- [Install and first setup](#install-and-first-setup)
- [Using Mac apps](#using-mac-apps)
- [Keyboard](#keyboard)
- [The hmt command line](#the-hmt-command-line)
- [File sharing](#file-sharing)
- [Settings](#settings)
- [USB devices](#usb-devices)
- [Proxy](#proxy)
- [Updates](#updates)
- [Backup, export and snapshots](#backup-export-and-snapshots)
- [Uninstall](#uninstall)
- [Known limits](#known-limits)
- [Troubleshooting](#troubleshooting)
- [Privacy](#privacy)

## Install and first setup

### Install Hermit

1. Download `Hermit-Setup-<version>.exe` and `SHA256SUMS-<version>.txt` from the [Releases page](https://github.com/xzZero/Hermit/releases).
2. Check the hash in PowerShell. It must match the line for the installer in `SHA256SUMS-<version>.txt`:

   ```powershell
   (Get-FileHash .\Hermit-Setup-<version>.exe -Algorithm SHA256).Hash.ToLower()
   ```

3. Run the installer. If SmartScreen says "Windows protected your PC", select **More info**, then **Run anyway**. The installer is not code-signed yet, so this warning is expected. Run it only if the hash matched.

The installer installs Hermit for your user only. It needs no administrator rights. The programs go to `%LOCALAPPDATA%\Programs\Hermit`, and the `bin` folder is added to your user PATH, so `hmt` works in new terminals.

### Before setup

Setup checks your PC and tells you what to fix:

- **Virtualization.** Turn on Intel VT-x or AMD SVM in the firmware (BIOS/UEFI). In Windows, turn on the features **Windows Hypervisor Platform** and **Virtual Machine Platform**, then restart.
- **GPU.** A GPU with a Vulkan driver is needed. Install the latest driver from your GPU maker if setup reports no Vulkan.
- **Memory.** macOS gets about 5 GB of memory (4 GB on PCs with 10 GB of RAM or less). Windows must be able to give it this memory. Close large programs if setup reports too little memory.
- **Disk.** Setup shows the space it needs. For macOS Tahoe this is about 40 GB during setup and about 20 GB afterwards. An SSD is strongly recommended. Setup warns you if the location is on a hard disk or USB drive.

### Run setup

1. Start **Hermit** from the Start menu. The setup window opens.
2. Optional: select **Choose storage location…** to keep macOS on another drive. Hermit then uses a `Hermit-Runtime` folder there. The location must be a folder on a local drive, not the root of a drive.
3. Read Apple's macOS Software License Agreement (<https://www.apple.com/legal/sla/>). By selecting **Install** you accept it.
4. Select **Install**.

Setup downloads macOS Tahoe directly from Apple (about 20 GB) and installs it. Hermit never ships or redistributes macOS. Setup takes about 75 minutes on an SSD, or longer on a hard disk or USB drive. You can keep using your PC. Keep it plugged in and awake.

If setup fails, select **Save diagnostic report** on the failure screen and see [Troubleshooting](#troubleshooting).

### Other macOS versions (experimental)

The setup window always installs macOS Tahoe. Sonoma and Sequoia are experimental. To list the versions and install one from a terminal:

```
hmt --list --online
hmt --install --version sequoia --name sequoia --accept-license
```

`--name` is needed once an instance exists. `--accept-license` accepts Apple's macOS licence.

## Using Mac apps

- **Start an app.** Open it from the Start menu or from its desktop shortcut. If macOS is not running, Hermit starts it first; the first app then takes longer to open.
- **Shortcuts.** Each installed Mac app gets a shortcut with its own name in the Start menu and on the desktop. If a Windows app already has that name, the shortcut is called `<App> (macOS)`.
- **Pins.** Mac apps can be pinned to the taskbar and to Start like Windows apps. Each app groups under its own taskbar button.
- **Windows.** Each Mac app window is a separate Windows window. Move, resize, minimize and close it as usual. Settings > Appearance > Mac app size sets the scale (Auto, or 100% to 250%).
- **Install apps.** Install Mac apps in macOS as usual, for example from the App Store, a `.dmg` or a `.pkg`. Their shortcuts appear in Windows.
- **Clipboard.** Copy text in Windows and paste it in a Mac app, and the other way round. Only text is shared, not images or files. Text that a password manager marks as private stays on Windows. Turn sharing off in Settings > General > Share the clipboard with Mac apps.
- **Hermit icon.** The Hermit icon in the notification area stays while Hermit runs. Use it to open Hermit or to quit.
- **Memory.** macOS keeps running when you close the last Mac app. Turn on Settings > General > Free memory when idle to shut macOS down 10 minutes after the last Mac app closes.

## Keyboard

### macOS input source

In macOS, use the **U.S.** input source (the default) or **Unicode Hex Input** (System Settings > Keyboard > Input Sources). Hermit sends keys as a U.S. keyboard would. With another input source, some keys type the wrong characters. Your Windows keyboard layout can stay as it is. To type accented and other non-U.S. characters, see [Typing accented and other non-U.S. characters](#typing-accented-and-other-non-us-characters).

### Modifier keys

Choose a layout in Settings > Keyboard:

| Windows key | Windows style (default) | Mac layout |
| --- | --- | --- |
| Ctrl | Command | Control |
| Windows key | Control | Command |
| Alt | Option | Option |
| Caps Lock | Caps Lock | Caps Lock |

- With the default, Ctrl+C, Ctrl+V and other Ctrl shortcuts work in Mac apps as Command shortcuts.
- You can remap each of Left/Right Ctrl, Left/Right Windows key, Left/Right Alt and Caps Lock to Command, Control, Option, Caps Lock, Escape or nothing. At least one key must send Command.
- With the Mac layout, **Ctrl shortcuts as Command** makes Ctrl+C, V, X, Z, A, S, F, W, T, N and Q send Command.
- **Send Windows shortcuts to macOS** sends Alt+Tab, Win+Tab, Win+D and the Windows key to macOS. Win+L always locks Windows.
- Scroll direction can be Windows or Natural.

### AltGr

On keyboards with AltGr (for example German or French), AltGr characters that a U.S. keyboard also has, such as `@`, `{` or `\`, work in Mac apps: Hermit sends the U.S. key that types the character. This works while Right Alt is set to Option (the default). Other AltGr characters, such as `€`, `µ` or `²`, need Unicode Hex Input in macOS (next section).

### Typing accented and other non-U.S. characters

With the U.S. input source, macOS types only what a U.S. keyboard has. To type every character of your Windows keyboard layout (for example German `ö`, `ß` and `€`, French `é` and `ç`, or accents made with dead keys such as `´` then `e`), switch macOS to the **Unicode Hex Input** source once:

1. In macOS, open System Settings > Keyboard, and under Text Input > Input Sources click **Edit**.
2. Click **+**, search for "Unicode", choose **Unicode Hex Input** and click **Add**.
3. Remove **U.S.** from the list (select it and click **-**), or switch to Unicode Hex Input in the input menu in the menu bar.

Hermit checks the input source each time it connects to macOS; restart macOS once (`hmt --shutdown`, then open a Mac app) so it picks up the change. With Unicode Hex Input, Hermit types each character of your Windows layout that a U.S. keyboard does not have as Option plus its four-digit hex code, which macOS turns into that character; other keys, shortcuts and the keypad work as before. macOS keeps the input source across restarts. To go back, add U.S. again and remove Unicode Hex Input.

### Function keys and the Menu key

- F13 to F24 reach macOS as the same keys. macOS has no keys beyond F20, and it uses F14 and F15 for screen brightness, as with any PC keyboard.
- Print Screen arrives in macOS as F13, Scroll Lock as F14 and Pause as F15, as with a PC keyboard on a Mac.
- The Menu key opens the context menu in Mac apps.
- Mute works. macOS does not act on Volume Up and Volume Down from Hermit's keyboard.

## The hmt command line

`hmt` works like `wsl`: it runs a command in macOS, or opens a macOS shell. Run `hmt --help` for the full list.

### Terminals

- **PowerShell or Command Prompt.** The installer puts `hmt` on your user PATH. Open a new terminal after installing, then type `hmt` for a macOS shell or `hmt <command>` to run one command. Windows paths in arguments to `--cd` work, for example `hmt --cd C:\Hermit-share ls`.
- **Windows Terminal.** Run `hmt --integrate` once. It adds a **Hermit (macOS)** profile to Windows Terminal, which opens a macOS shell. It also adds `Host hermit` (and `hermit-<name>` for other instances) to `%USERPROFILE%\.ssh\config`, so `ssh hermit` works. Hermit writes its own Windows Terminal fragment file and never edits Windows Terminal's `settings.json`. `hmt --integrate --remove` removes both.
- **The Mac Terminal app.** You can also open Terminal from the Start menu like any other Mac app. It runs in its own window.

### Run commands

| Command | What it does |
| --- | --- |
| `hmt` | Open an interactive macOS login shell. |
| `hmt <command> [args]` | Run a command in macOS, for example `hmt sw_vers`. |
| `hmt -e <command>` | Run the command without the macOS shell interpreting it. |
| `hmt --cd <dir> <command>` | Start in `<dir>` (a Windows path, a macOS path or `~`). |
| `hmt -u <name> <command>` | Run as another macOS user. |
| `hmt -- <words>` | Treat every following word as part of the command. |
| `hmt --path [-u\|-w\|-m] <path>` | Convert a path: `-u` Windows to macOS (default), `-w` macOS to Windows, `-m` macOS to Windows with forward slashes. |

### Status and control

| Command | What it does |
| --- | --- |
| `hmt --status` | Show the state of macOS, the SSH port and forwarded ports. |
| `hmt --version` | Show the Hermit version. |
| `hmt --shutdown` | Shut macOS down and stop the runtime. |
| `hmt --terminate` | Stop the runtime at once, without a macOS shutdown. Unsaved work in Mac apps is lost. |
| `hmt --quit` | Shut macOS down and quit Hermit on Windows. |
| `hmt --integrate` | Add a Windows Terminal profile and SSH config entries (`ssh hermit`). `--integrate --remove` removes them. |
| `hmt --enable-file-access` | Open the macOS setting that lets `hmt` read your shared folders (see [File sharing](#file-sharing)). |

### Instances

An instance is one macOS installation. The first one is called `hermit-default`.

| Command | What it does |
| --- | --- |
| `hmt --list [-v]` | List the instances (`*` marks the default). `-v` adds state and macOS version. |
| `hmt --list --online` | List the macOS versions that can be installed. |
| `hmt --list --usb` | List the USB devices that can be given to macOS. |
| `hmt --install [--version <macOS>] [--name <name>] --accept-license` | Install macOS without the setup window (default: Tahoe). |
| `hmt --set-default <name>` | Make an instance the default. No macOS may be running. |
| `hmt --clone <name> <new name>` | Copy a stopped instance. |
| `hmt --unregister <name>` | Delete a stopped instance and its disk. |
| `hmt --repair <name>` | Set up Hermit's macOS account in an instance again. |

### Resources and storage

| Command | What it does |
| --- | --- |
| `hmt --set-resources [--memory <size>] [--cpus <n>] [--restart]` | Change memory (such as `6G` or `6144M`) and CPU cores. Without `--restart` the change applies at the next start. |
| `hmt --resize-disk <size> [--restart]` | Make the disk larger (such as `160G` or `1T`). A disk cannot be made smaller. |
| `hmt --move-storage <folder>` | Move all instances to another folder. macOS must be stopped. Then `--delete-old` frees the old copy after macOS has started from the new one. `--resume` and `--rollback` continue or undo an interrupted move. |

### Developer tools

| Command | What it does |
| --- | --- |
| `hmt --devtools --accept-license` | Install the Xcode Command Line Tools and MacPorts in macOS. This accepts Apple's Command Line Tools licence. |
| `hmt --xcode-install <Xcode.xip> --accept-license` | Install Xcode from Apple's `.xip`, with its iOS platform. An Xcode that runs only on Apple silicon is refused. |
| `hmt --keychain-import <file>` | Import a signing identity (`.p12`, `.pfx`) or a provisioning profile (`.mobileprovision`) into macOS. |
| `hmt --keychain-unlock` | Unlock the macOS login keychain for `codesign` over `hmt`. |

Without the command line, choose **Install Xcode for iOS development** during setup or in Settings > Developer, and pick the Xcode `.xip` you downloaded from developer.apple.com. Hermit checks it first (Xcode 26 or earlier, Apple's file name, enough free space), then installs it in the background with the iOS Simulator. Cancel stops it.

In macOS, `hmt-sim` drives the iOS Simulator (experimental) once Xcode is installed. Run `hmt hmt-sim` without arguments to see its commands. JTAG debugging with OpenOCD and GDB in macOS is also experimental: start each session with `reset halt`. Halting a running ESP32-S3 resets the chip.

## File sharing

- **Default share.** Hermit shares a `Hermit-share` folder read-write. If your PC has an `H:` drive, the folder is `H:\Hermit-share`. Otherwise it is at the root of the drive that holds Hermit's data folder. Settings > Storage > Shared folders shows the exact path.
- **In macOS**, shared folders are in `~/Windows/<name>`, under `/Volumes/<name>` and in Finder under **Windows**. A shared drive is named by its letter, for example `C`.
- **Add a share.** In Settings > Storage > Shared folders, select **Add folder…** or **Share a whole drive…**. A whole drive is shared read-only at first. Each share can be read-only, read-write or off. Hermit asks you to confirm before it makes a whole drive or a sensitive folder writable.
- **Drag and drop.** Drag files from File Explorer onto a Mac app to open them. Files outside a shared folder are copied into macOS.
- **Paths.** On Windows, `hmt --path` converts paths. In macOS, `hmtpath` does the same, like `wslpath`:

  ```
  hmtpath -w /Volumes/Hermit-share/notes.txt
  ```

- **Long paths.** Paths longer than 260 characters work, also when Windows' long-path setting is off (the default). This covers deep files in a shared folder (for example in `node_modules`), `hmt --cd` and `hmtpath`. Both also take `\\?\C:\...` paths.
- **File access for `hmt`.** macOS blocks remote logins from reading shared folders until you allow it. Run `hmt --enable-file-access`, or in macOS open System Settings > Privacy & Security > Full Disk Access, select **+**, press Cmd+Shift+G, enter `/usr/libexec/sshd-keygen-wrapper`, select **Open** and turn it on. This lets any SSH login to the Mac read all of its files. Only this PC can log in, with Hermit's key.

## Settings

Open Hermit from the Start menu or the notification-area icon. The pages are:

| Page | What you can change |
| --- | --- |
| General | Sleep or shut down macOS, Start with Windows, clipboard sharing, Free memory when idle. |
| Appearance | Theme, style, accent colour, Mac app size. |
| Keyboard | Layout, key remapping, shortcut options, scroll direction. |
| Network | Localhost forwarding, ports not to forward, proxy. |
| Ports | Manual port forwarding rules, and the list of automatically forwarded ports. |
| Storage | Storage location and **Move…**, disk size, largest disk size, **Free up space**, shared folders, file access. |
| Resources | Memory, CPU cores, GPU (Graphics). |
| Interop | Open Windows apps from macOS, the allowed apps, Windows apps on the macOS PATH, default macOS user, passwordless sudo for the macOS user. |
| Devices | USB devices (experimental). |
| macOS instances | The installed instances and macOS versions, the runtime password. |
| Developer | Diagnostic report, Repair the runtime, `.hermitconfig`. |
| About | The Hermit version. |

Each setting shows when it applies: at once, or at the next start of macOS.

Some settings are also stored in `%USERPROFILE%\.hermitconfig`, like `.wslconfig`. You can edit it by hand; Settings > Developer > `.hermitconfig` > **Open file** opens it. Hermit reads it again when you come back to the Settings window. Unknown keys are reported and ignored.

## USB devices

USB passthrough is experimental. You can give these devices to macOS: iPhone, iPad, a separate USB Bluetooth adapter, and USB serial devices (USB-serial adapters, ESP32 boards). Hubs, keyboards, mice, disks and network adapters are never listed.

1. Plug the device in.
2. Open Settings > Devices and select **Refresh**.
3. Select **Connect** next to the device. Windows cannot use the device while it is connected to macOS. Select **Disconnect** to give it back.

`hmt --list --usb` lists the devices; connecting is done in Settings.

A device may need a WinUSB driver, or UsbDk. UsbDk is optional and not included with Hermit. If it is installed, Hermit uses it; otherwise Hermit uses WinUSB. macOS works with Apple-compatible (Broadcom) Bluetooth adapters. AirDrop and iPhone Mirroring are not available.

## Proxy

Settings > Network > Proxy sets the proxy for the `hmt` command and for macOS:

- **Automatic** (default) uses the proxy set in Windows.
- **Manual** uses the server and bypass list you enter.
- **Off** uses no proxy.

A proxy that runs on this PC is reached from macOS as `10.0.2.2`; Hermit rewrites `localhost` addresses for you. A change applies to `hmt` at once and to macOS at its next start.

## Updates

Once a day Hermit checks Hermit's releases on GitHub (Settings > General > **Check for updates automatically**) and shows a new version in the Manager. It installs an update only when you click Install. Updates offer stable releases only; turn on Settings > General > **Include pre-releases** to be offered test versions too.

To update by hand:

1. Download the new installer and `SHA256SUMS` file from the [Releases page](https://github.com/xzZero/Hermit/releases) and check the hash.
2. Shut macOS down (Settings > General > **Shut down**, or `hmt --shutdown`). The installer refuses to update while macOS runs.
3. Run the new installer. Your macOS runtime, installed Mac apps, passwords and settings are kept.

Watch the repository's releases on GitHub to hear about new versions.

## Backup, export and snapshots

These commands need the instance to be stopped (`hmt --shutdown`).

| Command | What it does |
| --- | --- |
| `hmt --snapshot <name>` | List the snapshots of an instance. |
| `hmt --snapshot <name> <snapshot>` | Take a snapshot (disk and UEFI settings). Snapshot names use `a`–`z`, `0`–`9` and `-`. |
| `hmt --restore <name> <snapshot>` | Put the instance back to a snapshot. |
| `hmt --snapshot-delete <name> <snapshot>` | Delete a snapshot. |
| `hmt --export <name> <file.tar>` | Write the whole instance to a tar file. |
| `hmt --import <name> <file.tar> [<dir>]` | Add an exported instance, then run `hmt --repair <name>`. |
| `hmt --import-in-place <name> <dir>` | Register an instance whose files are already in `<dir>`, then run `hmt --repair <name>`. |

An imported instance needs `hmt --repair <name>` once before other commands. Until then, starting macOS in it stops at once with a message that says so. Exports can be saved to and imported from deep folders, but Hermit refuses to import *into* a folder whose path is too long for macOS to run from.

Example:

```
hmt --shutdown
hmt --snapshot hermit-default before-update
hmt --export hermit-default D:\Backup\hermit-default.tar
```

Snapshots live inside the instance's disk. They do not protect against a lost or damaged disk; use an export for that.

**Keep exports private.** An export holds the whole macOS disk, including your macOS account, your files and the auto-login password (obfuscated, not encrypted), plus host paths and the MAC address.

### Use an existing VM folder

If another WSM-based app already made a macOS VM, Hermit can use its folder where it is, without copying the disk. The folder must hold `vm.toml` and `disk.qcow2`.

1. Quit the other app. Never let two apps start the same VM folder.
2. Back up the VM first, for example with a snapshot in the other app.
3. Open `vm.toml` in the folder. Its first line, such as `name = "my-mac"`, is the instance name to use below.
4. Register the folder:

   ```
   hmt --import-in-place my-mac D:\VMs\my-mac
   ```

5. Set up Hermit's macOS account in it. This starts macOS and takes about 10 minutes. Until it is done, starting macOS in this instance stops at once with a message that asks for this repair.

   ```
   hmt --repair my-mac
   ```

6. To make it the instance that apps and `hmt` use: `hmt --set-default my-mac`.

`hmt --list -v` may show the macOS version as `unknown` for such an instance. `hmt --unregister my-mac` only removes it from Hermit: the folder and its disk are kept.

## Uninstall

1. Shut macOS down and quit Hermit: `hmt --quit`.
2. Optional: remove the Windows Terminal profile and SSH entries: `hmt --integrate --remove`.
3. Uninstall **Hermit** in Windows Settings > Apps.

The uninstaller removes the programs, the `bin` folder from your PATH, the Start with Windows entry and Hermit's file type entries. It keeps your user data:

- the macOS disk and its instances (in `%LOCALAPPDATA%\Programs\Hermit\runtime`, or in the `Hermit-Runtime` folder you chose),
- Hermit's settings (`runtime\config`) and logs (`logs`) in `%LOCALAPPDATA%\Programs\Hermit`,
- `%USERPROFILE%\.hermitconfig`,
- the `Hermit-share` folder and its files,
- the Start menu and desktop shortcuts of Mac apps.

Delete these yourself if you do not need them. The macOS disk can be larger than 40 GB.

## Known limits

- **Admin rights in macOS.** By default, Hermit's macOS user can run admin commands (`sudo`) without a password, so any app you run in macOS can act as admin inside macOS. Treat apps you install there like apps on your PC. To stop this, turn off Settings > Interop > **Passwordless sudo for the macOS user** (`[user] passwordlessSudo = false` in `.hermitconfig`). `sudo` in a Mac Terminal then asks for the runtime password (Settings > macOS instances). Hermit's own work (setup, `hmt -u root`, app installs, developer tools, shutdown) uses a separate hidden Hermit login that only Hermit's key on your PC can use, so it keeps working. A macOS set up with Hermit 0.3.2 or earlier gets this login at its first start with 0.3.3. Until it has it, the switch stays on and shows "Needs one repair"; if that stays after a start, run `hmt --repair <name>` once.

## Troubleshooting

### Logs

Logs are in the `logs` folder of Hermit's data folder, normally `%LOCALAPPDATA%\Programs\Hermit\logs`:

| File | Contents |
| --- | --- |
| `provision.log` | Setup |
| `runtime.log` | The background service |
| `window-stream.log` | Mac app windows |
| `port-forward.log` | Port forwarding |
| `<instance>-qemu.log`, `<instance>-serial.log` | The virtual machine |

### Diagnostic report

Settings > Developer > Diagnostic report > **Save** writes `Hermit-diagnostics-<time>.txt` to your desktop. If setup fails, the failure screen has **Save diagnostic report**.

The report holds your PC's memory, CPU and GPU details, the instance's configuration, the ends of the logs, the list of Mac apps and images of the setup screens. Your user name and user profile path are replaced with `<redacted>`. Other paths and names are not removed. Read the report before you share it.

### Host check

`hermitdbg doctor` (in Hermit's `bin` folder) checks virtualization and the GPU and prints the result.

### Common problems

- **Setup says virtualization is not available.** Turn on VT-x or SVM in the firmware and the Windows features Windows Hypervisor Platform and Virtual Machine Platform. If they are on, run `bcdedit /set hypervisorlaunchtype auto` in an administrator terminal and restart.
- **Not enough memory.** Close large programs, or lower the memory in Settings > Resources.
- **The GPU is refused.** Pick another GPU in Settings > Resources > Graphics, for example the integrated one.
- **Keys type the wrong characters.** Set macOS to the U.S. input source.
- **`hmt` cannot read a shared folder.** Turn on file access (see [File sharing](#file-sharing)).
- **macOS is broken.** Settings > Developer > **Repair the runtime** reinstalls the macOS runtime. Files in the shared folder are kept.

### Report a bug

Report bugs at <https://github.com/xzZero/Hermit/issues>. Include your Windows version, CPU, GPU and RAM, the steps, and a diagnostic report you have checked for personal data. Report security problems privately, as described in [SECURITY.md](../SECURITY.md).

## Privacy

- Hermit sends no telemetry.
- Network use: setup downloads macOS from Apple. `hmt --devtools` downloads MacPorts packages from GitHub, checked against pinned hashes. Mac apps use the network as they would on a Mac.
- During macOS setup, Hermit leaves Apple's analytics sharing options turned off.
- Diagnostic reports stay on your PC until you share them.
- Exports hold your whole macOS disk. Keep them private.
- macOS is licensed by Apple. See [LEGAL.md](LEGAL.md).
