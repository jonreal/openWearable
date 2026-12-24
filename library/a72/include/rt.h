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

#ifndef _RT_H_
#define _RT_H_

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// Helpers for the A72 threads that pass data between the real-time cores (the
// C66x and C7x bridges). Linux is not a real-time system, but these two steps
// remove most of the delay an ordinary thread adds.

// Give the calling thread a real-time priority (SCHED_FIFO), so it runs as soon
// as it is ready instead of waiting its turn behind ordinary processes. Such a
// thread must never spin for long: every wait in it sleeps or is bounded.
// Needs root; on failure the thread simply stays an ordinary one.
#define RT_BRIDGE_PRIORITY 20
static inline void RtThisThread(const char* who, int priority) {
  struct sched_param sp;
  memset(&sp, 0, sizeof(sp));
  sp.sched_priority = priority;
  int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
  if (rc != 0)
    printf("%s: no real-time priority (%s); running as an ordinary thread.\n", who, strerror(rc));
}

static inline long RtMicrosSince(const struct timespec* t0) {
  struct timespec t1;
  clock_gettime(CLOCK_MONOTONIC, &t1);
  return (t1.tv_sec - t0->tv_sec) * 1000000L + (t1.tv_nsec - t0->tv_nsec) / 1000L;
}

// Wait for another core to answer. Answers normally come within a fraction of a
// millisecond, so look continuously for the first RT_SPIN_US, then sleep between
// looks so a late or missing answer does not hold a CPU.
#define RT_SPIN_US   300
#define RT_SLEEP_US  50
static inline void RtWaitStep(const struct timespec* t0) {
  if (RtMicrosSince(t0) >= RT_SPIN_US)
    usleep(RT_SLEEP_US);
}

#endif /* _RT_H_ */
