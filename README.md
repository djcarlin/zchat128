# ZChat 128

An IRC client for **CP/M 3.0 on the Commodore 128**. It runs on the C128's Z80 in the 80-column
mode and talks to the network through an **Ultimate II+** cartridge. Chat history lives in the REU.

![ZChat 128 in #c128 (emulator): a mention, an action, joins, a nick change and a quit; an unread channel and a private message waiting in the status bar](docs/zchat128.png)

![The one-page help in the green color scheme (emulator), switched with /set color green](docs/zchat128-help.png)

- One server, up to 8 windows (server, channels, private queries), with unread `*` and mention/private message `!` markers
- 4,096 lines of scrollback shared by all windows, kept in the REU (banks 8-15, 512 KB)
- Instant window switching: with a 64K VDC, the spare video memory keeps all 8 windows ready. A 16K VDC has
  all 8 windows too, but keeps only 2 ready; switching to the others redraws them from the REU (a short pause)
- A title bar with your nick, the active window's topic and a live clock; timestamps from the Ultimate's real-time clock
- Nick completion (Tab), input history, per-window drafts, line editing, a beep on mentions and private messages
- Word wrap with irssi-style indented continuation rows
- Settings edited inside the client and saved to `ZCHAT.CFG`, or one profile per network; four color schemes
  (cyan, green, amber, gray)
- Automatic reconnect (10/30/60 s) and keepalive, nickname fallback (`nick_`, `nick2`, `nick3`)
- CTCP VERSION, TIME, CLIENTINFO, PING and ACTION

## Where to chat

Two Commodore channels you can join. Enter them with `/set server`, `/set port` and `/set channels`:

| Channel | Server | Port |
|---|---|---|
| #c-64 | open.ircnet.net (IRCnet) | 6667 |
| #c64friends | irc.libera.chat (Libera.Chat) | 6667 |

## What you need

| | |
|---|---|
| Computer | Commodore 128 or 128D with an 80-column (RGBI) monitor |
| Operating system | Commodore CP/M 3.0: the **28 May 1987** system disk, **BIOS-R6** (1993) or **ZPM3**. Tested on real C128s with the 1987 system disk and with BIOS-R6 + ZPM3, and with all three in the emulator |
| Cartridge | **1541 Ultimate II+** with the **Command Interface** and **REU (1 MB or more)** enabled and the network connected. Tested with firmware 3.15a. The original Ultimate II and II+L should work but are untested |

ZChat leaves REU banks 0-7 to CP/M's `M:` RAM disk and uses banks 8-15 itself.

**New to CP/M on the C128?** The C128's Z80 runs CP/M 3.0 (also called CP/M Plus) from a boot disk. ZChat
works with three versions of it, all in the [Zimmers C128 CP/M archive](https://www.zimmers.net/anonftp/pub/cpm/sys/c128/):

- **The 28 May 1987 system disk:** Commodore's last official release
  ([`system/`](https://www.zimmers.net/anonftp/pub/cpm/sys/c128/system/), `28may87-1.d64.gz`).
- **BIOS-R6:** a 1993 community update by Randy Winchester of Commodore's BIOS, the C128-specific part of
  CP/M (screen, keyboard, disks), with bug fixes and extra features
  ([`patches/`](https://www.zimmers.net/anonftp/pub/cpm/sys/c128/patches/), `bios-r62.lbr`).
- **ZPM3:** Simeon Cran's faster replacement for CP/M's core (the BDOS), written in Z80 code and compatible
  with existing programs. It runs on Commodore's BIOS
  ([`system/`](https://www.zimmers.net/anonftp/pub/cpm/sys/c128/system/), `Commodore_ZPM_System.d81.gz`;
  more in [John Elliott's BDOS page](https://seasip.info/Cpm/dosses.html)).

## Install

The easiest way: mount `bin/zchat128.d81` (a 1581 disk with only ZCHAT.COM on it) as a second drive on the
Ultimate, set to unit 9, next to your CP/M boot disk in drive 8 (an image or a real 1541, 1571 or 1581). Boot
CP/M in 80-column mode, then either run it from there or copy it to your boot disk once:

```
B:ZCHAT
PIP A:=B:ZCHAT.COM
```

Or put `bin/ZCHAT.COM` straight onto a D81 boot disk image with the included tool
(`python3 tools/d81.py my-cpm.d81 p bin/ZCHAT.COM`), or any CP/M disk tool, and type `ZCHAT`.

## Quick start

With no arguments ZChat loads `ZCHAT.CFG`. The first time there is none, so it starts offline with the
defaults: irc.libera.chat, port 6667, channel #c64friends, and no nick. Set your nick, save, and connect:

```
/set nick MYNICK
/save
/connect
```

To join more channels, add `/set channels #c64friends,#c128` before `/save`.

**Other networks.** Each network can have its own profile. Set it up and save it under a name of up to
8 letters or digits, then start ZChat with that name next time:

```
/set server open.ircnet.net
/set channels #c-64
/save IRCNET
```

`ZCHAT IRCNET` then loads `IRCNET.CFG`, and plain `ZCHAT` still loads `ZCHAT.CFG`. `ZCHAT NEWNAME` for a
profile that does not exist yet starts offline with your usual nick and asks for the server and channels.

You can also start straight into a session: `ZCHAT irc.libera.chat 6667 MYNICK #c64friends`.

## Using it

Row 0 is the title bar (your nick, the active window's topic, the time), rows 1-21 show the chat,
row 22 is the status bar with every window (`[1:#c64friends]` is the active one, `*` unread, `!` mention or private message), and
row 23 is your input line.

| Keys | |
|---|---|
| F5 / F7 | previous / next window |
| SHIFT + F5 / F7 | previous / next window with unread messages (else the next window) |
| F1 / F3 | page back / forward through history; Esc returns to the newest messages |
| Tab | complete a nickname (press again for the next match) |
| ← → (the separate arrow keys), CRSR ⇔ and SHIFT+CRSR ⇔ | cursor left / right |
| CTRL+← / → | start / end of the line |
| ↑ ↓ (the separate arrow keys), CTRL+P / CTRL+N | previous / next line you typed |
| INST/DEL, CTRL+G, CTRL+U | delete left, delete under the cursor, clear the line |
| CTRL+C | quit |

The keys follow Commodore's CP/M key table, so the CRSR ⇕ key (which sends the same code shifted or not)
is not used. If you changed the table with KEYFIG, or your BIOS has its own (BIOS-R6), ZChat sets the
cursor, arrow and function keys and CONTROL+G to Commodore's codes while it runs and puts yours back when
it quits. Letters and other keys are not touched.

| Commands | |
|---|---|
| `/connect [host [port]]`, `/server`, `/reconnect`, `/disconnect` | connect, switch server, reconnect, go offline |
| `/settings`, `/set server/port/nick/channels/timestamps value`, `/save [NAME]` | show, change and save the profile (as NAME.CFG) |
| `/set color cyan/green/amber/gray` (or `/set color` to step through them) | color scheme: light cyan, light green, amber (the default) or light gray on black |
| `/join #chan`, `/part [reason]`, `/close` | join or switch to a channel, leave it, close a window |
| `/query nick [text]`, `/msg target text`, `/notice target text`, `/me action` | private chat and messages |
| `/nick name`, `/topic [text]`, `/names`, `/whois nick`, `/away [text]` | the usual IRC commands |
| `/win 0-7`, `/windows`, `/back`, `/forward`, `/last`, `/clear` | windows and history |
| `/status`, `/raw line` (or `/quote`), `/help`, `/quit [reason]` | diagnostics, raw IRC, help, quit |

`ZCHAT.CFG` (or a profile's `NAME.CFG`) is a small text file: host, port, nick, then one channel per line, plus optional
`@timestamps=0` (or `1`) and `@color=green` lines. Saving goes through `ZCHAT.NEW` and keeps the previous
file as `ZCHAT.BAK` until the new one is in place.

## Why the 40-column screen goes dark

While ZChat runs, it switches off the C128's 40-column (VIC-II) display and turns it back on when it quits.
It has the same effect as typing `SCREEN40 OFF` at the CP/M prompt (`SCREEN40.COM` is on the CP/M system disk). On some C128s with an Ultimate II+ on firmware 3.15a, an REU transfer that is still
running when the VIC-II takes over the bus (a "badline", every 8th screen line) corrupts memory or hangs the
machine, even with no 40-column monitor connected. With the display off there are no badlines, and every
machine tested works. VICE does not show the problem.

Other programs that use the REU under CP/M, including Commodore's `M:` RAM disk, don't switch the display off
themselves. Before using them, type `SCREEN40 OFF`, or add that line to `PROFILE.SUB` so it runs at every boot.
BIOS-R6 switches the display off at boot already, which also covers the RAM disk check while CP/M starts.

## Building

You need [z88dk](https://github.com/z88dk/z88dk) with its **zsdcc** compiler (tested at revision
`89863613bc4c99bc9539a7b4c5dd248ab395a001`), plus a C compiler for the host tests.

```sh
make -j8          # bin/ZCHAT.COM (about 4 minutes: zsdcc is set to optimise hard)
make test         # host tests with AddressSanitizer/UBSan: parser, windows, history ring, config, soak
make disk         # bin/zchat128.d81, the release disk (needs VICE's c1541)
```

Building zsdcc, its known optimizer bugs and memory use: [docs/building.md](docs/building.md).

## How it works

- **History:** a 4,096-line ring of 128-byte REU slots (80 bytes of text plus a 5-byte link to the
  window's previous line). Transfers go through the CP/M BIOS (`USERF 4`, FAST8502 commands 10/11), which
  hands the DMA to the 8502, exactly like the `M:` RAM disk.
- **Screen:** every row ZChat draws (chat, title bar, status bar, input line) goes straight to VDC memory
  with a short Z80 loop, not through CP/M's console, which costs about 2 ms per character. Scrolling uses
  the VDC's block copy. During a burst (while network reads come back full) new rows only go to a RAM
  copy, and the screen catches up with one block copy and the new rows when the burst ends, or about once
  a second. With 64 KB VDC RAM each window's view is cached in VDC memory for instant switching.
- **Speed:** the hot paths are measured, not guessed: `tools/burst-profile.py` (in the development tree)
  samples where the Z80 runs during a connect burst. Character filtering and the UCI reply read are in
  assembly (`src/vdc-stream.asm`); lines are split with the library's `memchr`/`memcpy`.
- **Keyboard:** the BIOS raw-key bit is set while ZChat runs so the function keys arrive as codes, and
  restored on exit.

## License

ZChat 128 is released under the MIT License (see [LICENSE](LICENSE)).
