from argparse import Namespace
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import AsyncMock

from BaseClasses import CollectionState, MultiWorld
from Fill import distribute_items_restrictive
from NetUtils import ClientStatus, NetworkItem

from .bridge import configuration, event_locations
from .client import Sanctum2Context
from .data import ITEMS, LOCATIONS, MAPS, TOKEN
from .options import DLC_OPTIONS, Sanctum2Options


def make_world(seed=1, slot_data=None, **options):
    multiworld = MultiWorld(1)
    multiworld.set_seed(seed)
    multiworld.game = {1: "Sanctum 2"}
    multiworld.player_name = {1: "Tester"}
    args = Namespace(**{key: {1: option.from_any(options.get(key, option.default))}
                        for key, option in Sanctum2Options.type_hints.items()})
    if slot_data:
        multiworld.re_gen_passthrough = {"Sanctum 2": slot_data}
    multiworld.set_options(args)
    multiworld.state = CollectionState(multiworld)
    world = multiworld.worlds[1]
    world.generate_early()
    world.create_regions()
    world.create_items()
    return world


class WorldTests(unittest.TestCase):
    def test_option_combinations_fill_and_are_beatable(self):
        all_dlc = dict.fromkeys(DLC_OPTIONS, 1)
        cases = [{}, all_dlc, {"goal": "goal_map", "classified_files": 20},
                 {**all_dlc, "goal": "goal_map"}, {"maps_to_win": 3}]
        for seed, options in enumerate(cases):
            with self.subTest(options=options):
                world = make_world(seed, **options)
                distribute_items_restrictive(world.multiworld)
                self.assertTrue(world.multiworld.can_beat_game())

    def test_goal_is_limited_to_enabled_content(self):
        self.assertEqual(make_world(maps_to_win=30).goal, 15)
        self.assertEqual(make_world(maps_to_win=30, dlc_the_pursuit=1).goal, 19)
        self.assertEqual(make_world(goal="goal_map", goal_map="dam").goal_map.dlc, 0)

    def test_dlc_content_is_absent_unless_enabled(self):
        world = make_world()
        names = [item.name for item in world.multiworld.itempool]
        self.assertNotIn("Tsygan Character", names)
        self.assertNotIn("Dam Access", names)
        self.assertEqual(len(world.maps), 15)

    def test_goal_map_needs_its_files(self):
        world = make_world(goal="goal_map", goal_map="the_end", classified_files=3)
        state = CollectionState(world.multiworld)
        state.collect(world.create_item("The End Access"), True)
        for _ in range(2):
            state.collect(world.create_item(TOKEN), True)
        self.assertFalse(state.can_reach("The End", "Region", 1))
        state.collect(world.create_item(TOKEN), True)
        self.assertTrue(state.can_reach("The End", "Region", 1))

    def test_tracker_reconstructs_actual_start(self):
        original = make_world(12, dlc_the_pursuit=1)
        tracked = make_world(987, original.fill_slot_data())
        self.assertEqual(tracked.fill_slot_data(), original.fill_slot_data())


SLOT = {"maps": [m.file for m in MAPS[:15]], "goal": 1, "goal_map": "Swamp_04", "files_required": 2,
        "starting": []}


class BridgeTests(unittest.TestCase):
    def test_configuration_lists_only_unlocked_content(self):
        items = ["Park Access", "Skye Character", "Cannon Tower", "Resource Bonus", "Resource Bonus",
                 "The End Access", TOKEN]
        lines = configuration(items, SLOT, ["SGFOSHardcore"]).splitlines()
        self.assertEqual(lines, ["sanctum2-ap 1", "map Facility_02", "unlock SGFamilyInfoSkye",
                                 "unlock SGTowerCannon", "feats SGFOSHardcore", "resources 50", "end"])
        self.assertIn("map Swamp_04", configuration([*items, TOKEN], SLOT).splitlines())

    def test_events_for_locked_maps_are_ignored(self):
        items = ["Park Access"]
        self.assertEqual(event_locations("wave facility_02 2", items, SLOT), ["Park Wave 2"])
        self.assertEqual(event_locations("win Facility_02", items, SLOT)[-2:], ["Park Wave 5", "Park Clear"])
        self.assertEqual(event_locations("wave Facility_02 6", items, SLOT), [])
        self.assertEqual(event_locations("win Facility_03", items, SLOT), [])
        with self.assertRaises(ValueError):
            event_locations("win", items, SLOT)


class ClientTests(unittest.IsolatedAsyncioTestCase):
    async def test_win_event_sends_checks_once_then_goal(self):
        with TemporaryDirectory() as directory:
            ctx = Sanctum2Context(None, None, Path(directory))
            ctx.slot, ctx.team, ctx.server_seed_name = 1, 0, "test"
            ctx.slot_data = {**SLOT, "goal_map": "", "files_required": 0}
            ctx.items_received = [NetworkItem(ITEMS["Park Access"], 0, 1, 0)]
            ctx.send_msgs = AsyncMock()
            await ctx.tick()
            (ctx.session / "events.txt").write_text("win Facility_02\n", encoding="ascii")
            await ctx.tick()
            await ctx.tick()
            ctx.send_msgs.assert_awaited_once()
            self.assertEqual(len(ctx.send_msgs.await_args.args[0][0]["locations"]), 6)
            ctx.checked_locations = {LOCATIONS["Park Clear"]}
            await ctx.tick()
            ctx.send_msgs.assert_awaited_with([{"cmd": "StatusUpdate", "status": ClientStatus.CLIENT_GOAL}])


def launch_tests(*args):
    with open(args[0], "w", encoding="utf-8") as stream:
        result = unittest.TextTestRunner(stream=stream, verbosity=2).run(
            unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__]))
    if not result.wasSuccessful():
        raise RuntimeError("Sanctum 2 tests failed.")
