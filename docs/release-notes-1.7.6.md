# NUchat 1.7.6

### Added
- **Ignore types, as in HexChat.** `/ignore <mask> [types...]` hides only what you name: `PRIV` (private messages), `CHAN` (channel messages), `NOTI` (notices), `CTCP`, `INVI` (invitations), `DCC` or `ALL`. For example `/ignore *!*@* CTCP` ignores CTCP from everyone while leaving their messages and `/me` actions alone. With no types a mask is still ignored for everything, so existing ignore lists work as before.
- `/ignore` with no arguments lists each mask with its types. `/unignore <mask>` removes the entry and `/unignore <mask> <types>` takes only those types off it.
- CTCP ignore also stops the automatic VERSION, PING and TIME replies to that sender, and hides their CTCP requests and replies.
- The Ignore List dialog shows the types for each entry and has tick boxes for choosing them when you add a mask.
- **Reply to CTCP requests** (Preferences > Advanced, on by default). Turn it off and NUchat never answers CTCP VERSION, PING or TIME. The request is still shown in the server tab.
- Channel invitations now show in the server tab, unless the sender is ignored for `INVI`.
- Nix flake: `nix run github:lord3nd3r/NUchat` or `nix profile install github:lord3nd3r/NUchat`.

### Changed
- Ignore entries now carry types and are stored in `ignore/entries`. Your existing list is imported on first start.
- A full mask like `bob!user@host` must match the user and host. Before, any user named `bob` was ignored whatever the host.
- Your own lines (including ZNC echoes) and server messages are never ignored.
