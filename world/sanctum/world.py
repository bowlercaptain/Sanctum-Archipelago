from BaseClasses import Item, ItemClassification, Location, Region
from worlds.AutoWorld import WebWorld, World

from .data import AIR_TOWERS, FILLER, FIRST_AIR_WAVE, GUNS, ITEMS, LOCATIONS, MAPS, TIERS, TOWERS
from .options import SanctumOptions


class SanctumWorld(World):
    game = "Sanctum"
    options_dataclass = SanctumOptions
    item_name_to_id = ITEMS
    location_name_to_id = LOCATIONS
    web = WebWorld()
    required_client_version = (0, 6, 8)
    topology_present = True
    ut_can_gen_without_yaml = True

    def generate_early(self):
        slot_data = getattr(self.multiworld, "re_gen_passthrough", {}).get(self.game)
        if slot_data:
            self.options.included_maps.value = set(slot_data["maps"])
            self.options.maps_to_win.value = slot_data["goal"]
            self.options.randomize_televator.value = int(slot_data["randomize_televator"])
            self.options.trap_percentage.value = slot_data["trap_percentage"]
        self.maps = [name for name in MAPS if name in self.options.included_maps.value]
        if not self.maps:
            raise ValueError("Sanctum requires at least one included map.")
        if self.options.randomize_block:
            raise ValueError("Randomized Block is planned but not supported by this draft's logic.")
        self.goal = self.options.maps_to_win.value or len(self.maps)
        if self.goal > len(self.maps):
            raise ValueError("maps_to_win exceeds the number of included maps.")
        self.start_map = slot_data["starting_map"] if slot_data else self.random.choice(self.maps)
        self.start_gun = slot_data["starting_gun"] if slot_data else self.random.choice(
            [gun for gun in GUNS if gun != "Freeze"])
        # A map that opens with flyers would otherwise leave no reachable wave.
        self.start_tower = slot_data["starting_tower"] if slot_data else self.random.choice(
            AIR_TOWERS if FIRST_AIR_WAVE.get(self.start_map) == 1 else TOWERS[2:])
        self.starting = [f"Progressive {self.start_map} Access",
                         f"Progressive {self.start_gun} Gun",
                         f"Progressive {self.start_tower} Tower", "Progressive Block Tower"]
        if not self.options.randomize_televator:
            self.starting.append("Progressive Televator Tower")

    def create_item(self, name):
        classification = ItemClassification.progression
        if name in FILLER:
            classification = ItemClassification.trap if FILLER[name] < 0 else ItemClassification.filler
        return Item(name, classification, ITEMS[name], self.player)

    def create_regions(self):
        menu = Region("Menu", self.player, self.multiworld)
        self.multiworld.regions.append(menu)
        for name in self.maps:
            region = Region(name, self.player, self.multiworld)
            self.multiworld.regions.append(region)
            menu.connect(region, f"Enter {name}", lambda state, name=name:
                         state.has(f"Progressive {name} Access", self.player))
            for wave in range(1, MAPS[name] + 1):
                location_name = f"{name} Wave {wave}"
                location = Location(self.player, location_name, LOCATIONS[location_name], region)
                # Optimistic draft logic: a damaging gun, plus an air-capable tower once flyers appear.
                needs_air = wave >= FIRST_AIR_WAVE.get(name, MAPS[name] + 1)
                location.access_rule = lambda state, needs_air=needs_air: any(
                    state.has(f"Progressive {gun} Gun", self.player) for gun in GUNS if gun != "Freeze"
                ) and (not needs_air or any(
                    state.has(f"Progressive {tower} Tower", self.player) for tower in AIR_TOWERS))
                region.locations.append(location)
            location_name = f"{name} Clear"
            clear = Location(self.player, location_name, LOCATIONS[location_name], region)
            clear.access_rule = lambda state, name=name: state.can_reach(
                f"{name} Wave {MAPS[name]}", "Location", self.player)
            region.locations.append(clear)
            victory = Location(self.player, f"{name} Victory Event", None, region)
            victory.access_rule = lambda state, name=name: state.can_reach(f"{name} Wave {MAPS[name]}",
                                                                         "Location", self.player)
            victory.place_locked_item(Item("Map Victory", ItemClassification.progression, None, self.player))
            region.locations.append(victory)
        self.multiworld.completion_condition[self.player] = lambda state: state.has(
            "Map Victory", self.player, self.goal)

    def create_items(self):
        names = [f"Progressive {name} Access" for name in self.maps for _ in range(4)]
        names += [f"Progressive {gun} Gun" for gun in GUNS for _ in range(TIERS)]
        names += [f"Progressive {tower} Tower" for tower in TOWERS
                  for _ in range(1 if tower in TOWERS[:2] else TIERS)]
        for name in self.starting:
            names.remove(name)
            self.multiworld.push_precollected(self.create_item(name))
        slots = sum(MAPS[name] + 1 for name in self.maps)
        if len(names) > slots:
            raise ValueError("Not enough wave checks for the equipment pool; include more maps in this draft.")
        filler_count = slots - len(names)
        traps = filler_count * self.options.trap_percentage.value // 100
        names += [self.random.choice(("Money Drain", "Core Damage")) for _ in range(traps)]
        names += [self.random.choice(("Money", "Core Repair")) for _ in range(filler_count - traps)]
        self.multiworld.itempool.extend(self.create_item(name) for name in names)

    def get_filler_item_name(self):
        return "Money"

    def fill_slot_data(self):
        return {"bridge_version": 1, "maps": self.maps, "goal": self.goal,
                "starting": self.starting, "starting_map": self.start_map,
                "starting_gun": self.start_gun, "starting_tower": self.start_tower,
                "randomize_televator": bool(self.options.randomize_televator),
                "trap_percentage": self.options.trap_percentage.value}

    def interpret_slot_data(self, slot_data):
        self.options.included_maps.value = set(slot_data["maps"])
        self.options.maps_to_win.value = slot_data["goal"]
        return False
