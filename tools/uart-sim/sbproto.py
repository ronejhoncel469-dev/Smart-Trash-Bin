"""Smart Bin UART protocol (Python port of firmware/shared/protocol).

Frame: $<TYPE>,<seq>[,<field>...]*<XOR checksum, 2 uppercase hex>\\n
Checksum = XOR of every byte between '$' and '*'. Max line 200 bytes.
See docs/PROTOCOL.md. Golden frames are shared with the C++ tests.
"""
from __future__ import annotations

from dataclasses import dataclass, field

MAX_LINE = 200
MAX_FIELDS = 12
TYPES = (
    "HELLO", "PING", "PONG", "ITEM", "CAP", "DET", "EVT", "STAT", "ALERT", "LOCK", "TAP",
    "CFG", "CARD", "CARDBEGIN", "CARDEND", "TIME", "ERR", "ACK",
)
NO_ACK = {"ACK", "PING", "PONG"}
RESERVED = set("$*,\r\n\0")


def checksum(body: str) -> int:
    cs = 0
    for b in body.encode("ascii", "replace"):
        cs ^= b
    return cs


def clean(value: object) -> str:
    """Replaces reserved characters like the C++ encoder does."""
    return "".join(" " if c in RESERVED else c for c in str(value))


def build(type_: str, seq: int, *fields: object) -> str:
    if type_ not in TYPES:
        raise ValueError(f"unknown type {type_}")
    if len(fields) > MAX_FIELDS:
        raise ValueError("too many fields")
    body = ",".join([type_, str(seq), *(clean(f) for f in fields)])
    line = f"${body}*{checksum(body):02X}\n"
    if len(line) > MAX_LINE:
        raise ValueError("frame longer than 200 bytes")
    return line


def needs_ack(type_: str) -> bool:
    return type_ not in NO_ACK


@dataclass
class Frame:
    type: str
    seq: int
    fields: list[str] = field(default_factory=list)


class ParseError(Exception):
    pass


def parse(line: str) -> Frame:
    line = line.rstrip("\r\n")
    if not line:
        raise ParseError("empty")
    if len(line) + 1 > MAX_LINE:
        raise ParseError("too long")
    if not line.startswith("$"):
        raise ParseError("no start")
    star = line.rfind("*")
    if star < 0 or len(line) - star - 1 < 2:
        raise ParseError("no checksum")
    if len(line) - star - 1 > 2:
        raise ParseError("trailing junk")
    body, cs_hex = line[1:star], line[star + 1:]
    try:
        cs = int(cs_hex, 16)
    except ValueError as e:
        raise ParseError("bad hex") from e
    if cs != checksum(body):
        raise ParseError("bad checksum")
    parts = body.split(",")
    if parts[0] not in TYPES:
        raise ParseError("bad type")
    if len(parts) < 2 or not parts[1].isdigit():
        raise ParseError("bad seq")
    return Frame(parts[0], int(parts[1]), parts[2:])


class Reader:
    """Assembles frames from arbitrary chunks; counts bad lines."""

    def __init__(self) -> None:
        self.buf = ""
        self.in_frame = False
        self.stats = {"ok": 0, "bad": 0, "truncated": 0, "overlong": 0}

    def feed(self, data: bytes | str) -> list[Frame]:
        out: list[Frame] = []
        text = data.decode("ascii", "replace") if isinstance(data, bytes) else data
        for c in text:
            if c == "$":
                if self.in_frame and self.buf:
                    self.stats["truncated"] += 1
                self.buf, self.in_frame = "$", True
            elif not self.in_frame:
                continue
            elif c == "\n":
                try:
                    out.append(parse(self.buf))
                    self.stats["ok"] += 1
                except ParseError:
                    self.stats["bad"] += 1
                self.buf, self.in_frame = "", False
            else:
                self.buf += c
                if len(self.buf) >= MAX_LINE:
                    self.stats["overlong"] += 1
                    self.buf, self.in_frame = "", False
        return out


def ack(frame: Frame) -> str:
    return build("ACK", 0, frame.seq, frame.type)


# ---- fusion (Python port of firmware/shared/fusion, for the main-board role) ----
COMPARTMENT = {"plastic": 1, "paper": 2, "metal": 3, "unknown": 4}


def fuse(fomo: str, conf: float, objects: int, inductive: bool,
         min_conf: float = 0.70, metal_min_conf: float = 0.60) -> tuple[str, bool]:
    """Returns (final_class, rejected)."""
    if objects >= 2:
        return "unknown", True
    if inductive:
        return "metal", False
    if fomo == "metal":
        return "unknown", False  # vision says metal but no metal detected
    if fomo in ("plastic", "paper") and conf >= min_conf:
        return fomo, False
    return "unknown", False
