"""Sanctum 2 content. IDs follow list order, so only append.

DLC 0 is the base game; 1-4 are Road to Elysion, Ruins of Brightholme, The Pursuit and The Last Stand.
The tutorial (Facility_01) and the endless map (DLC_04_4) are left out.
"""
from typing import NamedTuple


class Map(NamedTuple):
    file: str
    name: str
    waves: int
    area: int
    dlc: int


class Thing(NamedTuple):
    cls: str
    name: str
    kind: str
    dlc: int

    @property
    def item(self):
        return f"{self.name} {self.kind}"


def _maps(prefix, area, dlc, first, *entries):
    return [Map(f"{prefix}{number}", name, waves, area, dlc)
            for number, (name, waves) in enumerate(entries, first)]


MAPS = [
    *_maps("Facility_0", 1, 0, 2, ("Park", 6), ("Bio Lab", 6), ("The Gate", 8)),
    *_maps("RockyFields_0", 2, 0, 1, ("Construction Site", 11), ("Com Tower", 10), ("Cliff Lodge", 10),
           ("Outpost", 10)),
    *_maps("GiantTrees_0", 3, 0, 1, ("Train Station", 10), ("Canopy", 10), ("Roadworks", 10),
           ("Abandoned Lab", 10)),
    *_maps("Swamp_0", 4, 0, 1, ("The Depths", 10), ("The Labyrinth", 7), ("The Wilderness", 9), ("The End", 1)),
    *_maps("DLC_01_", 5, 1, 1, ("Cluster", 10), ("The Smasher", 10), ("Jellyfish Cove", 10), ("Laser Bridge", 10)),
    *_maps("DLC_02_", 6, 2, 1, ("Shortcut", 10), ("The Slums", 10), ("Power Relay", 10), ("Sokol", 11)),
    *_maps("DLC_03_", 7, 3, 1, ("Dam", 10), ("Field", 10), ("Bog", 10), ("Last Chance", 10)),
    *_maps("DLC_04_", 8, 4, 1, ("Below Arc", 10), ("Arc", 10), ("Radar", 10)),
]
MAP_BY_FILE = {m.file.casefold(): m for m in MAPS}


def _things(kind, prefix, *dlc_groups):
    return [Thing(prefix + cls, name, kind, dlc)
            for dlc, entries in enumerate(dlc_groups)
            for cls, name in (entry.split(":") for entry in entries)]


CHARACTERS = _things(
    "Character", "SGFamilyInfo",
    ["Skye:Skye", "Sweet:Sweet", "Simo:SiMo", "Haigen:Haigen"],
    ["Tsygan:Tsygan"])

WEAPONS = _things(
    "Weapon", "SGWeapon",
    ["HandCannon:Voltaic Hand Cannon", "BattleRifle:Battle Rifle", "Tesla:ETK-Tesla Prototype", "SMG:SMG",
     "Assault:Assault Rifle", "Shotgun:Shotgun", "Sniper:Sniper", "REX:REX Launcher"],
    ["GatlingLaser:Gatling Laser", "Ballista:Ballista"],
    ["Saw:Circle Saw", "Nailgun:Nailgun"],
    ["DroneLauncher:Drone Launcher", "GrenadeLauncher:Grenade Launcher"],
    ["PlasmaRifle:Plasma Rifle", "CrackerRifle:Smatter Band"])

TOWERS = _things(
    "Tower", "SGTower",
    ["Cannon:Cannon", "Accelerator:Gatling", "Lightning:Lightning", "MineDispenser:AR-Mine Dispenser",
     "ACP:ACP", "Kairos:Kairos", "Drone:Drone", "Violator:Violator", "Rocket:Rocket", "AmpSpire:Amp Spire",
     "ScatterLaser:Scatter Laser", "Focus:Focus"],
    ["SlowFieldDispenser:Slow Field Dispenser", "RangeSpire:Range Spire"],
    ["MakeshiftCannon:Makeshift Cannon", "RuptureMineDispenser:Rupture Mine Dispenser"],
    ["FriendshipLaser:Friendship Laser", "MindControlSpire:Mind Control Spire"],
    ["AntiAir:Anti-Air", "OrbitalStrikeRelay:Orbital Strike Relay"])

PERKS = _things(
    "Perk", "SGPerk",
    ["HollowpointRounds:Hollowpoint Rounds", "StaticDischarge:Static Discharge", "ResilientCore:Resilient Core",
     "UnstableCore:Unstable Core", "SkillPerk:Marksman", "NoobPerk:Hip Fire", "CorpseExplosion:Corpse Explosion",
     "Phoenix:Phoenix", "TeflonShoes:Rymdskor", "Rymdskor:Plumber Shoes", "Overcharge:Overcharge",
     "AgainstAllOdds:Against All Odds", "AdrenalineRush:Adrenaline Rush", "Overclock:Tactical Juxtaposition",
     "ShockingRevelation:Shocking Revelation", "CripplingShot:Exposure Rounds",
     "SlowingPresence:Slowing Presence", "Engineer:Engineer", "PenetratorRounds:Penetrator Rounds",
     "SlowingAmmo:Slowing Rounds", "ConsumingRage:Consuming Rage", "CoreTowerSynergy:Core-Tower Synergy",
     "LongRangeRockets:Long Range Specialization", "Synergy:Synergy", "CoreGuardian:Core Guardian"],
    ["CompanionG2:G-2 Companion", "Dodge:Trickster", "Tinkerer:Tinkerer",
     "ElectricalOutburst:Electrical Outburst", "FastHands:Fast Hands", "SpikedArmor:Spiked Armor"],
    ["ExplosiveExchange:Explosive Exchange", "FuriouzTowerz:Thor Module",
     "LongRangeSuperiority:Long Range Superiority", "ParthianTactics:Parthian Tactics",
     "DesperateMeasures:Desperate Measures", "Bloodletter:Bloodletter", "CollateralDamage:Collateral Damage"],
    ["ZeusModule:Zeus Module", "FrighteningVisage:Frightening Visage", "Headache:Headache",
     "Reinforcements:Reinforcements", "BestFriendsForever:Best Friends Forever", "TechJunkie:Tech Junkie",
     "ArmorShredder:Armor Shredder"],
    ["Roboticist:Roboticist", "Overkill:Overkill", "HydraBlood:Hydra Blood", "SteadyAim:Steady Aim",
     "SprayAndPray:Spray 'N Pray", "BiologicalWarfare:Biological Warfare", "UpperClass:Upper Class",
     "WarmingUp:Warming Up", "TheDoctorIsIn:The Doctor Is In", "DiceyShootin:Dicey Shootin'",
     "SlowImmunity:Khronos Device", "HeadStart:Head Start", "RadioactiveCore:Radioactive Core",
     "HoldYourFire:Hold Your Fire", "ConcussionRounds:Concussion Rounds", "LimiterRemoval:Limiter Removal",
     "BlazeOfGlory:Blaze Of Glory", "Stabilizer:Stabilizer"])

THINGS = [*CHARACTERS, *WEAPONS, *TOWERS, *PERKS]

# Towers that cannot hold a lane on their own.
SUPPORT_TOWERS = {"Kairos", "Amp Spire", "Slow Field Dispenser", "Range Spire", "Mind Control Spire"}

FEATS = {"titan": "SGFOSTitanSlayer", "accuracy": "SGFOSImpeccableAccuracy", "hydra": "SGFOSHydraHunter",
         "ferocity": "SGFOSUnendingFerocity", "hardcore": "SGFOSHardcore"}

TOKEN = "Classified File"
FILLER = "Resource Bonus"
RESOURCES_PER_BONUS = 25

ITEMS = {name: 0x53320000 + index for index, name in enumerate(
    [f"{m.name} Access" for m in MAPS] + [t.item for t in THINGS] + [TOKEN, FILLER])}


def wave_location(map_, wave):
    return f"{map_.name} Wave {wave}"


def clear_location(map_):
    return f"{map_.name} Clear"


# The last wave is reported by the win itself, so it is the "Clear" check.
LOCATIONS = {}
for _index, _map in enumerate(MAPS):
    for _wave in range(1, _map.waves):
        LOCATIONS[wave_location(_map, _wave)] = 0x53330000 + _index * 100 + _wave
    LOCATIONS[clear_location(_map)] = 0x53330000 + _index * 100 + _map.waves
