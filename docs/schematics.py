"""Wiring diagrams for the quiz buzzers (FSD section 4.2).

Run:  pip install schemdraw
      python schematics.py
Writes wiring_v1.svg and wiring_neopixel.svg next to this file.
"""
from pathlib import Path

import schemdraw
import schemdraw.elements as elm

schemdraw.use("svg")
OUT = Path(__file__).parent


def drawing(name):
    d = schemdraw.Drawing(file=str(OUT / name), show=False)
    d.config(fontsize=12, bgcolor="white", color="black")
    return d


def wire(*points):
    for a, b in zip(points, points[1:]):
        elm.Line().at(a).to(b)


def terminal(pos, text, side="left"):
    elm.Dot(open=True).at(pos).label(text, side)


def wiring_v1():
    with drawing("wiring_v1.svg"):
        # battery on the pads
        elm.Battery().at((0, -4)).to((0, 0)).reverse().label("LiPo 3.7 V\nprotected", "bottom")
        wire((0, 0), (4, 0))
        terminal((2, 0), "BAT+", "top")
        wire((0, -4), (2, -4))
        terminal((2, -4), "BAT−", "bottom")
        elm.Label().at((0.4, -0.4)).label("+")

        # voltage divider
        elm.Resistor().at((4, 0)).to((4, -3)).label("R1\n200k", "bottom")
        elm.Dot().at((4, -3))
        elm.Resistor().at((4, -3)).to((4, -6)).label("R2\n200k", "bottom")
        elm.Ground().at((4, -6))
        wire((4, -3), (6.5, -3))
        elm.Dot().at((6.5, -3))
        elm.Capacitor().at((6.5, -3)).to((6.5, -6)).label("C1 100n\n(optional)", "bottom")
        elm.Ground().at((6.5, -6))
        wire((6.5, -3), (9, -3))
        terminal((9, -3), "D0", "right")

        # button, internal pull-up only
        terminal((12, 0), "D1\n(internal pull-up)", "top")
        wire((12, 0), (12, -1.5))
        elm.Button().at((12, -1.5)).to((12, -4.5)).label("Button\n(normally open)", "bottom")
        wire((12, -4.5), (12, -6))
        elm.Ground().at((12, -6))


def wiring_neopixel():
    with drawing("wiring_neopixel.svg"):
        # supply rail
        terminal((1, 0), "BAT+")
        wire((1, 0), (6, 0))
        elm.Dot().at((3.5, 0))

        # Q1: high-side switch, source up, gate to the left
        wire((6, 0), (6, -2.25))
        q1 = elm.PFet().at((6, -2.25)).theta(0).reverse()
        elm.Label().at((6.9, -3)).label("Q1\nP-MOSFET\nAO3401")
        elm.Label().at((6.3, -2.2)).label("S")
        elm.Label().at((6.3, -3.8)).label("D")
        elm.Label().at((4.5, -2.5)).label("G")

        elm.Resistor().at((3.5, 0)).to((3.5, -3)).label("R3\n100k", "top")
        elm.Dot().at((3.5, -3))
        wire((3.5, -3), tuple(q1.absanchors["gate"]))

        # Q2: drives the gate of Q1
        wire((3.5, -3), (3.5, -4))
        q2 = elm.NFet().at((3.5, -4)).theta(0).reverse()
        elm.Label().at((4.7, -4.75)).label("Q2\n2N7002")
        elm.Label().at((3.8, -3.9)).label("D")
        elm.Label().at((3.8, -5.6)).label("S")
        elm.Label().at((2.4, -4.45)).label("G")
        wire((3.5, -5.5), (3.5, -6))
        elm.Ground().at((3.5, -6))

        terminal((-1, -4.75), "D3")
        wire((-1, -4.75), (0.5, -4.75))
        elm.Dot().at((0.5, -4.75))
        wire((0.5, -4.75), tuple(q2.absanchors["gate"]))
        elm.Resistor().at((0.5, -4.75)).to((0.5, -7.75)).label("R4\n100k", "top")
        elm.Ground().at((0.5, -7.75))

        # switched pixel supply
        wire((6, -3.75), (6, -5.5), (11, -5.5))
        elm.Dot().at((8.5, -5.5))
        elm.Capacitor().at((8.5, -5.5)).to((8.5, -8)).label("C2\n100µ", "bottom")
        elm.Ground().at((8.5, -8))

        # data line
        terminal((-1, -10), "D10")
        elm.Resistor().at((-1, -10)).to((2.5, -10)).label("R5 330", "top")
        wire((2.5, -10), (11, -10))

        # the pixel
        elm.Rect(corner1=(0, 0), corner2=(3.5, -6)).at((11, -4.5))
        elm.Label().at((12.75, -7.5)).label("NeoPixel\nWS2812")
        elm.Label().at((11.7, -5.5)).label("VDD")
        elm.Label().at((11.7, -10)).label("DIN")
        elm.Label().at((12.75, -10.1)).label("GND")
        wire((12.75, -10.5), (12.75, -11))
        elm.Ground().at((12.75, -11))
        wire((14.5, -7.5), (15.2, -7.5))
        terminal((15.2, -7.5), "DOUT\nn.c.", "right")


if __name__ == "__main__":
    wiring_v1()
    wiring_neopixel()
