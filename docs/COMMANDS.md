# NUchat IRC Commands

All commands are case-insensitive and prefixed with `/`. Unknown commands are forwarded to the server as raw IRC.

A line that starts with `//` is sent as a normal message with one slash removed, so `//hello` sends `/hello`. A first word that itself contains a slash, such as `/etc/passwd`, is also sent as text and is not treated as a command. Pasting more than three lines asks for confirmation even when the paste starts with `/`.

---

## General

| Command | Aliases | Description |
|---------|---------|-------------|
| `/JOIN` | `/J` | Join a channel (with optional key) |
| `/PART` | `/LEAVE`, `/P` | Leave a channel |
| `/NICK` | | Change nickname |
| `/MSG` | `/PRIVMSG`, `/M`, `/QUERY`, `/Q` | Send private message or open query tab |
| `/ME` | | Send a CTCP ACTION |
| `/QUIT` | `/DISCONNECT`, `/BYE` | Disconnect from server |
| `/AWAY` | | Set away message (no args to unset) |
| `/BACK` | | Remove away status |
| `/CHARSET` | | `/CHARSET` shows this connection's text encoding and the ones available. `/CHARSET <name>` (for example `latin1`, `windows-1251`, `KOI8-R`) changes it until the next reconnect. Set Encoding in the Network List to keep it |
| `/CLEAR` | | Clear message buffer |
| `/CLOSE` | | Part channel and close tab |
| `/CYCLE` | `/REJOIN` | Part and rejoin channel |
| `/RAW` | `/QUOTE` | Send raw IRC command |
| `/SAY` | | Send the rest of the line as a normal message, including text that starts with `/` |
| `/ECHO` | | Print text in the current buffer. Nothing is sent to the server |

## Information

| Command | Aliases | Description |
|---------|---------|-------------|
| `/WHOIS` | `/W`, `/WI` | WHOIS lookup |
| `/WHOWAS` | `/WW` | WHOWAS lookup |
| `/WHO` | | WHO query. Replies are shown in the server tab. The WHO NUchat sends by itself after joining a channel is not shown |
| `/NAMES` | | List channel names |
| `/USERHOST` | | Userhost lookup |
| `/LIST` | | Channel list |
| `/SYSINFO` | | Display system info (OS, CPU, RAM, GPU, uptime) |

## Channel Management

| Command | Aliases | Description |
|---------|---------|-------------|
| `/TOPIC` | `/T` | Get or set channel topic |
| `/MODE` | | Set or query channel/user modes |
| `/KICK` | | Kick user from channel |
| `/BAN` | `/B` | Ban user (auto-builds hostmask) |
| `/UNBAN` | | Remove ban |
| `/KB` | `/KICKBAN` | Kick and ban user |
| `/INVITE` | `/INV` | Invite user to channel |
| `/NOTICE` | | Send a notice |

## User Modes

| Command | Aliases | Description |
|---------|---------|-------------|
| `/OP` | | Give operator status (+o) |
| `/DEOP` | | Remove operator status (-o) |
| `/HALFOP` | `/HOP` | Give half-operator (+h) |
| `/DEHALFOP` | `/DEHOP` | Remove half-operator (-h) |
| `/VOICE` | `/V` | Give voice (+v) |
| `/DEVOICE` | | Remove voice (-v) |

## Services

| Command | Aliases | Description |
|---------|---------|-------------|
| `/NS` | `/NICKSERV` | Message NickServ. `IDENTIFY` / `AUTH` / `REGISTER` / `GHOST` passwords are not written to the chat buffer or channel logs |
| `/CS` | `/CHANSERV` | Message ChanServ |
| `/OS` | `/OPERSERV` | Message OperServ |
| `/HS` | `/HOSTSERV` | Message HostServ |
| `/MS` | `/MEMOSERV` | Message MemoServ |
| `/BS` | `/BOTSERV` | Message BotServ |
| `/HELPSERV` | | Message HelpServ |

## CTCP

| Command | Aliases | Description |
|---------|---------|-------------|
| `/CTCP` | | Send arbitrary CTCP message |
| `/SLAP` | | Slap someone with a large trout |

## Server Information

| Command | Aliases | Description |
|---------|---------|-------------|
| `/LINKS` | | List server links |
| `/LUSERS` | | Network statistics |
| `/MOTD` | | Display Message of the Day |
| `/ADMIN` | | Show admin info |
| `/STATS` | | Server statistics |
| `/TRACE` | | Trace route |
| `/VERSION` | | Server version |
| `/TIME` | | Server time |
| `/MAP` | | Server map |

## Operator Commands

| Command | Aliases | Description |
|---------|---------|-------------|
| `/OPER` | | Authenticate as IRC operator |
| `/KILL` | | Kill user (oper only) |
| `/GLINE` | | Global ban (oper only) |
| `/KLINE` | | Local ban (oper only) |
| `/ZLINE` | | IP ban (oper only) |
| `/DLINE` | | IP range ban (oper only) |
| `/WALLOPS` | | Send wallops message (oper only) |
| `/SQUIT` | | Split server link (oper only) |
| `/REHASH` | | Rehash server config (oper only) |

## Other

| Command | Aliases | Description |
|---------|---------|-------------|
| `/IGNORE [<mask> [types...]]` | | Add a mask to the ignore list, or list the masks and their types when given no arguments. See [Ignore types](#ignore-types) |
| `/UNIGNORE <mask> [types...]` | | Remove a mask from the ignore list, or only the given types from it |

### Ignore types

`/ignore <mask> [types...]` hides only the kinds of traffic you name. The types are case-insensitive and can be separated by spaces or commas. With no types the mask is ignored for everything (`ALL`), which is how `/ignore` always behaved.

| Type | Hides |
|------|-------|
| `PRIV` | Private messages, and `/me` in a query |
| `CHAN` | Channel messages, and `/me` in a channel |
| `NOTI` | Notices |
| `CTCP` | CTCP requests and replies (VERSION, PING, TIME and so on). NUchat also stops sending its automatic VERSION, PING and TIME replies to that sender |
| `INVI` | Channel invitations |
| `DCC` | DCC offers |
| `ALL` | Everything above |

A bare nick such as `bob` means `bob!*@*`. A mask is `nick!user@host`, where `*` matches any run of characters and `?` matches one character. Server messages and your own lines are never ignored.

`/me` actions count as messages (`PRIV` or `CHAN`), not CTCP, so `/ignore *!*@* CTCP` leaves them visible.

Adding a mask that is already on the list replaces its types: `/ignore bob CTCP` after `/ignore bob` leaves bob ignored for CTCP only. `/unignore bob CTCP` takes only CTCP off bob's entry, and `/unignore bob` removes the entry.

```
/ignore *!*@* CTCP           ignore CTCP from everyone
/ignore spammer PRIV NOTI    no private messages or notices from spammer
/ignore *!*@*.example.net    ignore everything from that domain
/unignore spammer NOTI       notices from spammer are allowed again
/ignore                      list masks and their types
```

To stop NUchat answering CTCP requests from everybody, turn off Preferences > Advanced > "Reply to CTCP requests". The request is still shown in the server tab.

## Client commands

These are handled inside NUchat. They are not IRC protocol commands.

| Command | Aliases | Description |
|---------|---------|-------------|
| `/SERVER` | `/NEWSERVER` | Connect to `<host> [port] [password]`. A port that starts with `+` turns TLS on (default port 6697). Otherwise the default port is 6667 and TLS is off. Nick, username, and real name come from saved settings. |
| `/TIMER` | | `/TIMER <seconds> <command or text>` runs once after the delay, on the server and channel that were active when the timer was set. A leading `/` runs a command; other text is sent as a message. Delays that do not fit in a timer (including values past about 24 days) are rejected. |
| `/LASTLOG` | | `/LASTLOG <text>` prints lines from the current buffer whose text contains that string, case-insensitive. At most the latest 100 matches are shown. |
| `/EXEC` | | `/EXEC [-o] <command>` runs the command in a shell (`/bin/sh -c` on Unix, `cmd /c` on Windows). Output is shown locally. `-o` sends up to 20 lines to the current channel instead. The process is killed after 15 seconds. |
| `/ALIAS` | | `/ALIAS` lists aliases. `/ALIAS <name> <expansion>` saves one. `$*` in the expansion is replaced with the arguments; if `$*` is absent, the arguments are appended. Names are stored in uppercase. Alias expansion stops after 5 nested aliases. |
| `/UNALIAS` | | `/UNALIAS <name>` removes a saved alias. |
| `/NOTIFY` | | `/NOTIFY` prints the notify list with each nick's network and whether it is online. `/NOTIFY <nick>[,<nick>...] [network]` watches the nicks on the network you are viewing, on the named network, or on every network with `*`. `/NOTIFY -<nick>[,<nick>...] [network]` stops watching (`*` for an every-network entry). Uses `MONITOR` when the server advertises it, otherwise `ISON` every 60 seconds. Online and offline changes are shown in the server tab. |
| `/DCC` | | `/DCC SEND <nick> <filepath>` offers a file to that nick. The send is refused while a proxy is configured. `/DCC CHAT <nick>` offers a direct chat and opens an `=nick` tab; `/DCC ACCEPT <nick>` accepts that nick's chat offer; `/DCC CLOSE <nick>` (or `/DCC DECLINE <nick>`) declines an offer or ends a chat. In an `=nick` tab the nick can be left out, text and `/me` go to the peer, and `/close` ends the chat. Offering is refused while a proxy is configured; passive (port 0) offers are not supported. |

## Formatting Shortcuts (mIRC)

These keyboard shortcuts insert mIRC control characters into the message input:

| Shortcut | Code | Effect |
|----------|------|--------|
| `Ctrl+K` | `\x03` | Color — follow with number (e.g. `Ctrl+K 4` for red) |
| `Ctrl+B` | `\x02` | Bold |
| `Ctrl+U` | `\x1F` | Underline |
| `Ctrl+I` | `\x1D` | Italic |
| `Ctrl+O` | `\x0F` | Reset all formatting |

Strikethrough (`\x1E`) is rendered. There is no shortcut that inserts it.

Application shortcuts (overridable under Preferences → Shortcuts, keys `shortcut/*`):

| Default | Action |
|---------|--------|
| `Ctrl+W` | Close tab |
| `Ctrl+PgUp` / `Ctrl+PgDown` | Previous / next tab |
| `Ctrl+J` | Join channel |
| `Ctrl+N` | Quick connect |
| `Ctrl+D` | Disconnect |
| `Ctrl+L` | Channel list |
| `Ctrl+R` | Raw log |
| `Ctrl+F` | Search |
| `Ctrl+P` | Preferences |
| `Ctrl+Shift+N` | Network list |
| `Ctrl+Shift+K` | Change nick |
| `Ctrl+Shift+A` | Toggle away |
| `Ctrl+Shift+S` | Scripts |
| `Ctrl+Shift+U` | URL grabber |

Up and Down recall input history. Tab cycles nick completion. Help → Keyboard Shortcuts prints this list into the current buffer.
