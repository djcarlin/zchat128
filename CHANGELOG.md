# Changelog

## 1.0 (December 2026)

**New**
- Profiles, one per network: `/save NAME` saves the settings as `NAME.CFG`, `ZCHAT NAME` starts with them. A new
  profile starts offline with your usual nick and asks for its server and channels.
- Color schemes: `/set color cyan`, `green`, `amber` (the default) or `gray`; `/set color` alone steps through them.
- Word wrap, irssi style: long messages break at spaces, continuation rows indented under the text.
- Private messages count as mentions: `!` on the status bar and a beep.
- "away" on the status bar while you are marked away (`/away text`; `/away` alone clears it).
- Quieter joins, as in irssi: `*** Topic:` and one users line (or "#chan: N users (K ops); /names lists them"
  on a big channel); server replies show only their text.
- Forwarded joins (channel mode +f, e.g. Libera's ##chat): the window follows to the new channel.
- F5/F7 previous/next window, SHIFT+F5/F7 next window with unread messages.
- The editing keys also work with a remapped key table (KEYFIG, BIOS-R6, ZPM3); the user's own entries come
  back on exit.
- `bin/zchat128.d81`: a 1581 disk with only ZCHAT.COM, to mount as drive B next to any CP/M boot disk.

**Better**
- No glitch when ZChat starts or quits: the screen stays blank until the new screen is drawn, and CP/M's own
  colors come back on exit.
- A new one-page help: every command in aligned columns with a short description.
- Paging (F1/F3/ESC) no longer freezes the keyboard, and F3 returns to exactly the page F1 left.
- Defaults without `ZCHAT.CFG`: irc.libera.chat and #c64friends, no nick; `/connect` asks for one first.
- `/status` shows the Ultimate's clock (as the title bar does), the history in use and the VDC cache.
- The status bar says "connecting..." and "joining..." while that is happening, and shares its width better
  between many windows.
- Timestamps as `14:05 ` (two more columns for the message); the forward line has one too.

**Under the hood**
- Room for all of this in CP/M's memory: the config file uses direct CP/M BDOS calls instead of the C file
  library, and the separately compiled modules link a smaller printf back end. 47.6 KB; about 740 of the 2.8 KB
  left for the stack are used (the self-test measures it).
- Source split into 14 modules (`src/zchat.h` lists them), formatted for reading; `make -j` builds in about 4
  minutes instead of 7.
- MIT license (was GPL-3.0-or-later).

## 0.17 (November 2026)

Built with zsdcc instead of sccz80, measured in the emulator with the Ultimate's real network timing:

| | 0.15 | 0.16 | 0.17 |
|---|---|---|---|
| 63-line MOTD | 23.1 s | 6.3 s | 5.1 s |
| joining a channel with 200 nicks | 21.2 s | 10.8 s | 6.5 s |
| 30 arrow-key presses | 4.6 s | 0.9 s | 0.12 s |
| 30 deletes in the middle of the line | 3.8 s | 0.8 s | 0.08 s |
| 6 window switches | 4.0 s | 2.0 s | 1.2 s |
| `/help` | 1.2 s | 0.5 s | 0.4 s |

- The program is 3.7 KB smaller; the stack margin grew from about 500 bytes to over 5 KB.
- The time comes from BDOS 105 instead of the library's `clock()` (needed for zsdcc, and cheaper).

## 0.16 (November 2026)

Speed. Measured in the emulator with the Ultimate's real network timing, same test, 0.15 -> 0.16:

| | 0.15 | 0.16 |
|---|---|---|
| 63-line MOTD | 23.1 s | 6.3 s |
| joining a channel with 200 nicks | 21.3 s | 10.5 s |
| 30 arrow-key presses | 4.7 s | 0.9 s |
| 30 deletes in the middle of the line | 3.8 s | 0.8 s |
| 6 window switches | 3.9 s | 2.0 s |
| `/help` | 1.1 s | 0.5 s |

- The title bar, status bar and input line are written straight to VDC memory instead of through CP/M's
  console. Editing in the middle of the line, arrow keys and window switching no longer redraw the input
  line at console speed.
- Bursts are drawn in one go: while more data is waiting, new rows go to RAM and the screen catches up
  with one block copy when the burst ends (or about once a second).
- Character filtering and the network reply read are in Z80 assembly; incoming lines are split with
  `memchr`/`memcpy` and parsed in place instead of copied; the timestamp is built once per clock change;
  history bookkeeping no longer runs 32-bit checks on every window per line; the clock is read once per
  8 polls instead of three times.
- Big NAMES replies skip nicks whose hash is already in the completion list instead of searching for them.
- Memory: about 1 KB freed (one file buffer instead of three, no 513-byte parse copy, a shared row buffer),
  so the stack margin stays near 0.15's despite the new code.
- Self-test: 121 checks (new: rows stay in order after a burst).

## 0.15 (November 2026)

- **Arrow keys work.** Commodore's CP/M key table sends control codes for the cursor keys that ZChat read as
  other commands: the separate ← key did nothing, → deleted a character, ↑ jumped to the end of the line, and
  SHIFT+CRSR jumped to the start. Now ← → and CRSR ⇔ (with or without SHIFT) move the cursor, CONTROL + ← / →
  go to the start / end, and ↑ ↓ recall earlier input. Delete under the cursor moved from Ctrl-D to Ctrl-G
  (Ctrl-D is the → key).
- **Fix: "not connected" while connected.** The status bar only went online when the server confirmed the
  join of the window you were looking at, so connecting from the server window (or a /join, a part or a kick)
  left it saying "not connected". It now follows the connection itself.
- **Joining a busy channel is much faster.** A 200-nick NAMES reply took about 95 s in the emulator, during
  which typing lagged by several seconds; now about 9 s. Keys typed during a burst are handled between
  incoming lines.
- Faster incoming text in general: 255-byte network reads instead of 64, quicker REU copies, and the clock is
  read every 8th poll instead of twice per poll.
- The title bar shows your nick and the topic only (the window name is on the status bar), so more of the
  topic fits; topics keep up to 63 characters.
- CTCP requests (VERSION, PING, TIME, CLIENTINFO) no longer open an empty query window.
- New emulator self-test with 120 numbered checks (`make selftest`).

## 0.14 (November 2026)

- **Fix: freezes and memory corruption on real hardware.** The 40-column VIC-II display is switched off while
  ZChat runs and restored on exit. With the display on, REU transfers on a C128 with an Ultimate II+ fail when
  a VIC-II badline interrupts them. See "REU and the VIC-II" in the README.
- The title bar shows the active window and its channel topic while connected. The command hints appear
  only when offline.
- New two-column `/help` page that fits on one screen.
- Faster history: each line is stored and read back with one REU transfer instead of two, and paging back no
  longer walks the whole 4,096-line history.
- The default server for a first start is `irc.libera.chat`.

## 0.13 and earlier

Development versions, tested mainly in an emulator. 0.13 froze on real hardware during busy traffic (the
problem fixed in 0.14).
