"""The snow: flakes in a layer of air high over the globe, falling slowly
to the ground, carried by the air, swirled when the globe spins and
stirred by the mouse.

Everything here is in the screen's axes (x right, y up, z out of the
screen), in units of the earth's radius, with the earth's middle at the
origin: the frame the camera sits still in, so a flake's speed means
what it looks like.

The physics, in three parts:

- The air turns with the earth, but late. Its angular velocity Omega is
  drawn toward the earth's, omega, with a time constant TAU_AIR:
  dOmega/dt = (omega - Omega) / TAU_AIR. Spin the globe and the air takes
  a moment to follow; stop it and the air spins on for a while: a snow
  globe's water, round a ball instead of in one.
- A flake has little mass, so its velocity v is drawn toward the air's
  where it is, with a shorter time constant TAU_FLAKE (Stokes drag):
  dv/dt = (u - v) / TAU_FLAKE, with u = Omega x p, the air turning, plus
  a gentle swirl, plus the flake's own fall straight down toward the
  ground. The swirl is the field (sin y, sin z, sin x), slowly changing:
  its divergence is nought, so it stirs the flakes without bunching them
  anywhere.
- The mouse pushes the air it passes through: a flake near the pointer,
  on the screen, takes on some of the pointer's velocity, more the
  nearer it is (a Gaussian in the distance).

A flake that reaches the ground lies there a moment, turning with the
earth, and melts; a new one starts at the top of the layer.
"""

import math
import random

from . import vec

COUNT = 420
# The layer: flakes start between these heights, in the earth's radii from
# its middle, and land at the ground.
TOP_LOW, TOP_HIGH = 1.12, 1.42
GROUND = 1.004
LOST = 1.9
# Speeds in the earth's radii a second; times in seconds.
FALL = 0.035
TAU_AIR = 1.4
TAU_FLAKE = 0.35
MAX_AIR_SPIN = 6.0
SWIRL = 0.05
SWIRL_WAVE = 2.3
# The mouse: how far its push reaches, in pixels, and how much of its
# velocity a flake takes at the pointer each frame at 25 frames a second.
STIR_REACH_PX = 48.0
STIR_SHARE = 0.55
MAX_STIR = 3.0
# A shake: how hard, and how long the swirl takes to calm.
SHAKE_SPEED = 0.9
SHAKE_SWIRL = 0.4
SHAKE_CALM_S = 3.0
# Flakes on the ground: how long they lie, and at most how many.
MELT_S = 2.5
MAX_LANDED = 200


class Flake:
    __slots__ = ("p", "v", "size", "fall", "crystal", "angle", "turn")

    def __init__(self, p, v, size, fall, crystal, angle, turn):
        self.p = p
        self.v = v
        self.size = size        # pixels across at the standard zoom
        self.fall = fall        # its own falling speed
        self.crystal = crystal  # drawn as a six-armed star
        self.angle = angle
        self.turn = turn        # radians a second


class Snow:
    def __init__(self, rng=None, count=COUNT):
        self.rng = rng or random.Random()
        self.flakes = [self._new_flake(self.rng.uniform(GROUND + 0.02, TOP_HIGH)) for _ in range(count)]
        self.air_spin = (0.0, 0.0, 0.0)
        self.swirl = SWIRL
        self.t = 0.0
        self.landed = []        # (earth direction, when it landed, size)
        self.last_pointer = None

    def _new_flake(self, height=None):
        rng = self.rng
        if height is None:
            height = rng.uniform(TOP_LOW, TOP_HIGH)
        size = rng.choice((1.3, 1.5, 1.8, 2.0, 2.3, 2.8, 3.3, 4.0))
        crystal = size >= 3.3 and rng.random() < 0.6
        return Flake(vec.scale(vec.random_unit(rng), height), (0.0, 0.0, 0.0), size,
                     FALL * rng.uniform(0.6, 1.4) * (0.7 + 0.12 * size), crystal,
                     rng.uniform(0.0, math.pi), rng.uniform(-1.2, 1.2))

    def shake(self):
        """Shaken: every flake thrown about, and the air swirling hard for
        a while."""
        for f in self.flakes:
            f.v = vec.scale(vec.random_unit(self.rng), SHAKE_SPEED * self.rng.uniform(0.3, 1.0))
        self.swirl = SHAKE_SWIRL

    def step(self, dt, spin, pointer=None, pointer_v=None, radius=140.0, cx=0.0, cy=0.0, on_ground=None):
        """Moves the snow on dt seconds. spin: the earth's angular velocity
        in the screen's axes; pointer: (x, y) in pixels and pointer_v its
        velocity in pixels a second, or None; radius, cx and cy: the
        globe's on the screen; on_ground(p) turns a point on the screen
        into the earth's own axes, to keep landed flakes on the earth."""
        if dt <= 0.0:
            return
        dt = min(dt, 0.1)
        self.t += dt
        t = self.t
        # The air follows the earth, late.
        k_air = 1.0 - math.exp(-dt / TAU_AIR)
        air = vec.add(self.air_spin, vec.scale(vec.sub(spin, self.air_spin), k_air))
        n = vec.norm(air)
        if n > MAX_AIR_SPIN:
            air = vec.scale(air, MAX_AIR_SPIN / n)
        self.air_spin = air
        # A shake's swirl calms back to the usual.
        self.swirl = SWIRL + (self.swirl - SWIRL) * math.exp(-dt / SHAKE_CALM_S)

        k_flake = 1.0 - math.exp(-dt / TAU_FLAKE)
        stir = None
        if pointer is not None and pointer_v is not None and radius > 0.0:
            pvx = max(-MAX_STIR, min(MAX_STIR, pointer_v[0] / radius))
            pvy = max(-MAX_STIR, min(MAX_STIR, -pointer_v[1] / radius))
            if pvx * pvx + pvy * pvy > 1e-6:
                share = 1.0 - (1.0 - STIR_SHARE) ** (dt * 25.0)
                stir = (pointer[0], pointer[1], pvx, pvy, share)
        reach2 = STIR_REACH_PX * STIR_REACH_PX
        a, b, c = 0.31 * t, 0.23 * t + 1.7, 0.17 * t + 4.1
        w = SWIRL_WAVE
        sw = self.swirl
        ax, ay, az = air
        for i, f in enumerate(self.flakes):
            px, py, pz = f.p
            r = math.sqrt(px * px + py * py + pz * pz)
            # The air here: turning, swirling, and the flake's fall.
            fall = f.fall / r
            ux = ay * pz - az * py + sw * math.sin(w * py + a) - fall * px
            uy = az * px - ax * pz + sw * math.sin(w * pz + b) - fall * py
            uz = ax * py - ay * px + sw * math.sin(w * px + c) - fall * pz
            vx, vy, vz = f.v
            vx += (ux - vx) * k_flake
            vy += (uy - vy) * k_flake
            vz += (uz - vz) * k_flake
            if stir is not None:
                dx = cx + px * radius - stir[0]
                dy = cy - py * radius - stir[1]
                d2 = dx * dx + dy * dy
                if d2 < 4.0 * reach2:
                    # On the screen the pointer only moves things across it.
                    g = stir[4] * math.exp(-d2 / reach2)
                    vx += (stir[2] - vx) * g
                    vy += (stir[3] - vy) * g
            f.v = (vx, vy, vz)
            px += vx * dt
            py += vy * dt
            pz += vz * dt
            f.p = (px, py, pz)
            f.angle += f.turn * dt
            r = math.sqrt(px * px + py * py + pz * pz)
            if r < GROUND:
                if on_ground is not None and len(self.landed) < MAX_LANDED:
                    self.landed.append((on_ground(vec.scale(f.p, 1.0 / r)), t, f.size))
                self.flakes[i] = self._new_flake()
            elif r > LOST:
                self.flakes[i] = self._new_flake()
        self.landed = [l for l in self.landed if t - l[1] < MELT_S]

    def paint(self, sky):
        """Draws the snow on a GlobusCanvas: the flakes on the ground, then
        the flakes in the air, the far ones fainter."""
        if sky.radius <= 0.0:
            return
        zoom = max(1.0, min(2.5, (sky.radius / 140.0) ** 0.5))
        rim = "#3c5a82"
        # Landed flakes, melting.
        if self.landed:
            sky.pen(None)
            for at, when, size in self.landed:
                x, y, z = sky.project(at, 1.0)
                if z <= 0.0:
                    continue
                left = 1.0 - (self.t - when) / MELT_S
                s = size * zoom * (0.5 + 0.5 * left)
                sky.brush("#ffffff%02x" % int(200 * left))
                sky.ellipse(x - s / 2.0, y - s / 2.0, s, s)

        near, far, stars = [], [], []
        for f in self.flakes:
            x, y, z = sky.on_screen(f.p)
            if not sky.shows(x, y, z):
                continue
            s = f.size * zoom
            if x < -s or y < -s or x > sky.width + s or y > sky.height + s:
                continue
            if f.crystal:
                stars.append((x, y, s * 1.6, f.angle, z >= 0.0))
            elif z >= 0.0:
                near.append((x, y, s))
            else:
                far.append((x, y, s))
        for dots, fill, edge in ((far, "#ffffffa0", rim + "50"), (near, "#ffffff", rim + "a0")):
            if not dots:
                continue
            sky.pen(edge, 0.6)
            sky.brush(fill)
            for x, y, s in dots:
                sky.ellipse(x - s / 2.0, y - s / 2.0, s, s)
        # The big ones as crystals: a dark stroke under a white one, so they
        # show on the pale land as on the sea.
        for under, width, colour in ((True, 2.2, rim + "60"), (False, 1.0, "#ffffff")):
            for x, y, s, angle, front in stars:
                sky.pen(colour if front else colour[:7] + ("40" if under else "a0"), width if front else width * 0.8,
                        cap="round")
                for k in range(3):
                    a = angle + k * math.pi / 3.0
                    dx, dy = math.cos(a) * s / 2.0, math.sin(a) * s / 2.0
                    sky.line(x - dx, y - dy, x + dx, y + dy)
