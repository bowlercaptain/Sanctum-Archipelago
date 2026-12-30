# Sanctum Archipelago

Early work on an Archipelago mod for Sanctum (Steam appid 91600, UE3, 32-bit).

## Current stage: reporting clears

`dinput8.dll` is a proxy that the game loads in place of the system DLL. It forwards
input calls, reads game memory, and writes it only for the testing cheats below. It logs to `sanctum_ap.log` beside
itself, including `EVENT wave-cleared` and `EVENT map-complete` lines. A real Bridge
run recorded waves 1-24 and the win; the fix for wave 25 is tested against a fake
game but not yet in the real game. Event detection polls game state and is not yet
proven reliable enough for Archipelago checks.

```powershell
.\build.ps1 -Test    # build and run against a fake game
```

- Install (game closed): copy `build\dinput8.dll` to `<Sanctum>\Binaries\Win32\`.
- Remove: delete that `dinput8.dll` (and `sanctum_ap.log`).
- Use single-player only while installed; the game has VAC enabled.

## Testing cheats

In fixed-wave single-player runs:

- **Insert**: add 5000 money. The on-screen total updates at the next game transaction.
- **Home**: toggle an unbreakable core (health is held very high).

Both set the game's own cheat flag first. The game code gates achievements and saved
map progression on that flag, but also contains a leaderboard write for flagged
runs; no guarantee is established that submissions are blocked. The cheats skip
runs with no fixed wave count, but this is not a proven multiplayer or leaderboard
safety boundary. Use them only in single-player.

## Saves

Saves are Steam Cloud files in `<Steam>\userdata\<account>\91600\remote\`
(`global`, `games\checkPoint`). Back up the whole `91600` folder to `backups\`
(not committed) with the game closed before changing anything.

## Plan

1. ~~Probe loads and finds the engine tables.~~
2. Report map loads, wave clears and map completion. *Final-wave fix needs a live test.*
3. Enforce one map and difficulty lock.
4. Lock one weapon and one tower (`SanctumPlayerController.mWeaponsLocked` /
   `mTowersLocked`, plus the default loadout).
5. Connector client and APWorld.

## Design notes

- Four difficulties: Easy, Normal (default), Hard, Insane.
- Progressive item per map: the first copy unlocks Insane, each further copy the
  next easier one.
- No starting-map, starting-gun, or starting-tower count options: grant exactly one
  random map, one random damaging gun, and one random tower, using the seed's RNG.
  Exclude Freeze (`SanctumWeaponMarker`, not Tesla) from the starting-gun pool;
  it remains a received item. All five other guns are starting candidates.
  Amp Field, Slow Field, and Holo remain starting-tower candidates.
- Do not build starting-loadout selection around each map's opening ground/air
  enemy composition. Towers can be ground-only or air-only; a damaging gun avoids
  relying exclusively on the random tower's targeting. This is a starting policy,
  not proof that every map, enemy, or third-party difficulty mod is beatable.
- The random tower is additional to the default free Block and Televator; neither
  is a candidate for that pick. Their separate randomization options remain off
  by default.
- Starting equipment grants its first progressive copy. Further copies permit
  higher paid upgrade tiers; remaining equipment types are received items.
- Generation must still account for opening-wave accessibility: surviving an
  early wave is not the same as being able to clear every later map.
- Checks: map and wave clears. Items: maps, weapons, towers.
- Block and Televator are always selected. Randomizing them is an option, off by
  default. If on, Block must be available before any check is expected (sphere 0).
- 6 weapons (3 carried). 14 towers shown in game, out of 16 slots in code.
- Map names are in `SanctumGlobals.LevelNames`; the game itself only locks the first
  campaign chain, so the mod must enforce the others.
- Still to learn: what a fresh save unlocks, including through the tutorial.

## Connection architecture research (2026-12-30)

These are cursory checks of public setup guides and source, not local playtests.

- **A Hat in Time:** the Workshop mod uses the game's `tcplink` beta and connects
  automatically to the separate Archipelago AHIT Client. That client connects to
  the AP host. See the [official setup guide](https://archipelago.gg/tutorial/A%20Hat%20in%20Time/setup_en).
- **Borderlands 2 / The Pre-Sequel:** Python SDK game mods plus separate Python
  Archipelago clients. Both clients run the AP `server_loop`; the BL2 setup guide
  instructs players to run the game mod and launch Borderlands 2 Client separately.
  See [the guide](https://github.com/EdricY/Bouncy-Loot-God#readme),
  [BL2 client](https://github.com/EdricY/Bouncy-Loot-God/blob/main/worlds/borderlands2/Client.py),
  and [TPS client](https://github.com/EdricY/Bouncy-Loot-God/blob/main/worlds/borderlands_tps/Client.py).
- **Dungeon Defenders 1:** a DDDK TotalConversion plus a separate Dungeon Defenders
  Client launched from Archipelago. Players supply server/slot and select their
  game folder; play is local-only. The Python client uses `CommonContext`,
  `server_loop`, and local bridge state.
  See [setup](https://github.com/Haywire32/DD1-AP#readme) and
  [client](https://github.com/Haywire32/DD1-AP/blob/main/apworld/dungeon_defenders/Client.py).
- **Mirror's Edge:** no original-game AP integration was identified in this search.
  The integration found is **Mirror's Edge Catalyst**, a different engine, and must
  not be treated as a UE3 example. It has separate Launcher clients built on
  CommonClient, which access game memory and communicate with an injected DLL for
  events and immediate ability application. See
  [the kit](https://github.com/vincenator218/MEC-AP-client-kit#readme) and
  [client architecture](https://github.com/vincenator218/MEC-AP-client-kit/blob/main/apworld/README.md).

The verified examples support keeping Sanctum's AP host connection in a companion
client, with the native mod responsible for game-side enforcement and events.
