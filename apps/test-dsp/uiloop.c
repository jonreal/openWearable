#include "ui.h"
#include "config.h"
#include <stdlib.h>
#include <stdio.h>
#include <signal.h>
#include <string.h>

extern volatile sig_atomic_t input_ready;

void UiPrintMenu(const pru_mem_t* pru_mem) {
  printf(
  "\n\n---------------------------------------------------------------------\n"
  "test-dsp -- 8 channels from the PRU ring, filtered on a C66x (run with -p 1)\n\n"
  "Menu: r - print the current envelopes\n"
  "      s - start log\n"
  "      d - stop log\n"
  "      e - exit\n"
  "-----------------------------------------------------------------------\n");
  fflush(stdout);
}

// The eight envelopes and the health counters of the filter thread.
static void UiPrintReading(const pru_mem_t* pru_mem) {
  const dsp_out_t* d = &pru_mem->s->cpu_state.dsp;
  printf("\t\tblocks=%u drops=%u status=%d | env:", (unsigned)d->blocks, (unsigned)d->drops, (int)d->status);
  for (int i = 0; i < DSP_N_CH; i++)
    printf(" %.3f", fix16_to_float(d->env[i]));
  printf("\n");
}

int UiLoop(const pru_mem_t* pru_mem) {
  char input_char = 0;
  char input_string[256] = {0};
  char log_file[256] = "datalog/";

  UiPrintMenu(pru_mem);
  while (!UiShouldExit()) {   // Ctrl-C, a fault, or the -t limit ends the menu too
    // Clear inputs
    input_char = ' ';
    input_string[0] = '\0';

    // Wait for user input.
    if (input_ready) {
      scanf(" %c", &input_char);

      switch(input_char){

        // ---- Exit ----------------------------------------------------------
        case 'e' : {
          UiStopAndSaveLog();
          printf("done.\n");
          return 1;
        }

        // ---- Print the current envelopes ------------------------------------
        case 'r' : {
          UiPrintReading(pru_mem);
          break;
        }

        // ---- Start data collection -----------------------------------------
        case 's' : {
          printf("\t\tEnter trial name: ");
          fflush(stdout);

          // Wait for input.
          UiPollForUserInput();
          scanf(" %s", input_string);
          strcat(log_file, input_string);
          printf("\t\tSaving data to %s\n",log_file);
          UiNewLogFile(log_file);

          // Wait for user input to start saving data
          printf("\t\tPress enter to start collection...\n");
          fflush(stdout);
          UiPollForUserInput();
          scanf(" %c", &input_char);

          // Data collection loop
          UiStartLog();

          UiPrintMenu(pru_mem);
          break;
        }

        // ---- Stop data collection -----------------------------------------
        case 'd' : {
          if (!UiLogging())
            printf("\t\t Not currently logging data!\n");
          else
            UiStopAndSaveLog();

          log_file[0] = '\0';
          strcat(log_file, "datalog/");
          UiPrintMenu(pru_mem);
          break;
        }
      }
    }
  }
  return 1;
}

// Parameters for this run: the defaults from the ow_config[] table in format.c,
// then the config file if one was given (-c). Values derived from them are set here.
int PruLoadParams(const char* file, param_mem_t* param) {
  if (ConfigLoad(file, param) != 0)
    return -1;

  param->fs_ticks = HZ_TO_TICKS(param->fs_hz);   // loop period in PRU timer counts
  return 0;
}


