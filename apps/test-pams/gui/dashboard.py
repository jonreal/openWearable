"""test-pams dashboard: pressures and the valve command, live. View only.

Field names are the ones in format.c. Run on the host, from the repository root:
    python -m gui.webhub.server --app test-pams
and start the app on the board with  -u <host address>.

No controls are declared: this app drives valves, and the pressure target is set from
the app's own menu on the board.
"""

from gui.webhub import Dashboard, TimePanel


def build():
    d = Dashboard(title="test-pams", x="frame")
    d.add(TimePanel("Muscle pressure", ["pm_raw", "pm", "pd"]))
    d.add(TimePanel("Reservoir pressure", ["p_res"]))
    d.add(TimePanel("Valve command", ["u"], step=True))
    return d
