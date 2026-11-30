# sh2perf – a smoother Stronghold 2

Unofficial improvements for **Stronghold 2 (Steam Edition, version 1.5.0.0)**:
far more frames per second with large armies, one crash fix and two quality-of-life changes.

**Deutsche Fassung:** [README.de.md](README.de.md)

> **In short:** copy the files into the game folder, double-click `Stronghold2_fast.bat`, play.
> The game files are not modified. Start the game through Steam as usual and everything is as it was.

---

## What do you get?

Stronghold 2 does almost all of its work on a single CPU core. With a few thousand characters on screen the frame rate collapses, no matter how powerful the PC is. sh2perf spreads the most expensive steps over several cores and removes a few needlessly slow spots.

Measured in a test scene (an army standing still, about 3,850 characters on screen, real-time shadows on):

| Setup | Frames per second | Time per frame |
|---|---|---|
| Original game | about 6 | about 160 ms |
| With sh2perf, performance only | about 20 | about 51 ms |
| With sh2perf, everything | about 21 | about 47 ms |

Test system: Ryzen 9 7900X, RTX 4090, 3840×2160, Windows 11, with [DXVK](https://github.com/doitsujin/dxvk) 3.2.

Two things to know:

- **The picture stays the same.** No detail is reduced and no animation is skipped. Built-in check modes compared the results bit for bit with the original code path (more than 700,000 character poses, no mismatch).
- How much you gain depends on your CPU and on what is happening in the game. In small matches that already run smoothly you will not notice a difference.

## What is included?

| Improvement | What it does | Changes gameplay? |
|---|---|---|
| Characters on several cores | Animation and skinning of characters run on up to 8 CPU cores instead of one | no |
| Faster sorting | Visible characters are sorted once per frame instead of once per character | no |
| Faster drawing | Weapons, shields and building parts are drawn with less overhead | no |
| Crash guard at the map edge | Placing a tower at the top edge of the map crashed the game. This is now caught | no |
| Faster target search | Ranged units no longer search map cells that contain no enemy at all | yes, see [Multiplayer](#multiplayer) |
| Self-targeting fire ballistae | Your own fire ballistae from the siege camp attack on their own as soon as an enemy is in range, just like tower ballistae | yes |

There is also a small tool for [permanent changes](#permanent-changes-optional): removing the troop and hovel limits, and a borderless window mode.

## Requirements

- Stronghold 2 **Steam Edition 1.5.0.0** (with any other version sh2perf does not switch itself on)
- Windows 10 or 11 (developed and tested on Windows 11)
- [Python 3](https://www.python.org/downloads/) – tick **"Add python.exe to PATH"** during installation. No additional packages are needed.
- A CPU with several cores. The more cores, the bigger the gain (up to 8 extra threads are used).

## Installation

1. At the top of this page choose **Code → Download ZIP** and unpack the ZIP file.
2. Open the game folder: in Steam, right-click *Stronghold 2* → *Manage* → *Browse local files*.
3. Copy the **contents** of the unpacked folder into the game folder.
   `Stronghold2_fast.bat` now sits right next to `Stronghold2.exe`, and there is a folder `sh2_tools`.

That is all. Nothing is installed and nothing in the game is overwritten.

## Playing

Double-click one of the two starters:

| Starter | Switches on | Meant for |
|---|---|---|
| `Stronghold2_fast.bat` | everything in the table above | single player, and multiplayer if **everyone** starts this way |
| `Stronghold2_fast_performance_only.bat` | only what does not change gameplay | multiplayer with people who do not use sh2perf |

A black window appears briefly and shows what was switched on. Then the game starts as usual. The improvements take effect with the first frame of a match.

The messages in that window are in German. The last line starts with `Eingeschaltet` ("switched on") and lists the active groups.

### Multiplayer

Stronghold 2 computes a match on every PC separately and only exchanges the players' inputs. If two PCs compute differently, the match drifts apart (a desync).

- Everything that only affects **drawing** (performance, crash guard) is not affected by this.
- The **target search** and the **fire ballistae** change the game's calculations. In multiplayer, use the starter with everything only if all players use it too. Otherwise use `Stronghold2_fast_performance_only.bat`.

### Is it really running?

During a match, open a command prompt in the game folder and type:

```
python sh2_tools\sh2_perf.py status
```

The first line shows after `aktiv:` ("active") what is currently switched on. The names are `sort`, `deform`, `pose`, `iblock` and `fx` (performance), `edge` (crash guard), `scan` (target search) and `ballista` (fire ballistae). The remaining lines are counters, for example how many characters were computed on several cores in the last frame.

### Getting rid of it

- **Play once without it:** start the game through Steam as usual.
- **Remove it completely:** delete the two `.bat` files and the folder `sh2_tools`.

## Permanent changes (optional)

These changes are **not** part of the starters. They modify game files on disk; a backup copy is created automatically first (`Stronghold2.exe.original`). The game must be closed.

| Command | Effect |
|---|---|
| `python sh2_tools\sh2_patch.py status` | shows what is currently changed |
| `python sh2_tools\sh2_patch.py apply limits` | removes the troop and hovel limits in multiplayer and Kingmaker mode |
| `python sh2_tools\sh2_patch.py apply borderless` | borderless window mode (switch on "windowed mode" in the game) |
| `python sh2_tools\sh2_patch.py apply laa` | lets the game use up to 4 GB of memory |
| `python sh2_tools\sh2_patch.py restore` | restores all original files |

**Careful with `limits`:** this changes the game's calculations. In multiplayer every player needs the same change, otherwise the match drifts apart.

Steam's "Verify integrity of game files" and game updates restore the original files. Simply run `apply` again afterwards.

## Known limitations

- **Early days.** Developed and measured on a single PC, mostly in one test scene and a few matches. Long matches, sieges and other hardware have seen little testing.
- **Fire ballistae:** in one test a fire ballista that already existed did not attack on its own, while one trained afterwards did. The cause is not yet known.
- **Faster target search:** there is a theoretical case in which the result could differ from the original (a unit changes owner in the middle of a simulation step). It never occurred in the check mode. Details are in the [technical description](sh2_tools/TECHNIK.md).
- **Real-time shadows** double the work per character in the game, because every character is computed a second time for its shadow. sh2perf leaves that as it is; if you want more frames per second you can switch the option off in the game.
- Only for the Steam Edition 1.5.0.0. Other versions are detected and left unchanged.

## Frequently asked questions

**My antivirus complains.**
sh2perf loads its own library into the running game. Malware uses the same technique, which is why some antivirus programs react to it. The complete source code is in this project, and you can [build the library yourself and compare](sh2_tools/TECHNIK.md#nachbauen-und-nachprüfen).

**"python" is not found.**
Python is not installed, or it was installed without "Add python.exe to PATH". Install Python again and tick that box.

**Are my saved games changed?**
No. Saved games, maps and settings are not touched.

**Files named `granny_w0.dll` … appear in `sh2_tools\perf`.**
These are working copies of one of the game's libraries, which sh2perf creates on first start (one per worker thread). You may delete them; they are created again.

**Why is so much of it in German?**
The author is German. The tool messages, the code comments and the technical description are in German; this page covers everything you need to use sh2perf.

## For the curious and for developers

How it all works, which places in the game are changed and how the results were verified is explained in the **[technical description](sh2_tools/TECHNIK.md)** (in German).

| File | Purpose |
|---|---|
| `Stronghold2_fast.bat` | starter: everything |
| `Stronghold2_fast_performance_only.bat` | starter: without changes to gameplay |
| `sh2_tools\sh2_perf.py` | loads and controls sh2perf in the running game |
| `sh2_tools\sh2_patch.py` | permanent changes (limits, borderless window) |
| `sh2_tools\sh2_profile.py` | profiler: where does the game spend its CPU time? |
| `sh2_tools\sh2_bench.py` | automated test run (tailored to the author's test map and screen resolution) |
| `sh2_tools\sh2_funcs.txt` | list of function start addresses of the game's EXE, used by the profiler |
| `sh2_tools\perf\sh2perf.c` | source code of the library |
| `sh2_tools\perf\sh2perf_v16.dll` | the library, ready built |
| `sh2_tools\perf\build.bat` | build the library yourself |
| `sh2_tools\perf\dll_vergleich.py` | checks whether your own build matches the shipped library |
| `sh2_tools\TECHNIK.md` | technical description (German) |

## License and legal

The source code and the texts of this project are released under the **[MIT License](LICENSE)**: you may use, change and share them freely as long as the license text is kept. The license covers only the files of this project, not the game.

This is an unofficial fan project. It is not affiliated with Firefly Studios or Valve. *Stronghold 2* is a trademark of its respective owners.

The project contains **no game files**. You need your own purchased copy of Stronghold 2.

Use at your own risk, without any warranty.
