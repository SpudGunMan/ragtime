"""Snow Globus as a plugin: two painted layers on Globus, the lights on the
ground and the snow in the sky above Ragtime's own marks, and two items on
the globe's menu."""

import random

from . import vec
from .lights import Lights
from .snow import Snow

LIGHTS = "lights"
SNOW = "snow"
# The lights twinkle at this many frames a second, and the snow falls at
# this many; both are painted again whenever the globe moves.
LIGHTS_FPS = 12
SNOW_FPS = 25

SHAKE = "shake"
RESTRING = "restring"


class SnowGlobus:
    def __init__(self, plugin, rng=None):
        self.plugin = plugin
        self.rng = rng or random.Random()
        self.lights = Lights(self.rng)
        self.snow = Snow(self.rng)
        self.first_ms = None
        # The snow's last frame: when, the globe's attitude, the pointer.
        self.last_ms = None
        self.last_attitude = None
        self.last_pointer = None
        plugin.on_ready(self.ready)
        plugin.on_globus_paint(self.paint)
        plugin.on_globus_menu(self.menu)

    def ready(self):
        p = self.plugin
        if not getattr(p, "has_globus_paint", False):
            p.log("this Ragtime has no painted layers on Globus: nothing to show")
            return
        p.globus_painted_layer(LIGHTS, "Christmas lights", fps=LIGHTS_FPS)
        p.globus_painted_layer(SNOW, "Snow", fps=SNOW_FPS, above=True)
        p.set_globus_menu([
            {"id": SHAKE, "label": "Shake the snow globe"},
            {"id": RESTRING, "label": "New string of lights"},
        ])

    def menu(self, item, click):
        if item == SHAKE:
            self.snow.shake()
        elif item == RESTRING:
            self.lights.restring()

    def seconds(self, ms):
        if self.first_ms is None:
            self.first_ms = ms
        return (ms - self.first_ms) / 1000.0

    def paint(self, sky):
        t = self.seconds(sky.ms)
        if sky.layer == LIGHTS:
            self.lights.paint(sky, t)
        elif sky.layer == SNOW:
            self.step_snow(sky)
            self.snow.paint(sky)

    def step_snow(self, sky):
        attitude = (sky.right, sky.up, sky.out)
        if self.last_ms is None or sky.ms <= self.last_ms:
            dt = 0.0
        else:
            dt = (sky.ms - self.last_ms) / 1000.0
        spin = (0.0, 0.0, 0.0)
        pointer_v = None
        if dt > 0.0:
            if self.last_attitude is not None:
                spin = vec.spin_between(self.last_attitude, attitude, dt)
            if sky.pointer is not None and self.last_pointer is not None:
                pointer_v = ((sky.pointer[0] - self.last_pointer[0]) / dt,
                             (sky.pointer[1] - self.last_pointer[1]) / dt)
            # A long gap (the pane hidden, the window down) is no spin.
            if dt > 0.5:
                spin, pointer_v = (0.0, 0.0, 0.0), None
            self.snow.step(dt, spin, sky.pointer, pointer_v, sky.radius, sky.cx, sky.cy, sky.to_earth)
        self.last_ms = sky.ms
        self.last_attitude = attitude
        self.last_pointer = sky.pointer
