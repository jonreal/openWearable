"""test-ads1299 dashboard: the eight channels and the link health, live.

Field names are the ones in format.c. Run on the host, from the repository root:
    python -m gui.webhub.server --app test-ads1299
and start the app on the board with  -u <host address>.

The telemetry carries the newest sample 200 times a second, so at 500 SPS and above
the plots show a thinned-out view; the log (menu `s`, or -o <file>) has every sample.
Values are raw counts: 1 count = 4.5 V / gain / 2^23 at the input.
"""

from gui.webhub import Dashboard, TimePanel, Readout


def build():
    d = Dashboard(title="test-ads1299", x="frame")
    d.add(TimePanel("Channels 1-4", ["adc1", "adc2", "adc3", "adc4"], y="counts"))
    d.add(TimePanel("Channels 5-8", ["adc5", "adc6", "adc7", "adc8"], y="counts"))
    d.readout(Readout("samples read", "nsample"))
    d.readout(Readout("bad frames (should stay 0)", "nbad"))
    return d
