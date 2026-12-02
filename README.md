# Dying Light: Bad Blood animations and moves

An ASI plugin plus a rebuilt animation pack that bring Dying Light: Bad Blood's equip animations and special moves into Dying Light (the first game, Steam build 24076292, July 15, 2026 update).

> **Just want to play?** Download `DyingLight_BadBlood_Mod.zip` from the Releases page and follow the README inside. This repository is the source code and the documentation for modders.
>
> **Want to reuse this in your own mod?** Start with [docs/MODDING_GUIDE.md](docs/MODDING_GUIDE.md).

## What it does

- Bad Blood's weapon equip animations, with instant weapon switching, and a weapon inspect (second press of the weapon key, or Y).
- Bad Blood attack animations (knife charged attack, heavy weapon swings, throws, ground pound).
- Charged attack, whirlwind, head stomp, attack while falling and ground pound keep needing their skill (optional `Unlock*` settings remove that).
- Bad Blood's dive attack ("death from above"), adapted to zombies: slowed fall, head destroyed on impact, kick or two-hit ending by weapon, camera that follows the target, per-weapon sounds.
- Bad Blood's parry against Rais's men (key X, optional); with bare hands, Dying Light's Grapple throws the enemy aside (Rais's men and ordinary zombies).
- Bad Blood's charged bow shot after a long enough draw.
- Every other track Bad Blood adds to its animation banks, with event ids translated to Dying Light's.

## Repository layout

| Path | Content |
|---|---|
| `plugin/` | `equip_anim.asi` source (C++20, Visual Studio, MinHook). `dllmain.cpp` finds every game function by signature and hooks it; `installer.cpp` adds the sound and the two key bindings at game start; `equip_anim.ini` holds the settings. |
| `tools/build_equip_rpack.py` | Builds the modified `common_anims_PC.rpack` from the game's original one and Bad Blood's unpacked animations (Python 3, standard library only). Contains a reusable RP6L pack reader/writer and animation-bank parser. |
| `tools/add_bb_sounds.py`, `tools/make_sound_pack.py` | Copy sounds from Bad Blood's `.csb` banks into Dying Light's; build the `equip_anim_sounds.bin` the plugin installs. |
| `tools/build_bindings_pak.py` | Adds actions to Options > Controls by patching `inputs_keyboard.scr` in a `DataN.pak`. |
| `docs/MODDING_GUIDE.md` | **How to reuse each part in another mod.** |
| `docs/DOCUMENTATION.md` | Everything learned about the formats and the game code: animation banks, rpack layout, addresses, how each move works, version history. |
| `licences/` | Licenses of MinHook and Ultimate ASI Loader. |

## Building

You need Visual Studio 2022 or later (v145 toolset, x64) and Python 3.

**Plugin:**

```
MSBuild plugin\equip_anim.vcxproj -p:Configuration=Release -p:Platform=x64
```

The result is `plugin\x64\Release\equip_anim.asi`. At run time it needs `MinHook.x64.dll` and an ASI loader (Ultimate ASI Loader renamed `dinput8.dll`) next to `DyingLightGame.exe`.

**Animation pack** (you need your own copy of both games):

```
python tools\build_equip_rpack.py --game "C:\...\Dying Light" --anims "C:\...\dlbb\unpack_dlbb\Animation" --install
```

`--anims` is the folder with Bad Blood's unpacked `.anm2` files; the compiled animation scripts must be in `AnimationScr` next to it. The script keeps a backup of the original pack (`common_anims_PC.rpack.equip_anim_backup`) and always builds from it. See `--help` for the option switches (`--no-drop-attack`, `--no-bb-port`, ...).

**Sound pack** (only if you change the sounds): `python tools\make_sound_pack.py --bb "C:\...\Dying Light Bad Blood"` writes `equip_anim_sounds.bin`; put it next to the `.asi`.

## Not included

Game files (the `.rpack`, the `.anm2` animations, sounds, the game DLLs) belong to Techland and are not in this repository, and must never be committed (`.gitignore` blocks them). After an update of Dying Light the signatures may need to be redone: see the "After a game update" part of the modding guide.

## Contributing

Issues and pull requests are welcome. Please state the game build you tested on and attach `equip_anim.log`. Do not attach game files.

## License

MIT for this repository's code and documentation (see `LICENSE`). Game data belongs to Techland. MinHook (BSD-2) and Ultimate ASI Loader (MIT) keep their own licenses.
