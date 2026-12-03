# Building ZChat 128

You need [z88dk](https://github.com/z88dk/z88dk) (tested at revision
`89863613bc4c99bc9539a7b4c5dd248ab395a001`, which includes the `c128cpm` library) **with its zsdcc compiler**,
plus a C compiler for the host tests.

```sh
make -j8          # bin/ZCHAT.COM; -j compiles the modules in parallel (about 4 minutes)
make test         # host tests with AddressSanitizer/UBSan: parser, windows, history ring, config, soak
make disk         # bin/zchat128.d81, the release disk (needs VICE's c1541)
```

The code is split into modules by job (network, IRC session, windows, screen, history, input...);
[`src/zchat.h`](../src/zchat.h) lists them and what they share, so start there.

The binary is built with `-pragma-define:CRT_TRIM_BSS=1`, so its zero-filled data is not stored in the
`.COM` file. Do not copy the `_BSS.bin` file z88dk writes next to it.

## The compiler

z88dk's default compiler, sccz80, works, but **use zsdcc** (SDCC 4.6.0 r16639 with z88dk's patch); the
Makefile selects it. ZChat built with zsdcc is about 4 KB smaller and much faster at parsing, editing and
switching windows. `make SDCCFLAGS="-O3"` builds with sccz80 if you can't build zsdcc.

To build zsdcc in the z88dk tree (it needs the Boost headers, for example `brew install boost`):

```sh
cd z88dk
CPPFLAGS=-I/opt/homebrew/include CXXFLAGS=-I/opt/homebrew/include \
  make BUILD_SDCC=1 BUILD_SDCC_HTTP=1 bin/z88dk-zsdcc   # fetches zsdcc_r16639_src.tar.gz, checks its SHA-256
```

Known z88dk bugs that matter for ZChat:

- [z88dk#3338](https://github.com/z88dk/z88dk/issues/3338): a zsdcc optimizer rule at `-SO3` (the level ZChat
  uses) can produce `add`/`or`/`and`/`xor a,(nn)`,
  which the Z80 does not have. The assembler only warns ("interpreting indirect value as immediate"), and
  the instruction then uses the variable's address. The Makefile fails the build on that warning.
- [z88dk#3337](https://github.com/z88dk/z88dk/issues/3337): another rule can turn `x | y` into `y | y`, with no
  warning.
- [z88dk#3344](https://github.com/z88dk/z88dk/pull/3344) fixes both, plus a third rule with the same fault.
  None of them affected ZChat when last checked: compiling it with the three rules removed from
  `sdcc_peeph.3` gave identical assembly. After changing the code, repeat that check, and test the
  new build.
- [z88dk#3345](https://github.com/z88dk/z88dk/issues/3345): the CP/M `clock()` returns with IX changed, and
  zsdcc keeps its stack frame in IX (other library routines that use the same helpers may too). ZChat reads
  the time with BDOS 105 instead.

## Memory

ZChat runs in CP/M's TPA (Transient Program Area): the memory from `$0100`, where every `.COM` program loads,
up to CP/M's BDOS at `$EA06`. Code and data end at `__tail` (see `bin/ZCHAT.map`), and the stack lives in
between. `python3 tools/code-sizes.py` prints the current numbers:

| | Bytes |
|---|---|
| C (`src/*.c`) | 36,464 |
| Assembly (`src/vdc-stream.asm`: VDC output, display filter, UCI reads, key-table patch) | 391 |
| z88dk library (mostly the printf core for `snprintf`) | 3,329 |
| Program and data end | `$DF08` |
| Left for the stack | 2,814 |

ZChat uses about 740 bytes of stack. The emulator self-test measures it on every run (it fills the gap with
a known byte while ZChat runs and counts the bytes never written) and fails if less than 1 KB stays free.

If space runs short:

- **The printf core, about 1 KB.** A small formatter for the few formats ZChat uses (`%s`, `%u`, `%lu`,
  `%02u`, `%c`) could replace `snprintf`.
- **Small byte-copying helpers belong in assembly.** zsdcc compiles them into large code: the key-table
  patch is 581 bytes in C and 269 in `src/vdc-stream.asm`.
- The largest C functions (`route_message`, `command_input`, `process`) are branching logic; rewriting them
  in assembly would save little.

ZChat reads and writes `ZCHAT.CFG` with direct BDOS calls, so none of z88dk's file layer is linked. Keep it
that way: `fopen`, `puts` or the C runtime's `>file` redirection (off in the Makefile) would pull it back in.

## The emulator self-test

`tools/zctest.py` (`make selftest`) boots the real `ZCHAT.COM` in x128 and runs 143 checks against a scripted
IRC server. It needs Ultimate Command Interface emulation, which VICE does not have yet.
