"""The string of lights: one long strand wandering over the globe, a
little above the ground, with a bulb every few degrees.

The strand is a random walk on the sphere that turns as it goes, its
turning drifting back and forth (an Ornstein-Uhlenbeck process: pulled
back to straight, pushed about at random), so it loops and wanders like
a string of lights flung over a ball. Each bulb has a colour of the old
C9 strings, never the same as the bulb before, and twinkles at its own
rate. Every so often a chase runs along the string. On the night side
the bulbs glow brighter and wider: the sun is where the plugin is told.
"""

import math
import random

from ragtime_plugin import radial

from . import vec

# The strand: how far each step goes, how far it goes in all, how high it
# floats (in the earth's radii), and a bulb every so many steps.
STEP_DEG = 1.0
LENGTH_DEG = 840.0
ALTITUDE = 1.012
BULB_EVERY = 4
# Its turning, in radians a step: pulled back to straight by this share
# each step, pushed by this much at random.
TURN_PULL = 0.08
TURN_PUSH = 0.015

# The bulbs' colours, as the old C9 strings had them: red, green, blue,
# amber and pink.
COLOURS = ((255, 42, 31), (22, 199, 74), (47, 109, 255), (255, 179, 0), (255, 63, 180))
WIRE = "#1d4a2b"

# A chase every CHASE_EVERY_S seconds, running along the strand at
# CHASE_SPEED bulbs a second.
CHASE_EVERY_S = 25.0
CHASE_SPEED = 30.0


def _hex(rgb, alpha=None):
    r, g, b = (max(0, min(255, int(round(c)))) for c in rgb)
    if alpha is None:
        return "#%02x%02x%02x" % (r, g, b)
    return "#%02x%02x%02x%02x" % (r, g, b, max(0, min(255, int(round(alpha * 255)))))


def smoothstep(e0, e1, x):
    t = max(0.0, min(1.0, (x - e0) / (e1 - e0)))
    return t * t * (3.0 - 2.0 * t)


class Bulb:
    def __init__(self, at, colour, phase, rate, flicker):
        self.at = at            # where on the earth, a unit vector
        self.colour = colour    # an index into COLOURS
        self.phase = phase
        self.rate = rate        # twinkles a second
        self.flicker = flicker  # a loose one that flickers

    def brightness(self, t):
        """How bright it is at t seconds, 0.25 to 1."""
        b = 0.68 + 0.32 * math.sin(2.0 * math.pi * self.rate * t + self.phase)
        if self.flicker:
            # A loose bulb: now and then it drops out for a moment.
            s = math.sin(7.3 * t + self.phase * 3.0) * math.sin(2.9 * t + self.phase)
            if s > 0.82:
                b *= 0.3
        return max(0.25, min(1.0, b))


def strand(rng, length_deg=LENGTH_DEG, step_deg=STEP_DEG):
    """The strand's points, unit vectors from its one end to the other."""
    step = math.radians(step_deg)
    p = vec.random_unit(rng)
    h = vec.any_tangent(p, rng)
    turning = 0.0
    points = [p]
    for _ in range(int(length_deg / step_deg)):
        turning += -TURN_PULL * turning + rng.gauss(0.0, TURN_PUSH)
        h = vec.turn(h, p, turning * step_deg)
        # Along the great circle through p heading h, and h carried along.
        p, h = (vec.add(vec.scale(p, math.cos(step)), vec.scale(h, math.sin(step))),
                vec.sub(vec.scale(h, math.cos(step)), vec.scale(p, math.sin(step))))
        p = vec.unit(p)
        h = vec.unit(vec.sub(h, vec.scale(p, vec.dot(h, p))))
        points.append(p)
    return points


class Lights:
    def __init__(self, rng=None):
        self.rng = rng or random.Random()
        self.restring()

    def restring(self):
        """A new string, thrown over the globe afresh."""
        rng = self.rng
        self.points = strand(rng)
        self.bulbs = []
        last = -1
        for i in range(0, len(self.points), BULB_EVERY):
            colour = rng.randrange(len(COLOURS))
            while colour == last:       # never the same colour twice running
                colour = rng.randrange(len(COLOURS))
            last = colour
            self.bulbs.append(Bulb(self.points[i], colour, rng.uniform(0.0, 2.0 * math.pi),
                                   rng.uniform(0.25, 0.9), rng.random() < 0.06))
        self.chase_at = rng.uniform(5.0, CHASE_EVERY_S)

    def _chase(self, t, i):
        """How much the chase lights bulb i at t: 0 to 1."""
        since = (t - self.chase_at) % CHASE_EVERY_S
        head = since * CHASE_SPEED
        behind = head - i
        if behind < 0.0 or behind > 8.0:
            return 0.0
        return math.exp(-behind / 2.5)

    def paint(self, sky, t):
        """Draws the string on a GlobusCanvas at t seconds."""
        if sky.radius <= 0.0:
            return
        zoom = sky.radius / 140.0
        # The wire, in runs where it is in sight.
        sky.pen(WIRE, max(0.7, min(2.0, 0.9 * zoom ** 0.5)), cap="round", join="round")
        run = []
        for p in self.points:
            x, y, z = sky.project(p, ALTITUDE)
            if sky.shows(x, y, z):
                run.append((x, y))
            else:
                if len(run) >= 2:
                    sky.lines(run)
                run = []
        if len(run) >= 2:
            sky.lines(run)

        sun = sky.vector(*sky.sun)
        size = max(1.6, min(6.5, 2.4 * zoom ** 0.6))
        shown = []
        for i, b in enumerate(self.bulbs):
            x, y, z = sky.project(b.at, ALTITUDE)
            if not sky.shows(x, y, z):
                continue
            if not (0.0 <= x + 20.0 <= sky.width + 40.0 and 0.0 <= y + 20.0 <= sky.height + 40.0):
                continue
            night = smoothstep(0.12, -0.18, vec.dot(b.at, sun))
            bright = min(1.0, b.brightness(t) + 0.6 * self._chase(t, i))
            shown.append((x, y, b, night, bright))

        # The glows first, so no bulb sits under another's.
        sky.pen(None)
        for x, y, b, night, bright in shown:
            rgb = COLOURS[b.colour]
            reach = size * (1.4 + 3.2 * night) * (0.55 + 0.45 * bright)
            strength = (0.15 + 0.6 * night) * bright
            sky.brush(radial(x, y, reach, ((0.0, _hex(rgb, strength)), (0.45, _hex(rgb, strength * 0.35)),
                                           (1.0, _hex(rgb, 0.0)))))
            sky.ellipse(x - reach, y - reach, 2.0 * reach, 2.0 * reach)

        # The bulbs, dimmed toward dark red-brown glass when low, a dark
        # rim so they show on the pale land, and a glint.
        rim = max(0.5, min(1.0, 0.6 * zoom ** 0.4))
        sky.pen("#00000070", rim)
        for x, y, b, night, bright in shown:
            rgb = COLOURS[b.colour]
            lit = 0.35 + 0.65 * bright
            sky.brush(_hex((c * lit for c in rgb)))
            sky.ellipse(x - size / 2.0, y - size / 2.0, size, size)
        if size >= 3.0:
            sky.pen(None)
            sky.brush("#ffffffb0")
            g = size * 0.32
            for x, y, b, night, bright in shown:
                if bright > 0.55:
                    sky.ellipse(x - size * 0.28, y - size * 0.3, g, g)
