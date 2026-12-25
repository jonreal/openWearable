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

#ifndef _CMD_H_
#define _CMD_H_

#include "mem_types.h"

// Commands from a host while the app runs, UDP port 1501 (the return path of the
// telemetry on port 1500; started together with it by -u <host>). A background
// thread, off the real-time path, receives ASCII lines "<name> <value>\n".
//
// Safety: one arm gate. "arm 1" / "arm 0" sets or clears ARM_ARMED in the shared
// arm word; every other command is applied only while armed. The channel is
// disarmed when the app starts and when it ends, and the host side disarms when
// its operator goes away. There are no acknowledgements: an app echoes what it
// applied, and `armed`, into its telemetry, and the operator's display shows the echo.
//
// Two commands belong to the library and work whether armed or not, because they
// do not act on anything: "record_start <trial>" starts a log in datalog/<trial>
// and "record_stop" ends it.
//
// What any other name means is the app's: CmdApply() is a per-app hook. The default
// accepts the parameters the app marked CFG_LIVE in its ow_config[] table
// (format.c), range-checked; an app overrides it for anything else. It returns 0
// if the command was applied and -1 if it was refused.
//
// While a log is being written, every command is also recorded in its event log
// (log.h): "set" when applied, "refused" when not, "ignored" when it arrived
// disarmed, and "arm" / "disarm".
void CmdInit(pru_mem_t* pm);
void CmdCleanup(void);
int  CmdApply(pru_mem_t* pm, const char* name, float value);   // 0 = applied, -1 = refused

#endif /* _CMD_H_ */
