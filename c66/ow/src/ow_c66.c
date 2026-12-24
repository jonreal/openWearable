/* openWearable C66x service: a heartbeat and a ping/pong word in the mailbox.
 * It proves the core boots, the RTOS tick runs, and the A72 and the C66x can
 * exchange data through shared memory. Signal-processing work replaces the body
 * of ow_c66_run() later; the mailbox and the start-up path stay.
 */
#include <ti/osal/osal.h>
#include <ti/osal/TaskP.h>
#include <ti/osal/CacheP.h>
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

static ow_c66_status_t* const st  = (ow_c66_status_t*)MAILBOX_ADDR;
static ow_c66_cmd_t*    const cmd = (ow_c66_cmd_t*)(MAILBOX_ADDR + OW_C66_CMD_OFFSET);

static void publish(void)                 /* cache -> memory, where the A72 reads */
{
  CacheP_wb((const void*)st, sizeof(*st));
}

void ow_c66_mark(uint32_t stage)
{
  st->magic = OW_C66_MAGIC;
  st->core  = CORE_ID;
  st->stage = stage;
  publish();
}

void ow_c66_run(void)
{
  uint32_t last_ping = 0u;

  st->beat = 0u;
  st->pong = 0u;
  ow_c66_mark(OW_C66_STAGE_TASK);

  for (;;) {
    CacheP_Inv((const void*)cmd, sizeof(*cmd));        /* pick up the A72's ping  */
    uint32_t ping = cmd->ping;
    if (ping != last_ping) {
      last_ping = ping;
      st->pong  = ping + 1u;
    }
    st->beat++;
    st->ticks = (uint32_t)xTaskGetTickCount();
    publish();
    TaskP_sleep(10u);                                  /* 10 ticks = 10 ms        */
  }
}
