from collections import Counter

from .data import FILLER, GUNS, MAPS, TOWERS


def configuration(items):
    counts = Counter(items)
    maps = [min(4, counts[f"Progressive {name} Access"]) for name in MAPS]
    guns = [min(6, counts[f"Progressive {name} Gun"]) for name in GUNS]
    towers = [min(6, counts[f"Progressive {name} Tower"]) for name in TOWERS]
    money = sum(counts[name] * FILLER[name] for name in ("Money", "Money Drain"))
    health = sum(counts[name] * FILLER[name] for name in ("Core Repair", "Core Damage"))
    return " ".join(map(str, [1, *maps, *guns, *towers, money, health])) + "\n"


def event_location(line, counts, included_maps):
    parts = line.split()
    if len(parts) != 3:
        raise ValueError(f"Invalid native event: {line!r}")
    map_key, wave_text, difficulty_text = parts
    map_name = next((name for name in MAPS if name.casefold() == map_key.casefold()), None)
    if map_name is None:
        raise ValueError(f"Unknown map in native event: {map_key}")
    wave, difficulty = int(wave_text), int(difficulty_text)
    if not 0 <= difficulty <= 3:
        raise ValueError(f"Invalid difficulty {difficulty}")
    if not 0 <= wave <= MAPS[map_name]:
        raise ValueError(f"Invalid wave {wave} for {map_name}")
    if map_name not in included_maps:
        return None
    access = counts[f"Progressive {map_name} Access"]
    if not access or difficulty < max(0, 4 - access):
        return None
    if wave == 0:
        return f"{map_name} Clear"
    return f"{map_name} Wave {wave}"
