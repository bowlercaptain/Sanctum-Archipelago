# Setup guide: Sanctum and Sanctum 2 Archipelago

These mods are experimental. The steps are the same for both games; only the file and
folder names differ.

| | Sanctum | Sanctum 2 |
|---|---|---|
| Download | `Sanctum-1.zip` | `Sanctum-2.zip` |
| APWorld | `sanctum.apworld` | `sanctum2.apworld` |
| Settings file | `Sanctum.yaml` | `Sanctum2.yaml` |
| Launcher button | **Sanctum Client** | **Sanctum 2 Client** |
| Restriction switch | `%LOCALAPPDATA%\SanctumAP\active.txt` | `%LOCALAPPDATA%\Sanctum2AP\active.txt` |

Both downloads contain a file called `dinput8.dll`. **They are different files.** Never
put one game's `dinput8.dll` into the other game's folder.

## What you need

- A Windows PC with the Steam version of the game. The game and the Archipelago client
  must run on the same PC.
- [Archipelago](https://github.com/ArchipelagoMW/Archipelago/releases) 0.6.8 (the
  version tested). Download and run the `Setup.Archipelago...exe` installer.
- The zip for your game from the
  [releases page](https://github.com/bowlercaptain/Sanctum-Archipelago/releases).

**Back up your save first.** With the game closed, copy the folder
`<Steam>\userdata\<your number>\91600` (Sanctum) or `...\210770` (Sanctum 2) somewhere
safe. Archipelago play can add to your normal progress.

## 1. Install the game mod

1. Close the game.
2. Right-click the downloaded zip and choose **Extract All**.
3. In Steam, right-click the game and choose **Manage > Browse local files**.
4. In the window that opens, open `Binaries`, then `Win32`.
5. Copy `dinput8.dll` from the extracted zip into that `Win32` folder.

If Windows or your antivirus blocks the file, that is because it is unsigned and loads
itself into the game. Only allow it if you downloaded it from the releases page above.

## 2. Install the APWorld

Double-click the `.apworld` file. If nothing happens, open **Archipelago Launcher**,
click **Install APWorld** and choose the file. Then close and reopen the Launcher.

## 3. Make your settings file

1. Open the `.yaml` file in Notepad.
2. Change the `name:` line to your player name (16 characters or fewer). You will type
   this name again when connecting.
3. Sanctum 2 only: set a `dlc_...` line to `true` **only** for DLC you own. A DLC you
   do not own makes the seed impossible to finish.
4. In the Launcher, click **Browse Files**, open the `Players` folder and put the
   `.yaml` there.

If someone else is organising a multiworld, send them the `.yaml` and the `.apworld`
instead, skip step 4, and ask them for the server address.

## 4. Generate and host

1. Move any other `.yaml` files out of `Players` unless those players are joining.
2. In the Launcher, click **Generate**. A zip appears in the `output` folder.
3. Host it in one of two ways:
   - **On your PC:** click **Host** and choose that zip. Your address is
     `localhost:38281`. Keep the server window open while you play.
   - **On the website:** upload the zip at
     [archipelago.gg/uploads](https://archipelago.gg/uploads), create a room and use the
     address shown there.

## 5. Connect and play

1. In the Launcher, click your game's client.
2. Type the server address in the box at the top and press **Connect**.
3. When asked for a slot name, type your player name in the box at the bottom and
   press Enter.
4. **Now** start the game from Steam.

Connect the client before starting the game, and keep it open while playing. The client
lists which maps and equipment you have.

- Play alone. Sanctum uses VAC anti-cheat, so do not join online games with the mod
  installed.
- Sanctum: new access items make easier difficulties available. Reopen level select to
  see them.
- Sanctum 2: only **Campaign** mode sends checks.
- Maps and equipment you have not received yet are missing or locked. That is normal.

## Playing normally again

The restrictions stay on even after you close the client. To turn them off, close the
game, then either:

- delete the `active.txt` file listed in the table above (paste the path into File
  Explorer's address bar, without `\active.txt`, to find it); or
- delete `dinput8.dll` from the game's `Binaries\Win32` folder (removes the mod).

Connecting the client again turns the restrictions back on.

## If something is wrong

| Problem | Try |
|---|---|
| No Sanctum client in the Launcher | Install the APWorld again, then restart the Launcher. |
| The game is not restricted | Check that `dinput8.dll` is in `Binaries\Win32` and the client is connected, then restart the game. |
| Wins or waves do not count | Keep the client connected. Play a map the client lists, on an allowed difficulty. |
| Crash or odd menus | Report it on the [issues page](https://github.com/bowlercaptain/Sanctum-Archipelago/issues) with `sanctum_ap.log` or `sanctum2_ap.log` from the `Win32` folder. Copy the log before restarting the game. |
