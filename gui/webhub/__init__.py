"""openWearable web hub — shared host-side scope/telemetry stack.

`gui/` is the host "library/": reusable machinery lives here; each app hand-rolls a
thin instance in `apps/<app>/gui/dashboard.py` using these primitives.
"""

from gui.webhub.dashboard import (
    Dashboard, TimePanel, Slider, Toggle, Readout, auto_dashboard, load_app_dashboard,
)

__all__ = ["Dashboard", "TimePanel", "Slider", "Toggle", "Readout",
           "auto_dashboard", "load_app_dashboard"]
