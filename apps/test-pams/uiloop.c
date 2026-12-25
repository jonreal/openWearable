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
  "Pd = %3.2f\n\n"
  "Menu: p - set Pd (desired muscle pressure)\n"
  "      s - start log\n"
  "      d - stop log\n"
  "      e - exit\n"
  "-----------------------------------------------------------------------\n",
  fix16_to_float(pru_mem->p->Pd));
  fflush(stdout);
}

int UiLoop(const pru_mem_t* pru_mem) {
  char input_char = 0;
  char input_string[256] = {0};
  char log_file[256] = "datalog/";
  float input_float = 0;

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

        // ---- Set Pd (desired muscle pressure) ------------------------------
        case 'p' : {
          printf("\t\tEnter Pd: ");
          fflush(stdout);
          UiPollForUserInput();
          scanf(" %f", &input_float);
          // through the parameter table: range-checked, and recorded in the event log
          if (UiSetParam("muscle_pressure_setpoint", input_float) != 0)
            printf("\t\tRefused: outside the range in format.c.\n");
          UiPrintMenu(pru_mem);
          break;
        }

        // ---- Start data collection -----------------------------------------
        case 's' : {
          printf("\t\tEnter trial name: ");
          fflush(stdout);
          UiPollForUserInput();
          scanf(" %s", input_string);
          strcat(log_file, input_string);
          printf("\t\tSaving data to %s\n", log_file);
          UiNewLogFile(log_file);

          printf("\t\tPress enter to start collection...\n");
          fflush(stdout);
          UiPollForUserInput();
          scanf(" %c", &input_char);

          UiStartLog();
          UiPrintMenu(pru_mem);
          break;
        }

        // ---- Stop data collection ------------------------------------------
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
