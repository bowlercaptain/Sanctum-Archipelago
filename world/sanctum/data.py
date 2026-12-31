"""Stable IDs and verified standard-mode wave counts (retail Steam build)."""

BASE_ID = 9160000
MAPS = {
    "Mine": 20, "Bridge": 25, "Arc": 30, "Glade": 30, "Complex": 15,
    "Facility": 30, "Aftermath": 30, "Aftershock": 25, "Cavern": 20,
    "Slums": 13, "Below": 30, "Christmas": 20, "Corporation": 20,
    "Invasion": 15, "Chasm": 20, "TigerHawkins": 20,
}
GUNS = ("Assault", "Sniper", "Shotgun", "Freeze", "REX", "Tesla")
TOWERS = (
    "Block", "Televator", "Holo", "Slow Field", "Amp Field", "Gatling",
    "Penetrator", "Lightning", "Mortar", "Scatter Laser", "Violator", "Anti-Air",
    "Killing Floor", "Kairos", "Accelerator", "Drone",
)
# Provisional pool size; actual archetype limits and native tier caps need verification.
TIERS = 6
# First wave with flying enemies, read from the retail map packages. Maps not listed have none.
FIRST_AIR_WAVE = {
    "Bridge": 6, "Arc": 6, "Glade": 6, "Facility": 3, "Aftermath": 4, "Aftershock": 6,
    "Slums": 5, "Below": 1, "Christmas": 3, "Corporation": 5,
}
AIR_TOWERS = ("Scatter Laser", "Violator", "Anti-Air", "Kairos")
FILLER = {"Money": 100, "Core Repair": 20, "Money Drain": -100, "Core Damage": -10}

ITEMS = {
    **{f"Progressive {name} Access": BASE_ID + i for i, name in enumerate(MAPS)},
    **{f"Progressive {name} Gun": BASE_ID + 100 + i for i, name in enumerate(GUNS)},
    **{f"Progressive {name} Tower": BASE_ID + 200 + i for i, name in enumerate(TOWERS)},
    **{name: BASE_ID + 300 + i for i, name in enumerate(FILLER)},
}
LOCATIONS = {
    **{f"{name} Wave {wave}": BASE_ID + 1000 + i * 100 + wave
       for i, (name, count) in enumerate(MAPS.items()) for wave in range(1, count + 1)},
    **{f"{name} Clear": BASE_ID + 1000 + i * 100 + 99 for i, name in enumerate(MAPS)},
}
