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

#ifndef _REPLAYER_H_
#define _REPLAYER_H_

#include "mem_types.h"
#include "replay.h"

// A72 side of replay (library/common/include/replay.h): reads a recorded trial
// and keeps the shared ring filled for the real-time core that pops it.
// Enable at run time with -r <file>.
//
// The file is an openWearable log (the format the logger writes; utils/owlog.py
// can also write one from any data). Its 32-bit columns, except `frame`, become
// the values of a replay frame, in file order, up to REPLAY_MAX_CH.
//
// The file is played once. When its last frame has been taken, ReplayFinished()
// turns true and the run ends by itself, so "replay this trial and log what the
// app does with it" needs no timing: app -r trial -o result.

int  ReplayStart(pru_mem_t* pru_mem, const char* file);   // 0 on success
void ReplayStop(void);
int  ReplayFinished(void);                                // 1 once the whole file has been taken

#endif /* _REPLAYER_H_ */
