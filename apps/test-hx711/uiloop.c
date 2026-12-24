#include "ui.h"
#include "config.h"
#include <stdlib.h>
#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

extern volatile sig_atomic_t input_ready;

void UiPrintMenu(const pru_mem_t* pru_mem) {
  printf(
  "\n\n---------------------------------------------------------------------\n"
  "Menu: r - print current HX711 reading\n"
  "      w - watch the reading live (Enter to stop)\n"
  "      s - start log\n"
  "      d - stop log\n"
  "      e - exit\n"
  "-----------------------------------------------------------------------\n");
  fflush(stdout);
}

// Latest completed state slot: raw counts + conversions read so far.
static void UiPrintReading(const pru_mem_t* pru_mem) {
  uint32_t i = (pru_mem->s->cbuff_index + STATE_BUFF_LEN - 1) % STATE_BUFF_LEN;
  printf("\t\thx_raw = %9d   conversions = %u   ",
         (int) pru_mem->s->state[i].hx_raw,
         (unsigned) pru_mem->s->state[i].hx_count);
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

        // ---- Print the latest reading -------------------------------------
        case 'r' : {
          UiPrintReading(pru_mem);
          printf("\n");
          break;
        }

        // ---- Watch: live reading at ~10 Hz until Enter ----------------------
        case 'w' : {
          printf("\t\twatching -- press Enter to stop\n");
          input_ready = 0;
          while (!input_ready) {
            printf("\r");
            UiPrintReading(pru_mem);
            fflush(stdout);
            usleep(100000);
          }
          printf("\n");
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
