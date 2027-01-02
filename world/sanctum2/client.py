"""AP protocol companion; game-side state and events are scoped to seed/team/slot."""
import asyncio
import contextlib
import hashlib
import json
import os
from pathlib import Path

import Utils
from CommonClient import (ClientCommandProcessor, CommonContext, get_base_parser, gui_enabled, handle_url_arg,
                          logger, server_loop)
from NetUtils import ClientStatus

from .bridge import allowed_maps, configuration, event_locations
from .data import FEATS, ITEMS, LOCATIONS, MAP_BY_FILE, clear_location


class Sanctum2CommandProcessor(ClientCommandProcessor):
    def _cmd_feats(self, *names):
        """Force Feats of Strength: all, none, keep (choose in game), or any of titan accuracy hydra ferocity hardcore."""
        names = [name.casefold() for name in names]
        if not names:
            feats = self.ctx.feats
            self.output("Feats: " + ("chosen in game" if feats is None else " ".join(feats) or "forced off"))
            return
        if names == ["keep"]:
            self.ctx.feats = None
        elif names == ["none"]:
            self.ctx.feats = []
        elif names == ["all"]:
            self.ctx.feats = list(FEATS.values())
        elif all(name in FEATS for name in names):
            self.ctx.feats = [FEATS[name] for name in names]
        else:
            self.output(f"Unknown feat; use all, none, keep or: {' '.join(FEATS)}")
            return
        self.output("Applies to the next lobby.")


class Sanctum2Context(CommonContext):
    game = "Sanctum 2"
    items_handling = 0b111
    command_processor = Sanctum2CommandProcessor

    def __init__(self, server_address, password, root):
        super().__init__(server_address, password)
        self.root = root
        self.slot_data = {}
        self.session = None
        self.identity = None
        self.feats = None
        self.last_configuration = None
        self.last_maps = None
        self.sent = None
        self.goal_sent = False

    def make_gui(self):
        manager = super().make_gui()

        class Sanctum2Manager(manager):
            base_title = "Sanctum 2 Archipelago Client"

        return Sanctum2Manager

    async def server_auth(self, password_requested=False):
        if password_requested and not self.password:
            await super().server_auth(password_requested)
        await self.get_username()
        await self.send_connect()

    def on_package(self, cmd, args):
        if cmd == "Connected":
            self.slot_data = args["slot_data"]
            if self.slot_data.get("bridge_version") != 1:
                raise ValueError("Unsupported Sanctum 2 bridge version.")
            self.sent = None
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
            self.last_configuration = self.last_maps = self.sent = None
            self.goal_sent = False
            logger.info("Bridge: %s; starting items: %s.", self.session, ", ".join(self.slot_data["starting"]))
        inverse = {value: name for name, value in ITEMS.items()}
        names = [inverse[item.item] for item in self.items_received]
        # Wait for the first item packet so the game never sees an empty unlock list.
        if not names:
            return
        text = configuration(names, self.slot_data, self.feats)
        if text != self.last_configuration:
            temporary = self.session / "state.tmp"
            temporary.write_text(text, encoding="ascii")
            os.replace(temporary, self.session / "state.txt")
            (self.root / "active.txt").write_text(self.session.name + "\n", encoding="ascii")
            self.last_configuration = text
        maps = ", ".join(m.name for m in allowed_maps(names, self.slot_data))
        if maps != self.last_maps:
            logger.info("Playable maps: %s", maps)
            self.last_maps = maps
        await self.send_checks(names)

    async def send_checks(self, names):
        try:
            events = (self.session / "events.txt").read_text(encoding="ascii")
        except FileNotFoundError:
            events = ""
        locations = set()
        # Ignore an unfinished append until the mod completes it.
        for line in events.splitlines(keepends=True):
            if line.endswith("\n"):
                locations.update(LOCATIONS[name] for name in event_locations(line, names, self.slot_data))
        locations -= self.checked_locations
        if locations and locations != self.sent:
            await self.send_msgs([{"cmd": "LocationChecks", "locations": sorted(locations)}])
            self.sent = locations
        goal_map = self.slot_data["goal_map"]
        maps = [MAP_BY_FILE[file.casefold()] for file in ([goal_map] if goal_map else self.slot_data["maps"])]
        wins = sum(LOCATIONS[clear_location(m)] in self.checked_locations for m in maps)
        if wins >= self.slot_data["goal"] and not self.goal_sent:
            await self.send_msgs([{"cmd": "StatusUpdate", "status": ClientStatus.CLIENT_GOAL}])
            self.goal_sent = True
            self.finished_game = True

    async def bridge_loop(self):
        while not self.exit_event.is_set():
            try:
                await self.tick()
            except (OSError, ValueError, KeyError):
                logger.exception("Sanctum 2 bridge stopped; fix the error and restart the client.")
                raise
            await asyncio.sleep(0.5)


async def main(args):
    root = Path(args.bridge)
    root.mkdir(parents=True, exist_ok=True)
    ctx = Sanctum2Context(args.connect, args.password, root)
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
    parser = get_base_parser(description="Sanctum 2 Archipelago Client")
    parser.add_argument("--name")
    parser.add_argument("url", nargs="?", help="archipelago:// connection URL")
    parser.add_argument("--bridge", default=str(Path(os.environ["LOCALAPPDATA"]) / "Sanctum2AP"))
    args = handle_url_arg(parser.parse_args(launch_args), parser)
    Utils.init_logging("Sanctum2Client", exception_logger="Client")
    asyncio.run(main(args))
