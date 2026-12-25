"""test-hx711 dashboard: the bridge reading, live.

Field names are the ones in format.c. Run on the host, from the repository root:
    python -m gui.webhub.server --app test-hx711
and start the app on the board with  -u <host address>.

hx_raw is the raw 24-bit reading in counts; it changes about ten times a second (the
HX711's conversion rate), so the trace is a staircase. hx_count counts conversions.
"""

from gui.webhub import Dashboard, TimePanel, Readout


def build():
    d = Dashboard(title="test-hx711", x="frame")
    d.add(TimePanel("Bridge reading", ["hx_raw"], y="counts", step=True))
    d.readout(Readout("reading (counts)", "hx_raw"))
    d.readout(Readout("conversions", "hx_count"))
    return d
