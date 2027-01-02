import logging

from BaseClasses import Item, ItemClassification, Location, Region
from worlds.AutoWorld import WebWorld, World

from .data import (CHARACTERS, FILLER, ITEMS, LOCATIONS, MAPS, PERKS, SUPPORT_TOWERS, THINGS, TOKEN, TOWERS,
                   WEAPONS, clear_location, wave_location)
from .options import DLC_OPTIONS, Sanctum2Options

DAMAGE_TOWERS = {t.item for t in TOWERS if t.name not in SUPPORT_TOWERS}


class Sanctum2World(World):
    game = "Sanctum 2"
    options_dataclass = Sanctum2Options
    item_name_to_id = ITEMS
    location_name_to_id = LOCATIONS
    item_name_groups = {
        "Maps": {f"{m.name} Access" for m in MAPS},
        "Characters": {t.item for t in CHARACTERS},
        "Weapons": {t.item for t in WEAPONS},
        "Towers": {t.item for t in TOWERS},
        "Damage Towers": DAMAGE_TOWERS,
        "Perks": {t.item for t in PERKS},
    }
    web = WebWorld()
    required_client_version = (0, 6, 8)
    topology_present = True
    ut_can_gen_without_yaml = True

    def generate_early(self):
        slot_data = getattr(self.multiworld, "re_gen_passthrough", {}).get(self.game)
        if slot_data:
            for number, option in enumerate(DLC_OPTIONS, 1):
                getattr(self.options, option).value = int(number in slot_data["dlc"])
        self.dlc = [number for number, option in enumerate(DLC_OPTIONS, 1) if getattr(self.options, option)]
        owned = {0, *self.dlc}
        self.maps = [m for m in MAPS if m.dlc in owned]
        self.things = [t for t in THINGS if t.dlc in owned]

        if slot_data:
            self.goal_map = next((m for m in MAPS if m.file == slot_data["goal_map"]), None)
            self.goal = slot_data["goal"]
            self.files = slot_data["files_required"]
            self.starting = list(slot_data["starting"])
            return

        self.goal_map = None
        self.files = 0
        self.goal = 1
        if self.options.goal == "goal_map":
            self.goal_map = MAPS[self.options.goal_map.value]
            if self.goal_map not in self.maps:
                replacement = self.random.choice(self.maps)
                logging.warning("%s: goal map %s needs DLC that is not enabled; using %s.",
                                self.player_name, self.goal_map.name, replacement.name)
                self.goal_map = replacement
            self.files = self.options.classified_files.value
        else:
            wanted = self.options.maps_to_win.value or len(self.maps)
            self.goal = min(wanted, len(self.maps))
            if wanted > self.goal:
                logging.warning("%s: maps_to_win lowered from %d to the %d maps available.",
                                self.player_name, wanted, self.goal)

        start_map = self.random.choice([m for m in self.maps if m.area == 1 and m != self.goal_map])

        def owned_items(group):
            return [t.item for t in group if t.dlc in owned]

        self.starting = [
            f"{start_map.name} Access",
            self.random.choice(owned_items(CHARACTERS)),
            *self.random.sample([item for item in owned_items(TOWERS) if item in DAMAGE_TOWERS], 2),
            self.random.choice(owned_items(WEAPONS)),
            self.random.choice(owned_items(PERKS)),
        ]

    def create_item(self, name):
        if name == FILLER:
            classification = ItemClassification.filler
        elif name == TOKEN or name in DAMAGE_TOWERS or name in self.item_name_groups["Maps"]:
            classification = ItemClassification.progression
        else:
            classification = ItemClassification.useful
        return Item(name, classification, ITEMS[name], self.player)

    def create_regions(self):
        player = self.player
        menu = Region("Menu", player, self.multiworld)
        self.multiworld.regions.append(menu)
        for map_ in self.maps:
            region = Region(map_.name, player, self.multiworld)
            self.multiworld.regions.append(region)
            files = self.files if map_ == self.goal_map else 0
            menu.connect(region, f"Enter {map_.name}", lambda state, item=f"{map_.name} Access", files=files:
                         state.has(item, player) and (not files or state.has(TOKEN, player, files)))

            # Later areas expect a wider defence for the second half of a map.
            needed = min(map_.area, 4) if map_.area > 1 else 0
            locations = [(wave_location(map_, wave), wave) for wave in range(1, map_.waves)]
            locations.append((clear_location(map_), map_.waves))
            if self.goal_map in (None, map_):
                locations.append((f"{map_.name} Victory Event", map_.waves))
            for name, wave in locations:
                location = Location(player, name, LOCATIONS.get(name), region)
                if wave * 2 > map_.waves and needed:
                    location.access_rule = lambda state, needed=needed: state.has_group(
                        "Damage Towers", player, needed)
                if location.address is None:
                    location.place_locked_item(Item("Map Victory", ItemClassification.progression, None, player))
                region.locations.append(location)
        self.multiworld.completion_condition[player] = lambda state: state.has("Map Victory", player, self.goal)

    def create_items(self):
        names = [f"{m.name} Access" for m in self.maps] + [t.item for t in self.things]
        names += [TOKEN] * self.files
        for name in self.starting:
            names.remove(name)
            self.multiworld.push_precollected(self.create_item(name))
        names += [FILLER] * (sum(m.waves for m in self.maps) - len(names))
        self.multiworld.itempool.extend(self.create_item(name) for name in names)

    def get_filler_item_name(self):
        return FILLER

    def fill_slot_data(self):
        return {"bridge_version": 1, "dlc": self.dlc, "maps": [m.file for m in self.maps], "goal": self.goal,
                "goal_map": self.goal_map.file if self.goal_map else "", "files_required": self.files,
                "starting": self.starting}

    @staticmethod
    def interpret_slot_data(slot_data):
        return slot_data
