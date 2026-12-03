# NUchat 1.8.0

Release since [1.7.6](https://github.com/lord3nd3r/NUchat/releases/tag/v1.7.6). Full notes are in [CHANGELOG.md](https://github.com/lord3nd3r/NUchat/blob/main/CHANGELOG.md).

This is the HexChat-parity release. Ignore types (`PRIV`, `CHAN`, `NOTI`, `CTCP`, `INVI`, `DCC`) shipped in [1.7.6](https://github.com/lord3nd3r/NUchat/releases/tag/v1.7.6). 1.8.0 adds the remaining pieces: a notify list, IRCv3 capabilities, WHO on join, SASL SCRAM-SHA-256, per-network text encoding, DCC CHAT, detachable tabs, an optional ident server, and the Preferences and Scripts work that had been sitting unfinished.

### Added

- **Notify list.** User > Notify List... adds and removes nicks and shows who is online. `/NOTIFY nick [network]` watches a nick on the network you are viewing, a named network, or every network (`*`). NUchat uses the server's `MONITOR` list when it advertises one (respecting its size limit) and polls with `ISON` every minute otherwise. "Notify: nick is online/offline on network" is shown in the server tab. Preferences > Notifications can raise a desktop notification when someone comes online (on by default).
- **IRCv3.** `echo-message`, `account-notify`, `extended-join` and `away-notify` are requested when the server offers them. With `echo-message`, your messages, actions and notices are shown from the server's echo (one copy, with the server's time) instead of a local copy, so `/NOTICE` is visible the same way a message is. Join lines add "(account: name)" when the user is logged in to services. Away users are greyed out in the nick list, and hovering a nick shows its account and away message.
- **WHO on join.** After you join a channel (up to 500 users) NUchat asks the server `WHO` once, queued one channel at a time, so users who were already away are greyed out right away, and on servers with `WHOX` their accounts are known too. Those replies are not shown. Preferences > Advanced can turn this off.
- **SASL SCRAM-SHA-256** (RFC 5802 / RFC 7677). Choose it as the network's SASL method in the Network List. The password is never sent: NUchat proves it knows it, and checks the server's signature in return, aborting if it does not match. Iteration counts below 4096 or absurdly high are refused. `AUTHENTICATE` payloads are split into 400-byte chunks both ways.
- **Per-network text encoding.** Encoding in the Network List (UTF-8 by default; windows-1252, ISO-8859-1/2/15, windows-1251, KOI8-R, Shift_JIS, GB18030, Big5 and others where Qt has them), and `/CHARSET` to show or change it for the current connection. Incoming text that is valid UTF-8 is read as UTF-8; anything else is read in the network's charset, so a UTF-8 network shows legacy text as windows-1252 instead of replacement characters. Outgoing text is written in the network's charset. The HexChat import keeps each network's charset.
- **DCC CHAT.** `/DCC CHAT nick`, User > Direct Chat (DCC) or the nick menu offers a direct chat, and it opens in an `=nick` tab whose text and `/me` go straight to the peer, not through the IRC server. Incoming offers show a dialog and are never auto-accepted (`/DCC ACCEPT nick` and `/DCC CLOSE nick` work too). The address rules are the ones DCC SEND uses: loopback and non-unicast offers are refused, accepting uses the configured proxy or fails closed, and offering is refused while a proxy is configured. Closing the tab ends the chat. Passive (reverse) DCC CHAT is not supported.
- **Detachable tabs.** Window > Detach Tab, or Detach Tab on a sidebar tab's right-click menu, opens that buffer in its own window with an input line; it keeps receiving lines, and what you type there runs as if typed in that tab. Attach Tab, the window's Attach button or closing the window puts it back, and closing the tab or its server closes the window. The detached window has no nick list, topic bar, tab completion or input history yet.
- **Ident server** (RFC 1413), off by default: Settings > Identd Server, or Preferences > Advanced with the port (default 113). It answers only for NUchat's own connections and only to the server each one goes to; every other query gets `NO-USER`. Port 113 needs privileges (`setcap cap_net_bind_service=+ep` or a port forward); a failure to listen says so.
- **Preferences > Plugins** lists the loaded plugins and can load a plugin file, and unload or reload the selected plugin. **Preferences > Scripts** lists the loaded Python, Lua and JavaScript scripts and can load, unload, reload and open them in your editor. The plugin and script folder fields now choose the folders NUchat loads from at the next start.
- **Scripts > Load Script** accepts Lua (`.lua`) as well as Python (`.py`). Reload All Scripts reloads Lua too.
- **Save Buffer** (File menu and the tab context menu) writes the open buffer to a text file you choose: one line per message with a date and time, IRC colors and formatting stripped.

### Changed

- Preferences > SASL / Auth no longer has a method list that was saved but never used (`auth/methodIndex`); it now says where SASL is set. The Network List offers only the mechanisms that work (None, PLAIN, EXTERNAL, SCRAM-SHA-256), so the ECDSA-NIST256P-CHALLENGE option is gone. The default NickServ command in Preferences now fills in networks you add.

### Fixed

- Our own CTCP requests, DCC offers and automatic CTCP replies relayed back by the server or by ZNC (`znc.in/self-message`) are no longer shown as if someone else sent them, and a relayed DCC offer of ours is no longer treated as an incoming one. A relayed `/msg NickServ IDENTIFY ...` has its password hidden like the local copy.
- Replies to a `/WHO` you type are shown in the server tab. Before, they were dropped.
- CAP capabilities are matched by name. Before, a capability was requested when its name appeared anywhere in the server's list.
- The notify list was sent to the server before it said whether it supports `MONITOR`, and servers without `MONITOR` never reported anyone. It now starts at the end of the MOTD and falls back to `ISON`.
- A script loaded from outside the scripts folder now reloads from where it came from. Script load, unload and error messages are shown in the open buffer instead of being dropped.
- ISO-8859-15 is decoded with a built-in table, so the euro sign is correct even when Qt has no ICU codecs.
- The ident server listens on IPv4 (and IPv6 on the same port when available), so an IPv4 query is answered on Windows too.

### Downloads

| Platform | Archive | Contents |
|----------|---------|----------|
| Linux | `nuchat-linux.zip` | `nuchat` |
| FreeBSD | `nuchat-freebsd.zip` | `nuchat` |
| macOS | `nuchat-macos.zip` | `nuchat-macos.dmg` |
| Windows | `nuchat-windows-installer.zip` | `NUchat_1.8.0_Windows_x64.exe` |

- https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-linux.zip
- https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-freebsd.zip
- https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-macos.zip
- https://github.com/lord3nd3r/NUchat/releases/download/v1.8.0/nuchat-windows-installer.zip
