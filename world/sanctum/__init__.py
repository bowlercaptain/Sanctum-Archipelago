from importlib import import_module

from worlds.LauncherComponents import Component, Type, components, launch

from .world import SanctumWorld as SanctumWorld


def launch_client(*args):
    from .client import launch as main
    launch(main, name="Sanctum Client", args=args)


components.append(Component("Sanctum Client", func=launch_client, component_type=Type.CLIENT,
                            game_name="Sanctum", supports_uri=True))

try:
    import_module(f"{__name__}.dev")  # absent from release builds
except ModuleNotFoundError as error:
    if error.name != f"{__name__}.dev":
        raise
