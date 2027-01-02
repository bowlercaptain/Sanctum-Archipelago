from dataclasses import dataclass

from Options import Choice, PerGameCommonOptions, Range, Toggle

from .data import MAPS


class RoadToElysion(Toggle):
    """Add the Road to Elysion DLC (4 maps and its items). Only enable DLC you own."""

    display_name = "DLC: Road to Elysion"


class RuinsOfBrightholme(Toggle):
    """Add the Ruins of Brightholme DLC (4 maps and its items). Only enable DLC you own."""

    display_name = "DLC: Ruins of Brightholme"


class ThePursuit(Toggle):
    """Add The Pursuit DLC (4 maps and its items). Only enable DLC you own."""

    display_name = "DLC: The Pursuit"


class TheLastStand(Toggle):
    """Add The Last Stand DLC (3 maps, not the endless one, and its items). Only enable DLC you own."""

    display_name = "DLC: The Last Stand"


class Goal(Choice):
    """maps: win the number of maps set by maps_to_win.
    goal_map: collect the Classified Files, unlock the goal map and win it."""

    display_name = "Goal"
    option_maps = 0
    option_goal_map = 1
    default = 0


class MapsToWin(Range):
    """Maps to win for the "maps" goal. 0 means all of them.
    The base game has 15 maps here (no tutorial); each of the first three DLC adds 4 and The Last Stand 3.
    A number above what your enabled content has is lowered to fit."""

    display_name = "Maps To Win"
    range_start = 0
    range_end = len(MAPS)
    default = 0


def _map_key(map_):
    return map_.name.lower().replace(" ", "_")


GoalMap = type("GoalMap", (Choice,), {
    "__doc__": "The map to win for the goal_map goal. A map from disabled DLC is replaced by a random one.",
    "__module__": __name__,
    "display_name": "Goal Map",
    "default": "random",
    **{f"option_{_map_key(map_)}": index for index, map_ in enumerate(MAPS)},
})


class ClassifiedFiles(Range):
    """Classified Files needed to open the goal map, for the goal_map goal."""

    display_name = "Classified Files"
    range_start = 1
    range_end = 20
    default = 5


@dataclass
class Sanctum2Options(PerGameCommonOptions):
    dlc_road_to_elysion: RoadToElysion
    dlc_ruins_of_brightholme: RuinsOfBrightholme
    dlc_the_pursuit: ThePursuit
    dlc_the_last_stand: TheLastStand
    goal: Goal
    maps_to_win: MapsToWin
    goal_map: GoalMap
    classified_files: ClassifiedFiles


DLC_OPTIONS = ("dlc_road_to_elysion", "dlc_ruins_of_brightholme", "dlc_the_pursuit", "dlc_the_last_stand")
