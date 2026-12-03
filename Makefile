# ZChat 128 - build with z88dk (tested revision 89863613bc4c99bc9539a7b4c5dd248ab395a001).
# Set PATH and ZCCCFG for that z88dk checkout before running make.
ZCC ?= zcc
CC ?= cc
# CRT_TRIM_BSS: zero-filled data is not stored in the .COM. ZChat does its own file I/O with BDOS calls
# and prints with BDOS 2, so no z88dk file layer is linked: CRT_COMMANDLINE_REDIRECTION=0 drops the
# ">file"/"<file" argument feature (its freopen pulls in ~3.5 KB of stdio/fcntl), CLIB_OPEN_MAX=0 drops the
# library's CP/M file buffer, and CLIB_FOPEN_MAX=4 keeps the stdin/stdout/stderr slots.
CRTFLAGS ?= -pragma-define:CRT_TRIM_BSS=1 -pragma-define:CRT_COMMANDLINE_REDIRECTION=0 \
	-pragma-define:CLIB_OPEN_MAX=0 -pragma-define:CLIB_FOPEN_MAX=4
# zsdcc (SDCC 4.6.0 r16639 with z88dk's patch, built by z88dk with BUILD_SDCC=1): about 2x faster code than
# sccz80 and 3.7 KB smaller. --max-allocs-per-node20000 takes ~7 minutes to compile and is ~5% faster.
SDCCFLAGS ?= -compiler=sdcc -SO3 --opt-code-speed --max-allocs-per-node20000
ZFLAGS = +cpm $(SDCCFLAGS) -m $(CRTFLAGS)
SANITIZE = -std=c99 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer

all: bin/ZCHAT.COM

# Each module compiles to its own object, so `make -j` compiles them in parallel (zsdcc takes minutes
# per module at these settings). The assembler only warns when zsdcc emits an instruction the Z80 does
# not have (z88dk#3338), so the build fails on that warning.
SRC = $(wildcard src/*.c)
OBJ = $(SRC:src/%.c=build/obj/%.o)

build/obj/%.o: src/%.c src/zchat.h Makefile
	@mkdir -p build/obj
	$(ZCC) $(ZFLAGS) -c -o $@ $< > build/obj/$*.log 2>&1 || (cat build/obj/$*.log; exit 1)
	@! grep -q "interpreting indirect value" build/obj/$*.log || (echo "zsdcc emitted an invalid instruction in $<; see build/obj/$*.log"; rm -f $@; exit 1)

bin/ZCHAT.COM: $(OBJ) src/vdc-stream.asm
	@mkdir -p bin
	$(ZCC) $(ZFLAGS) -o $@ $(OBJ) src/vdc-stream.asm -lc128cpm 2>&1 | tee build/zcc.log
	@! grep -q "interpreting indirect value" build/zcc.log || (echo "invalid instruction; see build/zcc.log"; rm -f $@; exit 1)
	@rm -f bin/ZCHAT_BSS.bin

# The release disk: a 1581 image with only ZCHAT.COM, to mount as a second drive next to any CP/M boot
# disk (B:ZCHAT, or PIP A:=B:ZCHAT.COM). Formatted fresh with VICE's c1541, so nothing else is on it.
C1541 ?= c1541
disk: bin/zchat128.d81
bin/zchat128.d81: bin/ZCHAT.COM tools/d81.py
	rm -f $@
	$(C1541) -format "zchat128,zc" d81 $@ > /dev/null
	python3 tools/d81.py $@ n
	python3 tools/d81.py $@ p bin/ZCHAT.COM

# Host-side tests: parser, windows, history ring, config saves, 200,000-write soak.
test:
	@mkdir -p build
	$(CC) $(SANITIZE) -Wall tests/host-test.c -o build/host-test
	$(CC) $(SANITIZE) tests/config-failure-test.c -o build/config-failure-test
	$(CC) $(SANITIZE) tests/soak-test.c -o build/soak-test
	cd build && ./host-test && ./config-failure-test && ./soak-test

clean:
	rm -rf build bin/ZCHAT.map bin/ZCHAT_BSS.bin

# Emulator self-test (tools/zctest.py): about 120 numbered checks of bin/ZCHAT.COM in x128, with a
# scripted IRC server. Needs an x128 with Ultimate Command Interface emulation and the stock CP/M disk:
#   make selftest X128=/path/to/x128 SYSTEM=cpm-system.d81 SUBMIT=submit.com
X128 ?= x128
# The README's screenshots (the scene, then /help over it): a staged scene in #c128 (tools/zctest.py --showcase), drawn from VDC RAM at 640x400.
screenshot: bin/ZCHAT.COM
	python3 tools/zctest.py $(X128) $(SYSTEM) $(SUBMIT) build/showcase --vdc 64 --showcase docs/zchat128.png --showcase-help docs/zchat128-help.png

selftest: bin/ZCHAT.COM
	python3 tools/zctest.py $(X128) $(SYSTEM) $(SUBMIT) build/selftest-64k --vdc 64
	python3 tools/zctest.py $(X128) $(SYSTEM) $(SUBMIT) build/selftest-16k --vdc 16

.PHONY: all disk test selftest screenshot clean
