# Sanctum Archipelago

Early work on an Archipelago mod for Sanctum (Steam appid 91600, UE3, 32-bit).

## AI Usage disclosure:
Yep. The only thing worse than reading other people's code is reading other people's compiled code. Most code and text in this project (not counting this disclosure) was written through Copilot Fusion, various models, guided by a human player/programmer. "Vibe-Coded" PRs are welcome with human attestation of their intention and testing.

## License

[MIT](LICENSE): take whatever is useful. Forks and pull requests are welcome.

This is an unofficial fan mod, not affiliated with or endorsed by Coffee Stain.
Sanctum and Sanctum 2 are the property of Coffee Stain; the license covers only this
project's own code and documentation.

## Install a release

Follow the [setup guide](SETUP.md), which covers both Sanctum and
[Sanctum 2](sanctum2/README.md). Use the mod in single-player only: Sanctum has VAC.

## Current stage: experimental

`dinput8.dll` is a proxy that the game loads in place of the system DLL. It forwards
input calls, reads game memory, and applies AP equipment/map lock arrays and filler
effects when a companion client activates a session. It logs to `sanctum_ap.log` beside
itself, including `EVENT wave-cleared` and `EVENT map-complete` lines. A real Bridge
run recorded waves 1-24 and the win; the fix for wave 25 is tested against a fake
game but not yet in the real game. Event detection polls game state and is not yet
proven reliable enough for Archipelago checks.

The APWorld and companion client are in `world\sanctum`. The six base campaign
maps provide 156 checks. Wave counts were read from each installed map's wave
spawner, rather than assumed to be 25. The client connects to Archipelago and
exchanges ASCII state/journals with the native mod in
`%LOCALAPPDATA%\SanctumAP\<seed-team-slot-hash>`. Preserve these directories:
`applied.txt` prevents normal reconnect/relaunch replay of filler effects.

### Build, install and test

```powershell
.\build.ps1 -Test    # build and run against a fake game
python .\tools\build-world.py         # release: only "Sanctum Client"
python .\tools\build-world.py --dev   # adds tests and developer Launcher entries
```

Both commands write `release\sanctum.apworld`, so rebuild without `--dev` before
publishing.

- Install (game closed): copy `build\dinput8.dll` to `<Sanctum>\Binaries\Win32\`.
- Install `release\sanctum.apworld` in `<Archipelago>\custom_worlds`.
- Run `ArchipelagoLauncherDebug.exe "Sanctum Tests" -- <absolute-report-path>`
  to test the world/bridge using Archipelago's bundled Python (`--dev` build).
- Remove: delete that `dinput8.dll` (and `sanctum_ap.log`).
- Use single-player only while installed; the game has VAC enabled.

The supplied `Sanctum.yaml` selects six campaign maps, a one-map goal and 10%
traps among filler items. `maps_to_win: 0` means all included maps; another
positive value requests that many distinct map wins. There are no starting-count
sliders. Generate in an isolated Players/output directory:

```powershell
ArchipelagoGenerate.exe --player_files_path <test-players> --outputpath <test-output> --spoiler 1
ArchipelagoServer.exe <generated-archipelago-file> --host 127.0.0.1 --port 38281 --savefile <test-save>
ArchipelagoLauncherDebug.exe "Sanctum Client" -- --connect 127.0.0.1:38281 --name SanctumTest
ArchipelagoLauncherDebug.exe "Universal Tracker" -- --connect 127.0.0.1:38281 --name SanctumTest
```

Universal Tracker reconstructs the exact maps, goal and starting equipment from
slot data; it does not require copying this YAML into a shared Players directory.
Launch the game only after the client has connected and written its state, then
hand playtesting to the human. Do not automate game input while they are using
their computer.

For a **separate disposable room**, `Sanctum Logic Test` (`--dev` build) launches the installed
Slow Release Client with correctly unpacked arguments. This avoids the installed
Slow Release launcher's headless tuple-argument bug without changing that package:

```powershell
ArchipelagoLauncherDebug.exe "Sanctum Logic Test" -- --connect 127.0.0.1:38282 --name SanctumTest --time 0.1 --nogui
```

Never point it at the human playtest room: it sends checks without playing the game.
The Archipelago Launcher GUI crashed once while constructing a KivyMD text-field
line of width zero; later GUI launches, including Universal Tracker, worked.
Headless (`--nogui`) clients connect but provide no window.

### Validation evidence (2026-12-30)

- Native fake-game cases pass: normal reporting, AP lock arrays and unique
  loadout slots with empty sentinels, one-time filler across run restarts, and an
  invalid-ledger failure that grants nothing.
- Six packaged-runtime tests pass, including exact Universal Tracker starting
  state reconstruction, quick/N/all goal options and goal reporting from server
  checks even when no native event journal exists.
- Isolated seed 916001 generated 156 checks. Its human slot is `SanctumTest` at
  `127.0.0.1:38281`; starting equipment is Facility / Shotgun / Penetrator, plus
  Block and Televator. The game must start Facility on Insane until access copies
  arrive. Companion and headless UT connected successfully.
- Separate seed 916002 at port 38282 was exercised by Slow Release: the server
  received all 156 checks, including six distinct map clears. This validates
  generated logic and live check/item exchange, **not native game behavior**.
  A companion connected afterward using an isolated bridge directory, and the
  server confirmed its quick goal. The disposable clients/server were then stopped.
- Test-room files and server saves are deliberately ignored by git; do not reset
  them casually. The human server disables automatic collection/release so a
  quick goal does not silently consume the remaining playtest.

### First-playtest limitations

- The menu's difficulty selector lists only unlocked difficulties: **Insane** at
  first, then Hard, Normal and Easy with additional copies of a map's access item.
  The list is shared by all maps, so it shows the most any open map permits, and
  Survival's difficulty labels can be blank. Playtested on 2027-01-01 with
  Insane-only access; after an extra access item, reopen level select. The client rejects checks on locked
  maps or too-easy difficulties; native lock arrays are experimental, not complete
  protection against alternate map entry or vanilla menu behavior.
- The menu offers only Archipelago's maps, regardless of save progress. The mod
  also disables the game's on-load save check, which would otherwise return such a
  map to the menu.
- Empty weapon and tower slots are allowed. Unowned equipment still shows as DLC.
- Equipment selection replaces disallowed/duplicate slots with unused unlocked
  equipment, or the game's `-1` empty-slot sentinel. Actual menu/loadout behavior
  still needs a human test. Code contains 16 towers, while the observed UI showed
  14; ownership/availability of every tower is not established.
- Six progressive copies per upgradeable equipment type are a provisional pool.
  Actual archetype-specific maximum tiers and native upgrade-cap enforcement are
  **not implemented/verified**. Extra copies currently do not enforce paid tiers.
- Combat logic requires map access and a damaging gun. From a map's first flying
  wave onward it also requires Violator, Scatter Laser, Anti-Air or Kairos, the
  only towers with an air range. Mine, Complex, Cavern, Invasion, Chasm and
  TigerHawkins have no flying waves. This is not a guarantee that every generated
  progression is realistically completable.
- Randomized Block explicitly refuses generation until sphere-zero logic exists.
  Secret/platforming checks and challenge-specific variants are not implemented.
- Filler effects and their ledger are not one atomic game transaction. A crash
  between the effect and persistence can replay an effect. Ledger failures disable
  the bridge and require investigation; do not delete the ledger to recover.
- Polling is not an engine event hook and can miss short transitions.

## Leaderboard and achievement blocking

Applying a filler item sets the game's own cheat flag on that run. The game code
gates achievements and saved map progression on that flag, but also contains a
leaderboard write for flagged runs. The mod makes
`SanctumPlayerController.ClientWriteLeaderboardStats` and
`SanctumAchievements.FlushAllStats` no-ops in memory (UnrealScript Return /
Nothing / EndOfScript). It requires a uniquely identified Script-array offset
shared by both functions and verifies the written bytes. The AP bridge stays
disabled if this safety gate fails. Both patches were verified in the live retail
process on 2026-12-30 (Script offset 0x54), but actual submission blocking across a
complete run has not been independently network-tested. This is not a proven
multiplayer or leaderboard safety boundary. Use the mod only in single-player.

That menu-only launch exited with a Windows APPCRASH (`c0000028`, StackHash_0197).
The user reported Alt-Tab, and an automation close was also attempted around the
exit; the root cause is not established. Preserve logs and do not blame Alt-Tab
or claim the new mod is crash-free.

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
5. ~~Connector client and APWorld draft.~~ Finish in-game enforcement and test a
   real connected wave/win before claiming a playable randomizer.

## Design notes

- Four difficulties: Easy, Normal (default), Hard, Insane.
- Progressive item per map: the first copy unlocks Insane, each further copy the
  next easier one.
- No starting-map, starting-gun, or starting-tower count options: grant exactly one
  random map, one random damaging gun, and one random tower, using the seed's RNG.
  Exclude Freeze (`SanctumWeaponMarker`, not Tesla) from the starting-gun pool;
  it remains a received item. All five other guns are starting candidates.
  Amp Field, Slow Field, and Holo remain starting-tower candidates.
- Starting-loadout selection ignores map enemy composition, with one exception:
  Below has flyers on wave 1, so starting there grants an air-capable tower (it
  would otherwise have no reachable wave). Towers can be ground-only or air-only;
  a damaging gun avoids relying exclusively on the random tower's targeting.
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
