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
  "test-fault -- injects a fault to exercise the fail-stop path (see README.md)\n\n"
  "Menu: s - start log\n"
  "      d - stop log\n"
  "      e - exit\n"
  "-----------------------------------------------------------------------\n");
  fflush(stdout);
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

// The fault to inject comes from the environment, so one binary serves every
// case:  OW_FAULT=<mode> [OW_FAULT_FRAME=<n>] apps/bin/test-fault -t 5
// Modes are the FAULT_* values in state.h; unset or 0 runs normally.
// Parameters for this run: the defaults from the ow_config[] table in format.c,
// then the config file if one was given (-c). Values derived from them are set here.
int PruLoadParams(const char* file, param_mem_t* param) {
  if (ConfigLoad(file, param) != 0)
    return -1;

  // The self-test injects a fault without a file: OW_FAULT / OW_FAULT_FRAME override.
  const char* mode  = getenv("OW_FAULT");
  const char* frame = getenv("OW_FAULT_FRAME");
  if (mode)  param->fault_mode  = (uint32_t) atoi(mode);
  if (frame) param->fault_frame = (uint32_t) atoi(frame);

  param->fs_ticks = HZ_TO_TICKS(param->fs_hz);   // loop period in PRU timer counts
  return 0;
}
