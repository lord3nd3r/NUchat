# NUchat

[![Donate - PayPal](https://img.shields.io/badge/Donate-PayPal-0070ba?style=for-the-badge&logo=paypal&logoColor=white)](https://3nd3r.net/paypal) [![Donate - Cash App](https://img.shields.io/badge/Donate-Cash%20App-00d632?style=for-the-badge&logo=cashapp&logoColor=white)](https://3nd3r.net/cashapp) [![Donate - Venmo](https://img.shields.io/badge/Donate-Venmo-008cff?style=for-the-badge&logo=venmo&logoColor=white)](https://3nd3r.net/venmo) [![Donate - BTC](https://img.shields.io/badge/Donate-BTC-f7931a?style=for-the-badge&logo=bitcoin&logoColor=white)](https://3nd3r.net/btc)

A modern, full-featured IRC client built with Qt 6 and QML — inspired by HexChat.

![Version](https://img.shields.io/badge/version-1.8.0-blue)
![License](https://img.shields.io/badge/license-GPL--3.0-green)
![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20macOS%20%7C%20FreeBSD-lightgrey)

See [CHANGELOG.md](CHANGELOG.md) for what's new in each release.

---

## Screenshot

![NUchat Screenshot](docs/screenshot.png)

The image is an earlier window. The current UI adds a menu bar, a topic bar (channel, modes, and topic), nick mode buttons, and a status bar with the lag meter. The picture was not replaced.

---

## Features

- **Multi-server** — connect to multiple networks simultaneously
- **SSL/TLS** on all connections with **per-network SASL** and **NickServ auto-identify**. SASL mechanisms: **PLAIN**, **EXTERNAL** and **SCRAM-SHA-256** (RFC 7677: the password never leaves the machine, and NUchat checks the server's signature so a server that does not know the password cannot pretend to). `AUTHENTICATE` payloads are split into 400-byte chunks both ways. A PEM client certificate and unencrypted key from Preferences are presented on the TLS handshake
- **IRCv3** — requests `server-time`, `multi-prefix`, `echo-message`, `account-notify`, `extended-join`, `away-notify`, and ZNC's `znc.in/self-message` when the server offers them. With `echo-message` your own lines are shown from the server's copy, so they carry the server's timestamp and appear once. Join lines show the user's services account, and away users are greyed out in the nick list (hover for the account and away message). After joining a channel (up to 500 users) NUchat asks the server `WHO` once, queued one channel at a time, to learn who is already away, and with ISUPPORT `WHOX` their accounts too. Those replies are not shown (Preferences > Advanced can turn this off). ISUPPORT `PREFIX`, `CHANTYPES`, `CHANMODES`, and `CASEMAPPING` (`ascii`, `rfc1459`, `strict-rfc1459`) drive channel detection, nick prefixes, and identity. Until 005 arrives the client assumes rfc1459 and the usual `#&` / `qaohv` defaults
- **Text encoding per network** — UTF-8 by default. A network can use a legacy charset (windows-1252, ISO-8859-1/2/15, windows-1251, KOI8-R, Shift_JIS, GB18030, Big5 and more where Qt has them) for what you send. Incoming text that is valid UTF-8 is always read as UTF-8, and anything else is read in the network's charset (windows-1252 on a UTF-8 network). Set it in the Network List or with `/CHARSET`
- **Notify list** — tells you when friends come online or go offline, on every network or on one. Uses the server's `MONITOR` list when it has one, otherwise asks with `ISON` every minute. Manage it with `/NOTIFY` or User > Notify List...
- **Identd** — optional ident server (RFC 1413), off by default, that answers only for NUchat's own connections. Settings > Identd Server or Preferences > Advanced; port 113 needs `setcap cap_net_bind_service` or a port forward (see [docs/MENUS.md](docs/MENUS.md))
- **Reconnect** — a connection that does not finish within 30 seconds is aborted. Auto-reconnect also starts when a connection is refused or a DNS or proxy lookup fails. It waits the configured delay, then doubles it after each later attempt, up to 15 minutes
- **25 built-in themes** — HexChat Dark, Monokai, Dracula, Nord, Gruvbox, Catppuccin, and more. Each theme object has 42 color properties. The theme named in the menu is **Rosé Pine**
- **mIRC color codes** — foreground and background (palette and hex), bold, italic, underline, and strikethrough. Input shortcuts insert color, bold, underline, italic, and reset. There is no strikethrough shortcut (`\x1E` is rendered when it is already in the text). Reverse video swaps the two colors
- **Clickable URLs** with inline image previews (off by default; enable under Preferences → URL Handlers). Fetches allow only http(s), block private and special-use addresses, check each redirect, and cap the on-disk cache at 100 MB
- **DCC file transfer** — send and receive with progress, ETA, and speed. Sends listen in `dcc/portLow`–`dcc/portHigh` (default 1024–5000). Offers to loopback, unspecified, link-local, and other non-unicast addresses are rejected. Private-LAN offers stay pending for a manual accept unless `dcc/allowPrivatePeers` is set. Receives use the configured proxy, or they are refused when that proxy cannot be applied. An active send is refused while a proxy is configured, because it listens for a direct connection. DCC CHAT works too (see below)
- **DCC CHAT** — `/DCC CHAT nick`, User > Direct Chat (DCC), or the nick menu offer a direct chat; it opens an `=nick` tab whose text goes straight to the peer, not through the IRC server. Incoming chat offers are never auto-accepted: a dialog (or `/DCC ACCEPT nick`, `/DCC CLOSE nick`) asks first. The address rules are the ones DCC SEND uses: loopback and non-unicast offers are refused, accepting connects through the configured proxy or fails closed, and offering is refused while a proxy is configured. Passive (reverse) DCC CHAT is not supported
- **Detach/attach tabs** — Window > Detach Tab (or Detach Tab on a sidebar tab's right-click menu) opens that buffer in its own window with its own input line; lines keep arriving there, and what you type runs as if typed in that tab. Attach Tab, the window's Attach button, or closing the window puts it back. Closing the tab (or its server) closes the window. The detached window has no nick list, topic bar, tab completion or input history, and image previews are not shown in it
- **Nick list** with multi-select (Ctrl+click, Shift+click) and mode buttons (Op, DeOp, Ban, Kick, Voice, DeVoice). Away users are greyed out on servers with `away-notify`
- **Tab nick-completion** with cycling
- **Input history** — Up/Down arrow keys recall previous messages
- **Paste flood protection** — confirmation dialog when a paste has more than three non-empty lines, including a paste that starts with `/`
- **Spell checker** — Hunspell. Dictionaries are searched in `DICPATH`, next to the application (`hunspell/` and `dictionaries/`), `/usr/share/hunspell`, `/usr/share/myspell`, `/usr/share/myspell/dicts`, `/usr/local/share/hunspell`, `/usr/local/share/myspell/dicts`, Homebrew paths on macOS (`/opt/homebrew/share/hunspell` and `/usr/local/share/hunspell`) plus `/Library/Spelling` and `~/Library/Spelling`, the LibreOffice wordbook under `ProgramFiles` on Windows, and the user data directory (`hunspell/`). `en_US` and `en-US` names both match.
- **Auto-focus input** — typing anywhere in the window goes to the input bar
- **Smart chat area** — auto-scroll, and a jump-to-bottom button labeled "New messages" when the view is scrolled up. Joining a channel inserts an "End of scrollback" line after the loaded log. There is no separate new-messages marker inside the buffer (`lastSeenIndex` is unused)
- **Collapsible event groups** — three or more consecutive joins, parts, or quits collapse into one clickable summary (`ui/collapseEvents`, on by default)
- **Lag meter** — visual PING/PONG RTT indicator in the status bar
- **Scrollback** — loads last 200 lines from logs when rejoining a channel
- **Channel logging** — an empty `log/directory` uses `~/.config/NUchat/NUchat/logs/` on Linux. Saving Preferences writes the Logging field, whose unset text is `~/.config/NUchat/logs`. Rotation is 10 MB and keeps `.log.1` through `.log.5`
- **Built-in commands and aliases** — see [docs/COMMANDS.md](docs/COMMANDS.md)
- **Services menus** — NickServ, ChanServ, OperServ, HostServ, MemoServ, BotServ, plus Channel Settings, Network Info, Channel Stats, and Oper Commands
- **Right-click context menus** on nicks and links
- **10 pre-configured networks** — Libera.Chat, OFTC, EFnet, DALnet, Undernet, Rizon, IRCnet, QuakeNet, Snoonet, and freenode (legacy)
- **Per-network identity** override (nick, username, real name)
- **Channel modes on join** — displays mode string when entering a channel
- **Dynamic title bar** — a channel tab is titled `NUchat: <channel> on <server> — <topic>`. The server tab title is `NUchat`
- **Preferences that take effect** — logging, DCC download directory and max size, URL handling, highlights, tray unread, and tab completion. These controls stay disabled because they are not applied: IPv6, identify-before-join, turning CAP off, the command character, HTML/JSON log format, the nick-completion popup, hanging indent, and taskbar flash
- **C++ plugin API**, **Python scripting**, and **Lua scripting** — a HexChat-style subset. Print hooks are stored and not called. Python `prnt` works; Lua `prnt` does not. See the scripting doc
- **Migrate from HexChat** — first-launch wizard imports your scripts, server list, and identity
- **ZNC bouncer** support
- **Proxy support** — SOCKS5 and HTTP CONNECT. SOCKS4 is refused (Qt has no SOCKS4 client). A proxy with no host or an invalid port is refused instead of connecting directly.
- **Desktop integration** — `.desktop` file, SVG icon, system tray, notifications, `make install` support

---

## Quick Start

### Dependencies

**Ubuntu/Debian:**
```
sudo apt install build-essential cmake pkg-config \
  qt6-base-dev qt6-declarative-dev \
  qml6-module-qtquick-controls qml6-module-qtquick-layouts \
  qml6-module-qtquick-templates \
  libgl1-mesa-dev \
  python3-dev liblua5.4-dev libhunspell-dev
```

Python, Lua, and Hunspell are optional. CMake disables the matching feature when the development files are missing. On current Debian and Ubuntu, Qt Quick Controls ships in `qt6-declarative-dev`; there is no separate `qt6-quickcontrols2-dev` package. `find_package(Python3)` uses whichever Python 3 development files it finds first, and the embedded interpreter is tied to that ABI.

**Fedora:**
```
sudo dnf install cmake gcc-c++ \
  qt6-qtbase-devel qt6-qtdeclarative-devel \
  mesa-libGL-devel
```

Qt Quick Controls ships in `qt6-qtdeclarative-devel`. On current Fedora, `qt6-qtquickcontrols2-devel` is a provide of that package, not a separate source package. Optional: `python3-devel`, `lua-devel`, `hunspell-devel`, and `qtkeychain-qt6-devel`.

**Arch:**
```
sudo pacman -S cmake qt6-base qt6-declarative
```

Qt Quick Controls is part of `qt6-declarative`. The old `qt6-quickcontrols2` package was merged into it. Optional: `python`, `lua`, `hunspell`, and `qtkeychain-qt6`.

**FreeBSD:**
```
pkg install cmake pkgconf qt6-base qt6-declarative python3 lua54 hunspell
```

Optional keychain package: `qtkeychain` (formerly `qtkeychain-qt6`).

**macOS:** `brew install lua hunspell`. The macOS CI job installs Qt 6.8.3 with aqtinstall (see the Windows/macOS notes below). QtKeychain is a separate Qt 6 build.

### Build & Run

```bash
git clone https://github.com/lord3nd3r/NUchat.git
cd NUchat
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
./src/nuchat
```

On Make and Ninja, omitting `-DCMAKE_BUILD_TYPE` also selects Release. Pass `Debug` for an unoptimized build. Visual Studio and Xcode are multi-config generators: they ignore `CMAKE_BUILD_TYPE` and take `--config Release` (or `Debug`) on the build command.

### Install (optional)

```bash
sudo make install
```

Uses GNUInstallDirs — installs binary, desktop file, icon, AppStream metadata, man page, and plugin/script directories. Uninstall with `sudo make uninstall`.

To build the `.deb`, AppImage or Flatpak yourself, see [Building the Linux packages locally](docs/RELEASING.md#building-the-linux-packages-locally).

### Nix / NixOS

NUchat can be built and run with [Nix flakes](https://wiki.nixos.org/wiki/Flakes):

```bash
nix run github:lord3nd3r/NUchat
```

Install it into your Nix profile:

```bash
nix profile install github:lord3nd3r/NUchat
```

Or add it as a flake input:

```nix
{
  inputs.nuchat.url = "github:lord3nd3r/NUchat";

  # packages = [ nuchat.packages.${system}.default ];
  # or overlays = [ nuchat.overlays.default ];  # then pkgs.nuchat
}
```

The flake builds NUchat 1.8.0 with Qt 6, Lua, Python, Hunspell, and QtKeychain, matching the official release feature set.

### Continuous integration


| Workflow | Qt | Tests |
|----------|----|-------|
| Linux (`ubuntu-latest`) | Distro Qt 6 packages | `ctest` |
| Linux ASan/UBSan | Distro Qt 6, Python disabled | `ctest` under AddressSanitizer and UndefinedBehaviorSanitizer |
| Windows (`windows-2022`) | Qt 6.5.3 via aqtinstall | `ctest -C Release` |
| macOS (`macos-15`) | Qt 6.8.3 via aqtinstall | `ctest` |
| FreeBSD (VM on `ubuntu-latest`) | pkg Qt 6 (`qt6-base`, `qt6-declarative`) | `ctest` |
| Linux packages (`deb`, `appimage`, `flatpak` jobs in the Linux workflow) | Distro Qt on `ubuntu-24.04` and `ubuntu-26.04` for the `.deb` files; Qt 6.8.3 via aqtinstall on `ubuntu-22.04` for the AppImage; KDE 6.10 runtime for the Flatpak | The `.deb` is installed with apt and the AppImage is started headless (`QT_QPA_PLATFORM=offscreen`). The Flatpak job may fail without failing the workflow. |
| Release (published release or `v*` tag) | The platform jobs above | Same `ctest` runs, then uploads the four zip assets and the Linux packages |

Windows stays on Qt 6.5.3 and `windows-2022` because newer MSVC standard-library headers removed an API that Qt 6.5.3 still uses. macOS stays on Qt 6.8.3 because that release's OpenGL find-module still references the AGL framework, which the Xcode 26 SDK removed.

Publishing a GitHub Release, or pushing a `v*` tag for a release that already exists, runs the Release workflow. It reuses the Linux, FreeBSD, macOS, and Windows jobs and uploads `nuchat-linux.zip`, `nuchat-freebsd.zip`, `nuchat-macos.zip`, and `nuchat-windows-installer.zip`, plus the `.deb`, the AppImage and (when it builds) the Flatpak bundle. See [Releasing](docs/RELEASING.md).

---

## Configuration

| Path | Purpose |
|------|---------|
| `~/.config/NUchat/NUchat.conf` | Settings (theme, window geometry, networks, identity). Password fields are blank when the OS keychain is in use |
| `~/.config/NUchat/NUchat/logs/` | Channel logs. Directory, enable, timestamps, private messages, and per-channel files follow Preferences. Rotated `.log.1`–`.log.5`. Control characters and mIRC codes stripped |
| `~/.config/NUchat/scripts/` | Python, Lua and JavaScript scripts (Preferences > Scripts can choose another folder) |
| `~/.cache/NUchat/NUchat/images/` | Cached inline image previews (Qt `CacheLocation` plus `/images`, organization and application both `NUchat`). The directory is trimmed to 100 MB |

### Passwords and the OS keychain

Server `PASS`, SASL, NickServ, ZNC, and proxy passwords are stored in the OS keychain (libsecret on Linux, Keychain on macOS, Credential Manager on Windows) through [QtKeychain](https://github.com/frankosterfeld/qtkeychain). On the first launch after upgrading, existing passwords are copied out of `NUchat.conf` and the copies in the file are cleared. Every other setting in that file is left as it was.

QtKeychain is optional at build time:

| Platform | Package |
|----------|---------|
| Debian / Ubuntu | `qtkeychain-qt6-dev` |
| Fedora | `qtkeychain-qt6-devel` |
| Arch | `qtkeychain-qt6` |
| FreeBSD | `qtkeychain` |
| macOS | QtKeychain built for Qt 6 (`brew` / a source build) |
| Windows | QtKeychain built for the same Qt 6 used to compile NUchat |

The official release binaries for all four platforms are built with QtKeychain. Configure with `-DNUCHAT_REQUIRE_KEYCHAIN=ON` to make a missing QtKeychain a configure error instead of a warning; the release workflows use it.

If CMake does not find Qt6Keychain, the build still succeeds and passwords stay in `NUchat.conf` as plaintext — the same place they lived in older versions. The CMake warning names the missing package. A keychain write that fails at runtime (no secret service, locked keychain, denied prompt) also leaves the plaintext value in `NUchat.conf`, so a failed migration cannot drop a saved password.

`/msg NickServ IDENTIFY` (and the same kind of command to ChanServ, OperServ, Q, X, and the other service bots: `AUTH`, `REGISTER`, `GHOST`, `SET PASSWORD`, …) is still sent to the server, but the password is replaced with `***` in the chat buffer, the channel log, and the raw log. `PASS`, SASL `AUTHENTICATE` payloads, and `OPER` passwords are redacted there too.

### Self-signed / untrusted SSL certificates

If your IRC server uses a self-signed certificate or one where the hostname doesn't match (common on self-hosted servers), you'll see an SSL error and the connection will be refused. To allow it:

1. Open **Settings → Preferences → Connection**
2. Check **"Accept self-signed / untrusted SSL certificates"**
3. Reconnect

The preference is global. When it is checked, the handshake continues for self-signed certificates, hostname mismatches, and untrusted issuer chains. Expired certificates and every other TLS error still abort the connection. The default is off, and then any TLS error aborts the connection.

Outbound IRC lines have CR, LF, and NUL removed before they are sent. Debug logs redact `PASS`, `OPER`, SASL `AUTHENTICATE` payloads, and NickServ `IDENTIFY`. Inline image fetches use the IRC proxy or they are skipped, and they do not follow a redirect onto a private or special-use address.

### Logging

Logs are written under the directory from Preferences (`log/directory`). A leading `~` is expanded. When that setting is empty, the logger uses Qt's application config location plus `/logs` (`~/.config/NUchat/NUchat/logs/<network>/<channel>.log`). The Logging page displays `~/.config/NUchat/logs` when the key is unset, and saving Preferences writes that field, so the first OK moves logs there unless you edit it. `log/enable` turns logging off. `log/privateMessages` skips queries when it is off; the server tab is still written. `log/perChannel` off folds every channel of a network into `messages.log`. `log/timestamps` off writes `[type] message` with no time prefix. The format combo is disabled. The logger always writes plain text and does not read a format key.

Each file rotates at 10 MB and keeps `.log.1` through `.log.5`. Lines strip C0 controls, ANSI escapes, and mIRC color codes so one message stays one line. Each line is flushed to the OS as it is written. Open log files are `fsync`'d every 2 seconds and on quit, not after every line, so logging never stalls the UI. New log files and directories are owner-only. A name of `.` or `..` stays inside the log directory. Trailing dots are removed so Windows stores the same path the logger opens.

## Downloads

Pre-built binaries and installers for **NUchat 1.8.0** are available on the [GitHub Releases page](https://github.com/lord3nd3r/NUchat/releases/tag/v1.8.0).

| Platform   | Archive                        | Approx. Size | Contents |
|------------|--------------------------------|--------------|----------|
| Linux      | `nuchat-linux.zip`             | 620 KiB      | Single `nuchat` executable (extract + `chmod +x ./nuchat`) |
| FreeBSD    | `nuchat-freebsd.zip`           | 528 KiB      | Single `nuchat` executable |
| macOS      | `nuchat-macos.zip`             | 54 MiB       | `nuchat-macos.dmg` — open the DMG and drag NUchat to Applications |
| Windows    | `nuchat-windows-installer.zip` | 20 MiB       | `NUchat_1.8.0_Windows_x64.exe` (NSIS installer) |

**Linux packages** (attached to the same release, not zipped). Each `.deb` depends on its Ubuntu release's own Python library, so pick the one for your release; on other distributions use the AppImage or the Flatpak:

| Package | File | Approx. Size | Runs on |
|---------|------|--------------|---------|
| Ubuntu 24.04 LTS | `nuchat-1.8.0-ubuntu24.04-amd64.deb` | 750 KiB | Ubuntu 24.04 and derivatives based on it (such as Linux Mint 22). Qt 6, Python 3.12, Lua, Hunspell and QtKeychain come from the distribution. |
| Ubuntu 26.04 LTS | `nuchat-1.8.0-ubuntu26.04-amd64.deb` | 810 KiB | Ubuntu 26.04 and newer releases that still ship Python 3.14. Dependencies come from the distribution. |
| AppImage | `NUchat-1.8.0-x86_64.AppImage` | 44 MiB | Most x86_64 distributions with glibc 2.35 or newer (Ubuntu 22.04 and later). Qt 6.8.3 is bundled. Python scripting is not included; Lua and JavaScript scripts work. |
| Flatpak | `NUchat-1.8.0-x86_64.flatpak` | 780 KiB | Any distribution with Flatpak. Pulls the KDE 6.10 runtime from Flathub on install. |

Install them with:

```bash
# .deb for your Ubuntu release (apt installs the dependencies)
sudo apt install ./nuchat-1.8.0-ubuntu24.04-amd64.deb

# AppImage
chmod +x NUchat-1.8.0-x86_64.AppImage
./NUchat-1.8.0-x86_64.AppImage

# Flatpak (single-file bundle; needs the Flathub remote for the runtime)
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user ./NUchat-1.8.0-x86_64.flatpak
flatpak run dev.nuchat.NUchat
```

In the Flatpak, settings live under `~/.var/app/dev.nuchat.NUchat/config/NUchat/`, DCC downloads can be saved to your Downloads folder, and the identd server cannot bind port 113.

**Direct download links** (or visit the [Releases page](https://github.com/lord3nd3r/NUchat/releases/tag/v1.8.0) for all assets and release notes):

- Linux: https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-linux.zip
- FreeBSD: https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-freebsd.zip
- macOS: https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-macos.zip
- Windows: https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-windows-installer.zip
- Ubuntu 24.04 (.deb): https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-1.8.0-ubuntu24.04-amd64.deb
- Ubuntu 26.04 (.deb): https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-1.8.0-ubuntu26.04-amd64.deb
- AppImage: https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/NUchat-1.8.0-x86_64.AppImage
- Flatpak: https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/NUchat-1.8.0-x86_64.flatpak

Older / CI builds are still available from the GitHub Actions artifacts if needed.

---

## Windows Build (for developers)

If you prefer to build locally on Windows:

**Local build steps (recommended for testing):**

1. Install **Visual Studio 2022** with the "Desktop development with C++" workload.
2. Download and install **Qt 6.8.x** for **MSVC 2022 64-bit** from [qt.io](https://www.qt.io/download-open-source) (open source version is fine). The Windows CI job is different: it installs Qt 6.5.3 on `windows-2022`, because a newer MSVC standard library no longer provides an API that Qt 6.5.3's headers use. Local builds should stay on 6.8.x.
3. Add the Qt bin directory to your PATH (e.g. `C:\Qt\6.8.3\msvc2022_64\bin`).
4. Open **Developer Command Prompt for VS 2022**.
5. In the project directory:
   ```cmd
   mkdir build && cd build
   cmake .. -A x64
   cmake --build . --config Release
   ```
6. The executable is `build\src\Release\nuchat.exe`.

To bundle the Qt DLLs, run `windeployqt --qmldir ..\qml --no-translations build\src\Release\nuchat.exe`.

**Note:** The Windows CI job passes `-DCMAKE_DISABLE_FIND_PACKAGE_Python3=ON`, so that build has no Python scripting. A local Windows build enables Python when the development libraries are found. Lua is enabled when Lua is found. A C++ plugin is loaded only when it embeds `Q_PLUGIN_METADATA` for `com.nuchat.PluginInterface` (see [docs/PLUGINS.md](docs/PLUGINS.md)). HexChat migration also works.

See `CMakeLists.txt` and `src/CMakeLists.txt` for the cross-platform setup. PRs welcome for improvements.



## Migrating from HexChat

If HexChat data is detected in `~/.config/hexchat/` on first launch, NUchat will offer to import:

| What | Source |
|------|--------|
| Python & Lua scripts | `~/.config/hexchat/addons/*.py` / `*.lua` |
| Server/network list | `~/.config/hexchat/servlist.conf` |
| Nick, username, realname | `~/.config/hexchat/hexchat.conf` |

You can also run the wizard later via **Settings → Preferences → Scripts → Open Migration Wizard**.

Existing scripts and networks in NUchat are never overwritten.

---

## Themes

25 themes available via **Settings > Themes** or the Next/Previous Theme menu items. Each theme object defines 42 color properties:

HexChat Dark (default), Monokai, Solarized Dark/Light, Dracula, Nord, Gruvbox Dark/Light, One Dark/Light, Catppuccin Mocha/Latte, Tokyo Night, Material Dark, Cyberpunk, Retro Green, Retro Amber, Zenburn, Ayu Dark, GitHub Dark, Midnight Blue, Rosé Pine, Everforest Dark, Ice, High Contrast

---

## Documentation

| Document | Contents |
|----------|----------|
| [Commands](docs/COMMANDS.md) | Built-in IRC commands and aliases |
| [Menus & Dialogs](docs/MENUS.md) | Menu bar reference, right-click menus, and dialog descriptions |
| [Scripting API](docs/SCRIPTING.md) | Python and Lua scripting reference (HexChat-compatible) |
| [Plugin API](docs/PLUGINS.md) | C++ plugin interface and build instructions |
| [Releasing](docs/RELEASING.md) | How the four release archives are built and uploaded |
| [Third-party notices](THIRD-PARTY.md) | Licenses for Qt, Python, Lua, Hunspell, and related notes |

---

## Project Structure

```
NUchat/
├── src/                    C++ backend
│   ├── main.cpp            Entry point
│   ├── IrcConnection.*     IRC protocol (QSslSocket, CAP LS 302, SASL)
│   ├── IRCConnectionManager.*  Multi-server management, command dispatch
│   ├── MessageModel.*      Chat messages, IRC→HTML, image embeds, nick colors
│   ├── Logger.*            Channel logging
│   ├── Version.h.in        Version header template. CMake writes Version.h from PROJECT_VERSION
│   └── ...                 ThemeManager, Settings, ScriptManager, PluginManager
├── qml/                    QML UI (21 files)
│   ├── main.qml            Main window (sidebar, chat, nick list, menus)
│   ├── ThemeManager.qml    25 built-in themes (42 color properties each)
│   ├── NetworkListDialog.qml  Network manager with drag-and-drop reorder
│   └── ...                 Dialogs (preferences, DCC, channel list, and others)
├── plugins/                C++ plugin directory
├── scripts/                Example Python, Lua, and JavaScript scripts
├── resources/              Icons, .desktop file, theme JSON
├── tests/                  Unit tests
└── docs/                   Extended documentation
```

---

## Plugins & Scripts

### C++ Plugins

Implement `PluginInterface` (see `src/PluginInterface.h`) as a `QObject` with `Q_PLUGIN_METADATA(IID "com.nuchat.PluginInterface")`, and compile it as a shared library. The loader skips any library whose embedded IID is not `com.nuchat.PluginInterface`. On startup NUchat scans, in order, a non-empty `plugin/directory` (a leading `~` expanded), `plugins/` next to the executable, `<build>/plugins` for an in-tree build, `${CMAKE_INSTALL_LIBDIR}/nuchat/plugins` after install (including `lib/<triplet>/nuchat/plugins`), and `~/.config/NUchat/plugins`. Preferences > Plugins sets that folder and lists, loads, unloads and reloads plugins. The sample `plugins/exampleplugin/` CMake file writes the library to `${CMAKE_BINARY_DIR}/plugins`. See [docs/PLUGINS.md](docs/PLUGINS.md).

### Python and Lua scripts

Place `.py` and `.lua` files in `~/.config/NUchat/scripts/` (or the folder set in Preferences > Scripts). Both engines load that directory on startup. **Scripts → Load Script...** loads a `.py` or `.lua` file from anywhere. See `scripts/example.py` and [docs/SCRIPTING.md](docs/SCRIPTING.md).

A separate JavaScript loader (`ScriptManager`) loads `*.js` from the in-tree `scripts/` directory on a dev build, `<prefix>/share/nuchat/scripts` after install, `scripts/` next to the executable, and `~/.config/NUchat/scripts/`. It is not the HexChat API. `scripts/hello.js` defines `onMessage` and is called for `PRIVMSG` and `NOTICE` text. See [docs/SCRIPTING.md](docs/SCRIPTING.md).

---

## TODO

### Planned Features

Nothing is planned right now. Ideas and requests are welcome in the [issue tracker](https://github.com/lord3nd3r/NUchat/issues).

Already in the client, and previously listed here: `.deb`, AppImage and Flatpak packages (see [Downloads](#downloads)), per-network auto-join (the Autojoin field in the Network List dialog), channel-list user counts, topics, search, and a minimum-user filter, size-based log rotation (`.log.1` through `.log.5`), and the Logging preferences for enable, directory, timestamps, private messages, and per-channel files.

---

## License

Licensed under the [GNU General Public License v3.0](LICENSE). Notes on Qt, Python, Lua, Hunspell, themes, and icons are in [THIRD-PARTY.md](THIRD-PARTY.md).
