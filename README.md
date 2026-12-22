# SaaPatcher

**English** | [简体中文](README.zh-CN.md)

A tiny 32-bit ASI plugin that decides, **per filename**, which files bypass SA-MP's built-in `samp.saa` overlay and are read from disk or from ModLoader instead.

By default it only enables **10 entries whose contents match single-player**; the other **16 entries that differ from single-player** (`gta.dat`, `default.dat`, `LAn2.ide`, etc.) keep reading from `samp.saa`, so the whole SA-MP data set is not replaced with single-player data and made incompatible. For files enabled by default such as `handling.cfg`, ModLoader mods and merged caches work as usual.

Tools for this kind of request have traditionally been called "multiplayer data patches". There are other community projects such as CustomSAA2 and OpenSaa; this project takes a different approach: it does not replace the SAA file, but uses the settings in `SaaPatcher.ini` to decide, for each of the 26 supported filenames, whether it bypasses SAA and reads from disk or keeps reading SAA.

## Why SaaPatcher exists

One core purpose of SA-MP's official introduction of `samp.saa` (San Andreas Archive) is anti-cheat and consistency of multiplayer data: vehicle handling, weapon parameters, core map configuration and so on could all originally be modified directly by players in their local files. In multiplayer, this can give an unfair advantage and can also make the data used by the client disagree with the server. Gathering `handling.cfg`, `weapon.dat`, `gta.dat` and similar files into `samp.saa` and reading them with priority can shadow same-named files on the player's disk and reduce the impact of such local tampering.

Therefore, to tune drift parameters through `handling.cfg`, change weapon parameters, or replace map configuration in SA-MP, you usually need a "multiplayer data patch"-style tool that opens up SAA's override for chosen files while the client is running. SaaPatcher does that, but only per filename as configured in `SaaPatcher.ini`, rather than replacing the whole SAA data source.

## Quick start

You need:

- 32-bit x86 GTA:SA 1.0 and SA-MP (0.3.7 R1 / R2 / R3 / R3-1 / R4 / R5, and 0.3.DL).

Installation:

1. Put `SaaPatcher.asi` where your ASI Loader will load it.
   - With ModLoader 0.3.7, `modloader\SaaPatcher\SaaPatcher.asi` is recommended (it is loaded by ModLoader's `std.asi`).
   - With other loaders, follow that loader's convention (usually the game root directory).
2. Start the game. The plugin creates a default `SaaPatcher.ini` next to the ASI and leaves a log in `saa-patcher.log`.
3. Three log lines similar to these mean it loaded successfully:

   ```text
   SaaPatcher: ASI loaded; waiting for samp.dll
   SaaPatcher.ini created with defaults: 10 of 26 filenames bypass samp.saa, the rest stay on SAA
   samp.dll+0x62B7C: per-file archive filter installed; 10 of 26 filenames bypass SAA, remainder still read SAA
   ```

The log is append-only. Changes exist only in process memory and disappear when the game restarts; to undo them, exit the game and delete or rename the ASI. The plugin pins itself until the process ends and cannot be unloaded live.

## Configuring `SaaPatcher.ini`

The config lives in the same directory as the ASI and the log. If the file does not exist on first load it is generated automatically; restart the game after editing it.

```ini
[Files]
; 1 = this filename bypasses samp.saa and is read from disk/ModLoader
; 0 = this filename keeps reading from samp.saa
handling.cfg=1
...
gta.dat=0
...
```

The defaults are:

```text
Enabled (1, contents identical to single-player, 10 entries):
melee.dat, carmods.dat, handling.cfg, object.dat, weapon.dat,
surface.dat, timecyc.dat, vehicles.ide, ped.dat, shopping.dat

Disabled (0, still read from samp.saa, contents differ from single-player, 16 entries):
stream.ini, tracks2.dat, tracks4.dat, vehicle.txd, props.ide, LAn2.ide,
script.img, peds.ide, default.ide, LAxref.ide, loadscs.txd, ar_stats.dat,
default.dat, LAw2.ide, main.scm, gta.dat
```

- Only the filename part of a key is matched, case-insensitively; other filenames are outside the plugin's control and keep SA-MP's original behavior.
- `1` only skips SAA's override; it does not extract SAA. If the corresponding disk file is missing, the real `CreateFileA` fails and does not fall back to SAA, so keep the complete single-player files. `samp.saa` itself still cannot be deleted.
- Changing all 16 "disabled" entries to `1` is allowed, but that is the earlier full-bypass behavior and may crash the client at startup. On this machine under Open Multiplayer Launcher + 0.3.DL, full bypass was measured to crash at `0x00534134` while loading `LAn2.IPL`, so that is not the default.

## Overriding files with ModLoader

For files enabled by default such as `handling.cfg`, put mods in their own subdirectories under `modloader`; there is no need to unpack or merge manually, and do not overwrite the original file in the game root:

```text
GTA San Andreas\
  modloader\
    SaaPatcher\
      SaaPatcher.asi
    HandlingA\
      handling.cfg
    HandlingB\
      handling.cfg
```

- **With only one `handling.cfg`, ModLoader replaces the whole file and does not merge it line by line with the default `data\handling.cfg`.** Copy the complete original `handling.cfg` and then edit the relevant lines; shipping only a modified line drops other vehicles' definitions and the trailing `^` vehicle animation group definitions, and may crash in `CVehicleAnimGroup::ComputeAnimDoorOffsets` (`0x6E3DD8`) as soon as you exit a vehicle.
- With multiple `handling.cfg` files, only then does ModLoader merge the default file and each mod into a cache, for example `%LOCALAPPDATA%\modloader\<id>\gta3.std.data\0\handling.cfg`. But **every custom `handling.cfg` must contain the complete default entries**: entries present in the original but missing from any custom file are dropped, so "two files each containing only one `ELEGY` line" does not work, and neither does one complete file plus a one-line file.
- If two complete files both change `ELEGY`: identical lines are fine; if the lines differ, ModLoader uses "values that differ from the default take priority; equal weights follow enumeration order". Do not treat this as a reliable last-wins override. Do not rely on conflicting edits to the same vehicle in two files.
- Files that are not mergeable follow ModLoader's own priority. Do not put `handling.cfg` directly at `modloader\handling.cfg`; ModLoader requires it inside a mod subdirectory.

### Editing only the changed handling line

If you do not want to copy the full `handling.cfg`, you can use ModLoader's readme line-reading feature:

```text
GTA San Andreas\
  modloader\
    SaaPatcher\
      SaaPatcher.asi
      elegy.txt
```

- The filename is arbitrary; it does not have to be `elegy.txt` or `readme.txt`. It is recognized when the extension is `.txt`, the file is no larger than 60,000 bytes, and it is in a mod subdirectory under `modloader` (not directly in the `modloader` root).
- Put only the full edited `ELEGY ...` line or lines in the `.txt`. ModLoader 0.3.7 tries each line against its supported data formats; once recognized as a handling line it is merged on top of the default `data\handling.cfg`, while other entries still come from the default file.
- When using this method, do not also put a `handling.cfg` in the same mod subdirectory. If you already put a complete `handling.cfg` there and want to switch to `.txt`, move or rename that `handling.cfg` first.

**Why this does not bypass ModLoader:** ModLoader sets the path to read (the mod file or merged cache) before SA-MP starts, so the path SA-MP's `CreateFileA` hook receives is already that path. For filenames configured as `1`, this plugin lets SA-MP hit the real disk read and does not reset the path to the default path.

Check `modloader\modloader.log`: `handling.cfg` should show `Loading custom vehicles handling "<mod file or cache path>"`; if it still shows `default vehicles handling`, first check whether the directory is wrong and whether ModLoader itself loaded.

## SAA and these 28 slots

SAA is SA-MP's built-in SAA2 archive `samp.saa`. When SA-MP handles `CreateFileA`, it takes only the last component of the path (ignoring directories), lowercases it, and hashes it:

- On a hit it returns the data from the archive directly without opening the disk file; ModLoader cache paths are also matched by their basename.
- Only on a miss does it call the real `CreateFileA`.

This `samp.saa` contains 26 single-player files that can be matched by filename: 16 differ from single-player and 10 are identical. See [`docs/saa-reference.md`](docs/saa-reference.md) for fields, hashes, sizes and the call chain.

## How it works

SA-MP hooks `CreateFileA` in `samp.dll`; after the SAA lookup:

```c
if (archive_index != 0xFFFFFFFF) {
    return open_from_saa(archive_index);   // hit: use SAA
}
return real_CreateFileA(name, ...);        // miss: read disk
```

The current implementation **does not rewrite the code bytes of this branch**. It still searches the executable section of `samp.dll` for the same unique 32-byte instruction window and locates the `g_pArchive` pointer from it; it then copies the `CArchiveFS` vtable and replaces the `GetFileIndex(char*)` slot (offset `0x0C`) with the plugin's filter:

- For a basename enabled in the config: return `0xFFFFFFFF` directly, so SA-MP's original "miss" branch calls the real `CreateFileA`.
- For all other names: call the original `GetFileIndex(char*)` and keep using SAA.

The filter only replaces the vtable pointer of this `CArchiveFS` object (not the shared `.rdata`); code and configuration live in memory and disappear when the process exits. A `samp.dll` whose match is not unique is rejected; if another component has already turned the branch into a global `0xEB` jump, the plugin does not overwrite it, because such a global jump can no longer preserve SAA per filename.

### Integrity counter fix (all versions)

During startup, SA-MP 0.3.7 and 0.3.DL compare the integrity of three filenames through the `CArchiveFS` read branch — `handling.cfg`, `melee.dat` and `weapon.dat` — by comparing a digest of the filename against built-in 20-byte constants. Each match increments a counter in `CGame`; when all three pass, it is 3. **All 7 clients were measured to reach this count of 3 without SaaPatcher installed.**

When SaaPatcher bypasses a file, `HookGetFileIndex` returns `0xFFFFFFFF`, so SA-MP takes the disk `CreateFileA` branch directly and **the archive branch that would have performed the integrity comparison and incremented the counter is skipped**. With the default 10-entry config all three files are bypassed, so the counter stops at 0 — not the original 3.

On R1/R2 this difference also causes an input lockout: when firing (in R1 at `0xA9E70`, which reads the fire control block at `0xB73458+0x22`), the code sees the counter is not 3, calls `100B2F70` and enters the obfuscated VM in the `.poop1` section, rewriting GTA's input patches (`0x541DF5`, `0x53F417`, `0x53F41F`, etc.). The symptom is that the shot cannot be released and WASD/camera input stops working. The `.poop1` VM is only the execution vehicle for this punishment logic on R1/R2, not the root cause of the missing count. R3/R3-1/R4/R5/0.3.DL have no `.poop1`; with a count of 0 they still fire normally without locking input, but they still perform the same three digest comparisons and counting. To match the original no-plugin behavior, the skipped increments are restored there as well.

The fix: before `HookGetFileIndex` returns `0xFFFFFFFF` per config, if the filename is one of those three, add back the skipped increment. Clients are distinguished by `samp.dll`'s PE `AddressOfEntryPoint`:

| Version | EntryPoint RVA | CGame global RVA | Counter offset |
|---|---:|---:|---:|
| 0.3.7-R1 | `0x31DF13` | `0x21A10C` | `+0x61` |
| 0.3.7-R2 | `0x3195DD` | `0x21A114` | `+0x55` |
| 0.3.7-R3 / R3-1 | `0xCC490` / `0xCC4D0` | `0x26E8F4` | `+0x55` |
| 0.3.7-R4 | `0xCBCB0` | `0x26EA24` | `+0x55` |
| 0.3.7-R5 | `0xCBC90` | `0x26EBAC` | `+0x55` |
| 0.3.DL | `0xFDB60` | `0x2ACA3C` | `+0x55` |

A `samp.dll` with an unknown EntryPoint is never written to. With the default 10-entry config (all three bypassed), all 7 versions read a counter of 3 after the fix; on R1/R2 real mouse `mouse_event` firing verified that the patches stay original and the lockout no longer occurs, and R3 also verified normal firing after the fix (ammo 83-17→83-16, patches unchanged).

## Building

Requires Windows x86 MSVC, the Windows SDK and CMake. At runtime it only depends on `KERNEL32.dll`, with a static CRT and no third-party libraries.

```powershell
cmake -S . -B build -A Win32 -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Manual GitHub build: **Actions → Build SaaPatcher → Run workflow**, then download **SaaPatcher-win32.zip** (contains only `SaaPatcher.asi`). The workflow only listens to `workflow_dispatch` and uses `actions/checkout@v7` and `actions/upload-artifact@v7`.

## License

[MIT License](LICENSE)
