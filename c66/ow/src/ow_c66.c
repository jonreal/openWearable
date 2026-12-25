/* openWearable C66x framework: receives blocks of samples from the A72 through
 * the mailbox, hands them to the app's hooks (c66loop.h) and returns the result,
 * keeps a heartbeat and a ping/pong word that show the core is alive, and stops
 * the core when Linux asks. See ow_c66.h for the mailbox protocol.
 */
#include <math.h>
#include <c6x.h>                          /* TSCL: the CPU cycle counter         */
#include <ti/osal/osal.h>
#include <ti/osal/TaskP.h>
#include <ti/osal/CacheP.h>
#include <ti/drv/sciclient/sciclient.h>
#include "FreeRTOS.h"
#include "task.h"
#include "ow_c66.h"
#include "c66loop.h"

#if defined(CPU_c6x_1)
  #define MAILBOX_ADDR  OW_C66_1_MAILBOX
  #define CORE_ID       1u
#elif defined(CPU_c6x_2)
  #define MAILBOX_ADDR  OW_C66_2_MAILBOX
  #define CORE_ID       2u
#else
  #error CPU_c6x_1 or CPU_c6x_2 must be defined
#endif

#define AT(offset)  ((void*)(MAILBOX_ADDR + (offset)))

/* Linux remoteproc's stop request. Before it resets a core the driver sends
 * SHUTDOWN through the hardware mailbox (main NAVSS cluster 3, shared by the two
 * C66x cores), waits for SHUTDOWN_ACK, and then requires the core to report
 * itself idle within 2 ms. Core 1 receives on FIFO 1 and answers on FIFO 0;
 * core 2 uses FIFOs 3 and 2 (the board device tree's mbox-c66-N). */
#define HW_MBOX_BASE        0x31F83000u
#define HW_MBOX_MESSAGE(f)  (*(volatile uint32_t*)(HW_MBOX_BASE + 0x40u + 4u * (f)))
#define HW_MBOX_COUNT(f)    (*(volatile uint32_t*)(HW_MBOX_BASE + 0xC0u + 4u * (f)))
#define RX_FIFO             (2u * (CORE_ID - 1u) + 1u)
#define TX_FIFO             (2u * (CORE_ID - 1u))
#define RP_MBOX_SHUTDOWN      0xFFFFFF14u
#define RP_MBOX_SHUTDOWN_ACK  0xFFFFFF15u

/* C66x power-down controller: with GEMPD set, the next IDLE powers the core's
 * megamodule down, which is the state the SoC reports as "idle". */
#define PDCCMD              (*(volatile uint32_t*)0x01810000u)
#define PDCCMD_GEMPD        0x00010000u

static ow_c66_status_t* const st  = (ow_c66_status_t*)AT(OW_C66_STATUS_OFFSET);
static ow_c66_cmd_t*    const cmd = (ow_c66_cmd_t*)   AT(OW_C66_CMD_OFFSET);
static ow_c66_config_t* const cfg = (ow_c66_config_t*)AT(OW_C66_CONFIG_OFFSET);
static float*           const in  = (float*)          AT(OW_C66_INPUT_OFFSET);
static float*           const out = (float*)          AT(OW_C66_OUTPUT_OFFSET);
static float*           const env = (float*)          AT(OW_C66_ENV_OFFSET);

static uint32_t active_cfg_seq = 0xFFFFFFFFu;   /* cfg_seq of the config the hooks hold */

static void publish_status(void)          /* cache -> memory, where the A72 reads */
{
  CacheP_wb((const void*)st, sizeof(*st));
}

/* Fingerprint of the sources this image was built from; the Makefile passes it in. */
#ifndef OW_SRC_HASH
#define OW_SRC_HASH "unknown"
#endif
static const char build_sources[] = OW_SRC_HASH;

void ow_c66_mark(uint32_t stage)
{
  uint32_t i;

  st->magic   = OW_C66_MAGIC;
  st->core    = CORE_ID;
  st->version = OW_C66_VERSION;
  st->stage   = stage;
  for (i = 0u; i < OW_C66_APP_NAME_LEN - 1u && C66AppName[i] != '\0'; ++i)
    st->app[i] = C66AppName[i];
  st->app[i] = '\0';
  for (i = 0u; i < OW_C66_SRC_HASH_LEN - 1u && build_sources[i] != '\0'; ++i)
    st->src[i] = build_sources[i];
  st->src[i] = '\0';
  publish_status();
}

/* Hand the A72's config to the hooks, as a plain copy. */
static void load_config(void)
{
  c66_config_t c;
  uint32_t i;

  CacheP_Inv((const void*)cfg, sizeof(*cfg));
  c.n_sections = cfg->n_sections;
  c.env_alpha  = cfg->env_alpha;
  for (i = 0u; i < OW_C66_MAX_SECTIONS; ++i) {
    c.section[i].b0 = cfg->section[i].b0;
    c.section[i].b1 = cfg->section[i].b1;
    c.section[i].b2 = cfg->section[i].b2;
    c.section[i].a1 = cfg->section[i].a1;
    c.section[i].a2 = cfg->section[i].a2;
  }
  for (i = 0u; i < OW_C66_N_USER; ++i)
    c.user[i] = cfg->user[i];
  if (c.n_sections > OW_C66_MAX_SECTIONS)
    c.n_sections = OW_C66_MAX_SECTIONS;
  C66Config(&c);
}

/* The RTOS tick comes from a DM timer whose interrupt the boot firmware has to
 * route to this core: timer 0 to core 1 (host interrupt 21), timer 1 to core 2
 * (host interrupt 20). These are the values TI's OS_init() uses
 * (ti/osal/src/freertos/TaskP_freertos.c). */
#if defined(CPU_c6x_1)
  #define TICK_SRC   TISCI_DEV_TIMER0
  #define TICK_DST   TISCI_DEV_C66SS0_CORE0
  #define TICK_IRQ   21u
#else
  #define TICK_SRC   TISCI_DEV_TIMER1
  #define TICK_DST   TISCI_DEV_C66SS1_CORE0
  #define TICK_IRQ   20u
#endif

/* Replaces TI's OS_init() on this core, which makes the same two calls but stops
 * dead if the route request fails. The route outlives a reset of the core (and
 * the boot firmware refuses to release it), so when the firmware is restarted the
 * request fails because the route is already there; that is not an error. Both
 * results are recorded in the mailbox: after a cold boot the request returns 0,
 * after a restart -1. */
void ow_c66_os_init(void)
{
  Sciclient_ConfigPrms_t           config;
  struct tisci_msg_rm_irq_set_req  req;
  struct tisci_msg_rm_irq_set_resp resp;

  st->sci_init    = OW_C66_NOT_REACHED;
  st->irq_set     = OW_C66_NOT_REACHED;
  publish_status();

  Sciclient_configPrmsInit(&config);
  st->sci_init = Sciclient_init(&config);
  publish_status();

  req.valid_params          = TISCI_MSG_VALUE_RM_DST_ID_VALID | TISCI_MSG_VALUE_RM_DST_HOST_IRQ_VALID;
  req.src_id                = TICK_SRC;
  req.src_index             = 0u;
  req.dst_id                = TICK_DST;
  req.dst_host_irq          = TICK_IRQ;
  req.global_event          = 0u;
  req.ia_id                 = 0u;
  req.vint                  = 0u;
  req.vint_status_bit_index = 0u;
  req.secondary_host        = TISCI_MSG_VALUE_RM_UNUSED_SECONDARY_HOST;
  st->irq_set = Sciclient_rmIrqSet(&req, &resp, SCICLIENT_SERVICE_WAIT_FOREVER);
  publish_status();
}

/* Read whatever Linux sent through the hardware mailbox. A stop request is
 * acknowledged and the core then powers down, with every interrupt masked, until
 * Linux resets it; anything else (rpmsg notifications, which this firmware does
 * not use) is discarded so the FIFO never fills. */
static void poll_stop_request(void)
{
  while (HW_MBOX_COUNT(RX_FIFO) != 0u) {
    if (HW_MBOX_MESSAGE(RX_FIFO) == RP_MBOX_SHUTDOWN) {
      st->stage = OW_C66_STAGE_STOPPED;
      publish_status();
      _disable_interrupts();
      IER = 0u;                           /* nothing may wake the core again     */
      PDCCMD |= PDCCMD_GEMPD;
      HW_MBOX_MESSAGE(TX_FIFO) = RP_MBOX_SHUTDOWN_ACK;
      for (;;) {
        asm(" IDLE");
      }
    }
  }
}

/* Serve one request. Returns OW_C66_OK or an error code. */
static uint32_t process_request(void)
{
  const uint32_t n_ch   = cmd->n_ch;
  const uint32_t n_samp = cmd->n_samp;

  if (cmd->cfg_seq != active_cfg_seq) {
    load_config();
    active_cfg_seq = cmd->cfg_seq;
  }
  if (n_ch == 0u || n_ch > OW_C66_MAX_CH || n_samp == 0u || n_samp > OW_C66_MAX_SAMPLES)
    return OW_C66_ERR_SIZE;

  CacheP_Inv((const void*)in, n_ch * n_samp * sizeof(float));
  C66Process(in, out, env, n_ch, n_samp);
  CacheP_wb((const void*)out, n_ch * n_samp * sizeof(float));
  CacheP_wb((const void*)env, n_ch * sizeof(float));
  return OW_C66_OK;
}

/* Serve the request in the command block, if there is a new one. The caller has
 * just refreshed its view of the block. Returns 1 if a request was served. */
static int serve_if_requested(void)
{
  const uint32_t req = cmd->req_seq;
  if (req == st->done_seq)
    return 0;
  const uint32_t t0 = TSCL;
  st->error    = process_request();
  st->cycles   = TSCL - t0;
  st->done_seq = req;                     /* last: the output is complete        */
  return 1;
}

/* How long the task stays awake after a request, in RTOS ticks (1 ms). */
#define OW_C66_ATTENTIVE_TICKS 100u

void ow_c66_run(void)
{
  uint32_t last_ping = 0u;
  uint32_t loops     = 0u;

  TSCL = 0u;                              /* any write starts the cycle counter  */
  CacheP_Inv((const void*)cmd, sizeof(*cmd));
  st->beat     = 0u;
  st->pong     = 0u;
  st->done_seq = cmd->req_seq;            /* whatever is there predates this start: not a request */
  st->error    = OW_C66_OK;
  st->cycles   = 0u;
  C66Init();
  ow_c66_mark(OW_C66_STAGE_TASK);

  uint32_t quiet = OW_C66_ATTENTIVE_TICKS;   /* ticks since the last request: start idle */

  for (;;) {                              /* once per RTOS tick (1 ms)           */
    poll_stop_request();
    CacheP_Inv((const void*)cmd, sizeof(*cmd));
    if (serve_if_requested())
      quiet = 0u;

    const uint32_t ping = cmd->ping;
    if (ping != last_ping) {
      last_ping = ping;
      st->pong  = ping + 1u;
    }
    if (++loops >= 10u) {                 /* heartbeat every 10 ms               */
      loops = 0u;
      st->beat++;
    }
    st->ticks = (uint32_t)xTaskGetTickCount();
    publish_status();

    /* While requests keep coming, do not sleep: watch the command block for the
     * rest of the tick, so a request is served within microseconds instead of
     * waiting for the next tick. After OW_C66_ATTENTIVE_TICKS without one the
     * task goes back to sleeping a tick at a time and the core idles. */
    if (quiet < OW_C66_ATTENTIVE_TICKS) {
      const TickType_t now = xTaskGetTickCount();
      quiet++;
      while (xTaskGetTickCount() == now) {
        CacheP_Inv((const void*)cmd, sizeof(*cmd));
        if (serve_if_requested()) {
          quiet = 0u;
          publish_status();
        }
      }
    } else {
      TaskP_sleep(1u);
    }
  }
}
