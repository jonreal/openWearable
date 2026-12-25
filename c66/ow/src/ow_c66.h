/* openWearable C66x service -- the mailbox shared with the A72.
 *
 * The top 64 KiB of each core's firmware carveout, reached by the A72 through
 * /dev/mem. Each block below has one writer. All fields are 32-bit (uint32 or
 * IEEE float) and little-endian on both sides. The mailbox is cacheable on the
 * C66x, so the firmware writes back what it changed and invalidates what the A72
 * writes before reading it; blocks of different writers never share a cache line.
 *
 * A request: the A72 fills the config block (once, or when the filter changes)
 * and the input block, then increments cmd.req_seq. The C66x processes the block
 * and sets status.done_seq = req_seq when the output block is complete.
 */
#ifndef OW_C66_H_
#define OW_C66_H_

#include <stdint.h>

#define OW_C66_MAGIC      0x3636574Fu     /* "OW66" */
#define OW_C66_VERSION    3u              /* mailbox layout version              */

/* Mailbox address = top of the core's carveout (see linker/ow_c66_N.cmd). */
#define OW_C66_1_MAILBOX  0xA8FF0000u     /* core 1: Linux remoteproc j7-c66_0   */
#define OW_C66_2_MAILBOX  0xA9FF0000u     /* core 2: Linux remoteproc j7-c66_1   */
#define OW_C66_MAILBOX_SIZE  0x10000u

/* Block offsets inside the mailbox. */
#define OW_C66_STATUS_OFFSET  0x0000u     /* ow_c66_status_t        C66x writes  */
#define OW_C66_CMD_OFFSET     0x0100u     /* ow_c66_cmd_t           A72 writes   */
#define OW_C66_CONFIG_OFFSET  0x0200u     /* ow_c66_config_t        A72 writes   */
#define OW_C66_INPUT_OFFSET   0x1000u     /* float in[ch][sample]   A72 writes   */
#define OW_C66_OUTPUT_OFFSET  0x8000u     /* float out[ch][sample]  C66x writes  */
#define OW_C66_ENV_OFFSET     0xF000u     /* float envelope[ch]     C66x writes  */

/* Limits of one request. */
#define OW_C66_MAX_CH        24u          /* 24 x 256 floats fill the input and output areas */
#define OW_C66_MAX_SAMPLES   256u         /* per channel, per request            */
#define OW_C66_MAX_SECTIONS  4u           /* biquad sections per channel         */

#define OW_C66_APP_NAME_LEN  32u
#define OW_C66_N_USER        8u           /* app-defined numbers in the config   */

/* How far start-up got. A value that stops changing names the step that hung. */
#define OW_C66_STAGE_MAIN     1u          /* main() entered                      */
#define OW_C66_STAGE_OS_INIT  2u          /* OS_init() returned (boot-firmware calls ok) */
#define OW_C66_STAGE_TASK     3u          /* the service task is running         */
#define OW_C66_STAGE_STOPPED  4u          /* Linux asked the core to stop; it acknowledged and powered down */

/* status.error */
#define OW_C66_OK             0u
#define OW_C66_ERR_SIZE       1u          /* n_ch, n_samp or n_sections out of range */

#define OW_C66_SRC_HASH_LEN 20u          /* 16 hex digits, a terminator, padding */

typedef struct {
  volatile uint32_t magic;                /* OW_C66_MAGIC once main() runs       */
  volatile uint32_t core;                 /* 1 or 2                              */
  volatile uint32_t stage;                /* OW_C66_STAGE_*                      */
  volatile uint32_t beat;                 /* +1 every 10 ms of RTOS time         */
  volatile uint32_t ticks;                /* RTOS tick count (1 kHz)             */
  volatile uint32_t pong;                 /* answer to the last ping: ping + 1   */
  volatile uint32_t version;              /* OW_C66_VERSION                      */
  volatile uint32_t done_seq;             /* last request finished               */
  volatile uint32_t error;                /* OW_C66_OK or OW_C66_ERR_* of that request */
  volatile uint32_t cycles;               /* CPU cycles the last request took    */
  volatile int32_t  sci_init;             /* start-up: Sciclient_init() result   */
  volatile int32_t  irq_set;              /* start-up: tick-interrupt route request result */
  volatile char     app[OW_C66_APP_NAME_LEN];  /* C66AppName of the hooks built into this image */
  volatile char     src[OW_C66_SRC_HASH_LEN];  /* fingerprint of the sources of this image (srchash.sh) */
} ow_c66_status_t;

#define OW_C66_NOT_REACHED  0x7FFFFFFF    /* value of the two results above until the call returns */

typedef struct {
  volatile uint32_t ping;                 /* any value; the C66x answers ping + 1 */
  volatile uint32_t req_seq;              /* increment to request processing     */
  volatile uint32_t n_ch;                 /* channels in the input block         */
  volatile uint32_t n_samp;               /* samples per channel                 */
  volatile uint32_t cfg_seq;              /* increment when the config changed: filter state is reset */
} ow_c66_cmd_t;

/* One biquad section, a0 = 1:  y = b0 x + b1 x[-1] + b2 x[-2] - a1 y[-1] - a2 y[-2] */
typedef struct {
  volatile float b0, b1, b2, a1, a2;
} ow_c66_biquad_t;

/* What the A72 tells the processing hooks. The default hooks apply the biquad
 * cascade to every channel and then an envelope: env += alpha * (y*y - env),
 * reported as sqrt(env). An app's own hooks may read these fields differently
 * and use user[] for anything else they need. */
typedef struct {
  volatile uint32_t n_sections;           /* 0 .. OW_C66_MAX_SECTIONS (0 = no filter) */
  volatile float    env_alpha;            /* 0 < alpha <= 1                      */
  ow_c66_biquad_t   section[OW_C66_MAX_SECTIONS];
  volatile float    user[OW_C66_N_USER];  /* app-defined                         */
} ow_c66_config_t;

void ow_c66_mark(uint32_t stage);         /* record a start-up stage             */
void ow_c66_os_init(void);                /* boot-firmware setup the RTOS tick needs */
void ow_c66_run(void);                    /* the service loop; never returns     */

#endif /* OW_C66_H_ */
