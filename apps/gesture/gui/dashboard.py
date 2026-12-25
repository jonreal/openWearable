"""gesture dashboard: EMG in, envelopes, the model's scores and its decision.

Field names are the ones in format.c. Run on the host, from the repository root:
    python -m gui.webhub.server --app gesture
and start the app on the board with  -u <host address>.

Gestures are numbered 0..5: rest, fist, wrist flexion, wrist extension, radial
deviation, ulnar deviation. With a replayed recording, `label` is the recording's
own label for each sample (1..6 for those gestures, 0 where it has none).
"""

from gui.webhub import Dashboard, TimePanel, Readout


def build():
    d = Dashboard(title="gesture", x="frame")
    d.add(TimePanel("Decision and label", ["gesture", "label"], step=True))
    d.add(TimePanel("Scores", ["score1", "score2", "score3", "score4", "score5", "score6"]))
    d.add(TimePanel("Envelopes 1-4", ["env1", "env2", "env3", "env4"]))
    d.add(TimePanel("Envelopes 5-8", ["env5", "env6", "env7", "env8"]))
    d.add(TimePanel("EMG 1-4", ["emg1", "emg2", "emg3", "emg4"], y="counts"))
    d.add(TimePanel("EMG 5-8", ["emg5", "emg6", "emg7", "emg8"], y="counts"))

    d.readout(Readout("gesture", "gesture"))
    d.readout(Readout("samples", "nsample"))
    d.readout(Readout("dropped", "dsp_drops"))
    d.readout(Readout("underruns", "underruns"))
    return d
