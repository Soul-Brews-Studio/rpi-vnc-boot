"""The emulated Pi's control socket (QMP), for run, looks.py and steady.py"""
import json, socket, time


class Refused(Exception): pass


class Qemu:
    def __init__(self, path, seconds=5):                        # it may have just started: it gets that long
        end = time.monotonic() + seconds
        while True:
            self.line = socket.socket(socket.AF_UNIX)
            self.line.settimeout(30)
            try:
                self.line.connect(path)
                break
            except (FileNotFoundError, ConnectionRefusedError):
                self.line.close()
                if time.monotonic() > end: raise
                time.sleep(0.02)
        self.file = self.line.makefile("rw")
        self.file.readline()
        self.ask("qmp_capabilities")

    def ask(self, command, **arguments):
        self.file.write(json.dumps({"execute": command, "arguments": arguments}) + "\n")
        self.file.flush()
        while "event" in (answer := json.loads(self.file.readline())): pass
        if "error" in answer: raise Refused(answer["error"]["desc"])
        return answer["return"]

    def picture(self, **how):
        """Of the monitor, as "screendump" makes it. The Pi stands still for that moment: else QEMU 10 may begin with it in the middle of a
        read from the SD card, and another of the Pi's processors gets at the same controller. Then QEMU locks itself up, or it refuses that
        processor ("Blocked re-entrant IO" in qemu.log), and Linux panics."""
        self.ask("stop")
        while self.ask("query-status")["running"]: time.sleep(0.001)        # QEMU may answer "stop" from inside such a read, and do it later
        try: self.ask("screendump", **how)
        finally: self.ask("cont")
