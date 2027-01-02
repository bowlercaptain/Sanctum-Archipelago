"""Developer-only Launcher entries; packaged only by `build-world.py --dev`."""
from worlds.LauncherComponents import Component, components


def launch_tests(*args):
    from .tests import launch_tests as main
    main(*args)


components.append(Component("Sanctum 2 Tests", func=launch_tests))
