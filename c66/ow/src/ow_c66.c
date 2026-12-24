/* openWearable C66x service: a per-channel band-pass filter and envelope on
 * blocks of samples the A72 passes through the mailbox, plus a heartbeat and a
 * ping/pong word that show the core is alive. See ow_c66.h for the protocol.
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

/* Filter memory, kept between requests so consecutive blocks form one stream. */
typedef struct {
  float z1[OW_C66_MAX_SECTIONS];          /* transposed direct form II state     */
  float z2[OW_C66_MAX_SECTIONS];
  float power;                            /* smoothed y*y                        */
} channel_t;

static channel_t       chan[OW_C66_MAX_CH];
static ow_c66_config_t active;            /* private copy of the config in use   */
static uint32_t        active_cfg_seq = 0xFFFFFFFFu;

static void publish_status(void)          /* cache -> memory, where the A72 reads */
{
  CacheP_wb((const void*)st, sizeof(*st));
}

void ow_c66_mark(uint32_t stage)
{
  st->magic   = OW_C66_MAGIC;
  st->core    = CORE_ID;
  st->version = OW_C66_VERSION;
  st->stage   = stage;
  publish_status();
}

/* Take the A72's config and clear the filter memory. */
static void load_config(void)
{
  uint32_t c, s;
  CacheP_Inv((const void*)cfg, sizeof(*cfg));
  active.n_sections = cfg->n_sections;
  active.env_alpha  = cfg->env_alpha;
  for (s = 0u; s < OW_C66_MAX_SECTIONS; ++s)
    active.section[s] = cfg->section[s];
  for (c = 0u; c < OW_C66_MAX_CH; ++c) {
    for (s = 0u; s < OW_C66_MAX_SECTIONS; ++s) {
      chan[c].z1[s] = 0.0f;
      chan[c].z2[s] = 0.0f;
    }
    chan[c].power = 0.0f;
  }
}

/* One channel, one block: biquad cascade, then the envelope. */
static void process_channel(channel_t* ch, const float* x, float* y, uint32_t n, float* envelope)
{
  uint32_t i, s;
  const uint32_t ns    = active.n_sections;
  const float    alpha = active.env_alpha;
  float power = ch->power;

  for (i = 0u; i < n; ++i) {
    float v = x[i];
    for (s = 0u; s < ns; ++s) {
      const float w = active.section[s].b0 * v + ch->z1[s];
      ch->z1[s] = active.section[s].b1 * v - active.section[s].a1 * w + ch->z2[s];
      ch->z2[s] = active.section[s].b2 * v - active.section[s].a2 * w;
      v = w;
    }
    y[i]  = v;
    power = power + alpha * (v * v - power);
  }
  ch->power = power;
  *envelope = sqrtf(power);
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
  uint32_t c;

  if (cmd->cfg_seq != active_cfg_seq) {
    load_config();
    active_cfg_seq = cmd->cfg_seq;
  }
  if (n_ch == 0u || n_ch > OW_C66_MAX_CH || n_samp == 0u || n_samp > OW_C66_MAX_SAMPLES ||
      active.n_sections > OW_C66_MAX_SECTIONS)
    return OW_C66_ERR_SIZE;

  CacheP_Inv((const void*)in, n_ch * n_samp * sizeof(float));
  for (c = 0u; c < n_ch; ++c)
    process_channel(&chan[c], &in[c * n_samp], &out[c * n_samp], n_samp, &env[c]);
  CacheP_wb((const void*)out, n_ch * n_samp * sizeof(float));
  CacheP_wb((const void*)env, n_ch * sizeof(float));
  return OW_C66_OK;
}

void ow_c66_run(void)
{
  uint32_t last_ping = 0u;
  uint32_t loops     = 0u;

  TSCL = 0u;                              /* any write starts the cycle counter  */
  st->beat     = 0u;
  st->pong     = 0u;
  st->done_seq = 0u;
  st->error    = OW_C66_OK;
  st->cycles   = 0u;
  ow_c66_mark(OW_C66_STAGE_TASK);

  for (;;) {                              /* once per RTOS tick (1 ms)           */
    poll_stop_request();
    CacheP_Inv((const void*)cmd, sizeof(*cmd));

    const uint32_t req = cmd->req_seq;
    if (req != st->done_seq) {
      const uint32_t t0 = TSCL;
      st->error    = process_request();
      st->cycles   = TSCL - t0;
      st->done_seq = req;                 /* last: the output is complete        */
    }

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
    TaskP_sleep(1u);
  }
}
