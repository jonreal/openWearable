/* Copyright 2026 Jonathan Realmuto

 Licensed under the Apache License, Version 2.0 (the "License");
 you may not use this file except in compliance with the License.
 You may obtain a copy of the License at

     http://www.apache.org/licenses/LICENSE-2.0

 Unless required by applicable law or agreed to in writing, software
 distributed under the License is distributed on an "AS IS" BASIS,
 WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 See the License for the specific language governing permissions and
 limitations under the License.
=============================================================================*/

#ifndef _CONFIG_H_
#define _CONFIG_H_

#include <stddef.h>
#include <stdint.h>

// App parameters by name, read from a JSON file.
//
// Each app lists its parameters once, in the ow_config[] table in its format.c
// (next to the log schema): name, type, where it lives in param_mem_t, default
// and allowed range. From that one table the library
//   - sets the defaults,
//   - applies a config file given with -c (apps/<app>/config/<name>.json),
//   - prints the values at start-up and writes them into every log header.
//
// A config file is one JSON object: { "loop_rate_hz": 1000, "gains": [1, 2] }.
// It needs to name only what differs from the defaults. A name that is not in
// the table, a value of the wrong kind, a wrong array length or a value outside
// its range is an error and the app does not start: a typo must not run silently
// with a default. JSON has no comments, so names say what the number is and in
// which unit (loop_rate_hz, not fs).

typedef enum {
  CFG_U32,       // uint32_t, whole number
  CFG_I32,       // int32_t, whole number
  CFG_FIX16,     // fix16_t (Q16.16); written as an ordinary number in the file
} cfg_type_t;

typedef struct {
  const char* name;      // key in the JSON file
  cfg_type_t  type;
  size_t      offset;    // offsetof(param_mem_t, field)
  uint32_t    count;     // 1 = a single number; N > 1 = an array of exactly N numbers
  double      def;       // default (every element, for an array)
  double      min, max;  // allowed range, inclusive
  uint32_t    live;      // CFG_LIVE: may also be changed while the app runs (command channel)
} cfg_param_t;

// Last field of a row, optional. Most parameters are read once when the cores start, so
// changing them mid-run would do nothing or leave the cores disagreeing; only rows marked
// CFG_LIVE are accepted from the command channel.
#define CFG_LIVE 1u

// The app's table (format.c). Every app defines it: an app with no settings of
// its own still lists the loop rate.
extern const cfg_param_t ow_config[];
extern const size_t      ow_config_count;

// Write the defaults into `param`, then apply `file` if it is not NULL.
// Returns 0, or -1 after printing what is wrong with the file.
int ConfigLoad(const char* file, void* param);

// Set one value by name (element `index` of an array). Returns 0, or -1 if the
// name is unknown or the value is outside its range; nothing is changed then.
int ConfigSet(void* param, const char* name, uint32_t index, double value);

// The same, for a command received while the app runs: refused (-1) unless the row
// is marked CFG_LIVE.
int ConfigSetLive(void* param, const char* name, double value);

// The current values as one JSON object on one line, e.g. for a log header.
// Returns the number of characters written (not counting the terminator).
int ConfigSprintJson(const void* param, char* buff, size_t size);

// The current values as "#Parameters:" comment lines, one per parameter.
void ConfigSprint(const void* param, char* buff);

// Turn what was given to -c into a path: a name without '/' means
// <app_dir>/config/<name>.json; anything with a '/' is taken as it is.
void ConfigPath(const char* app_dir, const char* arg, char* path, size_t size);

#endif /* _CONFIG_H_ */
