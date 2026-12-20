"""Three-vectors as tuples, and the little geometry the lights and the snow
need on the unit sphere."""

import math


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def scale(a, k):
    return (a[0] * k, a[1] * k, a[2] * k)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    return math.sqrt(dot(a, a))


def unit(a):
    n = norm(a)
    return scale(a, 1.0 / n) if n > 0.0 else (1.0, 0.0, 0.0)


def random_unit(rng):
    """A direction picked evenly over the sphere."""
    z = rng.uniform(-1.0, 1.0)
    a = rng.uniform(0.0, 2.0 * math.pi)
    s = math.sqrt(1.0 - z * z)
    return (s * math.cos(a), s * math.sin(a), z)


def any_tangent(p, rng):
    """A direction along the sphere at p, picked at random."""
    return unit(cross(p, random_unit(rng)))


def turn(h, p, angle):
    """h turned by angle about p (h at right angles to p): left when
    looking down on the sphere at p, for a positive angle."""
    return add(scale(h, math.cos(angle)), scale(cross(p, h), math.sin(angle)))


def spin_between(a, b, dt):
    """The angular velocity, in radians a second about the screen's axes,
    that turned the globe from attitude a to attitude b in dt seconds.
    An attitude is (right, up, out): the earth directions along the
    screen's x, y and z.

    A point fixed in the earth, e, is at A e on the screen, with A the
    matrix whose rows are right, up and out; so a point on the screen
    moved by Q = B A^T. Q is a turn; its angle comes from its trace and
    its axis from the parts that aren't symmetric."""
    if dt <= 0.0:
        return (0.0, 0.0, 0.0)
    ra, rb = a, b
    q = [[dot(rb[i], ra[j]) for j in range(3)] for i in range(3)]
    trace = q[0][0] + q[1][1] + q[2][2]
    cos_angle = max(-1.0, min(1.0, (trace - 1.0) / 2.0))
    angle = math.acos(cos_angle)
    axis = (q[2][1] - q[1][2], q[0][2] - q[2][0], q[1][0] - q[0][1])
    n = norm(axis)
    if n < 1e-12 or angle < 1e-9:
        return (0.0, 0.0, 0.0)
    return scale(axis, angle / (n * dt))
