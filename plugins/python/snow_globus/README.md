# Snow Globus

A Christmas plugin for Ragtime: a random string of lights thrown over
Globus, and a layer of snow high above it that falls slowly to the
ground, stirred by the mouse and swirled by the globe's spin. Nothing of
it goes on the air; it only draws.

Install it from Settings > Plugins > Install plugin... (pick this
folder's `plugin.json`), or try it for one run with
`ragtime --plugin plugins/python/snow_globus`. It starts with Ragtime
and adds two layers to the globe's right-click menu, under Layers:
Christmas lights and Snow, each with a tick to hide it. Its own items
there are **Shake the snow globe** and **New string of lights**.

It needs a Ragtime with painted layers on Globus (docs/PLUGINS.md,
"Painted layers"); an older one says so in the plugin's log and shows
nothing.

## The lights

The strand is a random walk on the sphere, a degree a step and 840
degrees long, a little above the ground (1.012 earth radii). Its
turning, in radians a step, is an Ornstein-Uhlenbeck process:

    k <- k - 0.08 k + N(0, 0.015)

pulled back toward straight and pushed about at random, so the strand
runs for a while, bends, and now and then loops, like a string of lights
flung over a ball. Its heading is carried along each step's great circle
and turned about the local vertical by k.

Every fourth degree hangs a bulb in one of the old C9 colours (red,
green, blue, amber, pink), never the colour of the bulb before. Each
twinkles at its own rate, a few are loose and drop out for a moment,
and every 25 seconds a chase runs along the string. On the night side
(the sun is where Ragtime lights the globe) a bulb's glow is wider and
brighter. The lights twinkle at 12 frames a second, and are painted
again whenever the globe moves.

## The snow

420 flakes live between 1.12 and 1.42 earth radii from its middle, in
the screen's own axes: the frame the camera sits still in, so a flake's
speed is what it looks like.

- **The air** turns with the earth, late. Its angular velocity Omega
  follows the earth's, omega, with a time constant of 1.4 s:
  dOmega/dt = (omega - Omega) / 1.4 s. Spin the globe and the air takes
  a moment to catch up; stop it and the air goes on turning, then
  calms, like the water in a snow globe.
- **A flake** has little mass, so its velocity v follows the air's where
  it is with a shorter time constant, 0.35 s (Stokes drag):
  dv/dt = (u - v) / 0.35 s, with u = Omega x p, plus a slow swirl, plus
  the flake's own fall toward the ground (bigger flakes fall faster).
  The swirl is the field (sin y, sin z, sin x), slowly changing; its
  divergence is nought, so it stirs the snow without bunching it.
- **The mouse** pushes the air it passes through: a flake near the
  pointer on the screen takes on some of the pointer's velocity, a
  Gaussian in its distance (48 pixels).

The earth's spin comes from two frames: with A the matrix whose rows
are the earth directions along the screen's x, y and z, a point fixed in
the earth moves on the screen by Q = B A^T from one frame to the next;
Q is a turn, its angle from its trace, cos(angle) = (trace Q - 1) / 2,
and its axis from the parts of Q that aren't symmetric.

A flake that reaches the ground lies there for 2.5 s, turning with the
earth, and melts, and a new one starts at the top of the layer. A shake
throws every flake about and swirls the air hard, calming over a few
seconds. The snow is drawn over Ragtime's own marks, at 25 frames a
second; the far flakes, behind the globe but out past its rim, fainter.

## Tests

    python3 -B -m unittest discover -s tests

from this folder, or `ctest -R snow_globus` in a build.
