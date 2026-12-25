"""template dashboard: what the web console shows for this app.

Field names are the ones in format.c. Run on the host, from the repository root:
    python -m gui.webhub.server --app template
and start the app on the board with  -u <host address>.
"""

from gui.webhub import Dashboard, TimePanel, Slider, Readout


def build():
    d = Dashboard(title="template", x="frame")
    d.add(TimePanel("Core counters", ["pru0var", "pru1var", "r5fvar"]))
    d.add(TimePanel("C66x envelopes (-p)", ["env1", "env2", "env3", "env4"]))
    d.add(TimePanel("C7x outputs (-n -i)", ["nn_y0", "nn_y1", "nn_y5", "nn_y7"]))
    d.add(TimePanel("Setpoint (echo of the slider)", ["setpoint"]))

    # Numbers better read than plotted: these should all stay 0.
    d.readout(Readout("dropped samples", "dsp_drops"))
    d.readout(Readout("C66x status", "dsp_status"))
    d.readout(Readout("C7x status", "nn_status"))

    # Controls go to the board's command channel and apply only while ARMED.
    # `echo` is the telemetry field that shows what the board applied.
    d.control(Slider("setpoint", cmd="setpoint", echo="setpoint", lo=-1, hi=1, step=0.05))
    return d
