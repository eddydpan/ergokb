#!/usr/bin/env python3
"""Interactive HTML BOMs (InteractiveHtmlBom) for assembly, one per physical board:

  output/ibom/ergokb-daughter-left.html   daughterboard, left-half jumper settings
  output/ibom/ergokb-daughter-right.html  daughterboard, right-half jumper settings
  output/ibom/ergokb-main-left.html       main board, left half: back-face parts + back shifter set (U4, C29, C30, R12)
  output/ibom/ergokb-main-right.html      main board, right half: front-face parts + front shifter set (U5, C31, C32, R13)

Each file has Found / Placed checkboxes (saved in the browser per file) and columns for the BOM line, the part
actually ordered (substitutes included) and its DigiKey number, so parts can be matched to the bags.

The KiCad boards are not modified: each variant is edited in memory (fields, title, jumper rows, and for the
right half the per-key footprints flipped onto the front face, each checked against the real front pads) and saved
to a temporary copy for the generator.

Run:  cad/.venv/bin/python scripts/make_ibom.py        (needs KiCad's pcbnew and `pip install InteractiveHtmlBom`)
"""

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import pcbnew

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "output" / "ibom"
BOARDS = {"daughter": ROOT / "KiCad/ergokb-daughter/ergokb-daughter.kicad_pcb",
          "main": ROOT / "KiCad/ergokb-main/ergokb-main.kicad_pcb"}

# Part data (ordered MPN, DigiKey PN, source) comes from the BOM script's PARTS table. Only the table is
# executed: the rest of make_bom_xlsx.py writes the spreadsheet.
_src = (ROOT / "scripts/make_bom_xlsx.py").read_text().split("\nFAB = [")[0]
_src = "\n".join(l for l in _src.splitlines() if not l.startswith(("from openpyxl", "import openpyxl")))
_ns = {"__file__": str(ROOT / "scripts/make_bom_xlsx.py")}
exec(_src, _ns)
PARTS = {p["n"]: p for p in _ns["PARTS"]}


def refs(spec):
    """'C6-C10 C14' -> ['C6', 'C7', 'C8', 'C9', 'C10', 'C14']"""
    out = []
    for tok in spec.split():
        m = re.fullmatch(r"([A-Z]+)(\d+)-\1(\d+)", tok)
        out += [f"{m[1]}{i}" for i in range(int(m[2]), int(m[3]) + 1)] if m else [tok]
    return out


# BOM line per reference (docs/BOM.md numbering)
LINES = {
    "daughter": {9: "U2", 10: "X1", 11: "L1", 12: "U3", 13: "U5", 14: "C3 C17", 15: "C1 C2 C11 C13",
                 16: "C6-C10 C14", 17: "R1 R2 R9 R10 R16", 18: "R4 R5", 19: "R3", 20: "R11", 21: "R6 R7",
                 22: "R8", 23: "S1 S2", 24: "D2", 25: "J2 J3", 26: "U1 U4", 6: "C4 C5 C12", 7: "R12 R13",
                 8: "C15 C16", 27: "J1"},
    "main": {2: "S1-S28", 3: "D1-D28", 4: "LED1-LED28", 5: "U4 U5", 6: "C1-C28 C29 C31", 7: "R12 R13",
             8: "C30 C32", 27: "J1"},
}
NOTES = {
    ("daughter", "C2"): "0402 resistor-style pads (as on the Pico 2)",
    ("daughter", "C11"): "0402 resistor-style pads (as on the Pico 2)",
    ("daughter", "J1"): "after reflow: ribbon enters from the bottom, solder on top",
    ("main", "J1"): "solder last: ribbon enters from the face-down side; trim flush on top (plate is 1 mm above)",
}
SOCKET_NOTE = "solder the socket only; the switch (line 1) plugs in from the top after the plate is on"
# OPSCO datasheet p.4: the LED's cut corner ("C角") is on pin 3 = GND, and the footprint's silkscreen corner bracket
# marks pad 3. iBOM would highlight pad 1 (VDD), the diagonally opposite corner, so the variants swap the LED pad names
# 1 <-> 3 (iBOM never displays pad names; it only uses them to pick the highlighted pad). The highlight then lands on
# GND, and every part follows one rule: its mark (LED cut corner, diode band, U4/U5 pin-1 dot) goes on the highlighted pad.
LED_NOTE = ("cut corner (GND) goes on the highlighted pad = the silkscreen corner bracket. Body drops into the "
            "cutout from this face; lens faces through the board")
LED_FIRST = "LED27"   # the shifter feeds LED27's DIN: first in the data chain (LED27, 26, 28, 25, 13, ... 21)
SHIFTER = {"left": "U4 C29 C30 R12", "right": "U5 C31 C32 R13"}   # face-down set per half
JUMPERS = {"left": {"JP1": "Bridge 1-2", "JP2": "Bridge 1-2", "JP3": "Bridge"},
           "right": {"JP1": "Bridge 2-3", "JP2": "Bridge 2-3", "JP3": "Leave open"}}
FIELDS = ["Line", "Ordered as", "DigiKey PN", "Note"]


def set_field(fp, name, value):
    """Add/overwrite a footprint field, hidden so it isn't drawn on the board view."""
    fp.SetField(name, value)
    fp.GetField(name).SetVisible(False)


def per_key(ref):
    m = re.fullmatch(r"(S|D|LED|C)(\d+)", ref)
    return bool(m) and int(m[2]) <= 28


def local_flip(fp, direction):
    """Mirror a footprint onto the other face about one of its own axes (rotate to 0, flip, rotate back)."""
    pos, deg = fp.GetPosition(), fp.GetOrientation().AsDegrees()
    fp.Rotate(pos, pcbnew.EDA_ANGLE(-deg, pcbnew.DEGREES_T))
    fp.Flip(pos, direction)
    fp.Rotate(pos, pcbnew.EDA_ANGLE(deg, pcbnew.DEGREES_T))


def pads_on(fp, layer):
    return [(p.GetNumber(), p.GetPosition()) for p in fp.Pads() if p.GetLayerSet().Contains(layer)]


def flip_onto(fp, layer):
    """Move a reversible footprint onto `layer` so it shows exactly the pads that are really there.

    The reversible footprints mirror between faces about different axes (LEDs top-bottom; diodes, caps and sockets
    left-right). Both mirrors land pads on the same four LED corners, so pad geometry alone can't tell them apart:
    check that every pad number ends up where that number really is on `layer`, within 5 um.
    """
    want = pads_on(fp, layer)

    def matches():
        got = pads_on(fp, layer)
        return len(got) == len(want) and all(
            any(n == m and abs(q.x - p.x) < 5000 and abs(q.y - p.y) < 5000 for m, q in got) for n, p in want)

    for direction in (pcbnew.FLIP_DIRECTION_LEFT_RIGHT, pcbnew.FLIP_DIRECTION_TOP_BOTTOM):
        local_flip(fp, direction)
        if matches():
            return
        local_flip(fp, direction)  # undo (the same mirror twice is the identity)
    sys.exit(f"{fp.GetReference()}: no mirror reproduces its real pads on {pcbnew.LayerName(layer)}")


def variant(kind, half, tmp):
    board = pcbnew.LoadBoard(str(BOARDS[kind]))
    tb = board.GetTitleBlock()
    tb.SetTitle(f"ergokb {'daughterboard' if kind == 'daughter' else 'main board'} - {half.upper()} half")
    tb.SetRevision("v1")
    tb.SetCompany("")
    line_of = {r: n for n, spec in LINES[kind].items() for r in refs(spec)}
    blacklist = []
    if kind == "main":
        blacklist += SHIFTER["right" if half == "left" else "left"].split()
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        if kind == "daughter" and ref in JUMPERS[half]:
            fp.SetExcludedFromBOM(False)
            fp.SetValue(JUMPERS[half][ref])
            set_field(fp, "Note", "solder jumper: sets which half this daughterboard is")
            continue
        if fp.IsExcludedFromBOM() or ref.startswith("TP"):
            if ref.startswith("TP"):
                blacklist.append(ref)
            continue
        if ref not in line_of:
            sys.exit(f"{kind}: {ref} ({fp.GetValue()}) has no BOM line in LINES")
        # Flip before renaming any pads: flip_onto() checks the result against the real pad numbers.
        if kind == "main" and half == "right" and per_key(ref):
            flip_onto(fp, pcbnew.F_Cu)
        if kind == "main" and half == "left" and ref == "J1":   # ribbon enters from the back on the left half
            flip_onto(fp, pcbnew.B_Cu)
        p = PARTS[line_of[ref]]
        set_field(fp, "Line", str(p["n"]))
        set_field(fp, "Ordered as", p["order_mpn"])
        set_field(fp, "DigiKey PN", p["dk"] or p["src"])
        note = NOTES.get((kind, ref), "")
        if kind == "main" and ref.startswith("S"):
            fp.SetValue("Choc hotswap socket")
            note = SOCKET_NOTE
        if kind == "main" and ref.startswith("LED"):
            note = LED_NOTE + ("; FIRST LED in the data chain: solder and test this one first" if ref == LED_FIRST else "")
            for pad in fp.Pads():   # highlight GND (pad 3) instead of VDD (pad 1); see LED_NOTE
                pad.SetNumber({"1": "3", "3": "1"}.get(pad.GetNumber(), pad.GetNumber()))
        if p["notes"].startswith("SUBSTITUTE"):
            note = (note + "; " if note else "") + f"substitute for {p['mpn']}"
        set_field(fp, "Note", note)
    path = Path(tmp) / f"ergokb-{kind}-{half}.kicad_pcb"
    pcbnew.SaveBoard(str(path), board)
    return path, blacklist


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    gen = Path(sys.executable).parent / "generate_interactive_bom"
    with tempfile.TemporaryDirectory() as tmp:
        for kind in ("daughter", "main"):
            for half in ("left", "right"):
                path, blacklist = variant(kind, half, tmp)
                face = "B" if (kind, half) == ("main", "left") else "F"
                cmd = [str(gen), str(path), "--no-browser", "--dest-dir", str(OUT),
                       "--name-format", f"ergokb-{kind}-{half}",
                       "--checkboxes", "Found,Placed", "--mark-when-checked", "Placed",
                       "--extra-fields", ",".join(FIELDS),
                       "--show-fields", "Value,Footprint," + ",".join(FIELDS),
                       "--group-fields", "Value,Line",
                       "--highlight-pin1", "all", "--layer-view", face,
                       "--include-tracks", "--include-nets"]
                if blacklist:
                    cmd += ["--blacklist", ",".join(blacklist)]
                # iBOM names its version with `git describe` in its install dir. The venv sits inside this repo,
                # so git would answer with the repo's tag (e.g. geometry-v1-...), which breaks the page's script
                # (it expects "vX.Y"). Stop git's repo search at the venv so iBOM uses its own version.
                env = dict(os.environ, GIT_CEILING_DIRECTORIES=sys.prefix)
                r = subprocess.run(cmd, capture_output=True, text=True, env=env)
                if r.returncode or not (OUT / f"ergokb-{kind}-{half}.html").exists():
                    print(r.stdout[-2000:], r.stderr[-2000:])
                    sys.exit(f"iBOM failed for {kind}-{half}")
                print(f"wrote output/ibom/ergokb-{kind}-{half}.html  (view {face}, hidden: {' '.join(blacklist) or '-'})")


if __name__ == "__main__":
    main()
