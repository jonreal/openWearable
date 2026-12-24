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

#include "dsp.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>

extern volatile sig_atomic_t sigexit;   // set by the SIGINT handler (ui.c)

// --- A72<->C66x mailbox -- MUST match c66/ow/src/ow_c66.h ------------------------
#define MB_CORE1      0xA8FF0000UL
#define MB_CORE2      0xA9FF0000UL
#define MB_LEN        0x10000UL
#define MB_MAGIC      0x3636574Fu        // "OW66"
#define MB_VERSION    2u
#define MB_MAX_SAMP   256u               // samples per channel per request

#define ST_MAGIC      0x0000             // status block (C66x writes)
#define ST_VERSION    0x0018
#define ST_DONE_SEQ   0x001C
#define ST_ERROR      0x0020
#define ST_CYCLES     0x0024
#define CMD_REQ_SEQ   0x0104             // command block (A72 writes)
#define CMD_N_CH      0x0108
#define CMD_N_SAMP    0x010C
#define CMD_CFG_SEQ   0x0110
#define CFG_NSECT     0x0200             // config block (A72 writes)
#define CFG_ALPHA     0x0204
#define CFG_SECTION   0x0208             // 5 floats per section
#define MB_INPUT      0x1000             // float in[ch][sample]
#define MB_ENV        0xF000             // float envelope[ch]

// Block pace: 10 ms, i.e. about 10 samples per block at a 1 kHz PRU loop. The
// state ring holds STATE_BUFF_LEN samples, so the worker may run late by most of
// a ring before samples are lost (counted in `drops`).
#define DSP_PERIOD_US   10000
#define DSP_TIMEOUT_US  100000           // a block takes well under 1 ms on the C66x

static int               g_fd  = -1;
static volatile uint8_t* g_mb  = NULL;
static pru_mem_t*        g_mem = NULL;
static pthread_t         g_thr;
static volatile int      g_run = 0;
static uint32_t          g_nch = 0;

// The mailbox is mapped as device memory: one aligned 32-bit access at a time.
static inline void     wr32(uint32_t off, uint32_t v) { *(volatile uint32_t*)(g_mb + off) = v; }
static inline uint32_t rd32(uint32_t off) { return *(volatile uint32_t*)(g_mb + off); }
static inline void     wrf(uint32_t off, float v) { uint32_t u; memcpy(&u, &v, 4); wr32(off, u); }
static inline float    rdf(uint32_t off) { uint32_t u = rd32(off); float v; memcpy(&v, &u, 4); return v; }

// --- weak default hooks: an app that does not use the service ---------------------
__attribute__((weak)) uint32_t DspChannels(void) { return 0; }
__attribute__((weak)) void     DspConfig(dsp_config_t* cfg) { cfg->n_sections = 0; cfg->env_alpha = 1.0f; }
__attribute__((weak)) float    DspSample(const state_t* s, uint32_t ch) { (void)s; (void)ch; return 0.0f; }
__attribute__((weak)) void     DspPublish(pru_mem_t* mem, const dsp_result_t* r) { (void)mem; (void)r; }

// Request one block and wait for it. Returns 0, a C66x error code, or -1 on timeout.
static int dsp_request(uint32_t n_samp, uint32_t cfg_seq) {
  uint32_t req = rd32(ST_DONE_SEQ) + 1u;
  wr32(CMD_N_CH, g_nch);
  wr32(CMD_N_SAMP, n_samp);
  wr32(CMD_CFG_SEQ, cfg_seq);
  wr32(CMD_REQ_SEQ, req);                // last: this is what the C66x acts on
  for (long waited = 0; rd32(ST_DONE_SEQ) != req; waited += 100) {
    if (waited >= DSP_TIMEOUT_US) return -1;
    usleep(100);
  }
  return (int)rd32(ST_ERROR);
}

static void* dsp_thread(void* arg) {
  (void)arg;
  // Keep the control-side signals on the main thread (see nn.c).
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGALRM);
  sigaddset(&set, SIGIO);
  sigaddset(&set, SIGINT);
  pthread_sigmask(SIG_BLOCK, &set, NULL);

  const shared_mem_t* s = g_mem->s;
  const uint32_t cfg_seq = rd32(CMD_CFG_SEQ) + 1u;      // a new value: the C66x reloads the config
  dsp_result_t res;
  memset(&res, 0, sizeof(res));
  res.n_ch = g_nch;

  // cbuff_index is the newest slot the PRU has completed.
  uint32_t next = (s->cbuff_index + 1u) % STATE_BUFF_LEN;   // first slot not yet sent
  uint32_t expect = 0;                                   // frame number that slot should carry
  int have_expect = 0;
  int said = 0;

  while (g_run && !sigexit) {
    const uint32_t head = (s->cbuff_index + 1u) % STATE_BUFF_LEN;   // the slot the PRU fills next
    uint32_t n = (head + STATE_BUFF_LEN - next) % STATE_BUFF_LEN;
    if (n > MB_MAX_SAMP) n = MB_MAX_SAMP;

    if (n > 0) {
      for (uint32_t i = 0; i < n; i++) {
        const state_t* st = &s->state[(next + i) % STATE_BUFF_LEN];
        if (i == 0) {                                    // a gap in frame numbers = samples lost
          if (have_expect && st->frame != expect) res.drops += st->frame - expect;
          have_expect = 1;
        }
        for (uint32_t c = 0; c < g_nch; c++)
          wrf(MB_INPUT + 4u * (c * n + i), DspSample(st, c));
        res.stamp = st->frame;
      }
      expect = res.stamp + 1u;
      next = (next + n) % STATE_BUFF_LEN;

      res.status = dsp_request(n, cfg_seq);
      if (res.status == 0) {
        for (uint32_t c = 0; c < g_nch; c++)
          res.env[c] = rdf(MB_ENV + 4u * c);
        res.cycles = rd32(ST_CYCLES);
        res.blocks++;
      }
      DspPublish(g_mem, &res);
      if (res.blocks + (res.status != 0) == 1 && !said) {   // one line when the first block returns
        said = 1;
        printf("DSP: first block: %u samples, status %d, %u C66x cycles.\n", (unsigned)n, (int)res.status, (unsigned)res.cycles);
      }
    }
    usleep(DSP_PERIOD_US);
  }
  return NULL;
}

int DspStart(pru_mem_t* pru_mem, int core) {
  g_mem = pru_mem;
  g_nch = DspChannels();
  if (g_nch == 0 || g_nch > DSP_MAX_CH) {
    printf("DSP: this app defines no channels to filter (DspChannels).\n");
    return -1;
  }
  if (core != 1 && core != 2) { printf("DSP: core must be 1 or 2.\n"); return -1; }

  g_fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (g_fd < 0) { printf("DSP: open(/dev/mem) failed\n"); return -1; }
  unsigned long base = (core == 1) ? MB_CORE1 : MB_CORE2;
  g_mb = (volatile uint8_t*)mmap(NULL, MB_LEN, PROT_READ | PROT_WRITE, MAP_SHARED, g_fd, base);
  if (g_mb == MAP_FAILED) {
    printf("DSP: mmap(0x%lx) failed\n", base);
    close(g_fd); g_fd = -1; g_mb = NULL;
    return -1;
  }
  if (rd32(ST_MAGIC) != MB_MAGIC || rd32(ST_VERSION) != MB_VERSION) {
    printf("DSP: C66x core %d is not running the openWearable firmware (c66/ow).\n", core);
    DspStop();
    return -1;
  }

  dsp_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  DspConfig(&cfg);
  if (cfg.n_sections > DSP_MAX_SECTIONS) cfg.n_sections = DSP_MAX_SECTIONS;
  wr32(CFG_NSECT, cfg.n_sections);
  wrf(CFG_ALPHA, cfg.env_alpha);
  for (uint32_t i = 0; i < DSP_MAX_SECTIONS; i++) {
    const float* k = &cfg.section[i].b0;
    for (uint32_t j = 0; j < 5; j++)
      wrf(CFG_SECTION + 20u * i + 4u * j, k[j]);
  }

  printf("DSP: C66x core %d, %u channels, %u biquad sections; starting the filter thread.\n",
         core, (unsigned)g_nch, (unsigned)cfg.n_sections);

  g_run = 1;
  if (pthread_create(&g_thr, NULL, dsp_thread, NULL) != 0) {
    printf("DSP: pthread_create failed\n");
    g_run = 0;
    DspStop();
    return -1;
  }
  return 0;
}

void DspStop(void) {
  if (g_run) {
    g_run = 0;
    pthread_join(g_thr, NULL);
  }
  if (g_mb && g_mb != MAP_FAILED) {
    munmap((void*)g_mb, MB_LEN);
    g_mb = NULL;
  }
  if (g_fd >= 0) { close(g_fd); g_fd = -1; }
}
