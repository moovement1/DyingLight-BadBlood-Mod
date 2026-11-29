# Modding guide: reusing this work in your own Dying Light mod

This guide explains which parts of the project you can lift into another mod, and how. Everything here was verified on **Dying Light (Steam) build 24076292**, the July 15, 2026 update. For the full reverse-engineering notes (addresses, struct layouts, per-version history) read [DOCUMENTATION.md](DOCUMENTATION.md).

You are free to reuse the code under the MIT license (see `LICENSE`). Game data (animations, sounds, packs) belongs to Techland: never publish it; ship a builder script or a patcher instead, as this project does.

## Contents

1. [The big picture](#1-the-big-picture)
2. [What you can reuse](#2-what-you-can-reuse)
3. [Add or replace animations (the rpack)](#3-add-or-replace-animations-the-rpack)
4. [Trigger an animation from code (the ASI plugin)](#4-trigger-an-animation-from-code-the-asi-plugin)
5. [Hook game functions that survive updates (signature scanning)](#5-hook-game-functions-that-survive-updates-signature-scanning)
6. [Add a key binding to Options > Controls](#6-add-a-key-binding-to-options--controls)
7. [Add a sound to a sound bank](#7-add-a-sound-to-a-sound-bank)
8. [Compatibility with other mods](#8-compatibility-with-other-mods)
9. [After a game update](#9-after-a-game-update)
10. [Debugging](#10-debugging)
11. [Pitfalls we already hit](#11-pitfalls-we-already-hit)
12. [Publishing your mod](#12-publishing-your-mod)

---

## 1. The big picture

A feature that needs new animations usually has two halves:

| Half | What | Where it lives | Tool |
|---|---|---|---|
| **Data** | the animation clips (`.anm2`) and the *tracks* that name them and carry their events (sounds, hit frames) | `DW\Data\common_anims_PC.rpack` | `tools/build_equip_rpack.py` |
| **Code** | something has to *ask* the game to play the track at the right moment, because vanilla code never does | an ASI plugin loaded by Ultimate ASI Loader (`dinput8.dll`) | `plugin/` |

Dying Light and Bad Blood both run Chrome Engine 6 and share the same animation script and pack formats, so Bad Blood's clips and track definitions can be moved across. If you only want to use *your own* animations, the pack tooling is the same.

Deployment: `dinput8.dll` (Ultimate ASI Loader) + `MinHook.x64.dll` + your `.asi` next to `DyingLightGame.exe`. The ASI loader loads every `*.asi` in the folder, so several plugins can coexist.

## 2. What you can reuse

| Need | Take | Notes |
|---|---|---|
| Read / write `.rpack` files, add animations | `RPack` and `write_rpack` in `tools/build_equip_rpack.py` | Standard library only. Rebuilds the vanilla pack byte for byte when nothing changes (a built-in self-check). |
| Parse / edit animation track banks | `Bank` class in the same file | Decoded fully; parse, edit, serialize is lossless. Format: DOCUMENTATION section 4. |
| Find game functions without hard-coded addresses | `Scan`, `FindString`, `FindSections` in `plugin/dllmain.cpp` | See section 5. |
| Hook with MinHook | the `MH_CreateHook` blocks near the end of `plugin/dllmain.cpp` | |
| Add keys to the controls menu | `tools/build_bindings_pak.py` and the matching code in `plugin/installer.cpp` | Section 6. |
| Add sounds | `tools/add_bb_sounds.py`, `tools/make_sound_pack.py`, `plugin/installer.cpp` | Section 7. |
| Know how the engine does X | `docs/DOCUMENTATION.md` | Weapon switching, jump attack, parry, hand tracks, hit reactions, camera... |

## 3. Add or replace animations (the rpack)

### How the pack is organised

`common_anims_PC.rpack` is an RP6L resource pack. Its relevant sections:

- **Animation**: the `.anm2` clips, sorted by name.
- **AnimationScr** (10 banks, type 66/67): compiled animation scripts. Each bank has `part00` (track records and events) and `part01` (callback blocks and the `.anm2` name of every track). The two banks that matter for the player are `anims_player` and `anims_player_man_all`; AI banks exist as well.

A **track** is a named entry such as `fpp_knife_show`. It points to a clip and carries: loop count, blend time, fps, start/end frame, and a list of **events** (time, type, callback index, value). Events are what play sounds, enable hit detection, shake the camera, and so on. Their numeric ids differ between the two games; the builder has a translation table (see DOCUMENTATION section 7, "The rest of Bad Blood").

### Workflow

1. Unpack the original pack once (the RP6L unpacker from the Dying-Light-ResourcePack-Tools project, or your own) to look at what exists.
2. Put your `.anm2` files in a folder. The clips must use bone hashes that exist in the Dying Light FPP/TPP rig.
3. Write a small script that imports the builder, or copy the structure of `main()`:
   - load the vanilla pack from the **backup** (`*.equip_anim_backup`), never from the already-modified file;
   - parse the bank, add a track record (plus its events and its clip name), append callbacks;
   - add the `.anm2` resources to the Animation section;
   - call `write_rpack` and verify that every original resource is byte-identical.
4. Install by replacing `DW\Data\common_anims_PC.rpack`.

The writer follows the layout rules in DOCUMENTATION section 5 (section headers, alignment, the `phys.bitfield = (logical index << 16) | section` formula, zlib sections), so you do not need to redo them.

### Naming: how the game finds your track

`ResolveStateId` composes `"Fpp_" + <weapon AnimPrefix> + "_" + <name>` (first person) or `"Tpp_"...` (third person), then falls back to `"Fpp_" + name`, `"Fpp_Unarmed_" + name`. The `AnimPrefix` of a weapon comes from `data\scripts\inventory`. So:

- To make an animation for a given weapon, name the track `fpp_<prefix>_<name>` and ask the resolver for `<name>`.
- Records are sorted by lower-case name.
- A name that resolves to nothing returns a sentinel and the game does nothing; that is why unsupported weapons are left alone.

### Pitfalls specific to data

- Patch both player banks (`anims_player` and `anims_player_man_all`), not just one.
- Do not "shift" indices in the block after the records: it is the event list, not an index table.
- Rebuild from the retail pack, not from a dev-tools one (a dev pack lacks hundreds of retail tracks).
- Old repackers silently dropped the patched bank: always re-read the result and compare.

## 4. Trigger an animation from code (the ASI plugin)

Vanilla Dying Light has tracks it never plays. The plugin's job is to make the game play them. The minimal recipe, as used for the weapon equip animation (`hkSetWeaponSlot`, `hkAnimUpdate`):

1. Hook the function that signals the event (for example a weapon switch) and remember the object involved.
2. Hook the per-frame animation update of that object.
3. When your condition is met, call `ResolveStateId(animCtrl, &id, &str, iModel, 0)` with your short name ("Show"). It returns the state id of the matching track.
4. Make the game play that id:
   - **simple one-shot**: write the id into the landing one-shot (`animCtrl+0x182C`, timer `+0x1830`). Easy, but about 40 other handlers have higher priority (jump, fall, sprint pre-empt it);
   - **high priority**: use the *action state* branch at the start of AnimUpdate (`*(weaponMgr+0xBF8)`: active byte, phase, state id array), set around the original call and restored afterwards. This is what Bad Blood does;
   - **arms only**: write the hand tracks after Dying Light updated them (`hkHandOff` / `hkHandMain`). This leaves camera and body to the game.
5. Read the track duration from `animCtrl->vtable[0xD38/8]` so you know when to stop.

Always make the plugin **fail safe**: if a signature or a layout check fails, log it and do nothing (the existing code does this).

Settings: `plugin/equip_anim.ini` shows the convention: one `[Section]` per feature, one `Key=value` per behaviour, each key documented above it, `Enabled=0` as a global off switch and `Log=1` for diagnostics.

## 5. Hook game functions that survive updates (signature scanning)

Hard-coded RVAs break at every update (the July 2026 update shifted code by -0x690 in the animation region). The plugin instead finds each function by byte pattern:

```cpp
FindSections(moduleBase);                         // locate .text and .rdata of the game DLL
uintptr_t fn = Scan("48 89 5C 24 ?? 57 48 83 EC 20");   // '??' = wildcard; returns 0 if not unique
uintptr_t s  = FindString("Fpp_");                // a null-delimited string in .rdata
// pattern + RIP-relative reference to a known target (disambiguation):
uintptr_t fn2 = Scan("48 8B 05 ?? ?? ?? ?? 8B 8E", /*ripRef*/ 3, /*target*/ ptrSlot);
```

(The byte patterns above are illustrative; the real ones are in `dllmain.cpp`.)

Practical tips:

- `Scan` returns 0 when the pattern is **ambiguous**, so a pattern that matches twice fails loudly instead of hooking the wrong function.
- Anchor on a **string** the function references: find it with `FindString`, then scan for the `lea reg,[rip+disp]` that points to it. Strings are much more stable than code bytes.
- Verify a few bytes of the function (`CodeHas`) and then hook it with MinHook. Keep the original-function pointer and call it.
- Validate object layouts before trusting offsets (the plugin checks vtable slots and field patterns, and stays off on a mismatch).
- Use Ghidra or REA on the game DLL to understand a function before hooking it. DOCUMENTATION lists the purpose and RVA of each function for build 24076292; treat the RVAs as hints and the signatures in the source as the truth.
- The return type matters: an early version declared `SetWeaponSlot` as `void`, but it returns `bool` in AL, so callers got garbage.

## 6. Add a key binding to Options > Controls

Some game actions exist in the input tables but are never handled by vanilla code (for example `_ACTION_UNUSED` and `_ACTION_ADMIRE_WEAPON`). You can expose them in the controls menu and handle them in your plugin by hooking the player input switch.

`tools/build_bindings_pak.py` shows the whole mechanism:

1. It patches `data/scripts/inputs/inputs_keyboard.scr` (a text script) inside the **highest** `DW\DataN.pak` that contains it. A brand new `Data4.pak` is **not read** by the game for this file. If another mod (for example Night Runner, `Data3.pak`) already patched it, patch *that* file so its changes are kept.
2. It adds three things: `AddAction(...)` lines with a default key, `LayoutKeybinding(...)` entries, and menu lines on the Actions page.
3. It backs up the pak once (`.equip_anim_backup`) and writes a marker file inside the pak so it never patches twice.

`plugin/installer.cpp` does the same thing at game start from C++ (so players need no Python). Reuse it as a "patch this pak safely" starting point; replace the action names and keys with yours.

## 7. Add a sound to a sound bank

Animation events name a sound; the engine finds it by name in the loaded `.csb` banks. If the sound only exists in Bad Blood, add it to a Dying Light bank.

- **Bank format** (documented at the top of `tools/add_bb_sounds.py`): a 0x40 header, a table of 88-byte entries (`name[64]`, data offset, size, ...), then one FSB5 (Vorbis) blob per sound. Adding a sound appends an entry (every data offset shifts by 88) and the blob.
- `tools/add_bb_sounds.py` does this on a developer machine; `tools/make_sound_pack.py` bundles the chosen sounds into `equip_anim_sounds.bin`, and `plugin/installer.cpp` installs them at launch, backing up the bank first.
- Do **not** commit extracted sounds or the generated `.bin` (they are Techland's audio); distribute only the builder.

## 8. Compatibility with other mods

- **`common_anims_PC.rpack`** can only be replaced by one mod; two mods that both ship it conflict. Merge them with the rpack builder (apply both mods' tracks to the same vanilla pack) instead of overwriting.
- **ASI plugins** coexist as long as they hook different functions, or chain correctly (MinHook gives you the original; always call it).
- **`dinput8.dll`**: if a user already has one (a mod loader), keep theirs.
- **Paks**: patch the highest pak that already carries the file, and keep other mods' content.
- **Online play**: modified data may disable multiplayer. Say so on your mod page.

## 9. After a game update

Steam replaces `common_anims_PC.rpack` and the game DLL changes.

1. Delete the stale backup (`common_anims_PC.rpack.equip_anim_backup`) so the builder takes a new one.
2. Run the plugin: the log says which signature failed (`game version not supported`).
3. Re-derive only the failing signatures: find the function through its string anchor in the new DLL, rebuild the pattern, update `dllmain.cpp`.
4. Re-check the data: the builder verifies that every original resource is byte-identical and fails if the vanilla layout changed.

## 10. Debugging

- `equip_anim.log` is written next to the `.asi`. It shows which signatures were found, every hook installed, each weapon switch (with the caller RVA) and each step of the special moves.
- Turn features off one at a time in the ini to isolate a problem.
- Test in single player, with a clean copy of the game and your backups at hand.
- Document what you learn in `docs/`.

## 11. Pitfalls we already hit

- **Crash after an update**: a pattern matched in the middle of an instruction. Use unique patterns and sanity checks.
- **Animation plays but nothing is visible**: the clip lacked keys for bones the previous weapon's pose still held. Play it on the hand tracks and hold the firearm arm pose off during the clip.
- **The same animation twice does not restart**: the track node only re-applies when the state id changes, unless its restart flag (`node+0x1C`) is set.
- **Skills**: vanilla gates the moves with player properties; this mod keeps that (no progression changes) unless the user opts into the `Unlock*` settings. Derived mods should respect that choice.
- **Builders must be idempotent**: always build from the backup, never from your own previous output.

## 12. Publishing your mod

- Do not include Techland's files. Ship your plugin, your ini, and a builder or patch script.
- Credit Techland (animations, sounds), Ultimate ASI Loader (ThirteenAG, MIT) and MinHook (Tsuda Kageyu, BSD-2), and copy their license texts (`licences/`).
- State the game build you tested, how to uninstall (restore the backups), and that game updates may break the mod.
- Keep a changelog; the per-version sections of DOCUMENTATION.md are a good template.
