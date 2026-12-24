/* openWearable C66x service -- the mailbox shared with the A72.
 *
 * One 4 KiB page at the top of each core's firmware carveout, reached by the A72
 * through /dev/mem. It holds a status block the C66x writes and a command block
 * the A72 writes. All fields are 32-bit and little-endian on both sides. The page
 * is cacheable on the C66x, so the firmware writes its status back to memory
 * after every update and invalidates the command block before reading it.
 */
#ifndef OW_C66_H_
#define OW_C66_H_

#include <stdint.h>

#define OW_C66_MAGIC      0x3636574Fu     /* "OW66" */

/* Mailbox address = top page of the core's carveout (see linker/ow_c66_N.cmd). */
#define OW_C66_1_MAILBOX  0xA8FFF000u     /* core 1: Linux remoteproc j7-c66_0 */
#define OW_C66_2_MAILBOX  0xA9FFF000u     /* core 2: Linux remoteproc j7-c66_1 */

/* How far start-up got. A value that stops changing names the step that hung. */
#define OW_C66_STAGE_MAIN     1u          /* main() entered                      */
#define OW_C66_STAGE_OS_INIT  2u          /* OS_init() returned (boot-firmware calls ok) */
#define OW_C66_STAGE_TASK     3u          /* the service task is running         */

/* Written by the C66x only. */
typedef struct {
  volatile uint32_t magic;                /* OW_C66_MAGIC once main() runs       */
  volatile uint32_t core;                 /* 1 or 2                              */
  volatile uint32_t stage;                /* OW_C66_STAGE_*                      */
  volatile uint32_t beat;                 /* +1 every 10 ms of RTOS time         */
  volatile uint32_t ticks;                /* RTOS tick count (1 kHz)             */
  volatile uint32_t pong;                 /* answer to the last ping: ping + 1   */
} ow_c66_status_t;

/* Written by the A72 only. It sits 256 bytes above the status block, so the two
 * never share a cache line: a C66x write-back of its status cannot overwrite a
 * ping that arrived in the meantime. */
#define OW_C66_CMD_OFFSET  0x100u
typedef struct {
  volatile uint32_t ping;                 /* any value; the C66x answers ping + 1 */
} ow_c66_cmd_t;

void ow_c66_mark(uint32_t stage);         /* record a start-up stage             */
void ow_c66_run(void);                    /* the service loop; never returns     */

#endif /* OW_C66_H_ */
