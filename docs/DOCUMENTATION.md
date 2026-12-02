# Dying Light 1 — Weapon Equip Animation Port (Bad Blood → DL1)

*Last updated: 2026-12-02 (v47) — game build 24076292 (Steam update of 2026-07-15, gamedll timestamp 2026-07-05)*

---

## 1. Goal

Play the Dying Light: Bad Blood ("dlbb", `_dlbg` suffix) weapon equip animations in Dying Light 1 every time
the player switches weapon. Both games run Chrome Engine 6 and share the `.scr` / `.anm2` / rpack formats.

Two parts are needed:

| Part | What | Where |
|------|------|-------|
| Data | `fpp_<AnimPrefix>_show` tracks in the compiled player animation banks + the 8 `_dlbg.anm2` files | `DW\Data\common_anims_PC.rpack` |
| Code | trigger the Show state on weapon switch (DL1 has no code for it) | `equip_anim.asi` |

---

## 2. Install / uninstall

```
python tools\build_equip_rpack.py ^
    --game "C:\Program Files (x86)\Steam\steamapps\common\Dying Light" ^
    --anims "C:\path\to\dlbb\unpack_dlbb\Animation" --install
```
then copy to the game folder (next to `dinput8.dll` = Ultimate ASI Loader, and `MinHook.x64.dll`):
- `plugin\x64\Release\equip_anim.asi`
- `plugin\equip_anim.ini`

The builder keeps `common_anims_PC.rpack.equip_anim_backup` (vanilla) on first run and always builds from it.
**Uninstall:** delete `equip_anim.asi`, copy the backup over `common_anims_PC.rpack` (or Steam → Verify integrity).
**After a game update:** Steam replaces the rpack → delete the old backup, re-run the builder. The plugin finds
its addresses by signature; if one is missing it logs `game version not supported` and does nothing.

Build the plugin: `MSBuild plugin\equip_anim.vcxproj -p:Configuration=Release -p:Platform=x64`
(source: `plugin\dllmain.cpp`, links `MinHook.x64.lib`, static CRT).

---

## 3. Why it never worked before (fixed)

1. **The rpack never contained the Show tracks.** The old repacker (`tools\...\RP6_RepackCLI`) only rebuilt the
   Animation section and copied the compressed AnimationScr sections verbatim, so the patched
   `anims_player_part00.bin` was silently dropped (the deployed rpack had the vanilla 580 934-byte bank).
   Every lookup of a Show state returned the sentinel.
2. **The bank patch itself was corrupt.** `AnimBinPatcher` "shifted record indices" in the 66 KB block after the
   records. That block is the event list (see §4): it rewrote event times and callback indices of hundreds of
   vanilla animations. Only `anims_player` was patched, not `anims_player_man_all`.
3. **The DevTools build (2026-03-04) is older than the retail data**: its `anims_player` lacks 132 retail
   tracks (chainsaw, DLC weapons…) — deploying it breaks those weapons.
4. **The 2026-07-15 game update** moved all gamedll code (−0x690 in the anim/weapon region) and replaced the
   rpack. The hard-coded RVAs of the old plugin pointed into the middle of instructions.
5. The old `SetWeaponSlot` hook was declared `void`; the real function returns `bool` (AL), so the game got a
   garbage return value.
6. Track names: the old plugin mapped `EItemType` → DLBB names (`FPP_Pistol_Show`…). `ItemType_Pistol` also
   covers SMGs and `ItemType_TwoHandedHeavyStick` covers the Gnome. DL1 actually names its tracks after the
   weapon's `AnimPrefix` (see §5).

---

## 4. Compiled animation-script bank (`_ANIMATION_SCR_`, rpack type 66/67)

Fully decoded — parse → serialize is byte-identical on all retail and DevTools banks.

**part00 (ANIMSCR, section type 0x42):**
```
nrec × 56-byte records, sorted by lower-case track name
  +0  u32 name offset (into name table)     +4  u32 per-build word (0x24C retail, 0 DevTools)
  +8  u64 0                                 +16 u32 loopCount   +20 f32 blendTime
  +24 f32 fps   +28 f32 startFrame   +32 f32 endFrame          +36..+47 0
  +48 u32 event count                       +52 u32 per-build word (0x7FF9 retail)
sum(event count) × 12-byte events, in record order:
  u16 time (= frame × 5)  u16 event type  i32 callback index (−1 = none)  i16 value  u16 0
name table: the track names, NUL-terminated, in record order
```
**part01 (ANIMSFIX, section type 0x43):**
```
u32 nrec | u32 ncb | ncb callback blocks | nrec anm2 resource names (record order, NUL-terminated)
callback block: u32 n, then n × { name\0, u32 argc, argc × typed arg }  i=int32 f=float s=string\0 v=vec3
```
No other cross-references: inserting a track = insert record + its events + its anm2 name, append callbacks.

## 5. RP6L rpack layout rules (from the official ResPackCompilerConsole output)

- Header 36 bytes, 20-byte section headers, 16-byte physical entries, 12-byte logical entries, name index, name blob
  (suffix-merged, not in logical order — reuse it and append new names).
- Logical order: BuilderInformation (2), Animation (sorted by name), AnimationScr (10 banks).
- `phys.bitfield = (logical index << 16) | section`, `log.FirstNameIndex = logical index`, phys entries contiguous.
- In-section alignment: Animation 16, ANIMSCR/ANIMSFIX 4, Builder 16. Sections are zlib.
- `build_equip_rpack.py` rebuilds the vanilla pack byte-identically when nothing changes.

---

## 6. How DL1 resolves the state name

`ResolveStateId` (gamedll RVA 0xC748D0 → inner 0xC74AD0) does **not** look the name up as given. It tries, in order,
`"Fpp_" + <AnimPrefix of the weapon in hand> + "_" + name`, `"Fpp_" + name`, `"Fpp_Unarmed_" + name`, …
(`"Fpp_"` comes from animCtrl vtable slot 0xAA0; the TPP controller's slot returns `"Tpp_"`; the prefix from
RVA 0xC66230). The landing animation passes just `"land_medium"`.

The plugin passes `"Show"`, so the played track is `fpp_<AnimPrefix>_show`:

| Track | AnimPrefix (inventory scripts) | Animation |
|-------|--------------------------------|-----------|
| `fpp_knife_show` | Knife | m_fpp_knife_equip_dlbg |
| `fpp_stick_show` | Stick (1H) | m_fpp_onehand_equip_dlbg |
| `fpp_stick2close_show` | Stick2Close | m_fpp_stick2close_equip_dlbg |
| `fpp_stick2heavy_show` | Stick2Heavy | m_fpp_stick2heavy_equip_dlbg |
| `fpp_beretta_show`, `_schofield_`, `_sixshooter_`, `_walker_` | pistols on the Beretta rig | m_fpp_pistol_equip_dlbg |
| `fpp_shotgun_show`, `fpp_shotgun_pa_show` | Shotgun, Shotgun_PA | m_fpp_shotgun_pa_equip_dlbg |
| `fpp_bow_show` | Bow | m_fpp_bow_equip_empty_dlbg |
| `fpp_gnome_show` | Gnome | m_fpp_stick2heavy_equip_dlbg |
| `fpp_singleshot_show` | Singleshot (Beretta rig) | m_fpp_pistol_equip_dlbg |
| `fpp_m16/ak47/railgun/grenadelauncher/chainsaw/submachinegun/submachinegun_alt/crossbow/shotgun_sa_show` | DL1-only long guns | m_fpp_shotgun_pa_equip_dlbg, no pump sound (Bad Blood has no rifle draw; best bone coverage 90–100 %) |
| `fpp_fist_show`, `fpp_fistinfection_show` | fists | Bad Blood FPP_Fists_Show: m_fpp_fists_examine_dlbg 50→70 @45 fps |
| `fpp_shield_show` | Shield | **native DL1 track**, kept (never triggered in vanilla) |
| `fpp_unarmed_weapon_break` | (not triggered) | m_fpp_weapon_break_dlbg |

Weapons with any other prefix (throwables, items…) resolve to the sentinel → nothing plays.
Track parameters/events are the Bad Blood SeqTracks as compiled by the official compiler; all sounds exist in DL1
(`hdr_snd_groups.scr`). All bone hashes of the equip anims exist in the DL1 FPP rig.

---

## 7. Plugin (`equip_anim\dllmain.cpp`)

| Hook / use | RVA (build 24076292) | Notes |
|------------|----------------------|-------|
| `SetWeaponSlot(weaponMgr, slot, flag) -> bool` | 0xBD6F60 | fires when the switch **starts** (old weapon still in hand) |
| `AnimUpdate(animCtrl)` | 0xC76EC0 | waits until the item in hand changes, then arms the one-shot before the original runs |
| item in hand: `weaponMgr.vtable[0x798/8](mgr, 0 main / 1 off)` | read from GetAnimPrefix+0x2F | same choice as GetAnimPrefix |
| `ResolveStateId(animCtrl, &id, &str, iModel, 0)` | 0xC748D0 | |
| `BlendCompute(weaponMgr, hand, instant)` | 0xBAEEC0 | forced `instant=1` while a Show weapon is switched in |
| `GetAnimPrefix(animCtrl, -1)` | 0xC66230 | optional, for the log |
| `Fpp_` appender (FPP vtable[0xAA0/8]) | 0xBF8170 | filters out the TPP controller |
| layout check `call [rax+0xD38]; movss [rbx+0x1830]` | 0xC2007E | landing anim |
| sentinel: `mov rax,[rip+x]; mov ecx,[rsi+0x182C]; cmp ecx,[rax]` | 0xC7A4EE | → pointer slot 0x137B210 |
| FPP hand tracks (vis vtable 0xAE8 / 0xAF0) | 0xBFF760 / 0xBFF450 | optional; Show forced on both after the original |
| target node check `lea rcx,[r14+0x1670]; call` in BlendCompute | 0xBAF3B7 | busy / weapon put away |
| weapon OnInput fire / melee / bow (vtable 0xB0) | 0xD9F890 / 0xDB3720 / 0xD9BB60 | optional, attack block |
| firearm arm pose update (FPP vis vtable 0xAA8) | 0xBFD250 | v21 `FirearmShow`: weights `vis+0x2F38/+0x2F3C` held at 0 during a Show |
| jump attack grab type (7 cut / 8 blunt) | 0xDCCAA0 | `JumpAttackKill` (v22): 8 for a two-handed weapon, 7 otherwise |
| jump attack gate `call FUN_180DC1540; cmp eax,0xF; jz` | 0xDC4A83 | `JumpAttackHeavy` (v23): the `jz` (+8) becomes `66 90` |
| jump target search / ready check | 0xDC9B70 / 0xDCC270 | `JumpAttackNoSwing` (v23), called from the melee OnInput hook |
| `IControlObject::SetWorldPosition` / `GetWorldPosition` (engine exports) | — | `JumpAttackPushBack` (v25): enemy+0x18 held ahead of the player every frame from the landing to the end of the grab |
| `IModelObject::GetSkinName()` (engine export) | — | returns `ttl::string_base<char>` {ptr, u32 len, u32 cap}, freed with ucrtbase `free` |

**Playback priority (2026-10-30).** Versions 1–3 used the landing one-shot (`animCtrl+0x182C/+0x1830`,
consumer 0xC7A480): it sits after ~40 handlers, so jump/fall/land/sprint pre-empted the Show and the landing
anim overwrote it. Bad Blood plays its Show through the **first** handler of AnimUpdate (BB `FUN_180D84760`,
BB AnimUpdate 0xD89DE0): an "action state" object, played and returned before everything else. DL1 has the same
branch at the start of AnimUpdate: `*(weaponMgr+0xBF8)`, `+0x10` active, `+0x38` phase,
`+0x44 + phase*12` stateId, loop = phase 1/3, blend −1 (record blend). The plugin sets active=1, phase=0,
id0=Show around the original AnimUpdate call for the Show's duration (`vtable[0xD38/8]`) and restores the fields
right after. If the game's own action is still active when the Show is armed, the Show waits up to 300 ms
for it to end; if a game action starts mid-Show, the Show stops. A landing one-shot started during the Show is
cleared when the Show ends.

**How Bad Blood really plays Show/Hide (v5, 2026-10-30).** Traced from the `_Show`/`_Hide` strings:
- `InventoryItemController` (BB vtable 0x1817AE028) builds and caches the names: slot 0x48 = name builder
  (BB 0xC07850, "Fpp_<prefix>_Show/_Hide"), slot 0x30 caches name + duration (0xC07CC0), slot 0x18/0x20 =
  Show/Hide duration, 0x38/0x40 = Show/Hide name. All return empty/default unless `weaponMgr+0x1D7C` is set.
- `weaponMgr+0x1D7C` is the **3rd argument of BB `SetWeaponSlot`** (0xD03220). Only player-driven switches pass 1:
  the input handler 0xCE63E0 (next/prev, slots 0–3; *not* the "last weapon" key), next-weapon 0xCF73F0,
  select-slot 0x59ABB0, 0xCC8430. Pickups, restores and automatic switches pass 0. In DL1 the 3rd argument only
  resets `*(mgr+0xC10)+0x854`; the plugin logs the caller RVA of every switch (`from RVA 0x…`) to map them later.
  DL1 counterparts: input handler 0xB98450, next weapon 0xBD3070, local-player select 0x58D5F0 / 0x58D5AB.
- BB `BlendCompute` (0xD0F790, DL1 0xBAEEC0) uses the Show/Hide durations as raise/lower times and sets
  `+0x1CB9` (showing) / `+0x1CB8` (hiding) while the weight moves. Its "busy" branch is identical in DL1
  (`vtable[0x878]` = dead, 0xECCE30, movement object `+0xBA0` flag +0x48 with game param 0x30D, action `+0xBF8`):
  target item = none (weapon put away), durations 0.1 s, no Show.
- BB plays the anim on the **hand tracks**, not the main track: FPP vis vtable 0xAF0/0xAF8 (BB 0xD3F4A0 /
  0xD41C70) copy the main track, then call 0xD7C8C0, which sets stateId = current Show/Hide, blend −1, speed
  (+0x1C) 1.0, loop 0. DL1's versions are vtable **0xAE8 / 0xAF0** = 0xBFF760 (holder `*(vis+0x1A8)+0x18`,
  hand 1) / 0xBFF450 (holder +0x10, hand 0), called right after AnimUpdate by 0xC767B0; in their place DL1 calls
  0xC79270 (carried objects / vehicles) and per-hand one-shots (`vis+0x2F20..+0x2F34`).

v5 applies the BB hand-track fields after DL1's hand updates while the Show plays (`HandTracks=1`, logs
`... hand track wanted 0x.. forced to Show` when DL1 wanted something else), and detects the busy branch from
BlendCompute's result: target node `+0x1670 + hand*0x20` empty while the switched-to weapon is requested →
`weapon put away` → no Show / Show stopped. Each Show ends with `Show done: N frames in M ms`.

**v6 (2026-10-30), after test 5.** v5's log showed rifle → pistol Shows played to the end (`Show done: 196
frames`) with no hand-track correction, yet nothing visible; two weapons with the same AnimPrefix (`stick` →
`stick`) did not restart; two-handed Shows moved the camera. Findings:
- FPP anim tree (`PlayerFppVis` vtable 0x8C8 = 0xC156A0, array `*(vis+0x1A8)`, count `+0x1B0`):
  0 `MoveAnimNode`, 1 `MultislotAnimNode` main track (= vtable 0x8F0), 2 / 3 `MultislotAnimNode` hands
  (children of 1, bone masks `*(vis+0x70)+0x314` / `+0x194`), 4 / 5 `ItemAnimNode` (weapon model, child of 2 / 3,
  plays its hand's state when its own track is invalid), 6 `MimicAnimNode`.
- `MultislotAnimNode::NeedsUpdate` (0x10BCB60) only re-applies a track whose stateId differs from the playing one
  (`node+0x24`) unless the restart byte `node+0x1C` is set (cleared by the apply 0x10C32D0; the game sets it
  itself in 0xC79270). Same Show id → no restart.
- The BB pistol equip anim does not key two rig bones that the knife equip keys (hashes 6e5fc0c9, 647498d1) nor
  the weapon bones of the DL1 stands. Played on the main track these keep the previous weapon's pose; the BB
  two-handed equips key the camera. Bad Blood never plays the Show on the main track.
- BB weapon controllers (`WeaponFire/Melee/BowController`, OnInput = vtable 0xB0) return early while
  showing/hiding. DL1 OnInput: fire 0xD9F890, melee 0xDB3720, bow 0xD9BB60; owner = vtable[0x20] (= `+8`).

v6: Show only on the hand tracks by default (`MainTrack=0`; `MainTrack=1` = v4/v5), restart byte set on the
hand nodes on the first frame, weapon OnInput presses dropped during the Show (`BlockAttacks=1`, releases and
movement actions pass).

### Bad Blood special moves (v7, 2026-10-30)
Compare games from the Steam `DW\Data0.pak`: `dl1\datapacks\...\animscripts` still carries old-attempt edits.
6541 `.anm2` are shared and only 7 (TPP) differ, so BB's additions are new files plus the code that triggers them.

- **Copied tracks** (`BB_TRACKS` in `build_equip_rpack.py`, from BB's `6766_anims_player` bank, events and sounds
  included; DL1's melee code already asks for these names): knife hold attack (`m_fpp_knife_charge_attack_3hit`),
  heavy "dynamic" swings, weapon throw, mine throw. BB's normal attack wind-ups were left out on purpose (slower).
- **Events**: ids below ~700 match; above they moved. 720/721 mean PAUSE/UNPAUSE_GIVE_DAMAGE in BB but
  PVP_GRAB_* in DL1, 747/748 (motion trail) do not exist in DL1: all four are dropped. DL1 reads one damage window
  per track (FUN_180DC9393), so the knife's 3 stabs share one window: the target is hit once, not three times.
- **Skills** (player properties, `*(*(*holder+0xD0) + id*8)`, value at +8; `holder` is `player+0xE58` only when
  `player+0x50` is 0 or vtable+0x9C8 returns true, otherwise the global at RVA 0x1C122C8. PlayerDI's vtable+0x9C8 is
  `xor al,al; ret` and its +0xE58 stays null, so the player uses the global: **v7 read +0xE58 and never forced anything**,
  which the v7 log shows by having no `Skills before unlock` line. Fixed in v8, and the harness now runs the forcing on a
  fake PlayerDI. The id -> name switch FUN_180C59290
  starts with `dec edx`, so name-table index + 1 = id): ChargeAttack 0x3A5 (light melee), WhirlwindCharge 0x3A4
  (heavy, ItemType 0xF), StompLevel 0xC1 (-1 = off). Gate of the hold attack: FUN_180DBB220; stomp: StompFinisherController
  OnInput FUN_180D8C2A0 on `_ACTION_KICK` (0xA7), `_ACTION_CHARGE_ATTACK` (0x45) is on the left mouse button in both
  games. The plugin forces these values each frame (`UnlockCharge`, `UnlockWhirlwind`, `UnlockStomp`).
- **Head stomp**: `fpp_unarmed_stompfinisher_level1` is byte-identical in both games and is the only unarmed move
  besides the grab finisher with GRAB_DESTROY_HEAD. BB's skill sets `StompLevel` to -1 + 0, so whether BB reaches it
  this way is unconfirmed. The user said it is not the move they meant (that one is the jump attack below).
- **Jump attack** (v8, the move the user asked for: attack while falling on an enemy): property `JumpAttackHit`
  (DL1 id 0x3C0, BB 0x3C3), skill `DeathFromAbove`. Same code in both games: gate FUN_180DC4900 (BB FUN_180C81F00), which
  needs an attack press or hold, a non-heavy weapon and no off-hand item; target check FUN_180DC6B30 (fall start at least 1.8 m
  above the target's feet). The damage type picks the animation (FUN_180DCCAA0): Cut (1) = grab type 7 `JumpAttack`
  (the stab, `m_fpp_assassin_jumpattack`), Blunt (18) = type 8 `JumpAttackBlunt` (`m_fpp_stick_jumpattack`). All
  tracks and `.anm2` are identical in both games. The skill was **not** what blocked it: the v8 log reads
  `JumpAttackHit 1` before any forcing, the user's save already owns these skills. The move still did not start in test.
  Trigger chain, the same in both games: left click (0x9F) in the air starts a swing (`FUN_180DBA5A0` picks UD, type 2, in
  the air); type 2 is in mask 0xEC24 so `+0x770` is set; the gate then passes while action 0x45 > 0.9 (button down) or the
  charge stance `+0x328` is non-zero; each frame FUN_180DC9B70 searches targets within `JumpAttackRange`; the move starts in
  the player's collision callback (0x180B9A025 -> FUN_180DCBC50), so it needs **physical contact with the enemy**, then
  `target->vt[0x2E8](target, 1, player, 7|8)`. `_ACTION_GROUND_POUND` (0x23, key C held 0.3 s in DL1, unbound in BB) reaches
  this code only when vtable+0x878 is true, i.e. playing as the zombie; a human uses it for the ground pound.
  v9: `JumpAttackClick` counts a press in the air as a charge stance until landing (hook on the gate, `+0x328` set
  only for that call), `JumpAttackLog` writes each step to the log (`attack pressed in the air`, `gate open/closed`, `target`,
  `Contact in the air`, `landed`). v9 test (2026-10-31): all 4 contacts logged `gate 1, target 1`, the cooldown was set and the
  grab controller (`player+0xBB8`, `busy`) became active, with grab type 7 (`JumpAttack`, cutting) though the user believes
  the weapon is blunt; yet the user sees only the normal animation and says Bad Blood's version also slows the fall and
  ends with a kick. v10 logs for 3 s after a contact, one line per change: main track, the id it really plays (holder +0x24),
  both hand tracks, grab active/phase/type/set. Track id = index in the sorted `anims_player` bank (`fpp_stick_show` = 0x826,
  `fpp_unarmed_begin_jumpattack` = 0x8CE, `finishwins_jumpattack` = 0x939, blunt 0x8CF / 0x93A), -1 = name did not
  resolve. Grab branch of AnimUpdate: FUN_180C78980, name built in FUN_180C722B0 (`Begin_` + type name, table at 0xCD0BD8,
  index = type + 1). Melee controller = `player+0xC10`; `player+0xBF8` read at the top of AnimUpdate is another controller
  (the collision callback's register holds player+0x18).
  v10 test (2026-11-02, 2 contacts, one-handed `stick` weapon classed Cut): the main track really plays
  `fpp_unarmed_begin_jumpattack` (contact, in the air) then `fpp_unarmed_finishwins_jumpattack` from landing for 1.3 s, hand
  tracks -1 (no override, the arms follow the main track), then `fpp_stick_stand`. So DL1 plays its stab, which is also
  Bad Blood's move against zombies (same `.anm2` byte for byte, same zombie reactions `mz_deadly_finish*` in `anims_man_all`).
  The move the user remembers (fall slowed, landing on the target, kick at the end) is BB's **PvP** "death from above",
  no-kill version: grab `HumanJumpAttack`, BB-only tracks `fpp_/tpp_pvphumanjumpattack_attacker_*` (pounce 0-30, tackle 30-40,
  land 40-74, release 74-115 of `m_fpp_attacker_pvpgrab_dropattack_nokill`, absent from DL1) and the matching `victim_*`
  tracks plus `*_victimdied` variants. Its victim animations exist only in the player bank, none in any BB AI bank, so in BB
  it targets another player, not a zombie. BB trigger: FUN_180C45010 (needs `JumpAttackHit`, the gate FUN_180C81F00, vertical
  speed below -`f_btz_jump_attack_min_fall_speed`, a cone query FUN_180C42AA0 with `f_btz_jump_attack_range`,
  `_range_velocity_factor`, `_angle_max`, `_source_position_forward_offset`, filter FUN_180C43C10 -> FUN_180C43B30), then
  cooldown 6 and FUN_180C38F80(grab manager, target, 2, 0, dir). DL1 has the same variables (BTZ human vs Night Hunter,
  `m_fpp_human_pvp_deathfromabove`, kill version only). The "slowed fall" is the callback `activateslowmo(0.6, 0.2, 0.4)`
  in the pounce track (same in both games).
  v11 (2026-11-02, data; the user wants the move on zombies): the builder (`DROP_TRACKS`, `--no-drop-attack`
  to keep the stab) redefines the jump attack tracks in `anims_player`, `anims_player_man_all`, `anims_man_all` and
  `anims_hellraid_all`. Player `fpp_/tpp_unarmed_begin_jumpattack[blunt]` = attacker 30-40 (tackle),
  `finishwins_jumpattack[blunt]` = attacker 40-115 (land + release with the kick at track frame 30); AI
  `mz_/mzi_/w_/m_ncp_/m_npc_[begin_]deadly_finish[_blunt]` = victim (full-body man-skeleton animation, which BB also plays on
  third-person players) on the same ranges. The AI picks these through its anim graph parameter `grab_type` =
  `deadly_finish` / `deadly_finish_blunt` (enum at FUN_180662590), used only by this grab. Events: DL1's grab events kept
  (`GIVE_GRAB_DAMAGE` 611 at the landing, frame 8; `GRAB_RELEASE` 613 and `CAN_WALK` 610 at the end; AI IK events at 0,
  `EVENT_FORCE_FALL` 94 / `EVENT_LAY_DOWN` 177 / 1102 at the end), the stab's sounds and blood dropped, BB's speech, slow
  motion and hit sound added on the player's begin, rumble on landing and kick, wound effect on the AI at frame 9 (fpp tracks
  only). The spitter (own skeleton) keeps the stab. Unknowns for the test: whether the grab aligns the zombie with the BB
  pair (authored for two players), whether the zombie survives the damage, and how the end of the victim animation looks.
  The trace now covers 5 s.
  v11 test (2026-11-02): the user confirms the move plays right (landing, kick), but the camera stays level instead of
  looking down. The DL1 player grab never calls the look setter, so the BB attacker animation (whose camera seems
  level, BB's PvP grab system handling the view) shows the horizon.
  v12 (2026-11-02): `JumpAttackLookDown` (degrees, default 40, 0 = off). From the contact
  (`hkJumpHit`, gate and target passed) until the grab of type 7/8 ends (or 6 s), after each AnimUpdate the player's look
  pitch is held at min(pitch at the contact, -JumpAttackLookDown). Look angles, degrees, negative = down: `+0x116C`
  aim yaw, `+0x1170` aim pitch (melee code compares it with -35 / -25), `+0x1174` / `+0x1178` camera yaw / pitch
  (integrated from the mouse by FUN_180BA1350), `+0x11EC` yaw used by the contact code. Offsets read from the look setter
  FUN_180BA1C00(player, dir, notify) (signature in the plugin, movss at +0x4D / +0x77), called only by vehicle exit and
  spawn code. The log writes `camera held at`, each value the game writes in between (`game set the camera to`) and
  `camera released`. If the camera does not move, the FPP camera ignores the look pitch during grabs: next lead is the
  camera code (CameraFPPDI vtable 0x18147FF48).
  v12 test (2026-11-03): the hold works (the FPP camera uses `+0x1178` during the grab). The log shows the grab writing
  0 to `+0x1178` once, on its first frame, and nothing after; the user looked at -70 at the contact, so the view stayed on
  the feet. The user then explained that in Bad Blood the camera follows the victim, also when it is kicked away.
  v13 (2026-11-03): `JumpAttackCamera` (default 1) replaces `JumpAttackLookDown`. Each frame the
  pitch is aimed at the enemy, smoothed (1 - e^(-10 dt), ~0.3 s), clamped to -85..30: eye = FPP model bone `head`
  (model from animCtrl+0x40 vt[1]), target = enemy bone `spine2` (`spine1`, `spine`, `pelvis`), fallbacks player
  position + 1.6 m / enemy position (`vt[0x270]`, cached at `+0x808`) + 0.6 m, bones accepted within 3 m / 4 m of the
  object. Engine exports from `engine_x64_rwdi.dll`: `IModelObject::GetElementOrBoneElementID(const char*)` and
  `GetElementWorldPos(int)` (hidden return pointer). An AI or PlayerDI object is its own IModelObject (AI code at
  FUN_1805EC4D0 calls `vt[0x270]` and GetElementWorldPos on the same pointer; AI, HumanAI and PlayerDI share
  `vt[0x270]` = FUN_180191C60). Yaw is left to the grab. The log writes eye, enemy point and pitch every 250 ms.
  v13 test (2026-11-03): the camera follows the zombie (-85 under the player, -15 once kicked ~4.6 m away). The user
  reports the zombie getting up on its knees for ~0.5 s before its ragdoll. Traced chest height: lying 99.08-99.17 from
  +750 to +2750 ms, slide +1750..+2500 ms, up to 99.61 at +3000 ms; finish phase from ~+580 ms (begin stretched by the
  slow motion), so the slide ends at anim frame ~98 and the rise starts ~106.
  v14 (2026-11-03): AI finish tracks cut to 40-98 (`DROP_FINISH_VICTIM`), fall / lay down at track
  frame 57; the player's track is unchanged. The track trace also logs the hand nodes' playing ids (`+0x24`) and runs
  during the first 10 firearm Shows (the user still sees no pistol equip anim; no pistol switch in the v9-v13 logs).
  hkAnimUpdate now runs the trace and the camera after every path (AnimUpdateShow holds the Show logic).
  v15 (2026-11-03; the user asked for a real impact and an earlier camera release):
  - `GRAB_DESTROY_HEAD` (622, value 1) on the player's finish tracks (fpp and tpp) at track frame 30, the kick. It is the
    event DL1's grab finisher `fpp_unarmed_finishwins_scalping_1` fires at its frame 20 (also in `m_fpp_legs.scr`, the
    stomp finisher, value -1). No cut-in-half event exists in the banks.
  - The camera is given back `JumpAttackCameraTime` seconds (default 1.5, 0 = at the end) after the landing, i.e. the
    grab phase change 0 -> 6 (`grab+0xCC`; +578 ms after the contact in the v13 trace). At 1.5 s the zombie is ~2.9 m away
    and still sliding (slide ends ~+2.5 s).
  v15 test (2026-11-03): camera release liked; the head does not explode; the zombie freezes 0.5-1 s at the end of its
  track before its ragdoll (no pistol switch in the log: the 4 quick slots hold melee weapons).
  - Head: GrabController (vtable 0x18172D1B0) anim event handler vt[0xC0] = FUN_180D26750: 611 -> FUN_180D26830 (damage),
    622 / 623 -> FUN_180D26BF0(grab, 0 / 1) only if byte `grab+0xDC`, 613 -> `grab+0x48` = 0. The grab start
    FUN_180D222A0 sets +0xDC = 1; the update FUN_180D24280 clears it for grab types 7-16 when FUN_180BBCB50(player) is
    true and `player->vt[0xA20](FUN_1800A8FE0(3) = 128)` < 0.7 (a skill/stat value, not a player property; DL1's scalping
    finisher is type 10, in that range). FUN_180D26BF0 also needs the item "FinisherFront_Item" and the victim refs
    `+0x90` / `+0x98`.
  - Freeze: a grabbed AI only falls once released. DL1's back finisher releases mid-track: player `GRAB_RELEASE` 613 at 100,
    `CAN_WALK` 610 at 110 of 122, AI `EVENT_GRAB_RELEASE` (29) at 110. AI event names from the .scr pairing: 7
    EVENT_FALL, 29 EVENT_GRAB_RELEASE, 94 EVENT_FORCE_FALL, 1040/1041 VIS_EVENT_IK_ENABLE/DISABLE, 1043
    VIS_EVENT_IK_DISABLING_START, 1061 VIS_EVENT_LEFT_HAND_IK_STOP, 1100 VIS_EVENT_STOPANIM, 1102
    VIS_EVENT_ORIGINAL_BODY_SCALE, 1103 VIS_EVENT_BLOCK_GENERIC_MIMIC.
  v16 (2026-11-03): player finish track `GRAB_RELEASE` at 55, `CAN_WALK` at 62 (the track still runs to
  75); AI finish track fall / lay down at 56, `EVENT_GRAB_RELEASE` at 57. Plugin hooks FUN_180D26750 (`JumpAttackHead`,
  default 1; flag offset read from its `cmp byte [rbx+0xDC],0` at +0x3F) and sets `grab+0xDC` = 1 just before a 622 of
  grab type 7 / 8; logs `head destroyed by the kick (flag was N)`.
  v16 test (2026-11-03): the head explodes, but at the kick; the user wants it at the weapon's impact. The log showed the
  flag already at 1 when the 622 arrived, so the hook did not change anything this time.
  v17 (2026-11-03): `GRAB_DESTROY_HEAD` moved to finish frame 8, with `GIVE_GRAB_DAMAGE` (Bad Blood's
  victim takes its damage there, the landing impact); the log writes the time after the contact.
  Differences found: BB also requires a 2.7 m fall and 0.3 s in the air (`JumpAttackMinFallHeight`,
  `JumpAttackMinTimeInAir`, FUN_180C8D150); DL1 has 0.2 s hard-coded (FUN_180DC64F0) and no such properties. DL1's target check
  also refuses targets with `+0xC24` in 3..12 and has a level-dependent branch (FUN_180460C50) that requires the fall start
  `+0x1228` to be above 0 in world height on other levels; BB requires above 0 everywhere. `f_btz_jump_attack_*` (DL1
  FUN_180D611E0) is the PvP version described above.
- **Knife wind-up**: neither game has `fpp_knife_melee_attack_ja_*`, only stick and stick2close do. Knives pass the
  gate, so `CLONED_TRACKS` adds them from the stick tracks. Whether the game requests these names for a knife is
  not confirmed in-game.
- **Ground pound** (heavy weapons): property `GroundPound` (id 0x220, float > 0), check at 0xDB392C; BB's
  `gp_empty` (50-116 at 40 fps) and `gp_empty_rest` are copied. `GroundPoundMinHeight` (id 0x225) is forced to BB's 3.0
  (DL1 1.1) by the ini value of the same name. `GroundPoundDamageMul` stays DL1's (25, BB 1.5).
- **Not ported, need BB-only code**: parry/block reactions (`_ACTION_PARRY`, `TakeDamageParry*`), weapon break
  (`Unarmed_weapon_break`), crawl/downed state, weapon examine. The charged bow shot is in v18 (below).
  `FPP_Unarmed_Chraged_Attack_Kick` is not requested by BB's own DLL (string absent).

### The rest of Bad Blood (v18, 2026-11-04)
**Data: every Bad Blood track is in the banks.** `PORT_BANKS` in the builder copies each track a DL1 bank lacks, from
all of BB's compiled banks (`dlbb\unpack_dlbb\AnimationScr`): BB `anims_player` -> `anims_player` + `anims_player_man_all`
(+481 each), BB `anims_man_all` -> `anims_man_all`, `anims_hellraid_all` (+84) and `anims_player_man_all` (+64 not already
there), `armored` +4, `spitter` +7; 192 new `.anm2` (5.9 MB). DL1's `anims_player_man_all` is exactly `anims_player` ∪
`anims_man_all`, `anims_hellraid_all` is `anims_man_all` + 9 hellraid tracks. Left out: cinematics, intro/outro, lobby
poses and taunts (`PORT_SKIP`), and 2 TPP tracks whose animation is not in the unpack. DL1's own tracks are never
replaced. `--no-bb-port` gives the v17 rpack (same content; verified).
- **Events**: ids paired by name through both games' `animscripts\*.def` and `data\ai\ai_timing.def` (Steam
  `Data0.pak`). Identical up to 708 except AI 205 (BB `EVENT_GRENADE_KICK`, DL1 `EVENT_APPLY_RANGED_DAMAGE_MAGIC`);
  from 709 BB inserted ids: `BB_EVENT_REMAP` (714-719 -> 713-718, 723 -> 722, 731-737 -> 724-730, the BB-only ones dropped:
  709, 713, 720-722, 726-730, 738-750). It replaces v7's `BB_EVENTS_DROPPED` / `BB_EVENTS_SAME` (same result on those tracks).
- **Callbacks**: all functions exist in DL1 (playsound*, playfx, activateslowmo, playforcefeedback, playaisound). Some
  sound names are BB-only and simply do not play.
- **What plays without code** (names DL1's code already asks for): shield dodges `fpp_shield_dodgeback/left/right` (the
  shield used to fall back to `fpp_unarmed_dodge*`) and `fpp_shield_jump_begin`; bare-handed `fpp_unarmed_vigilent` and
  `fpp_unarmed_exhausted_idle`. DL1 asks for `Vigilent` / `Exhausted_Idle` only in the melee controller (FUN_180DBE134,
  with `Trick`, `VigilentLeft`, `Stand`), so melee weapons without their own (stick2heavy, gnome, chainsaw, shield) now
  fall back to the bare-handed pose, as Bad Blood does with the same track set.
- **Asked only by Bad Blood's code** (strings absent from DL1's gamedll; the tracks wait for a trigger): `ThrowPush`,
  `WallHitStun`, `ParryHit`, `ParryCounter`, `ShieldCounter` (TakeDamage* reactions), `BlockAlign` (BB FUN_180C56E70),
  `KnockDown_Crawl_*`, `GoonGrab`, `SpitterGrab`, `GoToLock`, `BodyLoot_Mod_Upgrade*`, `FPP_Unarmed_BodyLoot_Salvage`,
  `FPP_player_dead_dlbb`, `SpikesHit_Death_Back/Front`, `Exhausted` (bow / bare hands), `Frozen`, evacuation rope, sample
  extraction, PvP grabs (wrestling kick, parry counters, finisher...). BB-only items `Bottle2/3/4`, `FastBandage`,
  `ExtractionDevice` have no DL1 counterpart. BB also changed DL1 tracks (e.g. `fpp_bow_aim_ready` plays
  `m_fpp_bow_aim_idle_dlbg`); these are not touched.

**Charged bow shot (plugin, `BowChargeTime`, default 1.0 s, 0 = off).** BB bow (`WeaponBowController`): state -> name
FUN_180C69EB0 (0 Stand, 1 Begin, 2 Cancel, 3 Ready, 4 Shoot, **5 ShootCharged**, 6 Reload), name = (`+0xF2` aiming ?
"Aim_" : "") + state (FUN_180C67EE0). OnInput FUN_180C68840: fire released in state 1 -> SetState(4 + (charge `+0xA0` >=
0.9)). The charge springs to 1 while in state 1/3 (update FUN_180C6A020), time scale FUN_180C68500 = Begin duration x
arrow item param (vt 0x2E0) x player property 0x3D. Charged also means arrow parameter set 3 (arrow component vt 0x430 /
0x438, FUN_180C68070 / FUN_180C67FC0) and a charged-arrow effect (FUN_180C67DB0): **not ported**.
DL1 bow: states 0 Stand, 1 Begin, 2 Cancel, 3 Ready, 4 Shoot, 5 Reload, 6 PutArrow (FUN_180D9B680), state `ctrl+0x20`,
previous `+0x24`, SetState FUN_180D9C680, OnInput FUN_180D9BB60 (release in state 1 -> SetState(4)), name builder
FUN_180D9C750 resolved by FUN_180C7B140 through ResolveStateId; OnActivate FUN_180D9BD30 caches each state's duration at
`ctrl+0x4C + state*4` (by name, animCtrl vt 0xD40, divided by the item speed vt 0x320). The plugin hooks SetState (times
state 1; a long enough draw marks the next state 4 as charged) and ResolveStateId (`Aim_Shoot` -> `Aim_ShootCharged`,
`Shoot` -> `ShootCharged` while it plays; sentinel -> unchanged), and scales the cached Shoot duration by charged / normal
(0.89 s / 0.57 s) until the state changes. Log: `[Bow] shot after a N ms draw: charged|normal`, `[Bow] Aim_ShootCharged plays`.
v18 test (2026-11-05): log shows Shows for sixshooter, beretta, m16, submachinegun_alt, shotgun_sa, bow, fist all applied on
both hand tracks and handed back to the stand; no bow shot in the log. The user: shotgun, rifle, bow and pistol Shows are
"the worst"; with Moka's paw the fist Show plays but the claw is invisible, it only shows while attacking; the user wants the
mod not to touch progression (no unlocks).

### v19 (2026-11-05)
- **No unlocks by default**: `UnlockCharge/Whirlwind/Stomp/JumpAttack/GroundPound` and `JumpAttackHead` default to 0 (code and
  ini). The skill properties are not written, so the skill tree decides as in the game; `GroundPoundMinHeight` applies only
  with `UnlockGroundPound=1`. With `JumpAttackHead=0` the drop attack's GRAB_DESTROY_HEAD still acts when the game's own
  check lets it (the user's save did in the v16 log).
- **Firearm Shows played whole** (reverted in v20): the pistol and shotgun equip `.anm2` are 31 frames and end in the stance; Bad Blood's
  SeqTracks play 0-20 only (melee equips are 21 frames, played whole). In DL1 the hands were left two thirds of the way
  and the firearm stand (blend 0.3 s, melee 0.5 s) pulled them in. Now 0-30: pistol 1.0 s at 30 fps, shotgun / long guns
  1.3 s at Bad Blood's 23 fps. Rifles, SMGs, chainsaw and crossbow still borrow the shotgun draw (left hand placed for a
  pump; channel diff vs their stand: m16 -5/+16, ak47 -8/+26, crossbow -18/+17).
- **Bow Show = Bad Blood's FPP_Bow_Show** (`m_fpp_bow_put_arrow` 0-22 @30, blend 0.1, `bow_reload.wav`), the same animation
  as DL1's own `fpp_bow_putarrow`, which the bow's OnActivate (FUN_180D9BD30) starts as state 6 when it is taken out. v18
  played `Show_Empty` (the draw without arrows) on the arms against PutArrow on the body.
- **Moka's paw** (`Moka_Weapon`, AnimPrefix fist, the only fist item with `Visibility(true)` and a mesh): the FPP model of
  each hand's item (`*(animCtrl+0x1020+hand*8)`) is rendered only while FUN_180C88BA0(animCtrl, hand) is true
  (FUN_180C63B06 -> `IModelObject::EnableRendering`). It returns false while the hands are busy (movement state
  `*(player+0xBA0)+0x1C0` 0x18 or 0xB-0x17, controllers player+0xC08/0xC28/0xC30/0xC68/0xC70/0xCA8/0xBB8/0xC80, `+0xCC8`+0x68,
  per-hand controllers +0xC20 (hand 0) / +0xC18 (hand 1) in state 3/4, `+0x1226`, `+0x1027`, melee controller +0xC10 with
  item type +0x110 = pistol/revolver/SMG...) and otherwise returns the item's `Visibility` (item+0x58 vtable 0x5C8 = bit 1 of
  item params +0x17C, parsed in FUN_1807355E0). Which test hides the paw is unknown: v19 logs `[Item] hand N 'fist' ...
  HIDDEN/rendered` with all these fields at each change for items with Visibility (60 lines). EItemType names (switch
  FUN_1807032D0): 0xA fists, 0xB knuckles, 0xC knife, 0xD stick, 0xF two-handed heavy, 0x10 two-handed close, 0x11
  two-handed, 0x12 pistol, 0x13 revolver, 0x14 SMG, 0x15 rifle, 0x16 sniper, 0x17 heavy MG, 0x18 shotgun, 0x23 bow, 0x25
  crossbow.
v19 test (2026-11-05): **regression**: firearm Shows seen only in the air, not on the ground; the log shows them applied on both
hand tracks on the ground (`playing 0x2C0`) for their whole 1.0 / 1.3 s. No `[Item]` line for the claws: the trace logged changes
per hand, not per item, so the claw was rendered (the predicate true) all along; the trace was wrong for this question.
The claws are not Moka's paw but the NR mod's (`DW\Data3.pak`, `Craftplan_NR_HandClaws`): `Melee_Knuckle_lvl01_var01` /
`lvl02_var01`, ItemType_Knuckles, AnimPrefix fist, one mesh (`wn_claw_a_hq.msh` / `_b_`), so one claw in the right hand by
design. NR ships no player animations (only AI `melee_fighter.scr`) and the backup rpack is Steam's. The fist attacks key two
channels the fist stand, vigilant pose and our fists Show do not (`9aab60f0`, `5a736f73`; also keyed by the knife stand and
the exhausted idle): most likely the bone the claw hangs on, which explains a claw seen only while hitting, with or without
this mod (to confirm with Enabled=0).

### v20 (2026-11-05)
Firearm Show ranges back to Bad Blood's 0-20 (all Show tracks byte-identical to v18 except `fpp_bow_show`, checked against the
pre-v18 builder); rendering trace hook removed. Kept from v19: no unlocks by default, bow Show = BB's put-arrow.

### v21 (2026-11-07; analysis done with REA/Ghidra 12.1.4 on the current gamedll)
v20 test (2026-11-07): firearm (pistol, shotgun, rifle) and bow Shows still visible only in the air, never standing or
running on the ground, and a melee Show that follows a firearm starts from a strange pose. The log shows every firearm Show
applied on both hand tracks for its whole duration (`playing 0x2C0`), as in v19: the data ranges were never the cause.
- **Cause (firearms)**: Dying Light poses a firearm's arms with its own per-hand layers on top of the animation tree, not
  with the hand tracks. FPP vis vtable 0xAA8 = FUN_180BFD250 moves a weight per hand, `vis+0x2F38` / `+0x2F3C`, towards 1
  in 0.3 s (0.05 s when `player+0x101C` > 0 or `*(player+0xBA0)+0x36C` is set) while FUN_180C15210(vis, hand) is true: the item in that hand has an EItemType in mask
  0x2501FC0000 (0x12-0x18 pistol..shotgun, 0x20, 0x22, 0x25 crossbow; not the bow 0x23) and the player is not busy. While
  climbing, jumping or falling (`*(player+0xBD0)+0xB9`, `*(player+0xC58)+0x38` in 1..11, `+0x26AC` > 0, `+0xC28` active)
  it writes 0 to both (`mov [rbx+0x2F38],rsi` at 0xBFD343). After the tree is evaluated, the per-bone callback FUN_180C00670
  (called from FUN_180BFF8C0) replaces each arm bone with `lerp(bone, firearm pose, weight)`; the firearm pose is the
  hand's `Stand` / `Aim_Stand` layers (`vis+0x3198 + hand*0x98`, `+0x32C8`, FUN_180C15450 / FUN_180C76090) blended by the
  fire controller's aim value (`*(player+0xC18)+0xA4`), plus fire/reload layers (`vis+0x35F8/+0x3678 + hand*0x40`) and the
  per-hand noise (FUN_180BFDBA0: `StandNoise`/`MoveNoise`/`SprintNoise` additive over `Stand`, per hand for firearms).
  So on the ground the gun's stand covered the Show; in the air the weight is 0 and the hand tracks show. Switching from a
  firearm to another weapon, the weight falls in 0.3 s, during which the arms are pulled towards the gun pose.
- **Fix (`FirearmShow=1`)**: hook on FUN_180BFD250 (signature + `mov [rbx+w],rsi` / `lea rdi,[rbx+w]` / the bone pass's
  `comiss xmm7,[rcx+rsi*4+w]` checked): while a Show plays both weights are written 0 after the game's update, and once at
  the Show start (drops the previous firearm's pose at once). When the Show ends the game raises them again in 0.3 s, the
  same blend it does when landing. Log: `firearm arm pose 1.00/0.00 held off during the Show`.
- **Bow**: not affected by these layers (type 0x23 is outside the mask). Its Show is Bad Blood's FPP_Bow_Show = the arrow put on
  the string (`m_fpp_bow_put_arrow`), which DL1's bow also plays when taken out (state 6 PutArrow): on the ground it looks like
  vanilla. Only `Show_Empty` (v18) would differ, and the user disliked it.
- **Military zombies**: the head did not blow off. `Biter_Military_wast` (skin `zombie_military`, data preset `military`,
  `zombie_data_custom_preset_military.scr`) has `min_head_hits_to_kill 2` (and `min_body_hits_to_kill 5`); the drop attack sends
  one GRAB_DESTROY_HEAD. FUN_180D26BF0 (622) hits the head mesh element (`GetMeshElemFromBoneID(model, 8)`) of the grabbed model
  (`grab+0x98`) with `FinisherFront_Item`, damage = max health (victim vt[0x148] = FUN_1805EA9D0, cached at `+0x1550`) × 100,
  flags 0x2000100; damage is not the limit. The skins have their `_No_Head` / `_Head_Smashed_In_Half` variants in
  `zombie_man_a.msh` (suffixes chosen by damage flags in FUN_18062AD90). `biter_very_heavy` (lv4/lv5 biters: police_heavy,
  military, rais_3/4 skins) has health_mul 22 but no head-hit minimum.
- **Two endings (`JumpAttackKill=1`, builder `--no-kill-version` = v20 data)**: the blunt family of the grab now plays Bad Blood's
  kill version (`*_victimdied`): player `fpp/tpp_unarmed_finishwins_jumpattackblunt` = `m_fpp_human_pvp_deathfromabove` 40-120
  (DL1's own file; land 40-90 with the hits at 9 and 32, release 90-120), GIVE_GRAB_DAMAGE at 8, GRAB_DESTROY_HEAD at 8 **and**
  32, GRAB_RELEASE 52, CAN_WALK 64, BB rumbles 9/32 and slow motion 31; AI `mz_/mzi_/w_/m_npc_deadly_finish_blunt` =
  `m_fpp_victim_pvp_deathfromabove_dlbg` 40-95, BB wound effects 9/34, fall / lay down 53, EVENT_GRAB_RELEASE 54. The cut family
  keeps the drop attack with the kick. The contact FUN_180DCBC50 gets the type from FUN_180DCCAA0 and passes it to the enemy
  (vt[0x2E8](enemy, 1, player, type) → anim graph `grab_type` deadly_finish / deadly_finish_blunt); the plugin hooks
  FUN_180DCCAA0 and, during the contact, returns 8 when the enemy's skin (`IModelObject::GetSkinName`) contains a `HeavySkins`
  entry (default `military`), else 7. Log: `enemy skin '...': Bad Blood's kill version, two hits (grab type 8, the weapon's 7)`
  and, per GRAB_DESTROY_HEAD, `skin 'X' -> 'Y'` (the skin turns into its head variant when the head goes).
- AI preset fields are RTTI `CRTTIFieldStringNativeScript` (getter/setter, FUN_1801765C0: `m_CustomDataPreset` 0xAF0,
  `m_AISkinName` 0xBC0, `m_VisRepresentationsPool` 0xE68): not read directly. HumanAI RTTI vtable 0x18151D1C0.

v21 test (2026-11-07): `firearm arm pose 1.00/0.00 held off during the Show` on every firearm Show. Skins seen: `zombie_robes`,
`zombie_police_heavy`, `zombie_worker`, `zombie_military`. On the military biter (type 8) the head was already gone at the
**first** GRAB_DESTROY_HEAD (skin `zombie_military_head_cut_1` at the second event; the skin change shows one event later): the
`min_head_hits_to_kill 2` explanation was wrong. The user wants the kill ending for two-handed weapons, not by enemy, and the
head at the second hit.

### v22 (2026-11-07)
- `JumpAttackKill=1`: grab type from the weapon in hand, EItemType (item+0x58 vtable 0x1C0) 0xF-0x11 (two-handed) → 8, kill
  version; other weapons → 7, the kick. Unknown weapon → the game's type. `HeavySkins` removed. The gate calls FUN_180DCCAA0
  on every frame of contact too: one log line per enemy and second (`weapon type 0x10 (two-handed), enemy skin '...'`).
- Kill version data: GIVE_GRAB_DAMAGE and GRAB_DESTROY_HEAD both at track frame 32 (second hit) only; the first hit is the
  animation, its rumble and wound effect.

v22 test (2026-11-07): only `stick2heavy` (EItemType 0xF) tried: every contact `gate 0, target 1`, grab type 8. The gate
FUN_180DC4900 refuses heavy weapons itself (`FUN_180DC1540() != 0xF`, the EItemType in hand, just before the last check
`player+0x26A8`); FUN_180DBE8C0 also refuses fists 0xA and knuckles 0xB. Other gate conditions: an item in hand 0 and none in
hand 1 (player vtable 0x798), item+0x58 vtable 0xD08 bit 4 clear, FUN_180DCCAA0 != -1, `player+0xC58`+0x38 == -1, in the
air with the skill (FUN_180DC64F0), cooldown `player+0x1380`+0x5C <= 0, no grab (`player+0xBB8`+0x10), stance or air
swing with the button down. The user also wants no swing before the move: the press (OnInput 0x9F -> FUN_180DC65F0) starts
the air swing (and the hold stance through FUN_180DC6D00) that the move only replaces at the contact.

### v23 (2026-11-07)
- `JumpAttackHeavy=1`: the gate's `jz` after `cmp eax,0xF` (0xDC4A8B, found by signature inside the gate) is patched to a
  2-byte nop, so heavy two-handed weapons pass like the others (grab type 8 = kill version with `JumpAttackKill`). Other
  callers of the gate (FUN_180DB9F70 target search, FUN_180DC65F0 / FUN_180DB3720 zombie-player branches, FUN_180DCC270,
  FUN_180D611E0, FUN_180DBED90) see the same change.
- `JumpAttackNoSwing=1` (needs `JumpAttackClick=1`): on an attack press in the air the hook marks the press first (the gate
  then opens as on the next frames), runs the game's jump target search FUN_180DC9B70 (what FUN_180DB9F70 does each frame
  while the gate is open: best enemy in `JumpAttackRange` -> ctrl+0xA0 handle, +0x144 position) and asks FUN_180DCC270
  (not the zombie player, in the air, gate open, position set, FUN_180DC6B30 valid: fall start >= 1.8 m above the target).
  True -> the press is not passed on: no swing, no hold stance, the move starts at the contact. False -> the press goes
  through as before and the swing plays. Log: `attack pressed in the air above an enemy: no swing...` or `... no enemy in
  reach below: normal swing`; the state lines now also give the item type and whether hand 1 holds an item.

v23 test (2026-11-07): heavy weapons and the click without swing work ("ça va"). Remaining: with a long two-handed weapon
the player is over the zombie's torso, so the shaft hits the head and the weapon's end the ground; the impact sounds like
a cutting weapon even with a club; firearm Shows have no sound; the user also mentions the sound echoing in buildings
(ambiguous, asked).

Findings (REA):
- Event value of a callback (i16 at +8 of the 12-byte event): Bad Blood's firearm Shows carry -1, like DL1's reload tracks
  (main track); the melee Shows carry 2 and are heard although the Show plays on the hand tracks only. Treated as "which
  track plays it"; not traced in code.
- GIVE_GRAB_DAMAGE of the jump attack, FUN_180D24EB0: grab type 7 hits mesh bone 3 with the item `JumpAttack_Item`
  (inventory_special.scr: DamageType_Cut, HeadCutProb 1), type 8 hits bone 8 (head) with the weapon in hand. Hit
  direction for 7 = fixed vector, for 8 = player vtable 0x748.
- The grab's state names (`<phase>_JumpAttack[Blunt]`) are built by FUN_180C722B0 and resolved through ResolveStateId
  (FUN_180C748D0), the function the plugin already hooks for the bow, so a name can be redirected per weapon.
- DL1's own jump attack sounds: `jump_attack_sharp_hit.wav` (stab, fpp_unarmed_begin_jumpattack) and
  `jump_attack_blunt.wav` (head crush, fpp_unarmed_begin_jumpattackblunt), playsound23d at the head; v11+ dropped them
  with the stab and played Bad Blood's `player_jump_attack_hunter_hit` at the contact.
- Where the game places the two bodies during the grab was not found (FUN_180ECCA60 grab start, GrabController vtable
  0x18172D1B0, SetWorldXform/SetWorldPosition callers near the grab code checked: none aligns them).

### v24 (2026-11-07, tested: see below)
- Firearm Show sounds: event value 2 (was -1). Long guns get Dying Light's own handling sound: rifles, SMGs, grenade
  launcher, railgun `m16_rack.wav`; semi-auto shotgun the pump; crossbow `crossbow_load_bolt_00.wav`; chainsaw none.
- Jump attack impact sounds by weapon: the begin tracks lose `hunter_hit`; the first-person finish tracks get DL1's
  sound at each weapon impact (kick version frame 8, kill version 9 and 32, event value 1): the kick family `sharp_hit`,
  the kill family `blunt`. Copies `fpp_unarmed_finishwins_jumpattack_sndblunt` and
  `fpp_unarmed_finishwins_jumpattackblunt_sndcut` carry the other sound. `JumpAttackSound=1`: hkJumpWeapon keeps the
  weapon's own type (7 / 8) and the family given; when they differ hkResolve tries `<name>_SndBlunt` / `_SndCut` for
  names ending in the family's JumpAttack[Blunt], falling back to the original when not found. Log: `impact sound: ...`.
- `JumpAttackPushBack=0.4` (experimental): in the two-hit ending (grab type 8), at the landing (grab phase change, seen
  by the camera code HoldPitch, so it needs JumpAttackCamera=1) the enemy is moved that far away horizontally with
  IControlObject::SetWorldPosition(enemy+0x18). Log: `landed, enemy moved ... distance a -> b`, and the camera lines now
  give the distance every 250 ms, which shows whether the game keeps it.

v24 test (2026-11-07, two-handed weapons 0xF / 0x10 only): the user wants the two hits to sound different, and the
push looked like it brought the zombie closer. Log: `distance 0.10 -> 0.10` at the push, then `distance 0.00` until the
end in all 5 moves: the direction (the line between two positions 0.1 m apart) meant nothing, and the game puts both
bodies back on the same spot (the grab start FUN_180D2F1D0 calls the enemy's vtable 0x508 with the player, then the
enemy stays on the player). The m16 Show (the pump shotgun's draw) moves the rifle into the player before its stand: the
m16 stand is `m_fpp_rifle_a_standpose`, while the semi-auto shotgun's is the pump's own idle (no complaint there).

### v25 (2026-11-07)
- Two-hit ending: the second hit (frame 32, the head blows off) adds DL1's ground pound impact
  (`playplayersound7(11, "ground_pound_hit_XX.wav", 1, 0, 2, 1, 2)`, the first call of
  `fpp_abilities_ground_pound_attack`'s callback; the builder checks it is there) to the weapon's own sound; the first hit
  keeps the weapon's sound alone. Both `fpp_unarmed_finishwins_jumpattackblunt` and its `_sndcut` copy.
- `fpp_m16_show` = the m16's own reload end (`m_fpp_rifle_a_reload_01` 67-95 @30, `fpp_m16_reloadfinish`'s range), which
  ends in its stand; `m16_rack.wav` at frame 0. The other long guns keep the shotgun draw.
- `JumpAttackPushBack` rewritten: from the landing until the grab ends (even after the camera is given back), every
  frame after AnimUpdate the enemy is put at the player's landing spot + push metres along the player's camera yaw at the
  landing (player+0x1174 = camera pitch offset - 4, from the look setter FUN_180BA1C00), reached in 0.25 s, height kept
  (`IControlObject::GetWorldPosition` / `SetWorldPosition` on enemy+0x18). Log: `landed, enemy held ...`, then
  `push d m: enemy x z -> x z (now x z), player x z, distance` for the first 3 frames and every 250 ms: "enemy" (before)
  shows whether the game puts it back each frame, "now" whether the write is read back, "player" whether the player
  follows the enemy, and `grab over, enemy let go ... m` at the end.

v25 test (2026-11-07): m16 Show worse than v24; fists/knuckles Show silent; push not visible; the user later (2026-11-08)
chose the ending by damage type (cutting = kick, blunt = two hits: `JumpAttackKill=0`), heavy weapons back to the game
(`JumpAttackHeavy=0`) and no slow motion in the move (both `activateslowmo` callbacks), all to do after the v25 points.
- Push log: every frame during the grab the "before" position is exactly the player's (`enemy 302.44 638.44 ... player
  302.44 638.44`); the write is read back, the player does not follow, and after the grab the enemy stays where it was put.
  So the game snaps the enemy onto the player once per frame and the write never shows. Not found yet: the code doing it.
  Grab start FUN_180D2F1D0 calls the enemy's vt 0x508 = FUN_180EF4DC0 (stores the grabber handle at AI+0x1C8/+0x1D0 and
  calls vt 0x520, an empty stub) and FUN_180BACA30 (player/enemy collision ignore pair), none of which places the body.
- `activateslowmo(a, b, c)` (AnimActionActivateSlowMo, FUN_180B58180 -> FUN_180BCF2D0): player+0x17E0 = 1 and a,b,c written
  into slow-motion preset 5 (DAT_181BA91F0, 7 floats per mode); manager level+0x1028 (FUN_180B64F10 / FUN_180B663C0):
  delay, blend-in b, hold a-b-c, blend-out c, so a = total duration. The strength is the preset's: level timer speed 0.1
  (`ILevel::TimerSetSpeedUp`), the whole world. Mode 5 skips the 3 s cooldown. Bad Blood's pounce (0.6, 0.2, 0.4) = no hold.

### v26 (2026-11-08; data only, plugin unchanged)
- `fpp_m16_show` back to v24's shotgun draw + `m16_rack.wav` (DL1 has no rifle draw: stand, reload, shots, hits only).
- Fists Show: `Speech_Fist_Show_XX.wav` is not in DL1 (silent in v25), so frame 0 plays DL1's `clothes_throw_ready.wav`
  (replaced in v27 before any test).

### v27 (2026-11-08; data + ini, plugin unchanged)
- Fists Show: Bad Blood's knuckle crack, `PlaySound23D(SpecialSound, "m_fpp_fists_show.wav", 1, 3, "head", 1, [0,0,0], 0)`
  at frame 1, value 2. DL1's anim banks never name it but the sound is in `DW\Data\all_in_maps_2.csb` (csb files keep the
  names in clear without `.wav`, e.g. `m16_rack` in all_in_maps_persistant.csb: grep them before calling a sound missing).
- No slow motion in the drop attack: Bad Blood's two `activateslowmo` callbacks (pounce index 2, land_victimdied index 1)
  are no longer copied; the speech and the rumbles stay.
- ini: `JumpAttackKill=0` (the game's own grab type: cutting weapon 7 = the kick, blunt 8 = two hits; hkJumpWeapon is not
  installed), `JumpAttackHeavy=0` (heavy two-handed weapons refused as in the game), `JumpAttackPushBack=0`.
- Slowing only the fatal hit's animation (player + zombie, not the world): no speed event exists in the data
  (`animeventdata.scr`); it would need the plugin to scale both tracks' playback (hand track nodes have a speed field, see
  above, the main and AI tracks were not looked at). Not done.

### v28 (2026-11-08; plugin + ini, data unchanged): Bad Blood's parry against Rais's men
RE with REA/Ghidra on both gamedlls. **Bad Blood** (class `PlayerGrabAttackController`, vtable 0x17B1860, player+0xC50,
player controller id 0x21; it also runs BB's PvP jump attack):
- Fields: +0x70 time in phase, +0x74 phase length, +0x78 cooldown, +0x7C guard time left, +0x80 phase (1 Activation,
  2 Loop, 3 Recovery, 4 Hit), +0x88 type (1 Clash, 2 Nagewaza, 3 Shield), +0x30/+0x38 attacker.
- State name FUN_180C43640: `PVPParry_<type>_<phase>`, resolved with the weapon prefix (stick2close / stick2heavy have their
  own Clash tracks, the rest the generic ones). All these tracks are in DL1's `anims_player` since v18.
- Input FUN_180C45580: `i_dlbg_parry_enabled`, cooldown over (it only runs in phase 0), stamina not empty, no grab, melee
  idle, no firearm, `_ACTION_PARRY` (Q / LB) -> phase 1. Type FUN_180C44DB0: Shield if the inventory holds ItemType 0x34
  (`Parry_Shield`, BB only), Clash if a weapon is in hand and its EItemType is not 0xC (knife), else Nagewaza.
- Update FUN_180C44EE0: Activation -> Loop at the end of its animation, Loop -> Recovery when `f_dlbg_parry_min_time`
  (0.8 s after the press) runs out (a tap, not a hold), Recovery sets `f_dlbg_parry_cooldown` (0.5 s); Recovery / Hit ->
  phase 0 at their end.
- Check FUN_180C44A70 (only in Loop): attacker vtable 0x690 (IsPlayer), not grabbing, damage flag 0x10 clear, <= 3 m,
  damage type != KICK and in mask 0x4F002 (CUT, PUNCH1-3, PUNCH_KO, BLUNT), <= `f_dlbg_parry_angle_max` 60 deg.
- Attacker side FUN_180D59F60 (a player's melee hit): only if the TARGET is a player (vtable 0x690; AI = 0x698 skips it).
  Parried: damage 0, flags |= 0x80000000, attacker loses stamina (`f_dlbg_parry_stamina_drain_Clash` 0.5, Shield 0.75,
  shield also bleeds), Nagewaza starts PvP grab type 4 "Parry" (throw), the others give the attacker hit reaction 0xC
  `ParryHit` (`FPP_*_TakeDamageParryHit`). Victim side FUN_180C44350 (from PlayerDI TakeDamage FUN_180CEEE00): flag bit 31
  -> phase 4 Hit (`sharp_metal`, `ActivateSlowMo(0.3, 0, 0.2)`). An unparryable hit during phases 2-4 (KICK, or an AI)
  gives reaction 0xB `ParryCounter` (guard broken) and the damage. **AI hits are never parried in Bad Blood.**
- Reaction names FUN_18037C2B0: 7 ShieldCounter, 0xB ParryCounter, 0xC ParryHit. Damage types (same enum in both games,
  DL1 FUN at 0x2A5A00): 1 CUT, 2 BULLET, 0xC-0xE PUNCH1-3, 0xF PUNCH_KO, 0x12 BLUNT, 0x14 PUSH, 0x20 PUNCH_BLOCKED, 0x23 KICK.

**Dying Light** has none of it. Player TakeDamage = PlayerDI vtable(this+0x18) slot 0x88 = **FUN_180BA56D0**
(this = player+0x18). SDamageInfo: +0x08 attacker IGSObject (object+0x28), +0x10 victim, +0x18 damage, +0x20 hit point,
+0x2C direction, +0x38 mesh element, +0x3C type, +0x54 flags, size ~0xA8, no owned memory (copy FUN_1802CF5F0). Its own
early returns cancel a hit. Its reflect block (0xBA6DAA) does `__RTDynamicCast(attacker, IGSObject, HumanAI)` (thunk
0x134EC60, type descriptors 0x1BB1AE8 / 0x1BB31B8), copies the hit, sets attacker = player+0x28 and calls
GiveDamage **FUN_180BA96C0**(player, human, copy, 0.0, 0, -1). Player facing: vtable 0xB8. DL1's shield blocks natively
(`FPP_Shield_TakeDamage0-2`, `SHIELD_BLOCK_HIT` 615), not reused.

Plugin (`[Parry]` in the ini, `Parry=0` by default since it changes gameplay; the user's ini has 1 and `ParryKey=X`, Q
being DL1's survivor sense): ParryUpdate (each FPP AnimUpdate, before the Show code) plays the phases like a Show
(`PlayParryState`: resolver, hand tracks, plus the main track through the action-state branch when `ParryMainTrack=1`,
because the tracks' sound and slow-mo events have value 1 = main track, see v24). Refused during a cooldown, a Show or
weapon switch, a game action, 0.6 s after an attack press (no melee-state check was ported), or with an item outside
`ParryPrefixes`. Type: knife (EItemType 0xC), fists or bare hands -> Nagewaza, other melee -> Clash; the Hit is always
`PVPParry_Clash_Hit` (Bad Blood has no Nagewaza Hit). hkTakeDamage: during the Loop, a hit from a HumanAI of a melee type
within `ParryRange` / `ParryAngle` (flat) is not passed on; the next frame plays Hit; with `ParryStagger=1` the man gets
the reflect block's call with type KICK, `ParryKickDamage` (1.0), the direction reversed and his chest element.
Zombie hits go through (logged). Attack presses are dropped while a phase plays. Log lines start with `[Parry]`.
Open: whether `PVPParry_*` move the camera on the main track, whether DL1's humans really recoil from a 1-damage KICK,
the Nagewaza guard with bare hands / knife (no throw follows).
v28 test (2026-11-08): the guard works on X; three parries of a man's BLUNT swing (1.6 m, 2-8 deg), each followed by
the kick. The user wants the parried man's step-back.

### v29 (2026-11-08; plugin + data + ini): the parried man's step-back
**The animation.** Bad Blood plays reaction 0xC `ParryHit` on the attacker a parry stops: `TPP_Unarmed_TakeDamageParryHit`
(`m_tpp_block_parry_reaction_dlbg` 0-55 at 27 fps, about 2 s) + `_Rest` (55-60), no events, a full-body man-skeleton
animation (its third-person player body; `TPP_Stick_TakeDamageParryCounter` reuses it, the parrier's is
`TPP_PVPParry_Clash_Hit` = `m_tpp_block_parry_dlbg`, guard broken `m_tpp_parry_break_dlbg`). It is in `anims_player`
/ `anims_player_man_all` since v18, not in the human banks. Bad Blood has no AI version.

**How Rais's men pick a hit reaction (DL1, REA/Ghidra).** Data, per preset: `Data("hit_reaction:<pose>:<type>:<item>:
<damage>:<attacker side>:<body part>:<direction>:<severity>", -2, "<track>", -1, 1)` in `data\ai\human\*.scr` (the
key schema FUN_18065B280; `<damage>` is the damage type's lower-case name, FUN_1802A5A00: `kick` = 0x23, `light` 0x26,
`other_hit` 0x28...; types: 0 none, 1 pain, 2 parallel, 3 counter_attack, 4 react_on_block (unused), 5
counter_attack_from_stand, 6 counter_push, 7 counter_combo, 8 counter_berserk, 9 counter_360, 10 humanity, 11
confused, 12 counter_grab, 13-17 react_on_tackle / wrestle_kick / ground_pound / slide / charge, 18 in_dodge_reaction).
Each human preset carries its own list (NR's loose `DW\Data\ai\human\*.scr` override several), so a data-only change
would touch every preset. Code: `HitReactionModule` (AI module 15, vtable 0x181455B98, fields +0x7C direction, +0x80
body part, +0x84 damage type, +0x88 attacker side, +0x8C severity, +0x90 type, +0x40 the AI; ToString FUN_1802A7420).
Its update FUN_1802A6F20 calls **FUN_1802A7E20**(module, type, damage, side, part, dir, severity) -> entry (attractor
data, then the preset's, then the human_data tables, each through FUN_180643CD0; PUNCH1-3/KO count as BLUNT, legs
parts as legs) and plays it with FUN_180173770(slot, entry, 1, -1, -1.0, 0) (call returning at 0x2A707A, slot state
0), then asks again each frame while it plays (return 0x2A717F, state 3). The reaction-type probes (FUN_18067718E...,
FUN_180676FA2, FUN_1810DE6DC) call the same lookup. FUN_1802A6D70 sets type 2 "parallel" when the man is busy (e.g.
attacking): the reaction plays over the attack. Entry = { u32 pick, i32 mode (<0 in turn, else random), sub** subs, u32
count, u32 capacity }; sub = 0x50 bytes (ctor FUN_18021F3D0): vtables +0x00/+0x08, +0x10/+0x14 -2.0 (timings from the
animation), +0x18 events read (FUN_18021FA40, with the AI's anim bind; it adds VIS_EVENT_STOPANIM 1100 if missing),
+0x1C -1 (body variant, compared with AI+0xA7C), +0x28 EngineStr track name (looked up in the AI's bank when played),
+0x38/+0x40/+0x44 events, +0x48 1. HumanAI: IModelObject at +0, IGSObject at +0x28 (RTTI), so module+0x40 is the
man `__RTDynamicCast` returns in hkTakeDamage. Melee fighter attacks turn reactions off between frames 23 and 38 and
back on at 38, the frame that applies their damage (`M_MELEE_FIGHTER_A_attack_Left_01`).

**Data.** `build_equip_rpack.py` step 2d (`--no-parry-reaction` to skip): track `m_npc_takedamageparryhit` in
`anims_man_all` and `anims_hellraid_all` = `m_tpp_block_parry_reaction_dlbg` 0-60 at 27 fps, blend 0.15, record words
from `m_melee_fighter_a_hitreaction_kick_medium_01`; events: frame 0 IK on + both feet lifted (as DL1's kick reaction),
kick and dodge off; frame 55 (end of Bad Blood's Hit part) feet down, kick and dodge on, VIS_EVENT_STOPANIM. Damage
and reactions stay on (the opening is for a counter-attack). Verified in the installed rpack (7050 resources).

**Plugin.** `ParryReaction=1` (default, needs `ParryStagger=1`), `ParryReactionTrack`. Hook on FUN_1802A7E20
(signature of its prologue; the two calls by `8B 45 7C 89 44 24 28 8B 85 80 00 00 00 89 44 24 20 E8` + `48 8B CE` /
`48 8B CD`). ParryKick marks the man before GiveDamage. At the start call (return address check) for that man within
1.5 s: entry built once from the first vanilla entry's sub (copy, then the fields above reset, name = the track), the
man's bank checked (`IModelObject::GetAnimBind` export + vtable 0x148 = sentinel?), type forced to 1 pain, the plugin's
entry returned; then returned at the per-frame call for 4 s or until another reaction starts. Log: `the man's hit
reaction starts +N ms after the kick (<type>, damage ..., entry ...): m_npc_takedamageparryhit`, or why not (`no
vanilla entry`, `not in this man's animation bank`, `started no hit reaction`).
Open: whether the kick starts a reaction at all mid-attack, the blend from the attack, the man's facing / root motion,
whether 2 s is too long against Rais's men.

### v30 (2026-11-09; plugin + ini): the man steps back
v29 in-game: the substitution works (log `counter_attack ... : m_npc_takedamageparryhit` on every parry) but the man
stands still and waves his arms: Bad Blood's m_tpp_block_parry_reaction_dlbg is a player TPP animation (80-bone
skeleton, ANM2 flags 0x170 vs 0x140 for NPC tracks; BB players are moved by code), no step back.
`ParryReactionTrack` is now a comma-separated list (up to 6, one picked at random per reaction, only among the tracks
that man's bank has), default `m_melee_fighter_a_hitreaction_kick_hard_01`: Dying Light's own reaction of Rais's men to
a strong kick (anims_man_all and anims_hellraid_all, frames 16-132 @60, alternating foot LAND/LIFT events from frame 20
to 66 = steps back, STOPANIM at 76 = ~1 s, REACT_ON_HIT disabled 4-45, TAKE_DAMAGE 60/59, KICK/DODGE re-enabled 62-65).
One 0x50 sub per name (each keeps its own events cache), `s_reactSubs[0]` points to the pick.
Player camera shake, investigated with REA, not done: no anim event for it; `act_PlayerCameraShake` (game script
action, fields m_BlastDamage / m_BlastSource) and `EarthQuakeArea` (m_Light/Medium/StrongShakeMaxVal) only have engine
methods in their vtables; player variable `OnHitCameraShakeFactor` (index 0x66, name switch FUN_180C59290) has no
direct reader; engine exports only `IBaseCamera::SetShakeable`. The jolt felt when the player is hit comes from the FPP
`*_takedamage*` animations (camera bone on the main track). Clash_Hit already carries sharp_metal + ActivateSlowMo(0.3,
0, 0.2) at frame 7.

### v31 (2026-11-09; plugin + data + ini): camera jolt, no slow-motion, diagnostics
v30 in-game: the user saw no camera shake, does not want the slow-motion, and reports a bug: "whatever way Rais's man
attacks, I push him to one side, even without parrying". The log of that session has a single PARRIED line, so the
push is not the parry code. The data does not touch human attack tracks (anims_man_all diff vs vanilla: +87 tracks,
none a human melee reaction, 22 changed = jump attack / deadly finish); unresolved.
**Data** (`build_equip_rpack.py` step 2e): ActivateSlowMo dropped from the `*pvpparry_clash_hit` tracks
(`--parry-slowmo` keeps it); new tracks `fpp_pvpparry_clash_hitcam` (m_fpp_baseball_takedamagecolided_01, record of
fpp_stick2close_takedamagecollision, 0-30 at 30 fps) and `fpp_stick2heavy_pvpparry_clash_hitcam`
(m_fpp_stick2heavy_takedamagecolided_01) in anims_player / anims_player_man_all, one event: Clash_Hit's sharp_metal
at frame 1 (`--no-parry-camera` skips them).
**Plugin.** `ParryCamera=1`: on PARRY_HIT, "PVPParry_Clash_HitCam" is resolved (prefix fallback of the resolver) and
`BeginShow` writes it instead of the Show id into the action state, so the main track (camera bone) plays the jolt while
`ApplyHandShow` keeps Clash_Hit on both arm tracks (`s_showMainOwn` / `s_showMainId`). `ParryDebugLog=1`: `[Diag]`
lines for human hits on the player outside the guard and for every AI hit reaction start (type, damage, side, part,
dir, severity, first 3 track names of the entry), 300 lines max.

### v32 (2026-11-09; plugin + data + ini): sounds by weapon, clean parry kick
- Weapon kind (plugin `WeaponCuts`): as FUN_180DCCAA0 decides it, item component (item+0x58) vtable 0xD08 flags
  (0x10 cutting, 8 blunt), else vtable 0x988 damage type (0x12 blunt, 1 cut).
- Draw: a cutting weapon resolves "<AnimName>Cut" first; data step 2e clones `fpp_stick2close_show` /
  `fpp_stick_show` as `...showcut` with weapon_knife_show.wav instead of weapon_2h_show / weapon_1h_show (katana and
  machete no longer sound like a bat).
- Parry hit: a blunt weapon resolves "PVPParry_Clash_HitCamBlunt" first (clones of the HitCam tracks with DL1's
  zombie_attack_door_wood_hit_heavy_xx.wav instead of sharp_metal).
- `ParryKickClean=1`: the kick's damage copy has +0x10 (the second object of SDamageInfo, copied by FUN_1802CF5F0
  next to the attacker +0x08) set to the player too; the log writes the RTTI class of the original +0x08 / +0x10, to
  confirm it is the man's weapon (slicing sound and blood on the parry).
- `[Diag]` hook on GiveDamage FUN_180BA96C0: every damage the player gives to a HumanAI, type, amount, +0x10 class and
  the calling RVA (to find what throws Rais's man aside with stick2close weapons).

### v33 (2026-11-09; plugin + data + ini): sounds back, two-handed parry hit
- v32's ShowCut (weapon_knife_show on katana draw: rejected by the user) and HitCamBlunt (zombie door wood knock) are
  removed from the data; the draw no longer looks for "<AnimName>Cut". The plugin still asks for
  "PVPParry_Clash_HitCamBlunt" first with a blunt weapon (falls back to HitCam): a sound the user picks can be added
  with `clone_resound` in step 2e.
- Sound candidates for the blunt parry, extracted to `sons_candidats\*.fsb` (DW\Data\all_in_maps_*.csb: table of
  88-byte entries {u32, u32 index, u32, char name[64], u32 offset, u32 size} - the name comes BEFORE its offset - each pointing at one FSB5 (Vorbis, mode 15) per sound). All 5119 sounds (music excepted): `sons_tous\<bank>\`, list `sons_tous\liste_des_sons.txt`, script `re_scripts\extract_sounds.py`:
  npc_fighter_block_00-02, blunt_metal_00-03, blunt_wood_00-02, baseball_wood_collision_ground_00,
  player_parry_reaction, charge_attack_blunt_00, hit_moka_weapon_00, zombie_attack_door_wood_hit_heavy_00,
  sharp_heavy_wood_00, sharp_metal_00 (current). Anim events name them "<name minus _NN>_xx.wav" for a random pick.
- `ParryHitTwoHanded` (default 2h): with stick2close the Hit resolves "PVPParry_Clash_Hit<value>" first:
  `fpp_stick2close_pvpparry_clash_hit2h` (m_fpp_block_parry_2h_dlbg 0-40 at 60 fps, stick2heavy's) or `..._hitfull`
  (m_fpp_stick2close_clash_attacker 0-40 at 30 fps; Bad Blood plays 20-40 of its 101 frames), both with sharp_metal.

### v34 (2026-11-11; plugin + data + ini comment): death from above sounds
- The user's sounds, from CapCut mock-ups over game captures (`a local folder`: kick sfx, player kick variant
  1/2/3, smash sfx, player smash variant 1/2/3). Each sound was identified by normalized cross-correlation of the video's
  audio with every game sound (`sounds\sons_tous_wav`, `sounds\sons_voix_en_wav`), and placed by aligning the video on
  the animation (30 fps both; first hit of the smash at video frame 20 = finish frame 9: video frame v = begin frame v-1,
  finish frame v-11). Table in the builder: `DFA_SFX`, `DFA_VOICES`.
- Kick variant 2's first line (~0.28 s into the video) matches no game sound: left out (only Speech_Attack_04 at 34).
- Bad Blood's pounce speech (Speech_Attack_Heavy_Charge_XX), Dying Light's jump_attack_* and the ground pound impact
  are gone from the first-person tracks (kept as the fallback impact of "_V<n>" when the weapon family has no copy).
- Weapon impacts by sound family (`DFA_FAMILIES`, 23 player melee families): kick frame 8 = hit_head_<f>_XX (or
  hit_<f>_XX); smash frames 9 / 32 = hit_<f>_XX then hit_head_<f>_XX, or hit_<f>_00 then the last hit_<f>_NN.
- Data: per first-person begin/finish track, copies `_v1`..`_v3` and (finish) `_v<n>_<family>`: 150 per bank.
- Plugin RE (REA): the inventory parser FUN_18073FA80 stores AiHitSound at params +0x228 (FUN_1807062B0: interned
  lower-case {char*, u32 len}); the item component +0x58 (vtable 0x181562890) returns it at slot 0xA70
  (`mov rax,[rcx+0x228]; ret`, checked by bytes before the call), damage type at 0x988 (+0x2BE). FUN_180741E10 preloads
  empty_/hit_/hit_head_/hit_slomo_<family>_XX.wav for the item. At the contact (hkJumpWeapon, now hooked also with
  JumpAttackKill=0, which then keeps the game's ending) the plugin draws the voice (1-3) and reads the family; the
  ResolveStateId hook tries "<name>_V<n>_<family>", then "<name>_V<n>". Log: `sounds: voice variant N, weapon sound
  family '...'` and `sounds: '<state>'`.
- Test 1 (2026-11-11): voices OK (variants 1-3 drawn), family always '?': the item was asked from the weapon manager
  path (ActiveItem) with the controller's player object. Fixed: player vtable 0x798 (hand 0, else 1), as the game's
  jump attack check; the log line now says why when the family stays '?'.
- Test 2: "item component has no AiHitSound getter": item+0x58 is an ItemDescWithContext (RTTI, vtable 0x181563750),
  whose slots forward to the ItemDesc at +8 (`mov rcx,[rcx+8]; mov rax,[rcx]; jmp [rax+0xA70]`). The plugin follows
  that forwarder (up to 4 levels) before checking the getter (ItemDescMelee 0x181559BE0, ItemDescWeapon...).
- Test 3 (2026-11-12): same message, the forwarder's jmp has a REX.W prefix (`48 FF A0 70 0A 00 00`, read from
  the DLL at 0x180749660), which the byte pattern lacked; both forms accepted now. The user gave the weapon hit
  times from the mock-ups: smash video 0:18 and 1:12 -> finish frames 7 and 31 (`DFA_SMASH_HITS`), kick 0:19 ->
  frame 8 (unchanged). Damage frames unchanged.

### v35 (2026-11-12; data + plugin + ini comment)
- Bad Blood's two-handed heavy swings removed from `BB_TRACKS` at the user's request (normal rl/ud, charged ch_*,
  idle_rest): Dying Light's own tracks (all present in vanilla) play again. The heavy ground pound (gp) stays BB's.
- Knife / dagger parry: Clash guard (one-handed `fpp_pvpparry_clash_*`, weapon visible) instead of Bad Blood's
  Nagewaza (unarmed grab attempt, hands only). Bad Blood has no knife-specific parry track in any bank.
- `ParryNoSprint` (default 1, [Parry]): no sprint during the parry phases, walking only. Reuses the mission
  scripts' `BlockJumpAndSprint` (node vtable 0x1816E62F0, setter FUN_180B20EC0): byte +0x2F00 of the local player
  `[[[G+0x540]+0xB8]+0x58]` (G = global RVA 0x1C16348, found from the setter's bytes). The sprint check
  FUN_180D4A8C0 (reads action 0x11 `_ACTION_SPRINT`, ids stored as {ptr, len, len, id} by FUN_18006F840) and
  FUN_180D4E960 refuse while it is non-zero; it also blocks the jump. ParryUpdate raises it while a phase plays and
  restores the previous value after. Log: `sprint and jump blocked during the parry`, `sprint allowed again`.
- `ParryNoHandIK` (default 1, [Parry], **confirmed in game by the user, 2026-11-12**; replaces the `ParryHandIK` of tests 1-4, removed): while a
  parry phase plays, the game's own left-hand IK is left out. The player's first-person Vis has a virtual
  FUN_180C81190(vis, hand), called every frame per hand: for hand 1 it takes the body's "L_HandHolder", the item model
  `*(vis+0x1020)` and that mesh's element "HolderL" (hand 0: "R_HandHolder", `*(vis+0x1028)`, "Holder"); if the mesh
  has the element and the gate FUN_180C80CA0 passes, it moves the arm (FUN_18113DD40, bone ids from `[vis+0x70]`
  +0x1AC/+0x1F4/+0x284) so that the hand's holder point lands on it. Weight `vis+0x1708+hand*12` (target +4, speed
  +8, smoothed by FUN_180139840). Dying Light's own two-handed animations already hold that point (0.006 m off in
  the stand pose); Bad Blood's guard holds the weapon elsewhere, so the IK drags the arm 6-8 cm and the hand closes
  on air. Only meshes with "HolderL" are concerned: `wn_axe_b` (tribal axe, ZZ2Patch_Melee_AxeBigBPhosphor) has it,
  `wn_hammer_big_b` (bulava, Melee_BigHammerB*) names it `holder_l`, so its guard always looked right. The hook
  zeroes the three floats and skips the original for hand 1 during a parry phase. Log:
  `the game's left-hand IK (HolderL) is off for this guard (its weight was X)`. Bad Blood has the same function
  (string "HolderL" xref RVA 0xD6BB41).
  - Tests 1-4 (plugin IK of the left hand towards the shaft, hook on FUN_180C62CC0 + FUN_1810B7D80) were the wrong
    way round: they added the very correction that breaks the pose (the bulava went wrong too). Mesh measurements
    (rpack type 16: node table at the pointer of header +8, 0xD0 bytes per node = 3x4 local matrix, bbox at +0x60,
    name pointer +0x78 (offset + 1), index / parent int16 at +0xC4; vertices = half-float xyz + 1.0, or float xyz in
    older meshes) show both weapons have the same holder frame (10.8 degrees around X) and a straight shaft through
    it; the in-hand mesh is `InventoryMeshHq` (weapons_PC.rpack `*_hq`), with the same nodes.
- Investigated, not changed:
  - Fastmag Six Shooter draw: it uses `m_fpp_pistol_equip_dlbg` (80 bones), which lacks 24 of the revolver rig's
    bones (cylinder, reload bullets...; the mesh nodes are bone_cylinder, bone_reload_hammer, holder_bullet,
    full_bullet...), so those stay at their bind pose during the draw. Dropped by the user.
  - Heavy two-handed weapons, hand off the shaft in Bad Blood's guard: see `ParryNoHandIK` above (the earlier
    conclusion "holderl is only used by the AI Vis" missed the player's lookup, whose string is "HolderL").

### v44-v47 (2026-11-30 .. 2026-12-02; plugin + ini): key fallback, bare-hand grapple
- v44, key fallback: `InstallModData` returns whether the Parry / Inspect weapon keys are in the controls menu
  (`InstallBindings=0` now only checks). If they are not (pak patch failed, e.g. "error 5"), `ParryKey=GAME` becomes
  `X` and the new `[General] InspectKey=GAME` becomes `Y`, both read with GetAsyncKeyState (log: `Keys  no ... key in
  the menu`). The installer clears read-only flags, retries the file replace and logs the failing step.
- v45, shove: with bare hands a parried enemy (Rais's man, or an ordinary zombie whose bank has one of
  `ParryShoveTracks`, not a shot) is shoved: Crane plays `Fpp_Unarmed_FastFinishWins_Break_Grab`, the enemy a
  grab-counter / heavy hit reaction. Zombies are found from the damage's IGSObject by RTTI (complete object).
- v46, pressing `_ACTION_EXECUTE_NAGEWAZA` (0x79) through the player's OnInput does nothing: the game polls it.
- v47, the game's Grapple: FUN_180BD3800 reads GetActionValue(0x79) >= 0.8 plus a move action (forward -> grab type
  14, back 13, right 15, left 16), keeps the type at player+0x2BEC for 0.25 s; FUN_180B95E60 then calls
  FUN_180BE4CE0(player, enemy, type) = `enemy->vt[0x2E8](enemy, 1, player, type)` + stamina cost. The bare-hand parry
  now calls it with a side throw (15/16, side from the cross product of Crane's facing and the direction to the
  enemy); if the game refuses, the v45 shove. `ParryGrapple=1` (on). Log: `grapple (grab type 15 right ...): started`.
- Unverified in game: v47 (which side is "left"), the metal sound heard on the v45 shove, and human enemies picking a
  zombie track from `ParryShoveTracks` (human banks also hold zombie tracks).

### v39 (2026-11-24; plugin + data + ini): weapon inspect
- `Inspect=1` ([General]): pressing the key of the weapon already in hand again plays `Fpp_<AnimPrefix>_Inspect`. The
  slot keys' input cases (gamedll 0xB98976.., `mov edx,<slot>` / `call SetWeaponSlot`) call SetWeaponSlot without
  checking the current slot; the hook takes `newSlot == prevSlot` as the press. Ignored while a switch, a Show, an
  inspect or the guard plays. It plays like the Show (hand tracks, firearm arm pose off, ShowNoHandIK), up to 6 s;
  a weapon input (attack, aim) ends it at once instead of being blocked. Log: `[Inspect] slot N pressed again`.
- Data: Bad Blood's `FPP_*_BodyLoot_Mod_Upgrade_weapon_preview` animations (m_fpp_unarmed.scr), cut at their
  END_ANIMATION: knife (`m_fpp_knife_mod_examine_dlbg` 30-115, its `empty_knife_00.wav` at 7 and 46), stick2close and
  stick2heavy/gnome (`*_mod_examine` 30-115), pistols (`m_fpp_pistol_examine_dlbg` 0-120), shotguns, rifles, SMGs and
  crossbow (`m_fpp_shotgun_examine_dlbg` 0-115), bow (`m_fpp_bow_mod_examine_dlbg` 30-150), fists
  (`m_fpp_fists_examine_dlbg` 0-85, the knuckle crack: its own examine sound is not in DL1). One-handed weapons
  (`stick`) have none in Bad Blood: the knife's stands in. Chainsaw and shield: none.
- v39b (user's test): one-handed weapons do have one: Bad Blood has no `FPP_Stick_*` preview, its resolver falls back
  to `FPP_Unarmed_BodyLoot_Mod_Upgrade_weapon_preview` = `m_fpp_loot_apply_mod` 60-120 (blend 0.3). The fists' hand
  clap was missing: `m_fpp_fists_examine` is only in Bad Blood's `all_in_maps_2.csb`. New `data/add_bb_sounds.py`
  copies it into DL1's `all_in_maps_2.csb` (backup `.equip_anim_backup`, `--restore`). Bank layout (both games):
  0x40 zero bytes; at 0x40 u32 first entry (0x4C), u32 count, u32 version 2; 88-byte entries {name[64], data offset,
  size, channels?, samples, ms, flag}; then the FSB5 blobs. No hash or sorted index: one more entry, every data
  offset + 88, the blob at the end. The fists' inspect plays it at frame 1 (Bad Blood's exact callback, value 2).
- Unverified: whether the mouse wheel users get it (wheel = next/prev, never the same slot), the game's own reaction
  to the same-slot call.

### v38 (2026-11-24, **confirmed in game**; data): the kicked enemy keeps its speed
- v37 test: the body stopped dead where the track ended (no throw). Its fall came one frame before its release, while
  the grab still held it: a ragdoll starts with the speed of the latest animation move (`StartSpeedFromAnimMul`,
  ragdollbehaviors.def, default 1.0), zero there.
- Now the enemy's release is at 33 (2 frames after the player's, as in v36), it moves alone with the push for 5 frames,
  and falls at 38 (`DROP_KICK_VICTIM_END = 9`, track 40-80). Unverified: the speed carried into the ragdoll; those 5
  frames of push still ignore walls (a short distance).

### v37 (2026-11-24; data): death from above kick through walls, second try
- v36 test: voices, smash 3, hands (death from above, crossbow) confirmed; the kick still sends the enemy through
  walls. The release at frame 31 changed nothing: once let go the enemy kept playing the push (moved by the
  animation, no collision).
- `DROP_KICK_VICTIM_END = 4`: the kick version's victim track (`*_deadly_finish`, Bad Blood frames 40-98) now ends at
  40 + 31 + 4 = 75, so its fall (`EVENT_FORCE_FALL`, last frame - 1) and release (last frame) come right after the
  kick: the ragdoll takes over during the push. Unverified: whether the ragdoll keeps the push's speed (flies back
  into the wall) or drops on the spot.

### v36 (2026-11-12; plugin + data + ini): the user's to-do list
- Kick voices ("player kick variant 1/2/3" for the user): v34 drew the variant at the contact, after the fall track
  (`Begin_JumpAttack`, which has its own voice lines) had already been resolved with the previous move's variant, and
  drew it at random. The variant is now chosen when the move's first state is resolved (the fall, or a finish more
  than 4 s after the last pick) and rotates: kick 1 -> 2 -> 3, smash (`...Blunt`) 1 -> 2. Log: `sounds: kick voice
  variant N (of 3, in turn)`.
- "Player smash variant 3" removed at the user's request: the plugin never picks it (its data copies stay, unused).
- `JumpAttackNoHandIK` (default 1, [General]): the game's left-hand IK (see `ParryNoHandIK`) is left out during the
  death from above. Its gate FUN_180C80CA0 keeps it during a grab only when FUN_180BCD080 returns item type 0xF, so
  heavy two-handed weapons with "HolderL" had their left hand pulled off Bad Blood's pose. Window: from each resolve of
  a `...JumpAttack[Blunt]` state on the first-person controller, 1.5 s (fall) / 2.7 s (finish).
- `ShowNoHandIK` (default `crossbow`, [General], list of AnimPrefix): the same IK is left out while those weapons'
  Show plays. `wn_crossbow_f` and `dlc_wn_crossbow_a(_upgrade_a)` have "holderl"; the crossbow draw is Bad Blood's
  shotgun draw (`m_fpp_shotgun_pa_equip_dlbg`), which holds the weapon elsewhere, so the hand went through the
  crossbow until the Show ended and the IK pose came back. The bows' holderl sits on the holder (0 m).
- The hand IK hook is now installed whenever one of the three options is on (it was inside the Parry setup). Log at
  start: `NoHandIK the game's hand IK (RVA ...) off during: ...`; per use: `the game's left-hand IK (HolderL) is off
  for this guard / death from above / Show (its weight was X)`. A weight of 0.00 means the IK was not the cause.
- Death from above kick through walls (data, `DROP_KICK_RELEASE_FRAME = 31`): the grab holds the enemy on the player
  every frame, so the victim animation's push ignored walls. The kick version (`finish_player`) now sends
  `GRAB_RELEASE` at track frame 31 (was 55), right after the kick (30), and the enemy's `EVENT_GRAB_RELEASE` at 33 (was
  the last frame); `CAN_WALK` (62) and the enemy's fall (`EVENT_FORCE_FALL`) are unchanged. Expected: once let go the
  enemy is moved by its own controller or falls as a ragdoll, which collide with walls. Unverified: whether the enemy
  keeps playing the push after the release or freezes / falls on the spot.
- Katana / bat, Rais's man thrown aside: no data in the current log (no stick2close fight); `ParryDebugLog=1` already
  logs `[Diag]` hits and hit reaction starts. Needs a test with a katana against Rais's men.

### To do (deferred by the user, 2026-11-09)
1. Death from above kick through walls: v36 releases the grab right after the kick.
2. Heavy two-handed weapons' hands: the game's HolderL IK. Guard fixed (ParryNoHandIK, confirmed); death from above
   in v36 (JumpAttackNoHandIK).
3. Light two-handed weapons (katana, bat): Rais's man is thrown to one side when he attacks, parry or not (v32
   `[Diag]` lines to find the source).
4. Attack that drains the stamina (2026-11-12): Crane's tired sound plays together with the attack's shout; wanted:
   the shout with the hit, the tired heavy breathing clearly after it.

`equip_anim.ini`: `Enabled`, `Log`, `AnimName` (default Show), `InstantSwitch` (default 1), `InstantPrefixes`,
`HandTracks` (default 1), `MainTrack` (default 0), `BlockAttacks` (default 1), `FirearmShow` (default 1, v21),
`UnlockCharge`, `UnlockWhirlwind`,
`UnlockStomp`, `UnlockJumpAttack`, `UnlockGroundPound` (default 0 since v19), `GroundPoundMinHeight` (default 3.0, only with
UnlockGroundPound, 0 = keep the game's), `JumpAttackClick`, `JumpAttackLog` (default 1), `JumpAttackCamera` (default 1),
`JumpAttackCameraTime` (default 1.5), `JumpAttackHead` (default 0 since v19), `JumpAttackKill` (default 1, v21; by weapon
since v22), `JumpAttackHeavy` (default 1, v23), `JumpAttackNoSwing` (default 1, v23), `JumpAttackSound` (default 1, v24),
`JumpAttackPushBack` (default 0.4, v24), `BowChargeTime` (default 1.0),
`MaxDuration`; section `[Parry]` (v28): `Parry` (default 0), `ParryKey` (X), `ParryWindow` (0.8), `ParryCooldown` (0.5),
`ParryRange` (3.0), `ParryAngle` (60), `ParryStagger` (1), `ParryKickDamage` (1.0), `ParryReaction` (1, v29),
`ParryReactionTrack` (list since v30, default m_melee_fighter_a_hitreaction_kick_hard_01; v29 m_npc_takedamageparryhit),
`ParryMainTrack` (1), `ParryPrefixes`.
Build the rpack with Python 3.13 (`py -3.13`): its zlib gives the same bytes as the installed packs; 3.14's compresses differently.

### The lower/raise "lerp" (solved 2026-10-29)
Weapon switching is a per-hand state machine, not an animation:
- `SetWeaponSlot` only fills the **requested** nodes `weaponMgr+0x16B0` (main) / `+0x16D0` (off hand).
- Every frame `FUN_180BAEE40(mgr, instant)` → `BlendCompute(mgr, 1, instant)` then `(mgr, 0, instant)`.
- `BlendCompute` lowers the hand weight `+0x17AC + hand*4` (0x17AC = main, 0x17B0 = off hand — *not*
  new/old) with a default **0.2 s** (`0x1926CA4`), then `FUN_180BAEBE0(mgr, hand, item)` moves the item into the
  **active** node `+0x1630 + hand*0x20` (what `vtable[0x798](mgr, hand)` and the animation system read), then the
  weight is raised again.
- `instant != 0` zeroes both durations: swap + raise in one frame — Bad Blood's behaviour.
The plugin passes `instant=1` from SetWeaponSlot until the equip anim is armed (+100 ms), only when the requested
weapon's AnimPrefix is in `InstantPrefixes` (otherwise weapons without a Show anim would pop in).
The March "snap +0x17AC=1 / +0x17B0=0" was wrong (it hid the off hand) and is gone.

### In-game check (`equip_anim.log`, next to the .asi)
```
  SetWeaponSlot   RVA 0xBD6F60  ... FppPrefix RVA 0xBF8170 / sentinel 0x....  / Hooks enabled
[SetWeaponSlot] mgr=... slot 0 -> 1
  prefix 'Knife': Fpp_Knife_Show id=0x... 0.667s        <- played
  prefix 'Submachinegun': no Fpp_Submachinegun_Show track, skipped
```
First in-game test (2026-10-29): arming right after SetWeaponSlot played the *previous* weapon's Show
(knife → katana played the knife anim, then the katana appeared with no anim). Fixed by waiting for the item in
hand to change (`active ... after N ms` line). Second test: correct anim but ~250 ms of vanilla lower first →
InstantSwitch (below). With it the log should show `requested 'knife' (instant)` and `active ... after 0-30 ms`.

---

## 8. Older findings (pre-update build, kept for reference)

- Weapon manager: `+0x2998` weapon array (stride 0x18, count at +0x29A0), `+0x2A50` slot, `+0x2A54` previous,
  `+0xCFC` current slot (−1 = none), `+0x16B0/+0x16D0` hide/show list nodes, `+0x17AC/+0x17B0` blend weights.
- `weapon+0x58` component: vtable[0x1C0/8] = EItemType (0x0C Knife, 0x0D Stick, 0x0F 2H heavy, 0x10 2H close,
  0x12 Pistol, 0x13 Revolver, 0x18 Shotgun, 0x23 Bow).
- `*(weaponMgr+0xBF8)` = native DL1 "show state" struct checked first by AnimUpdate (+0x10 active, +0x38 phase,
  +0x44 + phase×12 stateId); never set in vanilla.
- Lerp experiments (writing +0x118/+0x124 of the lerp global, removing the +0x16B0 node) failed — see
  `equip_anim\lerp_suppress.cpp`.
- Bad Blood triggers its equip anims from FUN_C06C50 (prefix + "_Show"/"_Hide"), absent from DL1.
