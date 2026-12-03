/* The host tests build every module into one program, so they can check module-private state too.
 * Define CPMIRC_HOST_TEST (and main as client_main) before including this; tests/host-shim.h then
 * stands in for the hardware and the network. */
#include "../src/net.c"
#include "../src/clock.c"
#include "../src/util.c"
#include "../src/nicks.c"
#include "../src/config.c"
#include "../src/screen.c"
#include "../src/windows.c"
#include "../src/messages.c"
#include "../src/irc.c"
#include "../src/commands.c"
#include "../src/input.c"
#include "../src/history.c"
#include "../src/vdccache.c"
#include "../src/main.c"
