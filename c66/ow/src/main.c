/* openWearable C66x firmware entry: start the RTOS and run the service task.
 *
 * Follows the start-up order of TI's vision_apps C66x main (cache setup, OS_init,
 * one task, OS_start) without the vision_apps framework: no OpenVX, no IPC
 * service, no app_utils. The resource table TI's Linux remoteproc driver expects
 * is TI's own, included unchanged.
 */
#include <stdint.h>
#include <stddef.h>
#include <ti/osal/osal.h>
#include <ti/osal/TaskP.h>
#include <ti/osal/CacheP.h>
#include <app_ipc_rsctable.h>     /* defines the .resource_table section contents */
#include "ow_c66.h"

/* The firmware carveout lies in one 16 MiB cache-control block (the C66x sets
 * cacheability per 16 MiB). Code and data need the cache; the mailbox page is in
 * the same block, which is why ow_c66.c writes it back explicitly. */
#if defined(CPU_c6x_1)
  #define CARVEOUT_BLOCK  0xA8000000u
#else
  #define CARVEOUT_BLOCK  0xA9000000u
#endif
#define BLOCK_SIZE        0x01000000u

static uint8_t task_stack[16u * 1024u] __attribute__((section(".bss:taskStackSection"), aligned(8192)));

static void service_task(void* a0, void* a1)
{
  (void)a0; (void)a1;
  ow_c66_run();
}

int main(void)
{
  TaskP_Params params;

  CacheP_setMar((void*)CARVEOUT_BLOCK, BLOCK_SIZE, CacheP_Mar_ENABLE);
  ow_c66_mark(OW_C66_STAGE_MAIN);

  ow_c66_os_init();               /* routes the tick-timer interrupt through the boot firmware */
  ow_c66_mark(OW_C66_STAGE_OS_INIT);

  TaskP_Params_init(&params);
  params.priority  = 8;
  params.stack     = task_stack;
  params.stacksize = sizeof(task_stack);
  (void)TaskP_create(&service_task, &params);

  OS_start();                     /* does not return */
  return 0;
}
