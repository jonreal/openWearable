# test-fault — fault injection for the fail-stop path

Runs the bare multi-core loop and, at a chosen frame, breaks it on purpose. Every
case must end the same way: both PRUs leave their loops through cleanup, the R5F
stops calling its hooks, and the A72 prints one `[FAULT]` line and exits with
status 2. No peripherals are used.

```sh
cd apps/test-fault && make
OW_FAULT=<mode> apps/bin/test-fault -t 5      # -t: end by itself after 5 s if nothing happens
```

| `OW_FAULT` | What is injected (at frame 2000, or `OW_FAULT_FRAME`) | Expected report |
|---|---|---|
| unset / 0 | nothing | clean exit after `-t`, status 0 |
| 1 | PRU1 hook calls `ErrorRaise(ERR_APP, 0xF001)` | code 7, core PRU1, context 0x00f001 |
| 2 | PRU1 hook never returns | code 6 (peer timeout), core PRU0 |
| 3 | PRU0 hook never returns | code 6 (peer timeout), core PRU1 |
| 4 | R5F hook calls `ErrorRaise(ERR_APP, 0xF004)` | code 7, core R5F, context 0x00f004 |
| 5 | R5F hook never returns | code 9 (R5F heartbeat lost), core PRU0 |

Fault codes are `error_code_t` in `library/common/include/error.h`.
