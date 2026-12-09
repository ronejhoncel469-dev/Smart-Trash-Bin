"""Plays one board of the Smart Bin over a USB-serial adapter (3.3 V!), so the
other board can be tested alone on the bench.

  python uart_sim.py --port COM5 --role vision   # pretend to be the S3-CAM; test the MAIN board
  python uart_sim.py --port COM5 --role main     # pretend to be the main ESP32; test the S3-CAM

Wiring: adapter TX -> board RX, adapter RX -> board TX, GND -> GND.
  main board UART1: RX=GPIO16, TX=GPIO17      S3-CAM UART1: RX=GPIO41, TX=GPIO42

Type `help` for the commands of each role. Every frame in and out is printed.
`--port loop://` runs without hardware (frames echo back; for trying the tool).
"""
from __future__ import annotations

import argparse
import json
import threading
import time
from pathlib import Path

import serial  # pyserial

import sbproto as p

ACK_TIMEOUT_S = 0.5
PING_PERIOD_S = 5.0
STATE_FILE = Path(__file__).with_name(".uart-sim-state.json")


class Link:
    """Frames over the port: ACKs, one resend, duplicate filter, logging."""

    def __init__(self, port: serial.Serial, on_frame):
        self.port = port
        self.on_frame = on_frame
        self.reader = p.Reader()
        self.seq = 0
        self.pending: dict[tuple[str, int], tuple[str, float, int]] = {}
        self.last_rx: dict[str, int] = {}
        self.lock = threading.Lock()
        self.running = True

    def next_seq(self) -> int:
        self.seq += 1
        return self.seq

    def send(self, type_: str, *fields: object, seq: int | None = None) -> int:
        s = self.next_seq() if seq is None else seq
        line = p.build(type_, s, *fields)
        self._write(line)
        if p.needs_ack(type_):
            with self.lock:
                self.pending[(type_, s)] = (line, time.monotonic(), 0)
        return s

    def _write(self, line: str) -> None:
        print(f"  -> {line.rstrip()}")
        self.port.write(line.encode("ascii"))

    def pump(self) -> None:
        while self.running:
            data = self.port.read(256)
            for f in self.reader.feed(data):
                self._handle(f)
            self._resend()

    def _handle(self, f: p.Frame) -> None:
        if f.type not in ("PING", "PONG"):
            print(f"  <- {f.type} #{f.seq} {','.join(f.fields)}")
        if f.type == "ACK":
            if len(f.fields) >= 1:
                key = (f.fields[1] if len(f.fields) > 1 else "", int(f.fields[0]))
                with self.lock:
                    for k in list(self.pending):
                        if k[1] == key[1] and (not key[0] or k[0] == key[0]):
                            del self.pending[k]
            return
        if p.needs_ack(f.type):
            self._write(p.ack(f))
            if f.type != "HELLO" and self.last_rx.get(f.type) == f.seq:
                print("     (duplicate, already handled)")
                return
            self.last_rx[f.type] = f.seq
        self.on_frame(f)

    def _resend(self) -> None:
        now = time.monotonic()
        with self.lock:
            for k, (line, t, tries) in list(self.pending.items()):
                if now - t < ACK_TIMEOUT_S:
                    continue
                if tries == 0:
                    print(f"  (no ACK for {k[0]} #{k[1]}, resending)")
                    self.port.write(line.encode("ascii"))
                    self.pending[k] = (line, now, 1)
                else:
                    print(f"  !! FAULT: {k[0]} #{k[1]} never ACKed")
                    del self.pending[k]


# ------------------------------------------------------------------------------------
class VisionRole:
    """Pretends to be the S3-CAM. Tests the MAIN board's state machine."""

    HELP = """vision-role commands:
  item                        IR saw an item (sends ITEM)
  det <class> <conf> [objects] [ind]   answer the next CAP with this (default: plastic 0.9 1 0)
  nodet                       ignore the next CAP (main must time out after 3 s -> Unknown)
  mute                        stop answering PING (main marks the camera faulty after 3)
  unmute
  cfg key=value [key=value..] send CFG (e.g. cfg min_conf=0.8 unlock_ms=3000)
  cards                       send a demo card list (CARDBEGIN/CARD/CARDEND)
  time                        send TIME (now)
  quit"""

    def __init__(self):
        self.next_det = ("plastic", 0.9, 1, 0)
        self.skip_det = False
        self.mute = False
        self.link: Link | None = None

    def start(self, link: Link) -> None:
        self.link = link
        link.send("HELLO", "uart-sim", "sim-model")

    def on_frame(self, f: p.Frame) -> None:
        assert self.link
        if f.type == "PING":
            if not self.mute:
                self.link._write(p.build("PONG", f.seq))
        elif f.type == "CAP":
            if self.skip_det:
                self.skip_det = False
                print("     (ignoring CAP)")
                return
            cls, conf, objects, ind = self.next_det
            time.sleep(0.4)  # pretend inference time
            self.link.send("DET", cls, f"{conf:.2f}", objects, ind, 400)
        elif f.type in ("EVT", "LOCK", "TAP", "STAT", "ALERT"):
            pass  # ACKed by Link; printed above

    def command(self, words: list[str]) -> None:
        assert self.link
        c = words[0]
        if c == "item":
            self.link.send("ITEM")
        elif c == "det" and len(words) >= 3:
            self.next_det = (words[1], float(words[2]), int(words[3]) if len(words) > 3 else 1,
                             int(words[4]) if len(words) > 4 else 0)
            print(f"next DET: {self.next_det}")
        elif c == "nodet":
            self.skip_det = True
        elif c == "mute":
            self.mute = True
        elif c == "unmute":
            self.mute = False
        elif c == "cfg" and len(words) > 1:
            self.link.send("CFG", *words[1:])
        elif c == "cards":
            cards = [("A0000001", "admin", "Bin Admin", "admin", 0, 0),
                     ("04A1B2C3", "2021-00101", "Juan Dela Cruz", "student", 3, 4),
                     ("04A1B2C4", "2021-00102", "Maria Santos", "student", 0, 1)]
            version = int(time.time()) % 100000
            self.link.send("CARDBEGIN", version, len(cards))
            for card in cards:
                self.link.send("CARD", *card)
            self.link.send("CARDEND", version, len(cards))
        elif c == "time":
            self.link.send("TIME", int(time.time()))
        else:
            print(self.HELP)


# ------------------------------------------------------------------------------------
class MainRole:
    """Pretends to be the main ESP32. Tests the S3-CAM (vision, SD log, cloud)."""

    HELP = """main-role commands:
  (ITEM from the S3 is answered with CAP automatically; DET -> fused EVT)
  card <uid|->               card used for the next EVT (default -)
  evt <final> [uid]          send an EVT directly (plastic/paper/metal/unknown)
  burst <n>                  send n EVTs back to back (offline backlog test)
  stat                       send STAT (random fills, 12.6 V)
  alert <TYPE> <detail..>    e.g. alert BIN_FULL plastic 88%   |  alert CLEAR BIN_FULL plastic
  lock <uid> <UNLOCK|DENIED>
  tap <uid>
  quit
seq counters for EVT/LOCK/TAP persist in .uart-sim-state.json (like the main board's NVS)."""

    def __init__(self):
        self.uid = "-"
        self.link: Link | None = None
        self.state = json.loads(STATE_FILE.read_text()) if STATE_FILE.exists() else {"EVT": 0, "LOCK": 0, "TAP": 0}
        self.ping_thread: threading.Thread | None = None

    def persistent_seq(self, type_: str) -> int:
        self.state[type_] += 1
        STATE_FILE.write_text(json.dumps(self.state))
        return self.state[type_]

    def start(self, link: Link) -> None:
        self.link = link
        self.ping_thread = threading.Thread(target=self._ping, daemon=True)
        self.ping_thread.start()

    def _ping(self) -> None:
        assert self.link
        while self.link.running:
            self.link._write(p.build("PING", self.link.next_seq()))
            time.sleep(PING_PERIOD_S)

    def send_evt(self, final: str, uid: str, fomo: str = "none", conf: float = 0.0, objects: int = 1,
                 ind: int = 0, rejected: bool = False) -> None:
        assert self.link
        comp = 0 if rejected else p.COMPARTMENT[final]
        seq = self.persistent_seq("EVT")
        self.link.send("EVT", int(time.time()), uid, fomo, f"{conf:.2f}", objects, ind, final, comp, seq=seq)

    def on_frame(self, f: p.Frame) -> None:
        assert self.link
        if f.type == "ITEM":
            self.link.send("CAP")
        elif f.type == "DET" and len(f.fields) == 5:
            cls, conf, objects, ind = f.fields[0], float(f.fields[1]), int(f.fields[2]), f.fields[3] == "1"
            final, rejected = p.fuse(cls, conf, objects, ind)
            print(f"     fusion: {cls} {conf:.2f} x{objects} ind={int(ind)} -> {final}{' (REJECTED)' if rejected else ''}")
            self.send_evt(final, self.uid, cls, conf, objects, int(ind), rejected)
        elif f.type == "PING":
            self.link._write(p.build("PONG", f.seq))

    def command(self, words: list[str]) -> None:
        assert self.link
        c = words[0]
        if c == "card" and len(words) > 1:
            self.uid = words[1].upper() if words[1] != "-" else "-"
        elif c == "evt" and len(words) > 1:
            self.send_evt(words[1], words[2].upper() if len(words) > 2 else self.uid)
        elif c == "burst" and len(words) > 1:
            for i in range(int(words[1])):
                self.send_evt(["plastic", "paper", "metal", "unknown"][i % 4], self.uid)
                time.sleep(0.05)
        elif c == "stat":
            import random
            self.link.send("STAT", *[random.randint(0, 90) for _ in range(4)], "12.60", 350, 900)
        elif c == "alert" and len(words) > 1:
            self.link.send("ALERT", words[1], " ".join(words[2:]) or "-")
        elif c == "lock" and len(words) > 2:
            self.link.send("LOCK", int(time.time()), words[1].upper(), words[2].upper(), seq=self.persistent_seq("LOCK"))
        elif c == "tap" and len(words) > 1:
            self.link.send("TAP", int(time.time()), words[1].upper(), seq=self.persistent_seq("TAP"))
        else:
            print(self.HELP)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True, help="COM5, /dev/ttyUSB0, or loop://")
    ap.add_argument("--role", choices=("vision", "main"), required=True, help="which board this script plays")
    ap.add_argument("--baud", type=int, default=115200)
    a = ap.parse_args()

    port = serial.serial_for_url(a.port, baudrate=a.baud, timeout=0.05)
    role = VisionRole() if a.role == "vision" else MainRole()
    link = Link(port, role.on_frame)
    threading.Thread(target=link.pump, daemon=True).start()
    role.start(link)
    print(role.HELP)
    try:
        while True:
            words = input("> ").strip().split()
            if not words:
                continue
            if words[0] in ("quit", "exit"):
                break
            role.command(words)
    except (EOFError, KeyboardInterrupt):
        pass
    link.running = False
    print("stats:", link.reader.stats)


if __name__ == "__main__":
    main()
