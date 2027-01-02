# Sanctum 2 Archipelago (Steam appid 210770): early playtesting

## Install

Players: follow the [setup guide](../SETUP.md). From source:

1. Build: `..\build.ps1` for the mod, `python ..\tools\build-world.py` for the APWorld.
2. With the game closed, copy `build\sanctum2\dinput8.dll` into
   `<Sanctum2>\Binaries\Win32\`.
3. Put `release\sanctum2.apworld` in Archipelago's `custom_worlds`.
4. Copy [Sanctum2.yaml](../Sanctum2.yaml) into `Players`, set your DLC options, then
   generate and host.
5. Start **Sanctum 2 Client** from the Archipelago Launcher, connect, then start the game.

## What it does

- **Items:** map access, characters, weapons, towers, perks and resource bonuses.
- **Checks:** every wave cleared and every map won, in Campaign mode only.
- **Goals:** win a number of maps, or collect Classified Files and win a goal map.
- Locked maps and equipment are hidden. All loadout slots are open, and unlocked maps
  do not require earlier maps to be completed.
- Each character always has their default weapon, shown locked in the first weapon slot.
- **Steam achievements are blocked** while the mod is restricting the game, because
  hidden maps would otherwise count as completed.
- `/feats` in the client forces Feats of Strength on or off. Forcing more feats than
  the game has held before is not possible until you select that many in game once.

The mod changes memory only, not save data or game files. It stays in effect while
`%LOCALAPPDATA%\Sanctum2AP\active.txt` exists, even with the client closed. Delete that
file, or `dinput8.dll`, to play normally. It logs to `sanctum2_ap.log` beside the DLL.

The game's own log is `Documents\My Games\Sanctum2\SanctumGame\Logs\Launch.log`. It
shows map loads and game mode classes, but not waves.

## Engine notes

UE3 (engine 10246), 32-bit. The store page does not list VAC (the first game's does),
but it has Steam achievements and leaderboards.

Confirmed on 2027-01-01 from a lost campaign match on `RockyFields_01`:

| Signal | Where |
|---|---|
| Map | the world an `SGCore` or `SGGame` is in |
| Game mode | game class `SGGame` (campaign) or `SGGameSandbox`; `SGProgression.mLastGameMode` 0 or 3 |
| Wave cleared | `SGGameReplicationInfo.mCurrentWave` goes up as `mCurrentPhase` goes 1 to 0; `mMaxWaves` was 11 |
| Core health | `SGCore.mLife` (4000 at start) |
| Loss | `SGGameReplicationInfo.mGameOutcome = 2` when core health reaches 0 |
| Resources | `SGPlayerReplicationInfo.mResources` |
| XP | `SGPlayerControllerGame.mUnsavedXP`, added to `SGProgression.mXP` at the end |

A won campaign match on `Facility_02` (the first non-tutorial map) gave
`mGameOutcome = 1`. `mMaxWaves` was 6 and `mCurrentWave` last read 5, so the final
wave is signalled by the outcome, not by the wave counter.

| Loadout signal | Where |
|---|---|
| Character | `SGPlayerReplicationInfo.mChosenCharacter` (`SGFamilyInfoSkye`) |
| Saved weapons, towers, perks | `SGProgression.mCharacterLoadout[0..3]` and `mDLCCharacterLoadout[0]` (`SGWeapon*`, `SGHologramTower*`, `SGPerk*`) |
| Feats of Strength | `SGProgression.mLastUsedFoS` (`SGFOS*`) |

The in-match `mWeaponClasses`, `mPerkClasses` and `mHologramClasses` are `SGLinkedClass`
lists, which the probe does not walk yet.

## Observed

- The area select screen's game options set the game mode (Campaign, Survival, Easy
  Mode, Sandbox), session publicity, and Feats of Strength.
- SiMo's sniper is locked to the character; the second weapon was free to choose.
- Maps load by `SeamlessTravel` from `Sanctum2_MenuLobby`.
- Progress is Steam Cloud `SanctumProgress\Progress`.
- `SGGameReplicationInfo.mTowerCap` read 15 at the menu.

## Content

From the base and DLC localization files, so it is what the game *names*, not yet
proof of what can be equipped or how it unlocks.

**Maps**, 8 areas of 4. Base files are `Facility_0N`, `RockyFields_0N`,
`GiantTrees_0N`, `Swamp_0N`; DLC files are `DLC_0N_N`. The pairing of names to file
numbers is assumed to follow list order.

| Area | Maps |
|---|---|
| 1 Facility | introduction, park, bio lab, the gate |
| 2 Rocky Fields | construction site, com tower, cliff lodge, outpost |
| 3 Giant Trees | train station, canopy, roadworks, abandoned lab |
| 4 Swamp | the depths, the labyrinth, the wilderness, the end |
| 5 Coastline (DLC1) | cluster, the smasher, jellyfish cove, laser bridge |
| 6 Brightholme (DLC2) | shortcut, the slums, power relay, sokol |
| 7 Outskirts (DLC3) | dam, field, bog, last chance |
| 8 Arc Islands (DLC4) | below arc, arc, radar, the last stand |

**Characters:** Skye, Sweet, SiMo, Haigen; Tsygan (DLC1).

**Weapons (16):** Assault Rifle, SMG, Sniper, REX Launcher, Shotgun, Voltaic Hand
Cannon, Battle Rifle, ETK-Tesla Prototype, Ballista, Gatling Laser, Circle Saw,
Nailgun, Drone Launcher, Grenade Launcher, Plasma Rifle, Smatter Band.

**Towers (20):** Cannon, ACP, Lightning, Gatling, Violator, Scatter Laser, Rocket,
Kairos, Drone, Amp Spire, Focus, AR-Mine Dispenser, Range Spire, Slow Field
Dispenser, Makeshift Cannon, Rupture Mine Dispenser, Mind Control Spire, Friendship
Laser, Orbital Strike Relay, Anti-Air.

**Perks (67, some may be unused):** Adrenaline Rush, Corpse Explosion, Slowing
Presence, Against All Odds, Long Range Specialization, Rymdskor, Steady Grip, Core
Guardian, Exposure Rounds, Consuming Rage, Marksman, Hip Fire, Unstable Core,
Penetrator Rounds, Slowing Rounds, Incendiary Rounds, Overcharge, Hollowpoint Rounds,
Resilient Core, Engineer, Synergy, Shocking Revelation, Targeting System, Phoenix,
Tactical Juxtaposition, Core-Tower Synergy, Plumber Shoes, Static Discharge, G-2
Companion, Trickster, Electrical Outburst, Spiked Armor, Fast Hands, Tinkerer,
Desperate Measures, Parthian Tactics, Collateral Damage, Bloodletter, Thor Module,
Adaptive Armor, Explosive Exchange, Long Range Superiority, Armor Shredder, Tech
Junkie, Zeus Module, Frightening Visage, Best Friends Forever, Reinforcements,
Headache, Overkill, Spray 'N Pray, Biological Warfare, Hydra Blood, Steady Aim, Upper
Class, Warming Up, Roboticist, The Doctor Is In, Dicey Shootin', Khronos Device, Head
Start, Radioactive Core, Hold Your Fire, Concussion Rounds, Limiter Removal, Blaze Of
Glory, Stabilizer.

**Feats of Strength (5):** Hydra Hunter, Hardcore, Impeccable Accuracy, Titan Slayer,
Beast Tamer.
