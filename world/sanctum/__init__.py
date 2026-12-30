from worlds.LauncherComponents import Component, Type, components, launch

from .world import SanctumWorld as SanctumWorld


def launch_client(*args):
    from .client import launch as main
    launch(main, name="Sanctum Client", args=args)


components.append(Component("Sanctum Client", func=launch_client, component_type=Type.CLIENT,
                            game_name="Sanctum", supports_uri=True))


def launch_tests(*args):
    from .tests import launch_tests as main
    main(*args)


components.append(Component("Sanctum Tests", func=launch_tests))


def launch_logic_test(*args):
    from worlds.slowrelease.Client import launch as main
    main(*args)


components.append(Component("Sanctum Logic Test", func=launch_logic_test))
