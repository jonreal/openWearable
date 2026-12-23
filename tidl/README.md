# tidl/ — C7x + MMA deep-learning firmware

**TIDL** = *TI Deep Learning*, TI's inference stack for the **C7x + MMA** accelerator on the
J721E/TDA4VM. This tree holds the **two ways** openWearable runs neural nets on the C7x — pick one:

| Path | Dir | Use it when |
|------|-----|-------------|
| **openWearable — default** | [`ow/`](ow/) | You want NN inference in an OW app. A **fleet-free** C7x firmware — no TIOVX, no 6-core `vision_apps` barrier — driven over a simple A72↔C7x shared-memory mailbox. Committed prebuilt firmware; deploy is `make -C tidl/ow install` (symlink). This is what the template's `-n/-i` path uses. |
| **TI vision_apps fleet — expert** | [`vision-apps/`](vision-apps/) | You need TI's full TIOVX/`vision_apps` stack (e.g. the resnet OSRT proof). Requires the whole 6-core fleet up **and** the complete PSDK firmware environment — heavier and tightly coupled. |

## Which one for the fleet
**`ow/` is the default** for student boards and OW apps: it runs the C7x standalone on the base
openWearable DTB, with no external firmware fleet. Reach for `vision-apps/` only when you
specifically need TI's TIOVX graph runtime.

## Versions
| Path | TI Processor SDK RTOS | Model compiler (edgeai-tidl-tools) |
|---|---|---|
| `ow/` | 11.02.02.04 | `11_02_20_00` |
| `vision-apps/` | 10.01.00.04 | `10_01_00_02` |

The two paths provide alternative firmware for the same C7x core and are not used together. Each
needs model artifacts compiled by its own edgeai-tidl-tools release. Component versions and
download locations: [`vision-apps/MANIFEST.md`](vision-apps/MANIFEST.md).

## Further reading
- **`ow/`** — [`ow/README.md`](ow/README.md) (deploy, run, rebuild), `ow/src/PROVENANCE.md` (origin of
  each source file), `ow/firmware/PROVENANCE.md` (the committed image and its verification),
  [`ow/models/README.md`](ow/models/README.md) (compiling models).
- **`vision-apps/`** — `MANIFEST.md`, `patches/README.md` and the full guide
  [`../docs/C7X-TIDL.md`](../docs/C7X-TIDL.md).
