"""Dimensions shared by the Blender model and the Funke scene, in metres."""
from math import cos, pi

HALF_WIDTH = 4
END = 180
BELLS = [(12, 0), (82, 1.65), (165, 0)]
LIGHTHOUSE = (28, 180)


def smooth(t):
    return (1 - cos(pi * min(1, max(0, t)))) / 2


def lane(s):
    return 17 * smooth((s - 17) / 40) - 12 * smooth((s - 77) / 35) + 15 * smooth((s - 114) / 36)


def deck(s):
    return min(1.8, max(0, (s - 159) * .36))


def open_edge(s, side):
    return (side == 1 and 58 <= s < 67) or (side == -1 and 143 <= s < 152)
