"""Host -> board command sender (the return channel).

Browsers can't speak UDP, so the hub is the translator: it takes control messages
off the WebSocket and sends them to the board's command channel as ASCII lines
"<name> <value>\\n" on udp:1501 (see library/a72/src/cmd.c). The board enforces the
single arm gate; this class just forwards. Idempotent level-sets -- the board
echoes state back in telemetry, which the UI uses to confirm. A send that fails is
never silent: the reason is kept in last_error and the hub shows it to the operator.
"""

import socket

CMD_PORT = 1501


class Commander:
    def __init__(self, host, port=CMD_PORT):
        self.host = host
        self.port = port
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.last_error = None       # why the last send failed, for the operator

    def send(self, name, value):
        """Send one command line. Returns False (never raises) if there's no board
        host yet or the host doesn't resolve, so a bad target can't break control."""
        return self.send_line(f"{name} {float(value)}")

    def record(self, trial):
        """Start a log on the board (datalog/<trial>), or stop it with trial=None."""
        return self.send_line(f"record_start {trial}" if trial else "record_stop")

    def send_line(self, line):
        if not self.host:
            self.last_error = "no board address yet (no telemetry received)"
            return False
        try:
            self.sock.sendto((line + "\n").encode("ascii"), (self.host, self.port))
            self.last_error = None
            return True
        except OSError as e:                 # incl. gaierror (unresolvable host)
            self.last_error = f"cannot send to {self.host}:{self.port}: {e}"
            return False

    def arm(self, on):
        return self.send("arm", 1 if on else 0)
