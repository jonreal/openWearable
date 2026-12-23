/* openWearable: sciclient.c rebuilt with the expected TISCI ABI major lowered from 4 to 3.
 *
 * WHY: the BeagleBone AI-64's stock boot firmware (TIFS/DM "Fiery Fox" 10.0.1) answers
 * TISCI_MSG_VERSION with ABI 3.1. TI's sciclient library hard-codes an expected major of 4,
 * so Sciclient_abiCheck() fails and appSciclientInit() never succeeds. The transport itself
 * works on ABI 3 (proven on PSDK 10.1), so we only relax the check.
 *
 * HOW: this file compiles TI's own sciclient.c, unmodified, with that one constant overridden.
 * It is linked as an object ahead of TI's prebuilt sciclient.ae71, so the linker takes these
 * definitions and never pulls the library's copy of sciclient.c. The SDK stays untouched.
 * (On PSDK 10.1 the same change was made by patching the SDK header and rebuilding TI's
 * library in place, which was easy to lose on a fresh SDK install.)
 *
 * To drop this workaround: update the board's boot firmware to an ABI-4 TIFS and remove this
 * file from OBJS in the Makefile. */
/* The PDK builds its c7x_1 libraries with these two defines; sciclient.c uses BUILD_C7X to
 * select the C7x interrupt (CLEC) setup. Our firmware sources are not built with them. */
#ifndef BUILD_C7X
#define BUILD_C7X
#endif
#ifndef BUILD_C7X_1
#define BUILD_C7X_1
#endif
#include <ti/drv/sciclient/sciclient.h>
#undef  SCICLIENT_FIRMWARE_ABI_MAJOR
#define SCICLIENT_FIRMWARE_ABI_MAJOR (3U)
#include <ti/drv/sciclient/src/sciclient/sciclient.c>
