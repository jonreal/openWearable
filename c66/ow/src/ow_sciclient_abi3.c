/* openWearable: sciclient.c rebuilt with the expected TISCI ABI major lowered from 4 to 3.
 *
 * WHY: the BeagleBone AI-64's stock boot firmware answers TISCI_MSG_VERSION with ABI 3.1.
 * TI's sciclient library hard-codes an expected major of 4, so Sciclient_init() fails its
 * ABI check, and the C66x RTOS start-up (OS_init) needs sciclient to route its tick-timer
 * interrupt. The transport itself works on ABI 3, so only the check is relaxed.
 *
 * HOW: this file compiles TI's own sciclient.c, unmodified, with that one constant
 * overridden. It is linked as an object ahead of TI's prebuilt sciclient.ae66, so the linker
 * takes these definitions and never pulls the library's copy. The SDK stays untouched.
 * (Same approach as tidl/ow/src/ow_sciclient_abi3.c for the C7x.)
 *
 * To drop this workaround: update the board's boot firmware to an ABI-4 TIFS and remove this
 * file from OBJS in the Makefile. */
#include <ti/drv/sciclient/sciclient.h>
#undef  SCICLIENT_FIRMWARE_ABI_MAJOR
#define SCICLIENT_FIRMWARE_ABI_MAJOR (3U)
#include <ti/drv/sciclient/src/sciclient/sciclient.c>
