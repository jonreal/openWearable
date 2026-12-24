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

#include "config.h"
#include "cJSON.h"
#include "fix16.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cfg_param_t* find(const char* name) {
  for (size_t i = 0; i < ow_config_count; i++)
    if (strcmp(ow_config[i].name, name) == 0)
      return &ow_config[i];
  return NULL;
}

// Every supported type is 32 bits wide; the parameter memory is shared with the
// real-time cores, so write whole words.
static void put(void* param, const cfg_param_t* p, uint32_t index, double v) {
  volatile uint32_t* w = (volatile uint32_t*)((char*)param + p->offset) + index;
  switch (p->type) {
    case CFG_U32:   *w = (uint32_t)v;                       break;
    case CFG_I32:   *w = (uint32_t)(int32_t)v;              break;
    case CFG_FIX16: *w = (uint32_t)fix16_from_float((float)v); break;
  }
}

static double get(const void* param, const cfg_param_t* p, uint32_t index) {
  uint32_t w = *((const volatile uint32_t*)((const char*)param + p->offset) + index);
  switch (p->type) {
    case CFG_U32:   return (double)w;
    case CFG_I32:   return (double)(int32_t)w;
    case CFG_FIX16: return (double)fix16_to_float((fix16_t)w);
  }
  return 0.0;
}

// Why a value cannot be used, or NULL if it can.
static const char* refuse(const cfg_param_t* p, double v) {
  if (isnan(v) || v < p->min || v > p->max)
    return "is outside its range";
  if (p->type != CFG_FIX16 && v != floor(v))
    return "must be a whole number";
  return NULL;
}

int ConfigSet(void* param, const char* name, uint32_t index, double value) {
  const cfg_param_t* p = find(name);
  if (p == NULL || index >= p->count || refuse(p, value) != NULL)
    return -1;
  put(param, p, index, value);
  return 0;
}

int ConfigSetLive(void* param, const char* name, double value) {
  const cfg_param_t* p = find(name);
  if (p == NULL || !p->live)
    return -1;
  return ConfigSet(param, name, 0, value);
}

static void list_names(void) {
  fprintf(stderr, "  this app's parameters:");
  for (size_t i = 0; i < ow_config_count; i++)
    fprintf(stderr, " %s", ow_config[i].name);
  fprintf(stderr, "\n");
}

int ConfigLoad(const char* file, void* param) {
  for (size_t i = 0; i < ow_config_count; i++)
    for (uint32_t k = 0; k < ow_config[i].count; k++)
      put(param, &ow_config[i], k, ow_config[i].def);
  if (file == NULL)
    return 0;

  FILE* fp = fopen(file, "rb");
  if (fp == NULL) {
    fprintf(stderr, "config: cannot open %s\n", file);
    return -1;
  }
  char text[16384];
  size_t n = fread(text, 1, sizeof(text) - 1, fp);
  int whole = feof(fp);
  fclose(fp);
  text[n] = '\0';
  if (!whole) {
    fprintf(stderr, "config: %s is larger than %u bytes\n", file, (unsigned)sizeof(text) - 1);
    return -1;
  }

  cJSON* root = cJSON_Parse(text);
  if (root == NULL || !cJSON_IsObject(root)) {
    const char* at = cJSON_GetErrorPtr();
    fprintf(stderr, "config: %s is not a JSON object", file);
    if (root == NULL && at != NULL)
      fprintf(stderr, " (error near: %.30s)", at);
    fprintf(stderr, "\n");
    cJSON_Delete(root);
    return -1;
  }

  // Check everything first and change nothing unless the whole file is good.
  int bad = 0;
  for (int pass = 0; pass < 2 && !bad; pass++) {
    for (const cJSON* item = root->child; item != NULL; item = item->next) {
      const cfg_param_t* p = find(item->string);
      if (p == NULL) {
        fprintf(stderr, "config: %s: \"%s\" is not a parameter of this app\n", file, item->string);
        list_names();
        bad = 1;
        continue;
      }
      int is_array = cJSON_IsArray(item);
      uint32_t len = is_array ? (uint32_t)cJSON_GetArraySize(item) : 1u;
      if ((p->count > 1) != is_array || len != p->count) {
        if (p->count > 1)
          fprintf(stderr, "config: %s: \"%s\" must be an array of %u numbers\n", file, p->name, (unsigned)p->count);
        else
          fprintf(stderr, "config: %s: \"%s\" must be a single number\n", file, p->name);
        bad = 1;
        continue;
      }
      for (uint32_t k = 0; k < len; k++) {
        const cJSON* v = is_array ? cJSON_GetArrayItem(item, (int)k) : item;
        const char* why = cJSON_IsNumber(v) ? refuse(p, v->valuedouble) : "must be a number";
        if (why != NULL) {
          fprintf(stderr, "config: %s: \"%s\" %s (allowed: %g to %g)\n", file, p->name, why, p->min, p->max);
          bad = 1;
        } else if (pass == 1) {
          put(param, p, k, v->valuedouble);
        }
      }
    }
  }
  cJSON_Delete(root);
  return bad ? -1 : 0;
}

int ConfigSprintJson(const void* param, char* buff, size_t size) {
  size_t n = 0;
  n += (size_t)snprintf(buff + n, size - n, "{");
  for (size_t i = 0; i < ow_config_count && n < size; i++) {
    const cfg_param_t* p = &ow_config[i];
    n += (size_t)snprintf(buff + n, size - n, "%s\"%s\": %s", i ? ", " : "", p->name, p->count > 1 ? "[" : "");
    for (uint32_t k = 0; k < p->count && n < size; k++)
      n += (size_t)snprintf(buff + n, size - n, "%s%.10g", k ? ", " : "", get(param, p, k));
    if (p->count > 1 && n < size)
      n += (size_t)snprintf(buff + n, size - n, "]");
  }
  if (n < size)
    n += (size_t)snprintf(buff + n, size - n, "}");
  if (n >= size) {                    // did not fit: leave a valid, empty object
    n = (size_t)snprintf(buff, size, "{}");
  }
  return (int)n;
}

void ConfigSprint(const void* param, char* buff) {
  int n = sprintf(buff, "\n#Parameters:\n");
  for (size_t i = 0; i < ow_config_count; i++) {
    const cfg_param_t* p = &ow_config[i];
    n += sprintf(buff + n, "#\t%s =", p->name);
    for (uint32_t k = 0; k < p->count; k++)
      n += sprintf(buff + n, " %.10g", get(param, p, k));
    n += sprintf(buff + n, "\n");
  }
  sprintf(buff + n, "#");
}

void ConfigPath(const char* app_dir, const char* arg, char* path, size_t size) {
  if (strchr(arg, '/') != NULL) {
    snprintf(path, size, "%s", arg);
    return;
  }
  size_t len = strlen(arg);
  int has_ext = len > 5 && strcmp(arg + len - 5, ".json") == 0;
  snprintf(path, size, "%s/config/%s%s", app_dir, arg, has_ext ? "" : ".json");
}
