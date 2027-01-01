"""AP protocol companion; game-side state and journals are scoped to seed/team/slot."""
import asyncio
from collections import Counter
import contextlib
import hashlib
import json
import os
from pathlib import Path

import Utils
from CommonClient import CommonContext, get_base_parser, gui_enabled, handle_url_arg, logger, server_loop
from NetUtils import ClientStatus

from .bridge import configuration, event_location
from .data import ITEMS, LOCATIONS


def atomic_text(path, text):
    temporary = path.with_suffix(".tmp")
    temporary.write_text(text, encoding="ascii")
    os.replace(temporary, path)


class SanctumContext(CommonContext):
    game = "Sanctum"
    items_handling = 0b111

    def __init__(self, server_address, password, root):
        super().__init__(server_address, password)
        self.root = root
        self.slot_data = {}
        self.session = None
        self.identity = None
        self.last_configuration = None
        self.last_events = None
        self.goal_sent = False

    def make_gui(self):
        manager = super().make_gui()

        class SanctumManager(manager):
            base_title = "Sanctum Archipelago Client"

        return SanctumManager

    async def server_auth(self, password_requested=False):
        if password_requested and not self.password:
            await super().server_auth(password_requested)
        await self.get_username()
        await self.send_connect()

    def on_package(self, cmd, args):
        if cmd == "Connected":
            self.slot_data = args["slot_data"]
            if self.slot_data.get("bridge_version") != 1:
                raise ValueError("Unsupported Sanctum bridge version.")
        super().on_package(cmd, args)

    async def tick(self):
        if self.slot is None or self.team is None or not self.slot_data:
            return
        identity = (self.server_seed_name, self.team, self.slot)
        if identity != self.identity:
            token = hashlib.sha256(json.dumps(identity).encode()).hexdigest()
            self.session = self.root / token
            self.session.mkdir(parents=True, exist_ok=True)
            self.identity = identity
            self.last_configuration = None
            self.last_events = None
            self.goal_sent = False
            logger.info("Bridge: %s; start %s / %s / %s. Minimum difficulty: Insane until more map items arrive.",
                        self.session, self.slot_data["starting_map"], self.slot_data["starting_gun"],
                        self.slot_data["starting_tower"])
        inverse = {value: name for name, value in ITEMS.items()}
        names = [inverse[item.item] for item in self.items_received]
        counts = Counter(names)
        text = configuration(names)
        if text != self.last_configuration:
            atomic_text(self.session / "state.txt", text)
            atomic_text(self.root / "active.txt", self.session.name + "\n")
            self.last_configuration = text
            logger.info("Updated received-item state (%d items).", len(names))
        path = self.session / "events.txt"
        try:
            events = path.read_text(encoding="ascii")
        except FileNotFoundError:
            events = ""
        if events and events != self.last_events:
            locations = set()
            # Ignore an unfinished append until the native writer completes it.
            for line in events.splitlines(keepends=True):
                if not line.endswith("\n"):
                    continue
                name = event_location(line, counts, self.slot_data["maps"])
                if name:
                    locations.add(LOCATIONS[name])
            await self.send_msgs([{"cmd": "LocationChecks", "locations": sorted(locations)}])
            self.last_events = events
        wins = sum(LOCATIONS[f"{name} Clear"] in self.checked_locations
                   for name in self.slot_data["maps"])
        if wins >= self.slot_data["goal"] and not self.goal_sent:
            await self.send_msgs([{"cmd": "StatusUpdate", "status": ClientStatus.CLIENT_GOAL}])
            self.goal_sent = True
            self.finished_game = True

    async def bridge_loop(self):
        while not self.exit_event.is_set():
            try:
                await self.tick()
            except (OSError, ValueError, KeyError):
                logger.exception("Sanctum bridge stopped; fix the error and restart the client.")
                self.exit_event.set()
                raise
            await asyncio.sleep(0.5)


async def main(args):
    root = Path(args.bridge)
    root.mkdir(parents=True, exist_ok=True)
    ctx = SanctumContext(args.connect, args.password, root)
    ctx.auth = args.name
    ctx.server_task = asyncio.create_task(server_loop(ctx))
    bridge = asyncio.create_task(ctx.bridge_loop())
    # The base parser only defines --nogui when there is a console, which the Launcher window lacks.
    if gui_enabled and not getattr(args, "nogui", False):
        ctx.run_gui()
    ctx.run_cli()
    try:
        await ctx.exit_event.wait()
    finally:
        bridge.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await bridge
        await ctx.shutdown()


def launch(*launch_args):
    parser = get_base_parser(description="Sanctum Archipelago Client")
    parser.add_argument("--name")
    parser.add_argument("url", nargs="?", help="archipelago:// connection URL")
    parser.add_argument("--bridge", default=str(Path(os.environ["LOCALAPPDATA"]) / "SanctumAP"))
    args = handle_url_arg(parser.parse_args(launch_args), parser)
    Utils.init_logging("SanctumClient", exception_logger="Client")
    asyncio.run(main(args))
