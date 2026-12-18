"""Snow Globus's tests: the strand of lights, the snow's physics, and the
plugin against the SDK's FakeRagtime. No window is opened."""

import math
import os
import random
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
PLUGIN = os.path.dirname(HERE)
sys.path.insert(0, PLUGIN)
sys.path.insert(0, os.path.dirname(PLUGIN))     # plugins/python: ragtime_plugin

from ragtime_plugin import FakeRagtime, Plugin  # noqa: E402
from ragtime_plugin.globus import GlobusCanvas  # noqa: E402
from snow_globus import lights, snow, vec  # noqa: E402
from snow_globus.app import LIGHTS, RESTRING, SHAKE, SNOW, SnowGlobus  # noqa: E402


def turned(attitude, axis, angle):
    """An attitude (right, up, out) after the globe turned by angle about
    an axis of the screen: each earth direction along a screen axis is now
    the one that was angle back."""
    right, up, out = attitude
    ax = vec.unit(axis)
    # The screen point that was at w is now at R w; the earth direction now
    # on screen axis i is the old A^T R^T e_i.
    def rot(w, a):
        c, s = math.cos(a), math.sin(a)
        return vec.add(vec.add(vec.scale(w, c), vec.scale(vec.cross(ax, w), s)), vec.scale(ax, vec.dot(ax, w) * (1 - c)))
    rows = []
    for i in range(3):
        e = [0.0, 0.0, 0.0]
        e[i] = 1.0
        back = rot(tuple(e), -angle)
        rows.append(tuple(right[k] * back[0] + up[k] * back[1] + out[k] * back[2] for k in range(3)))
    return tuple(rows)


STILL = ((0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (1.0, 0.0, 0.0))


def frame(attitude=STILL, pointer=None, ms=0, layer=SNOW, radius=140.0, sun=(0.0, 0.0)):
    return GlobusCanvas({"layer": layer, "width": 320, "height": 320, "radius": radius, "right": attitude[0],
                         "up": attitude[1], "out": attitude[2], "sun": {"lat": sun[0], "lon": sun[1]},
                         "pointer": None if pointer is None else {"x": pointer[0], "y": pointer[1]},
                         "ms": ms})


class LightsTest(unittest.TestCase):
    def test_the_strand_wanders_in_steps_of_a_degree(self):
        points = lights.strand(random.Random(7))
        self.assertEqual(len(points), int(lights.LENGTH_DEG / lights.STEP_DEG) + 1)
        for a, b in zip(points, points[1:]):
            self.assertAlmostEqual(vec.norm(b), 1.0, places=9)
            self.assertAlmostEqual(math.degrees(math.acos(min(1.0, vec.dot(a, b)))), lights.STEP_DEG, places=6)
        # It turns: not one great circle.
        normal = vec.unit(vec.cross(points[0], points[10]))
        self.assertTrue(any(abs(vec.dot(p, normal)) > 0.3 for p in points))

    def test_a_string_is_random_and_its_colours_never_repeat(self):
        a = lights.Lights(random.Random(1))
        b = lights.Lights(random.Random(2))
        self.assertNotEqual(a.points[5], b.points[5])
        self.assertEqual(len(a.bulbs), (len(a.points) + lights.BULB_EVERY - 1) // lights.BULB_EVERY)
        for x, y in zip(a.bulbs, a.bulbs[1:]):
            self.assertNotEqual(x.colour, y.colour)
        self.assertEqual({bulb.colour for bulb in a.bulbs}, set(range(len(lights.COLOURS))))
        old = a.points[0]
        a.restring()
        self.assertNotEqual(old, a.points[0])

    def test_bulbs_twinkle_within_bounds(self):
        bulb = lights.Bulb((1.0, 0.0, 0.0), 0, 0.3, 0.5, True)
        seen = [bulb.brightness(t / 10.0) for t in range(600)]
        self.assertGreaterEqual(min(seen), 0.25)
        self.assertLessEqual(max(seen), 1.0)
        self.assertGreater(max(seen) - min(seen), 0.3)

    def test_only_the_near_side_is_drawn_and_night_glows_wider(self):
        rng = random.Random(3)
        string = lights.Lights(rng)
        sky = frame(layer=LIGHTS)
        string.paint(sky, 1.0)
        ellipses = [op for op in sky.ops if op[0] == "ellipse"]
        near = sum(1 for b in string.bulbs if sky.to_view(b.at)[2] > 0.0)
        self.assertGreater(near, 10)
        self.assertLess(near, len(string.bulbs))
        # A glow and a bulb each, a glint for some: never the far side's.
        self.assertLessEqual(len(ellipses), 3 * (near + 10))
        # Bulbs lit at night glow wider than by day.
        day, night = frame(sun=(0.0, 0.0)), frame(sun=(0.0, 180.0))
        string.paint(day, 1.0)
        string.paint(night, 1.0)

        def widest(sky):
            return max(op[3] for op in sky.ops if op[0] == "ellipse")
        self.assertGreater(widest(night), widest(day))


class SpinTest(unittest.TestCase):
    def test_spin_between_two_attitudes(self):
        for axis, rate in (((0.0, 1.0, 0.0), 2.0), ((1.0, 0.0, 0.0), -0.7), ((0.3, -0.5, 0.8), 3.0)):
            after = turned(STILL, axis, rate * 0.04)
            spin = vec.spin_between(STILL, after, 0.04)
            want = vec.scale(vec.unit(axis), rate)
            for got, w in zip(spin, want):
                self.assertAlmostEqual(got, w, places=6)
        self.assertEqual(vec.spin_between(STILL, STILL, 0.04), (0.0, 0.0, 0.0))


class SnowTest(unittest.TestCase):
    def test_flakes_stay_in_the_sky_and_fall(self):
        s = snow.Snow(random.Random(4), count=200)
        heights = [vec.norm(f.p) for f in s.flakes]
        self.assertTrue(all(snow.GROUND < h <= snow.TOP_HIGH for h in heights))
        landed = []
        for _ in range(400):
            s.step(0.04, (0.0, 0.0, 0.0), on_ground=lambda p: landed.append(p) or p)
            for f in s.flakes:
                self.assertTrue(snow.GROUND <= vec.norm(f.p) <= snow.LOST)
        # In 16 s some flakes reached the ground, lay there and melted.
        self.assertGreater(len(landed), 0)
        self.assertTrue(all(16.0 - when < snow.MELT_S for _, when, _ in s.landed))

    def test_a_spin_swirls_the_snow_round_after_it_and_the_air_spins_on(self):
        s = snow.Snow(random.Random(5), count=200)
        spin = (0.0, 2.0, 0.0)          # the globe spun about the screen's up
        for _ in range(75):             # 3 s
            s.step(0.04, spin)
        # The air has nearly caught up, and the flakes go round with it:
        # their angular momentum about the axis is along the spin.
        self.assertGreater(s.air_spin[1], 1.5)
        going = sum(vec.cross(f.p, f.v)[1] for f in s.flakes) / len(s.flakes)
        self.assertGreater(going, 1.0)
        # The globe stopped, the air keeps turning a while and then calms.
        s.step(0.04, (0.0, 0.0, 0.0))
        self.assertGreater(s.air_spin[1], 1.4)
        for _ in range(250):            # 10 s
            s.step(0.04, (0.0, 0.0, 0.0))
        self.assertLess(abs(s.air_spin[1]), 0.02)

    def test_the_pointer_stirs_the_flakes_near_it(self):
        s = snow.Snow(random.Random(6), count=0)
        near = snow.Flake((0.0, 1.3, 0.2), (0.0, 0.0, 0.0), 1.4, 0.0, False, 0.0, 0.0)
        far = snow.Flake((-1.2, -0.6, 0.2), (0.0, 0.0, 0.0), 1.4, 0.0, False, 0.0, 0.0)
        s.flakes = [near, far]
        s.swirl = 0.0
        # The pointer sweeps right over the near flake (at 160, 160 - 1.3 * 140).
        pointer = (160.0, 160.0 - 1.3 * 140.0)
        s.step(0.04, (0.0, 0.0, 0.0), pointer, (600.0, 0.0), 140.0, 160.0, 160.0)
        self.assertGreater(near.v[0], 1.0)
        self.assertLess(abs(far.v[0]), 0.05)

    def test_a_shake_throws_the_flakes_about(self):
        s = snow.Snow(random.Random(8), count=100)
        s.shake()
        speeds = [vec.norm(f.v) for f in s.flakes]
        self.assertGreater(sum(speeds) / len(speeds), 0.3)
        self.assertGreater(s.swirl, snow.SWIRL)
        for _ in range(400):
            s.step(0.04, (0.0, 0.0, 0.0))
        self.assertLess(s.swirl, snow.SWIRL * 1.1)

    def test_paint_hides_flakes_behind_the_globe(self):
        s = snow.Snow(random.Random(9), count=0)
        s.flakes = [snow.Flake((0.0, 0.0, -1.3), (0.0, 0.0, 0.0), 1.4, 0.0, False, 0.0, 0.0),
                    snow.Flake((0.0, 0.0, 1.3), (0.0, 0.0, 0.0), 1.4, 0.0, False, 0.0, 0.0),
                    snow.Flake((1.1, 0.0, -0.3), (0.0, 0.0, 0.0), 1.4, 0.0, False, 0.0, 0.0)]
        sky = frame()
        s.paint(sky)
        ellipses = [op for op in sky.ops if op[0] == "ellipse"]
        self.assertEqual(len(ellipses), 2)      # in front, and past the rim behind


class PluginTest(unittest.TestCase):
    def setUp(self):
        self.fake = FakeRagtime()
        self.plugin = Plugin(app=5, name="Snow Globus", version="1.0.0")
        self.app = SnowGlobus(self.plugin, random.Random(10))
        self.fake.attach(self.plugin)
        self.fake.pump()

    def test_two_painted_layers_and_a_menu(self):
        layers = self.fake.globus_layers
        self.assertEqual(set(layers), {LIGHTS, SNOW})
        self.assertFalse(layers[LIGHTS]["paint"]["above"])
        self.assertTrue(layers[SNOW]["paint"]["above"])
        self.assertEqual([i["id"] for i in self.fake.globus_menu_items], [SHAKE, RESTRING])
        self.assertEqual(self.fake.errors, [])

    def test_frames_as_the_globe_turns(self):
        attitude = STILL
        for i in range(60):
            attitude = turned(attitude, (0.0, 1.0, 0.0), 0.06)
            ops = self.fake.globus_paint(SNOW, right=attitude[0], up=attitude[1], out=attitude[2],
                                         pointer=(100 + 3 * i, 120), ms=1000 + 40 * i)
            self.assertTrue(any(op[0] == "ellipse" for op in ops))
            ops = self.fake.globus_paint(LIGHTS, right=attitude[0], up=attitude[1], out=attitude[2],
                                         ms=1000 + 40 * i)
            self.assertTrue(any(op[0] == "lines" for op in ops))
        # 1.5 rad/s about the screen's up, seen through the frames.
        self.assertGreater(self.app.snow.air_spin[1], 0.5)

    def test_the_menu_shakes_and_restrings(self):
        old = self.app.lights.points[0]
        self.fake.globus_menu(RESTRING, 45.0, -122.0)
        self.fake.pump()
        self.assertNotEqual(old, self.app.lights.points[0])
        self.fake.globus_menu(SHAKE, 45.0, -122.0)
        self.fake.pump()
        self.assertGreater(self.app.snow.swirl, snow.SWIRL)


if __name__ == "__main__":
    unittest.main()
