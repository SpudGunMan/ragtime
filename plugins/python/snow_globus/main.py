"""Snow Globus's program, as plugin.json runs it."""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
try:
    import ragtime_plugin  # noqa: F401
except ImportError:  # in Ragtime's checkout, the package is one folder up
    sys.path.insert(0, os.path.dirname(HERE))

from ragtime_plugin import Plugin  # noqa: E402

from snow_globus import __version__  # noqa: E402
from snow_globus.app import SnowGlobus  # noqa: E402

APP = 5


def main():
    plugin = Plugin(app=APP, name="Snow Globus", version=__version__)
    SnowGlobus(plugin)
    return plugin.run()


if __name__ == "__main__":
    raise SystemExit(main())
