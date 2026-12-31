"""Developer-only Launcher entries; packaged only by `build-world.py --dev`."""
from worlds.LauncherComponents import Component, components


def launch_tests(*args):
    from .tests import launch_tests as main
    main(*args)


def launch_logic_test(*args):
    from worlds.slowrelease.Client import launch as main
    main(*args)


components.append(Component("Sanctum Tests", func=launch_tests))
components.append(Component("Sanctum Logic Test", func=launch_logic_test))
