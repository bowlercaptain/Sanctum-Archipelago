from dataclasses import dataclass

from Options import OptionSet, PerGameCommonOptions, Range, Toggle

from .data import MAPS


class IncludedMaps(OptionSet):
    """Maps included in the room. Only include DLC maps you own."""

    display_name = "Included Maps"
    valid_keys = set(MAPS)
    default = set(list(MAPS)[:6])


class MapsToWin(Range):
    """Distinct map wins required. 1 is quick; 0 means all included maps."""

    display_name = "Maps To Win"
    range_start = 0
    range_end = len(MAPS)
    default = 1


class TrapPercentage(Range):
    """Percentage of filler items that are money-drain or core-damage traps."""

    display_name = "Trap Percentage"
    range_start = 0
    range_end = 100
    default = 0


class RandomizeBlock(Toggle):
    """Put Block in the item pool. Experimental; availability must precede combat."""

    display_name = "Randomize Block"


class RandomizeTelevator(Toggle):
    """Put Televator in the item pool instead of providing it for free."""

    display_name = "Randomize Televator"


@dataclass
class SanctumOptions(PerGameCommonOptions):
    included_maps: IncludedMaps
    maps_to_win: MapsToWin
    trap_percentage: TrapPercentage
    randomize_block: RandomizeBlock
    randomize_televator: RandomizeTelevator
