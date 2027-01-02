"""Text protocol shared with the native mod."""
from collections import Counter

from .data import FILLER, MAP_BY_FILE, RESOURCES_PER_BONUS, THINGS, TOKEN, clear_location, wave_location


def allowed_maps(items, slot_data):
    counts = Counter(items)
    maps = []
    for file in slot_data["maps"]:
        map_ = MAP_BY_FILE[file.casefold()]
        if not counts[f"{map_.name} Access"]:
            continue
        if map_.file == slot_data["goal_map"] and counts[TOKEN] < slot_data["files_required"]:
            continue
        maps.append(map_)
    return maps


def configuration(items, slot_data, feats=None):
    """`feats` is None to leave the in-game choice alone, otherwise the classes to force."""
    counts = Counter(items)
    lines = ["sanctum2-ap 1"]
    lines += [f"map {m.file}" for m in allowed_maps(items, slot_data)]
    lines += [f"unlock {t.cls}" for t in THINGS if counts[t.item]]
    if feats is not None:
        lines.append(" ".join(["feats", *feats]))
    lines.append(f"resources {counts[FILLER] * RESOURCES_PER_BONUS}")
    lines.append("end")
    return "\n".join(lines) + "\n"


def event_locations(line, items, slot_data):
    """Location names earned by one mod event; empty for maps that are not unlocked."""
    parts = line.split()
    if parts[:1] == ["wave"] and len(parts) == 3:
        wave = int(parts[2])
    elif parts[:1] == ["win"] and len(parts) == 2:
        wave = None
    else:
        raise ValueError(f"Invalid mod event: {line!r}")
    map_ = next((m for m in allowed_maps(items, slot_data) if m.file.casefold() == parts[1].casefold()), None)
    if map_ is None:
        return []
    if wave is None:
        # Winning means every wave was cleared, even ones the mod did not see.
        return [wave_location(map_, w) for w in range(1, map_.waves)] + [clear_location(map_)]
    return [wave_location(map_, wave)] if 1 <= wave < map_.waves else []
