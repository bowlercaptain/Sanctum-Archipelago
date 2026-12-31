from collections import Counter
from argparse import Namespace
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import AsyncMock

from BaseClasses import CollectionState, MultiWorld
from NetUtils import ClientStatus
from .bridge import configuration, event_location
from .client import SanctumContext
from .data import AIR_TOWERS, LOCATIONS
from .options import SanctumOptions


class BridgeTests(unittest.TestCase):
    def test_configuration_uses_total_counts_not_replay_deltas(self):
        items = ["Progressive Mine Access", "Progressive Assault Gun",
                 "Progressive Block Tower", "Money", "Money", "Core Damage"]
        values = list(map(int, configuration(items).split()))
        self.assertEqual(len(values), 41)
        self.assertEqual(values[1], 1)
        self.assertEqual(values[17], 1)
        self.assertEqual(values[23], 1)
        self.assertEqual(values[-2:], [200, -10])

    def test_wave_and_win_reject_locked_map_and_difficulty(self):
        counts = Counter({"Progressive Bridge Access": 1})
        self.assertIsNone(event_location("Bridge 1 0", counts, ["Bridge"]))
        self.assertEqual(event_location("Bridge 25 3", counts, ["Bridge"]), "Bridge Wave 25")
        self.assertEqual(event_location("Bridge 0 3", counts, ["Bridge"]), "Bridge Clear")
        self.assertIsNone(event_location("Arc 1 3", counts, ["Bridge"]))
        with self.assertRaises(ValueError):
            event_location("Bridge 26 3", counts, ["Bridge"])
        with self.assertRaises(ValueError):
            event_location("Bridge 1 4", counts, ["Bridge"])


class WorldTests(unittest.TestCase):
    def make_world(self, seed=1, slot_data=None, goal=1):
        multiworld = MultiWorld(1)
        multiworld.set_seed(seed)
        multiworld.game = {1: "Sanctum"}
        args = Namespace(**{key: {1: option.from_any(option.default)}
                            for key, option in SanctumOptions.type_hints.items()})
        args.maps_to_win[1].value = goal
        if slot_data:
            multiworld.re_gen_passthrough = {"Sanctum": slot_data}
        multiworld.set_options(args)
        multiworld.state = CollectionState(multiworld)
        world = multiworld.worlds[1]
        world.generate_early()
        world.create_regions()
        world.create_items()
        return world

    def test_starting_policy_pool_and_quick_number_all_goals(self):
        for seed, goal in ((1, 1), (2, 3), (3, 0)):
            with self.subTest(goal=goal):
                world = self.make_world(seed, goal=goal)
                self.assertNotEqual(world.start_gun, "Freeze")
                self.assertNotIn(world.start_tower, ("Block", "Televator"))
                starts = [item.name for item in world.multiworld.precollected_items[1]]
                self.assertEqual(Counter(starts), Counter(world.starting))
                self.assertEqual(len(starts), 5)
                self.assertEqual(world.goal, goal or len(world.maps))
                self.assertEqual(len(world.multiworld.itempool), 156)

    def test_flying_waves_require_an_air_capable_tower(self):
        world = self.make_world()
        state = CollectionState(world.multiworld)
        for name in ("Progressive Facility Access", "Progressive Shotgun Gun", "Progressive Penetrator Tower"):
            state.collect(world.create_item(name), True)
        reachable = lambda wave: state.can_reach(f"Facility Wave {wave}", "Location", 1)
        # Precollected items may already include an air tower, so remove them.
        for tower in AIR_TOWERS:
            state.prog_items[1][f"Progressive {tower} Tower"] = 0
        self.assertTrue(reachable(2))
        self.assertFalse(reachable(3))
        state.collect(world.create_item("Progressive Violator Tower"), True)
        self.assertTrue(reachable(3))

    def test_tracker_reconstructs_actual_start_not_new_random_roll(self):
        original = self.make_world(12)
        original.options.trap_percentage.value = 25
        slot_data = original.fill_slot_data()
        tracked = self.make_world(987, slot_data)
        self.assertEqual(tracked.fill_slot_data(), slot_data)

    def test_goal_cannot_exceed_included_maps(self):
        with self.assertRaisesRegex(ValueError, "exceeds"):
            self.make_world(goal=7)


class ClientTests(unittest.IsolatedAsyncioTestCase):
    async def test_goal_from_server_checks_without_native_journal(self):
        with TemporaryDirectory() as directory:
            ctx = SanctumContext(None, None, Path(directory))
            ctx.slot = 1
            ctx.team = 0
            ctx.server_seed_name = "logic-test"
            ctx.slot_data = {"maps": ["Mine"], "goal": 1, "starting_map": "Mine",
                             "starting_gun": "Assault", "starting_tower": "Gatling"}
            ctx.checked_locations = {LOCATIONS["Mine Clear"]}
            ctx.send_msgs = AsyncMock()
            await ctx.tick()
            await ctx.tick()
            ctx.send_msgs.assert_awaited_once_with(
                [{"cmd": "StatusUpdate", "status": ClientStatus.CLIENT_GOAL}])


def launch_tests(*args):
    with open(args[0], "w", encoding="utf-8") as stream:
        result = unittest.TextTestRunner(stream=stream, verbosity=2).run(
            unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__]))
    if not result.wasSuccessful():
        raise RuntimeError("Sanctum bridge tests failed.")
