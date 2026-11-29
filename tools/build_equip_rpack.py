"""Build Dying Light 1's common_anims_PC.rpack with the weapon equip ("Show") animations.

The game DLL resolves one-shot animations by composing  "Fpp_" + <weapon AnimPrefix> + "_" + <name>
(gamedll FUN_180C74AD0).  equip_anim.asi asks for <name> = "Show", so every weapon whose AnimPrefix has a
"fpp_<prefix>_show" track gets an equip animation and every other weapon is left untouched.

What this script does (stdlib only, no game tools needed):
  1. keeps a pristine backup of the game's rpack (first run only) and always builds from that backup;
  2. grafts the Show tracks into both player animation banks (anims_player, anims_player_man_all);
     the attack while falling on an enemy becomes Bad Blood's drop attack in the player and AI banks
     (--no-drop-attack keeps DL1's stab); every other track Bad Blood adds is copied with its events
     translated to DL1's ids (--no-bb-port leaves them out);
  3. adds the Bad Blood equip .anm2 resources to the Animation section;
  4. rebuilds the RP6L pack using the layout rules of the official ResPackCompilerConsole;
  5. re-reads the result and checks that every original resource is byte-identical before installing.

Usage:
  python build_equip_rpack.py --game "C:\\Program Files (x86)\\Steam\\steamapps\\common\\Dying Light" \
                              --anims "C:\\...\\dlbb\\unpack_dlbb\\Animation" [--install]

Track parameters/events below are the Bad Blood SeqTrack definitions as compiled by the official
Dying Light ResPackCompilerConsole (build of 2026-03-04), re-keyed to DL1 AnimPrefix names.
"""
import argparse
import collections
import hashlib
import os
import shutil
import struct
import sys
import zlib

# ---------------------------------------------------------------------------------------------
# Show track definitions
#   events: (time, type, value, callback block hex | None); time unit = frame * 5
# ---------------------------------------------------------------------------------------------
_CB_KNIFE = '01000000706c6179736f756e64326465787465726e616c0005000000690400000073776561706f6e5f6b6e6966655f73686f772e77617600660000803f69010000006901000000'
_CB_1H = '01000000706c6179736f756e64326465787465726e616c0005000000690400000073776561706f6e5f31685f73686f772e77617600660000803f69010000006901000000'
_CB_2H = '01000000706c6179736f756e64326465787465726e616c0005000000690400000073776561706f6e5f32685f73686f772e77617600660000803f69010000006901000000'
_CB_2H_HEAVY = '01000000706c6179736f756e643233640008000000690400000073776561706f6e5f32685f68656176795f73686f772e77617600660000803f66000040407368656164006901000000760000000000000000000000006901000000'
_CB_HAMMER_GRIP = '01000000706c6179736f756e643233640008000000690400000073656d7074795f68616d6d65725f68656176795f677269702e77617600660000803f66000040407368656164006901000000760000000000000000000000006901000000'
_CB_FIST_SPEECH = '01000000706c6179706c61796572736f756e643600060000006903000000735370656563685f466973745f53686f775f58582e77617600660000803f6900000000690100000066cdcccc3e'
_CB_BERETTA = '01000000706c6179736f756e64326465787465726e616c0005000000690400000073626572657474615f72656c6f61645f706172745f30312e77617600660000803f69010000006901000000'
_CB_SHOTGUN = '01000000706c6179736f756e64326465787465726e616c000500000069040000007353686f7467756e425f72656c6f61645f58582e77617600663333333f69010000006901000000'
_CB_BOW = '01000000706c6179736f756e64326465787465726e616c0005000000690400000073626f775f72656c6f61642e77617600663333333f69010000006901000000'
_CB_GLASS = '01000000706c6179736f756e64323364000800000069070000007364657374726f7961626c655f77696e646f775f676c6173735f30312e77617600660000803f66000040407368656164006901000000760000000000000000000000006901000000'


def callback(name, *args):
    """A one-call callback block (hex), as the compiler writes it: int, float, string or vec3 (3-tuple) arguments."""
    b = struct.pack('<I', 1) + name.encode() + b'\0' + struct.pack('<I', len(args))
    for a in args:
        if isinstance(a, int):
            b += b'i' + struct.pack('<i', a)
        elif isinstance(a, float):
            b += b'f' + struct.pack('<f', a)
        elif isinstance(a, str):
            b += b's' + a.encode() + b'\0'
        else:
            b += b'v' + struct.pack('<3f', *a)
    return b.hex()


# Long guns have no draw sound in Bad Blood: Dying Light's own reload sounds (same calls as its reload tracks)
_CB_RIFLE = callback('playsound2dexternal', 4, 'm16_rack.wav', 1.0, 1, 1)
_CB_CROSSBOW = callback('playsound2dexternal', 4, 'crossbow_load_bolt_00.wav', 1.0, 1, 1)
# Fists: Bad Blood's knuckle crack, PlaySound23D(GameVolumeSource_SpecialSound, "m_fpp_fists_show.wav", 1, 3, "head", 1,
# [0,0,0], 0) in its FPP_Fists_Show. DL1's anim banks never name it, but the sound is in DL1's all_in_maps_2.csb.
_CB_FIST_CRACK = callback('playsound23d', 7, 'm_fpp_fists_show.wav', 1.0, 3.0, 'head', 1, (0.0, 0.0, 0.0), 0)
assert _CB_BERETTA == callback('playsound2dexternal', 4, 'beretta_reload_part_01.wav', 1.0, 1, 1)
# Event value of a callback: the sound plays only from the track it names. Bad Blood's firearm Shows carry -1 (as
# Dying Light's own reload tracks, played on the main track); the Show plays on the hand tracks only, where the melee
# Shows' value 2 is heard (v23 test: no firearm draw sound). Firearm Shows use 2 as well.
HAND = 2
# Bad Blood's knife examine: PlaySound2DExternal(GameVolumeSource_SoundPlayer, "empty_knife_00.wav", 0.7, 1, 1)
_CB_FIST_CLAP = callback('playsound23d', 7, 'm_fpp_fists_examine.wav', 1.0, 3.0, 'head', 1, (0.0, 0.0, 0.0), 1)
_CB_KNIFE_EMPTY = callback('playsound2dexternal', 4, 'empty_knife_00.wav', 0.7, 1, 1)

ANIMS = {
    'knife':        dict(anm2='m_fpp_knife_equip_dlbg',       loop=1, blend=0.0, fps=30.0, start=0.0, end=20.0,
                         events=[(5, 0, 2, _CB_KNIFE)]),
    'onehand':      dict(anm2='m_fpp_onehand_equip_dlbg',     loop=1, blend=0.0, fps=30.0, start=0.0, end=20.0,
                         events=[(0, 0, 2, _CB_1H), (5, 0, 2, _CB_FIST_SPEECH)]),
    'stick2close':  dict(anm2='m_fpp_stick2close_equip_dlbg', loop=1, blend=0.0, fps=30.0, start=0.0, end=20.0,
                         events=[(5, 0, 2, _CB_2H), (45, 0, 2, _CB_FIST_SPEECH)]),
    'stick2heavy':  dict(anm2='m_fpp_stick2heavy_equip_dlbg', loop=1, blend=0.0, fps=30.0, start=0.0, end=20.0,
                         events=[(0, 0, 2, _CB_2H_HEAVY), (55, 0, 2, _CB_HAMMER_GRIP), (55, 0, 2, _CB_FIST_SPEECH)]),
    # The firearm draws are 31 frames long and Bad Blood plays frames 0-20. Playing them whole (v19) made the firearm
    # Shows invisible on the ground in test (seen only in the air): Bad Blood's range is kept.
    'pistol':       dict(anm2='m_fpp_pistol_equip_dlbg',      loop=1, blend=0.0, fps=30.0, start=0.0, end=20.0,
                         events=[(5, 0, HAND, _CB_BERETTA)]),
    'shotgun':      dict(anm2='m_fpp_shotgun_pa_equip_dlbg',  loop=1, blend=0.1, fps=23.0, start=0.0, end=20.0,
                         events=[(25, 0, HAND, _CB_SHOTGUN)]),
    # DL1-only long guns: the same two-handed draw, with the gun's own handling sound (none for the chainsaw)
    'longgun':      dict(anm2='m_fpp_shotgun_pa_equip_dlbg',  loop=1, blend=0.1, fps=23.0, start=0.0, end=20.0,
                         events=[]),
    'rifle':        dict(anm2='m_fpp_shotgun_pa_equip_dlbg',  loop=1, blend=0.1, fps=23.0, start=0.0, end=20.0,
                         events=[(25, 0, HAND, _CB_RIFLE)]),
    # (v25 gave the m16 its own reload end, m_fpp_rifle_a_reload_01 67-95: worse in test than the shotgun draw, which it
    # keeps again. DL1 has no rifle draw: its m16 script only has stand, reload, shots and hits.)
    'longshotgun':  dict(anm2='m_fpp_shotgun_pa_equip_dlbg',  loop=1, blend=0.1, fps=23.0, start=0.0, end=20.0,
                         events=[(25, 0, HAND, _CB_SHOTGUN)]),
    'crossbow':     dict(anm2='m_fpp_shotgun_pa_equip_dlbg',  loop=1, blend=0.1, fps=23.0, start=0.0, end=20.0,
                         events=[(25, 0, HAND, _CB_CROSSBOW)]),
    # Bad Blood FPP_Fists_Show (m_fpp_fists.scr): the knuckle crack at frame 1, event value 2, as Bad Blood has it (the
    # v25 Show was silent: only Speech_Fist_Show_XX.wav, which DL1 does not have)
    'fists':        dict(anm2='m_fpp_fists_examine_dlbg',     loop=1, blend=0.0, fps=45.0, start=50.0, end=70.0,
                         events=[(1, 0, 2, _CB_FIST_CRACK), (5, 0, 2, _CB_FIST_SPEECH)]),
    # Bad Blood FPP_Shield_Show (m_fpp_shield.scr); the animation already ships with DL1
    'shield':       dict(anm2='m_fpp_shield_actions',         loop=1, blend=0.3, fps=20.0, start=0.0, end=9.0,
                         events=[]),
    # Bad Blood FPP_Bow_Show: the arrow put on the string, the same animation as DL1's own fpp_bow_putarrow, which the
    # bow plays when it is taken out (state 6, FUN_180D9BD30), so the arms and the body play the same thing.
    # (Show_Empty, the draw without arrows, played against PutArrow on the main track.)
    'bow':          dict(anm2='m_fpp_bow_put_arrow',          loop=1, blend=0.1, fps=30.0, start=0.0, end=22.0,
                         events=[(0, 0, 0, _CB_BOW)]),
    'weapon_break': dict(anm2='m_fpp_weapon_break_dlbg',      loop=1, blend=0.1, fps=30.0, start=0.0, end=30.0,
                         events=[(5, 0, 1, _CB_GLASS), (125, 612, 1, None)]),
    # v39 inspect (the plugin plays "Fpp_<AnimPrefix>_Inspect" when the key of the weapon already in hand is pressed
    # again): Bad Blood's FPP_*_BodyLoot_Mod_Upgrade_weapon_preview tracks (m_fpp_unarmed.scr), cut at their
    # END_ANIMATION event. Event times are frames x 5, from the track start, as Bad Blood's.
    'knife_inspect':       dict(anm2='m_fpp_knife_mod_examine_dlbg',       loop=1, blend=0.1, fps=30.0, start=30.0,
                                end=115.0, events=[(35, 0, HAND, _CB_KNIFE_EMPTY), (230, 0, HAND, _CB_KNIFE_EMPTY)]),
    # one-handed weapons (machete, pipe...): Bad Blood has no Stick_ track, its resolver falls back to
    # FPP_Unarmed_BodyLoot_Mod_Upgrade_weapon_preview (compiled bank: m_fpp_loot_apply_mod 60-120, blend 0.3)
    'onehand_inspect':     dict(anm2='m_fpp_loot_apply_mod',               loop=1, blend=0.3, fps=30.0, start=60.0,
                                end=120.0, events=[]),
    'stick2close_inspect': dict(anm2='m_fpp_stick2close_mod_examine_dlbg', loop=1, blend=0.1, fps=30.0, start=30.0,
                                end=115.0, events=[]),
    'stick2heavy_inspect': dict(anm2='m_fpp_stick2heavy_mod_examine_dlbg', loop=1, blend=0.2, fps=30.0, start=30.0,
                                end=115.0, events=[]),
    'pistol_inspect':      dict(anm2='m_fpp_pistol_examine_dlbg',          loop=1, blend=0.2, fps=30.0, start=0.0,
                                end=120.0, events=[]),
    'shotgun_inspect':     dict(anm2='m_fpp_shotgun_examine_dlbg',         loop=1, blend=0.2, fps=30.0, start=0.0,
                                end=115.0, events=[]),
    # Bad Blood's hand clap m_fpp_fists_examine.wav at frame 1 (its compiled bank); DL1 has no such sound: add_bb_sounds.py
    # copies it from Bad Blood's all_in_maps_2.csb into DL1's. Value 2 (hand tracks), where the plugin plays it.
    'fists_inspect':       dict(anm2='m_fpp_fists_examine_dlbg',           loop=1, blend=0.1, fps=30.0, start=0.0,
                                end=85.0, events=[(5, 0, 2, _CB_FIST_CLAP)]),
    'bow_inspect':         dict(anm2='m_fpp_bow_mod_examine_dlbg',         loop=1, blend=0.2, fps=30.0, start=30.0,
                                end=150.0, events=[]),
}

# track name -> animation; "fpp_<AnimPrefix>_show" where AnimPrefix comes from data/scripts/inventory
TRACKS = {
    'fpp_knife_show':        'knife',        # ItemType_Knife
    'fpp_stick_show':        'onehand',      # ItemType_Stick / Hook
    'fpp_stick2close_show':  'stick2close',  # ItemType_TwoHandedCloseStick
    'fpp_stick2heavy_show':  'stick2heavy',  # ItemType_TwoHandedHeavyStick
    'fpp_gnome_show':        'stick2heavy',  # TwoHandedHeavyStick with its own prefix
    'fpp_beretta_show':      'pistol',       # pistols sharing the Beretta rig
    'fpp_schofield_show':    'pistol',
    'fpp_sixshooter_show':   'pistol',
    'fpp_walker_show':       'pistol',
    'fpp_singleshot_show':   'pistol',
    'fpp_shotgun_show':      'shotgun',
    'fpp_shotgun_pa_show':   'shotgun',
    'fpp_shotgun_sa_show':   'longshotgun',
    'fpp_m16_show':          'rifle',        # ItemType_Rifle
    'fpp_ak47_show':         'rifle',
    'fpp_railgun_show':      'rifle',
    'fpp_grenadelauncher_show': 'rifle',
    'fpp_chainsaw_show':     'longgun',
    'fpp_submachinegun_show':     'rifle',   # ItemType_Pistol, but held with both hands
    'fpp_submachinegun_alt_show': 'rifle',
    'fpp_crossbow_show':     'crossbow',
    'fpp_bow_show':          'bow',
    'fpp_fist_show':         'fists',        # ItemType_Fists / Knuckles
    'fpp_fistinfection_show': 'fists',
    'fpp_shield_show':       'shield',
    'fpp_unarmed_weapon_break': 'weapon_break',  # not triggered by the plugin, shipped for completeness
}
# v39: the inspect of each weapon family (long guns and the crossbow borrow the shotgun's, as for their Show)
INSPECT = {
    'knife': 'knife_inspect', 'stick': 'onehand_inspect', 'stick2close': 'stick2close_inspect',
    'stick2heavy': 'stick2heavy_inspect', 'gnome': 'stick2heavy_inspect',
    'beretta': 'pistol_inspect', 'schofield': 'pistol_inspect', 'sixshooter': 'pistol_inspect',
    'walker': 'pistol_inspect', 'singleshot': 'pistol_inspect',
    'shotgun': 'shotgun_inspect', 'shotgun_pa': 'shotgun_inspect', 'shotgun_sa': 'shotgun_inspect',
    'm16': 'shotgun_inspect', 'ak47': 'shotgun_inspect', 'railgun': 'shotgun_inspect',
    'grenadelauncher': 'shotgun_inspect', 'submachinegun': 'shotgun_inspect', 'submachinegun_alt': 'shotgun_inspect',
    'crossbow': 'shotgun_inspect', 'bow': 'bow_inspect', 'fist': 'fists_inspect', 'fistinfection': 'fists_inspect',
}
TRACKS.update({'fpp_%s_inspect' % k: v for k, v in INSPECT.items()})
# ---------------------------------------------------------------------------------------------
# Bad Blood attack animations: copied with their events and sounds from Bad Blood's compiled player
# bank. DL1's melee code already asks for these names, so no trigger is needed. Normal attack wind-ups
# (fpp_stick_melee_attack_rl_begin...) are left alone: Bad Blood's are slower and change the combat feel.
# ---------------------------------------------------------------------------------------------
BB_BANK = '6766_anims_player'
BB_TRACKS = (
    # hold attack with a knife: the 3 stabs, from the same wind-up on both sides
    'fpp_knife_melee_attack_ch_rl_empty',
    'fpp_knife_melee_attack_ch_rl_empty_rest',
    'fpp_knife_melee_attack_ch_lr_begin',
    'fpp_knife_melee_attack_ch_lr_loop',
    'fpp_knife_melee_attack_ch_lr_empty',
    'fpp_knife_melee_attack_ch_lr_empty_rest',
    # two-handed heavy weapons: Bad Blood's "dynamic" swings (normal and charged) removed at the user's request
    # (2026-11-12): Dying Light's own fpp_stick2heavy_idle_rest / melee_attack_rl|ud / ch_* tracks stay
    # weapon throw
    'fpp_knife_melee_throw',
    'fpp_stick_melee_throw',
    'fpp_stick2close_melee_throw',
    # mine throw
    'fpp_mine_throwbegin',
    'fpp_mine_throwready',
    'fpp_mine_throwattack',
    'fpp_mine_fastthrow',
    # ground pound with a two-handed heavy weapon: longer, faster swing down
    'fpp_stick2heavy_melee_attack_gp_empty',
    'fpp_stick2heavy_melee_attack_gp_empty_rest',
)
# Knives have no wind-up for the attack while falling, in either game; only stick and stick2close do.
# Their damage type allows the move, so they get the one-handed wind-up, which fires EVENT_JUMP_ATTACK.
CLONED_TRACKS = {
    'fpp_knife_melee_attack_ja_begin': 'fpp_stick_melee_attack_ja_begin',
    'fpp_knife_melee_attack_ja_empty': 'fpp_stick_melee_attack_ja_empty',
}
# Bad Blood event ids that mean something else in DL1, paired by name through both games' animscripts\*.def and
# data\ai\ai_timing.def (Steam Data0.pak). None = DL1 has no such event: dropped. Every other id means the same.
# DL1 reads one damage window per track (first START/END_GIVE_DAMAGE, FUN_180DC9393), so the pauses inside the
# knife's 3 stabs are dropped: one window covering the 3 stabs.
BB_EVENT_REMAP = {
    205: None,                                   # EVENT_GRENADE_KICK (DL1 205 = EVENT_APPLY_RANGED_DAMAGE_MAGIC)
    709: None,                                   # DROP_EQUIPPED_WEAPON
    713: None,                                   # PVP_GRAB_LOCK_LOOK
    714: 713, 715: 714, 716: 715,                # PVP_GRAB_CAN_MOVE, PVP_GRAB_ORIENT_START / _END
    717: 716, 718: 717, 719: 718,                # PVP_EXPLODE_LOCAL_PLAYER_ONLY, PVP_EXPLODE, PVP_BLOOD_SPLATTER
    720: None, 721: None,                        # PAUSE / UNPAUSE_GIVE_DAMAGE
    722: None,                                   # PVP_GRAB_FINISH_AND_STUN
    723: 722,                                    # PVP_GRAB_APPLY_TACKLE_IMPULSE
    726: None, 727: None, 728: None, 729: None, 730: None,  # PVP_GRAB_LOOK_AT_TYPE_*
    731: 724, 732: 725, 733: 726, 734: 727,      # SPECIAL_USE_CALLBACK, BUGGY_LAND_ATTACH_*
    735: 728, 736: 729, 737: 730,                # INFECTION_SHOW / HIDE_ITEM, BOSSFIGHT_SHOW_FLASHBACKS
    738: None, 739: None, 740: None,             # PVP_GRAB_LOOK_SPRING_*
    741: None, 742: None,                        # PVP_GRAB_TACKLE_CORRECTION_ORIENT_START / _END
    743: None, 744: None, 745: None, 746: None,  # PVP_GRAB_RELEASE_AND_APPLY_IMPULSE_*
    747: None, 748: None,                        # WEAPON_MOTION_TRAIL_START / _END
    749: None, 750: None,                        # BROOD_EXTRACTION_START / _STOP
}
# ---------------------------------------------------------------------------------------------
# Everything else Bad Blood adds to its banks: each track whose name a DL1 bank lacks is copied with its events
# and sounds, so whatever asks for the name (DL1's code, the plugin) finds it. Most of these names are only
# requested by Bad Blood's code (parry, crawl, charged bow shot...); DL1 itself asks for the shield's dodges and
# jump, and for the bare-handed vigilant / exhausted poses (which every weapon without its own falls back to).
# Cinematics and lobby poses are Bad Blood content and are left out.
# ---------------------------------------------------------------------------------------------
PORT_BANKS = {  # Bad Blood bank -> DL1 banks with the same tracks (anims_player_man_all = player + man_all)
    'anims_player': ('anims_player', 'anims_player_man_all'),
    'anims_man_all': ('anims_man_all', 'anims_hellraid_all', 'anims_player_man_all'),
    'armored': ('armored',),
    'spitter': ('spitter',),
}
PORT_SKIP = ('cin_', 'dlbg_', 'tpp_stand_lobby_', 'm_tpp_taunt_')
# ---------------------------------------------------------------------------------------------
# Attack while falling on an enemy (grab types JumpAttack / JumpAttackBlunt). Both games stab (or crush the
# head) with the same animations. The move wanted here is Bad Blood's PvP drop attack, no-kill version
# (land on the enemy, kick it away), which Bad Blood only does on another player. Its animations replace
# the stab on both sides of the grab: the player plays the attacker's, the AI the victim's (a full-body
# man-skeleton animation that Bad Blood also plays on third-person players).
# Events keep DL1's grab meaning (Bad Blood's PvP events are not used); sounds, slow motion and the wound
# effect come from Bad Blood's first-person tracks; the weapon's impact destroys the head like DL1's scalping finisher.
# ---------------------------------------------------------------------------------------------
DROP_ATTACKER = 'm_fpp_attacker_pvpgrab_dropattack_nokill'
DROP_VICTIM = 'm_fpp_victim_pvpgrab_dropattack_nokill'
DROP_BANKS = ('anims_player', 'anims_player_man_all', 'anims_man_all', 'anims_hellraid_all')
DROP_BEGIN = (30.0, 40.0)    # Bad Blood "tackle": the hit, still in the air
DROP_FINISH = (40.0, 115.0)  # "land" + "release": on the enemy, the kick (frame 30), back on the feet
# The victim gets up on its knees from frame ~106 (it survives in Bad Blood); the AI stops at 98, lying still
# after the slide (traced: chest height flat from the end of the slide, rising ~0.25 s before the old end).
DROP_FINISH_VICTIM = (40.0, 98.0)
# Bad Blood's other ending, played when the victim dies ("*_victimdied"): no kick, the weapon hits twice (land frames
# 9 and 32). The blunt family of the grab (type 8, JumpAttackBlunt / deadly_finish_blunt) plays it; the plugin gives
# type 8 when the weapon is two-handed and type 7 (the kick) otherwise. The damage and the head come at the second hit
# (one GRAB_DESTROY_HEAD at the first already blew the head off, v21 test); the first hit is the animation only.
KILL_ATTACKER = 'm_fpp_human_pvp_deathfromabove'           # already in Dying Light (its PvP death from above)
KILL_VICTIM = 'm_fpp_victim_pvp_deathfromabove_dlbg'
KILL_FINISH = (40.0, 120.0)        # land_victimdied 40-90 (the two hits) + release_victimdied 90-120 (back up)
KILL_FINISH_VICTIM = (40.0, 95.0)  # the two hits, then lying dead (Bad Blood's release part has no events)
DROP_TRACKS = {  # track -> role; the spitter has its own skeleton and keeps the stab
    'fpp_unarmed_begin_jumpattack': 'begin_player', 'fpp_unarmed_begin_jumpattackblunt': 'begin_player',
    'tpp_unarmed_begin_jumpattack': 'begin_player', 'tpp_unarmed_begin_jumpattackblunt': 'begin_player',
    'fpp_unarmed_finishwins_jumpattack': 'finish_player', 'fpp_unarmed_finishwins_jumpattackblunt': 'finish_player_kill',
    'tpp_unarmed_finishwins_jumpattack': 'finish_player', 'tpp_unarmed_finishwins_jumpattackblunt': 'finish_player_kill',
    'mz_begin_deadly_finish': 'begin_victim', 'mz_begin_deadly_finish_blunt': 'begin_victim',
    'mzi_begin_deadly_finish_blunt': 'begin_victim', 'w_begin_deadly_finish': 'begin_victim',
    'w_begin_deadly_finish_blunt': 'begin_victim', 'm_ncp_begin_deadly_finish': 'begin_victim',
    'm_npc_begin_deadly_finish_blunt': 'begin_victim',
    'mz_deadly_finish': 'finish_victim', 'mz_deadly_finish_blunt': 'finish_victim_kill',
    'mzi_deadly_finish_blunt': 'finish_victim_kill', 'w_deadly_finish': 'finish_victim',
    'w_deadly_finish_blunt': 'finish_victim_kill', 'm_ncp_deadly_finish': 'finish_victim',
    'm_npc_deadly_finish_blunt': 'finish_victim_kill',
}
# Bad Blood callbacks added to the first-person and AI tracks: (frame, Bad Blood track, index of its event)
DROP_BB_CALLBACKS = {
    # (Bad Blood's tackle hit sound, player_jump_attack_hunter_hit, is left out since v24: the weapon's impact sounds
    # below play when it really hits, cutting or blunt as the weapon)
    # Bad Blood's slow motions are left out since v27 (the user's choice): the pounce's activateslowmo(0.6, 0.2, 0.4),
    # whose dip made the player hang in mid-air, and the kill version's at frame 31 (the whole world at 10 % speed).
    'begin_player':  [(0, 'fpp_pvphumanjumpattack_attacker_pounce', 0)],  # speech
    'finish_player': [(9, 'fpp_pvphumanjumpattack_attacker_land', 0),     # rumble on landing
                      (32, 'fpp_pvphumanjumpattack_attacker_land', 1)],   # rumble on the kick
    'finish_player_kill': [(9, 'fpp_pvphumanjumpattack_attacker_land_victimdied', 0),    # rumble, first hit
                           (32, 'fpp_pvphumanjumpattack_attacker_land_victimdied', 2)],  # rumble, second hit
    'begin_victim':  [],
    'finish_victim': [(9, 'fpp_pvphumanjumpattack_victim_land', 1)],      # wound effect on landing
    'finish_victim_kill': [(9, 'fpp_pvphumanjumpattack_victim_land_victimdied', 1),    # wound effect, first hit
                           (34, 'fpp_pvphumanjumpattack_victim_land_victimdied', 4)],  # wound effect, second hit
}


def drop_range(role):
    if role.startswith('begin'):
        return DROP_BEGIN
    if role == 'finish_victim' and DROP_KICK_RELEASE_FRAME and DROP_KICK_VICTIM_END is not None:
        start = DROP_FINISH_VICTIM[0]
        return (start, start + DROP_KICK_RELEASE_FRAME + DROP_KICK_VICTIM_END)
    return {'finish_victim': DROP_FINISH_VICTIM, 'finish_player_kill': KILL_FINISH,
            'finish_victim_kill': KILL_FINISH_VICTIM}.get(role, DROP_FINISH)


def drop_anim(role):
    if role.endswith('_kill'):
        return KILL_ATTACKER if role.startswith('finish_player') else KILL_VICTIM
    return DROP_ATTACKER if role.endswith('player') else DROP_VICTIM


GIVE_GRAB_DAMAGE = 611
GRAB_RELEASE = 613
CAN_WALK = 610
DROP_DAMAGE_FRAME = 8  # landing on the enemy, where Bad Blood applies its damage
# The kick blows the enemy's head off, with the event DL1's grab finisher fpp_unarmed_finishwins_scalping_1 uses
# (GrabController FUN_180D26750; the plugin keeps its "head can be destroyed" flag +0xDC set for this move).
GRAB_DESTROY_HEAD = 622
DROP_HEAD_FRAME = 8    # the weapon's impact on landing, with the damage (the kick at 30 felt late)
# Release like DL1's back finisher (player GRAB_RELEASE, the AI's own EVENT_GRAB_RELEASE a few frames later): a
# grabbed AI only falls once released, the release at the end of the player's track froze it ~0.6 s.
DROP_RELEASE_FRAME = 55   # player: the AI track ends at 58
DROP_WALK_FRAME = 62      # player can move; its track goes on to 75
# v36: the kick pushes the enemy back with the victim animation while the grab holds it on the player (the game
# puts it back every frame, v24/v25 PushBack tests), so it went through a wall behind it. The kick version now lets
# go right after the kick (track frame 30): the player at 31, the enemy's own release 2 frames later as before (the
# player's track goes on to CAN_WALK, the enemy's to its fall). None = the old release at the end of the push.
DROP_KICK_RELEASE_FRAME = 31
# v37: the release alone changed nothing (test 2026-11-24, the enemy still went through the wall): once let go it kept
# playing the push, which moves it by the animation without collision. The kick version's victim track now stops a few
# frames after the kick (track frame 30 = Bad Blood frame 70): its fall (EVENT_FORCE_FALL) and its release come there,
# so the ragdoll takes over during the push, and a ragdoll collides with walls. None = the push played to the end.
# v38: with the fall before the release (v37) the body dropped on the spot: the ragdoll starts with the speed of the
# latest animation move (ragdoll def StartSpeedFromAnimMul, default 1.0), zero while the grab holds the enemy. The enemy
# is now released 2 frames after the player (33, as in v36), moves alone with the push for a few frames, then falls.
DROP_KICK_VICTIM_END = 9   # frames after the player's release frame: the fall at 38, the track ends at 39
# Kill version (track frames): the two hits at 8 and 32 (Bad Blood's rumbles at 9 and 32), the damage and the head at
# the second; release once the victim lies dead (its track ends at 55), walk when Bad Blood's attacker can move (~70).
KILL_FIRST_HIT_FRAME = 9
KILL_HIT_FRAME = 32
KILL_RELEASE_FRAME = 52
KILL_WALK_FRAME = 64
EVENT_FORCE_FALL = 94
EVENT_GRAB_RELEASE = 29   # AI side
# Impact sounds of the attack while falling, by the damage type of the weapon in hand: Dying Light's own jump attack
# sounds, taken from its stab / head crush tracks (they play on contact there, the drop attack hits on landing). Each
# family's first-person finish track sounds like its usual weapon (kick = cutting, kill version = blunt); a copy named
# <track>_snd<other> has the other sound, and the plugin resolves it when the weapon's damage type differs (a two-handed
# blade, a one-handed club). Without the plugin the family's own sound plays.
DROP_SOUND_SOURCE = {'cut': ('fpp_unarmed_begin_jumpattack', b'jump_attack_sharp_hit.wav'),
                     'blunt': ('fpp_unarmed_begin_jumpattackblunt', b'jump_attack_blunt.wav')}
DROP_SOUND_TRACKS = {'fpp_unarmed_finishwins_jumpattack': 'cut', 'fpp_unarmed_finishwins_jumpattackblunt': 'blunt'}
OTHER_SOUND = {'cut': 'blunt', 'blunt': 'cut'}
# Two-hit ending: the second hit (the killing one, the head blows off) also plays Dying Light's ground pound impact, the
# heavy weapon slammed into the ground (first call of fpp_abilities_ground_pound_attack's callback), so the two hits
# sound different (v24 test). The first hit keeps the weapon's own sound alone.
KILL_SOUND_SOURCE = 'fpp_abilities_ground_pound_attack'
_CB_KILL_HIT = callback('playplayersound7', 11, 'ground_pound_hit_XX.wav', 1.0, 0, 2, 1.0, 2.0)


def sound_variant(tname):
    return '%s_snd%s' % (tname, OTHER_SOUND[DROP_SOUND_TRACKS[tname]])


# v34: the user's sounds of the attack while falling (CapCut mock-ups over game captures, a local folder,
# 2026-11-11; each sound found by correlating the video's audio with the game's sounds). Video frame v (30 fps) = begin
# track frame v - 1 (begin 30-40) and finish track frame v - 11. Endings: 'kick' (finish_player, Bad Blood's drop attack)
# and 'smash' (finish_player_kill, the two hits). Entries: (phase, frame, wav); voices are the player's own lines
# (playplayersound6 category 3 = "playerm1_" + name, in SpeechEn), the rest are 3D sounds at the head.
DFA_SFX = {
    'kick':  [('begin', 3, 'hit_gore_head_smash_01.wav'), ('begin', 5, 'body_kick_weak_01.wav'),
              ('finish', 27, 'body_kick_heavy_04.wav')],
    'smash': [('begin', 7, 'body_kick_weak_01.wav'), ('finish', 22, 'hit_gore_head_smash_00.wav')],
}
DFA_VOICES = {  # three variants per ending, the plugin picks one at random per move ("_v1".."_v3" tracks)
    'kick':  [[('finish', 1, 'Speech_Attack_16.wav'), ('finish', 34, 'Speech_Attack_12.wav')],
              [('finish', 34, 'Speech_Attack_04.wav')],  # the video's first line (~0.28 s) is not a game sound
              [('begin', 9, 'Speech_Attack_04.wav'), ('finish', 34, 'Speech_Attack_12.wav')]],
    'smash': [[('begin', 9, 'Speech_Attack_Heavy_Begin_02.wav'), ('finish', 22, 'Speech_Attack_Stamina_Low_03.wav')],
              [('finish', 2, 'Speech_Attack_11.wav'), ('finish', 33, 'Speech_Attack_13.wav')],
              [('begin', 3, 'Speech_Attack_Stamina_Low_00.wav'), ('finish', 32, 'Speech_Attack_Heavy_05.wav')]],
}
DFA_VOICE_COUNT = 3
# The weapon's impact, by its sound family (inventory field AiHitSound, read by the plugin from the item, vtable 0xA70):
# the game's own hit sounds of that family, which it preloads for the weapon in hand. Kick: one impact (frame 8, the
# head); smash: two different ones (frames 9 and 32). Families with hit_head_<f>: hit_<f> then hit_head_<f>; the others
# two fixed hit_<f> variants (first and last). Value: the number of hit_<f> variants.
DFA_FAMILIES = {'axe': 6, 'axe_heavy': 4, 'axehell': 4, 'baseball_metal': 5, 'baseball_wooden': 5, 'blunt_heavy': 5,
                'blunt_light': 5, 'frying_pan': 5, 'golf_club': 4, 'guitar': 12, 'hammer': 5, 'hammer_heavy': 6,
                'knife': 6, 'mace': 4, 'maceheavy': 4, 'machete': 6, 'macheteastronaut': 5, 'pipe': 5,
                'rust_cleaver': 2, 'spikes': 2, 'sword': 5, 'swordheavy': 4, 'wrench': 5}
DFA_HEAD = ('axe', 'baseball_metal', 'baseball_wooden', 'hammer', 'knife', 'machete', 'macheteastronaut', 'pipe',
            'wrench')
DFA_SMASH_HITS = (7, 31)  # user's mock-up: video 0:18 and 1:12 (finish frame = video frame - 11)
DFA_KICK_HIT = DROP_HEAD_FRAME
DFA_TRACKS = {'fpp_unarmed_begin_jumpattack': 'begin', 'fpp_unarmed_begin_jumpattackblunt': 'begin',
              'fpp_unarmed_finishwins_jumpattack': 'finish', 'fpp_unarmed_finishwins_jumpattackblunt': 'finish'}


def dfa_sfx_cb(wav):
    return bytes.fromhex(callback('playsound23d', 7, wav, 1.0, 3.0, 'head', 1, (0.0, 0.0, 0.0), 0))


def dfa_voice_cb(wav):
    return bytes.fromhex(callback('playplayersound6', 3, wav, -1.0, 0, 2, 1.0))


def dfa_weapon(ending, fam):
    """[(frame, wav)] of the weapon's impacts for a family."""
    if fam in DFA_HEAD:
        hit, head = 'hit_%s_XX.wav' % fam, 'hit_head_%s_XX.wav' % fam
    else:
        hit, head = 'hit_%s_00.wav' % fam, 'hit_%s_%02d.wav' % (fam, DFA_FAMILIES[fam] - 1)
    if ending == 'kick':
        return [(DFA_KICK_HIT, head if fam in DFA_HEAD else 'hit_%s_XX.wav' % fam)]
    return [(DFA_SMASH_HITS[0], hit), (DFA_SMASH_HITS[1], head)]


def dfa_events(base, ending, phase, voice, weapon):
    """base: drop_attack_events() without impact sound; Bad Blood's pounce speech gives way to the user's voices.
    weapon: [(frame, wav)] or [(frame, callback block)] (the ending's default sound)."""
    out = [e for e in base if not (e[4] and b'Speech_Attack_Heavy_Charge' in e[4])]
    for ph, frame, wav in DFA_SFX[ending]:
        if ph == phase:
            out.append((frame, 0, 1, 0, dfa_sfx_cb(wav)))
    for ph, frame, wav in DFA_VOICES[ending][voice]:
        if ph == phase:
            out.append((frame, 0, 1, 0, dfa_voice_cb(wav)))
    for frame, snd in weapon:
        out.append((frame, 0, 1, 0, dfa_sfx_cb(snd) if isinstance(snd, str) else snd))
    return out


def dfa_names(tname):
    """The plugin's copies of a first-person track: "_v<n>" and, for the finish tracks, "_v<n>_<family>"."""
    out = []
    for v in range(1, DFA_VOICE_COUNT + 1):
        out.append('%s_v%d' % (tname, v))
        if DFA_TRACKS[tname] == 'finish':
            out += ['%s_v%d_%s' % (tname, v, f) for f in DFA_FAMILIES]
    return out


def drop_sounds(bank):
    """{'cut' | 'blunt': (event value, callback block)} from the bank's vanilla jump attack tracks, or None."""
    out = {}
    for kind, (tname, wav) in DROP_SOUND_SOURCE.items():
        t = bank.track(tname.encode())
        for e in (t['events'] if t else []):
            tm, etype, cb, value, pad = struct.unpack('<HHihH', e)
            if etype == 0 and cb >= 0 and wav in bank.cbs[cb]:
                out[kind] = (value, bank.cbs[cb])
    return out if len(out) == 2 else None

# ---------------------------------------------------------------------------------------------
# The parried man's step-back (plugin [Parry] ParryReaction). Bad Blood gives the attacker a parry stops its
# reaction ParryHit: TPP_Unarmed_TakeDamageParryHit (0-55) + _Rest (55-60) of m_tpp_block_parry_reaction_dlbg at
# 27 fps, a full-body man-skeleton animation without events, played on third-person players only. Rais's men get it
# as one track of their own in the human banks (the plugin hands it to their hit reaction after a parry). Events:
# the frame-0 IK / feet events of DL1's kick reaction (m_melee_fighter_a_hitreaction_kick_medium_01), no kick and no
# dodge during the step-back, feet down and VIS_EVENT_STOPANIM (back on guard) when Bad Blood's Hit part ends.
# Damage and reactions stay on: the parry's opening is for a counter-attack.
# ---------------------------------------------------------------------------------------------
PARRY_NPC_TRACK = 'm_npc_takedamageparryhit'
PARRY_NPC_ANIM = 'm_tpp_block_parry_reaction_dlbg'
PARRY_NPC_BANKS = ('anims_man_all', 'anims_hellraid_all')
PARRY_NPC_TEMPLATE = b'm_melee_fighter_a_hitreaction_kick_medium_01'
_VIS_IK_ENABLE, _VIS_LFOOT_LAND, _VIS_LFOOT_LIFT, _VIS_RFOOT_LAND, _VIS_RFOOT_LIFT = 1040, 1011, 1013, 1015, 1017
_VIS_STOPANIM = 1100
_EV_DODGE_DISABLED, _EV_DODGE_ENABLED, _EV_KICK_ENABLE, _EV_KICK_DISABLE = 57, 58, 140, 141
PARRY_NPC_BACK = 55  # end of Bad Blood's Hit part
PARRY_NPC = dict(anm2=PARRY_NPC_ANIM, loop=1, blend=0.15, fps=27.0, start=0.0, end=60.0, events=[
    (0, _VIS_IK_ENABLE, -1, None), (0, _VIS_RFOOT_LIFT, -1, None), (0, _VIS_LFOOT_LIFT, -1, None),
    (0, _EV_KICK_DISABLE, -1, None), (0, _EV_DODGE_DISABLED, -1, None),
    (PARRY_NPC_BACK * 5, _VIS_RFOOT_LAND, -1, None), (PARRY_NPC_BACK * 5, _VIS_LFOOT_LAND, -1, None),
    (PARRY_NPC_BACK * 5, _EV_KICK_ENABLE, -1, None), (PARRY_NPC_BACK * 5, _EV_DODGE_ENABLED, -1, None),
    (PARRY_NPC_BACK * 5, _VIS_STOPANIM, -1, None),
])

# ---------------------------------------------------------------------------------------------
# The parry hit, player side (plugin [Parry] ParryCamera). Bad Blood's PVPParry_Clash_Hit carries sharp_metal and
# ActivateSlowMo(0.3, 0, 0.2); the slow-motion is dropped (unless --parry-slowmo). Dying Light's FPP camera follows the
# main track's camera bone, and the jolt felt when the player is hit comes from its *_TakeDamage* animations: the
# plugin plays "PVPParry_Clash_HitCam" on the main track while the arms play Clash_Hit. HitCam = the weapon-collision
# reaction (TakeDamageCollision, frames 0-30 at 30 fps) with Clash_Hit's sharp_metal at frame 1 instead of its sounds.
# ---------------------------------------------------------------------------------------------
PARRY_HIT_SUFFIX = b'pvpparry_clash_hit'
PARRY_CAM = {  # track -> (animation, the vanilla track giving its record)
    'fpp_pvpparry_clash_hitcam': ('m_fpp_baseball_takedamagecolided_01', b'fpp_stick2close_takedamagecollision'),
    'fpp_stick2heavy_pvpparry_clash_hitcam': ('m_fpp_stick2heavy_takedamagecolided_01',
                                              b'fpp_stick2heavy_takedamagecollision'),
}
PARRY_CAM_SOUND = b'sharp_metal'


def is_slowmo(cb):
    return cb[4:].startswith(b'activateslowmo\0')


# Light two-handed weapons (stick2close: katana, bat): Bad Blood's parry hit plays only frames 20-40 of
# m_fpp_stick2close_clash_attacker and lacks impact. Alternatives (plugin ParryHitTwoHanded = 2h / full):
#   ..._hit2h   = the heavy two-handed parry hit (m_fpp_block_parry_2h_dlbg 0-40 at 60 fps, as stick2heavy's)
#   ..._hitfull = the whole clash of the attacker animation, contact included (frames 0-40 at 30 fps)
# Each carries Clash_Hit's sharp_metal.
PARRY_HIT_2H = {  # track -> (animation, the track giving its record, fps, start, end)
    'fpp_stick2close_pvpparry_clash_hit2h': ('m_fpp_block_parry_2h_dlbg', b'fpp_stick2heavy_pvpparry_clash_hit',
                                             60.0, 0.0, 40.0),
    'fpp_stick2close_pvpparry_clash_hitfull': ('m_fpp_stick2close_clash_attacker',
                                               b'fpp_stick2close_pvpparry_clash_hit', 30.0, 0.0, 40.0),
}


def clone_resound(bank, src, name, old_wav, new_wav):
    """Adds a copy of track src named name whose sound old_wav is new_wav; returns how many callbacks changed."""
    bank.clone_track(src, name)
    t = bank.track(name)
    n, evs = 0, []
    for e in t['events']:
        tm, etype, cb, value, pad = struct.unpack('<HHihH', e)
        if cb >= 0 and old_wav + b'\0' in bank.cbs[cb]:
            bank.cbs.append(bank.cbs[cb].replace(old_wav + b'\0', new_wav + b'\0'))
            cb = len(bank.cbs) - 1
            n += 1
        evs.append(struct.pack('<HHihH', tm, etype, cb, value, pad))
    t['events'] = evs
    return n


PLAYER_BANKS = ('anims_player', 'anims_player_man_all')
RPACK_REL = os.path.join('DW', 'Data', 'common_anims_PC.rpack')
BACKUP_SUFFIX = '.equip_anim_backup'

TYPE_ANIMATION = 64
TYPE_ANIM_SCR = 66


def fail(msg):
    print('[ERROR] ' + msg)
    sys.exit(1)


# ---------------------------------------------------------------------------------------------
# Compiled animation-script bank (_ANIMATION_SCR_)
#   part00 (ANIMSCR):  nrec x 56-byte records sorted by name | sum(evcount) x 12-byte events | names
#   part01 (ANIMSFIX): u32 nrec | u32 ncb | ncb callback blocks | nrec anm2 names (record order)
# ---------------------------------------------------------------------------------------------
REC = 56
EV = 12


def _cstr(d, o):
    e = d.index(b'\0', o)
    return d[o:e], e + 1


class Bank:
    def __init__(self, p0, p1):
        nrec, ncb = struct.unpack_from('<II', p1, 0)
        o = 8
        self.cbs = []
        for _ in range(ncb):
            st = o
            n = struct.unpack_from('<I', p1, o)[0]
            o += 4
            for _ in range(n):
                _, o = _cstr(p1, o)
                argc = struct.unpack_from('<I', p1, o)[0]
                o += 4
                for _ in range(argc):
                    t = p1[o]
                    o += 1
                    if t in b'if':
                        o += 4
                    elif t == ord('s'):
                        _, o = _cstr(p1, o)
                    elif t == ord('v'):
                        o += 12
                    else:
                        raise ValueError('unknown callback argument type 0x%02X at 0x%X' % (t, o - 1))
            self.cbs.append(bytes(p1[st:o]))
        anms = p1[o:].split(b'\0')
        if len(anms) != nrec + 1 or anms[-1] != b'':
            raise ValueError('anm2 name list does not match record count')
        recs = [bytearray(p0[i * REC:(i + 1) * REC]) for i in range(nrec)]
        nev = sum(struct.unpack_from('<I', r, 48)[0] for r in recs)
        strbase = nrec * REC + nev * EV
        self.tracks = []
        eo = nrec * REC
        for i, r in enumerate(recs):
            name, _ = _cstr(p0, strbase + struct.unpack_from('<I', r, 0)[0])
            cnt = struct.unpack_from('<I', r, 48)[0]
            evs = [bytes(p0[eo + k * EV:eo + (k + 1) * EV]) for k in range(cnt)]
            eo += cnt * EV
            self.tracks.append({'name': bytes(name), 'rec': r, 'events': evs, 'anm2': bytes(anms[i])})
        self._index = None  # name -> track, rebuilt after tracks are added or removed

    def names(self):
        return {t['name'] for t in self.tracks}

    def track(self, name):
        if self._index is None:
            self._index = {t['name']: t for t in self.tracks}
        return self._index.get(name)

    def add_track(self, name, a, template=None):
        tpl = (template and self.track(template)) or self.track(b'fpp_knife_stand') or self.tracks[0]
        rec = bytearray(tpl['rec'])  # keeps the per-build words at +4 / +52
        struct.pack_into('<Iffff', rec, 16, a['loop'], a['blend'], a['fps'], a['start'], a['end'])
        rec[8:16] = bytes(8)
        rec[36:48] = bytes(12)
        events = []
        for time, etype, value, cb in a['events']:
            idx = -1
            if cb is not None:
                idx = len(self.cbs)
                self.cbs.append(bytes.fromhex(cb))
            events.append(struct.pack('<HHihH', time, etype, idx, value, 0))
        self.tracks.append({'name': name, 'rec': rec, 'events': events, 'anm2': a['anm2'].encode()})
        self._index = None

    def copy_track(self, src, name):
        """Adds or replaces a track with Bad Blood bank src's, keeping this bank's per-build words (+4 / +52).
        Returns the Bad Blood event ids dropped (BB_EVENT_REMAP)."""
        s = src.track(name)
        own = self.track(name)
        rec = bytearray((own or self.track(b'fpp_knife_stand') or self.tracks[0])['rec'])
        rec[8:48] = s['rec'][8:48]
        events, dropped = [], []
        for e in s['events']:
            time, etype, cb, value, pad = struct.unpack('<HHihH', e)
            etype = BB_EVENT_REMAP.get(etype, etype)
            if etype is None:
                dropped.append(struct.unpack_from('<H', e, 2)[0])
                continue
            idx = -1
            if cb >= 0:
                idx = len(self.cbs)
                self.cbs.append(src.cbs[cb])
            events.append(struct.pack('<HHihH', time, etype, idx, value, pad))
        if own:
            self.tracks.remove(own)
        self.tracks.append({'name': name, 'rec': rec, 'events': events, 'anm2': s['anm2']})
        self._index = None
        return dropped

    def clone_track(self, src, name):
        """Adds a track identical to one of this bank's (same events, same callback indexes)."""
        s = self.track(src)
        self.tracks.append({'name': name, 'rec': bytearray(s['rec']), 'events': list(s['events']), 'anm2': s['anm2']})
        self._index = None

    def redefine_track(self, name, anm2, start, end, events):
        """Replaces a track's animation, frame range and events, keeping its loop, blend and fps.
        events: [(frame, type, value, pad, callback block | None)]"""
        t = self.track(name)
        struct.pack_into('<ff', t['rec'], 28, start, end)
        t['anm2'] = anm2
        t['events'] = []
        for frame, etype, value, pad, cb in sorted(events, key=lambda e: e[0]):
            idx = -1
            if cb is not None:
                idx = len(self.cbs)
                self.cbs.append(cb)
            t['events'].append(struct.pack('<HHihH', int(round(frame * 5)), etype, idx, value, pad))

    def serialize(self):
        tracks = sorted(self.tracks, key=lambda t: t['name'])
        strtab = bytearray()
        offs = {}
        for t in tracks:
            offs[t['name']] = len(strtab)
            strtab += t['name'] + b'\0'
        p0 = bytearray()
        for t in tracks:
            r = bytearray(t['rec'])
            struct.pack_into('<I', r, 0, offs[t['name']])
            struct.pack_into('<I', r, 48, len(t['events']))
            p0 += r
        for t in tracks:
            for e in t['events']:
                p0 += e
        p0 += strtab
        p1 = bytearray(struct.pack('<II', len(tracks), len(self.cbs)))
        for c in self.cbs:
            p1 += c
        for t in tracks:
            p1 += t['anm2'] + b'\0'
        return bytes(p0), bytes(p1)


def drop_attack_events(name, track, role, bb_bank, sound=None):
    """DL1's grab events of a jump attack track, moved onto the drop attack, plus Bad Blood's callbacks.
    sound: (event value, callback block) played at each weapon impact."""
    start, end = drop_range(role)
    last = end - start - 1
    out = []
    for e in track['events']:
        tm, etype, cb, value, pad = struct.unpack('<HHihH', e)
        if cb >= 0:
            continue  # the stab's sounds and blood
        frame = tm / 5.0
        if role == 'finish_player':
            frame = {GIVE_GRAB_DAMAGE: DROP_DAMAGE_FRAME, GRAB_RELEASE: DROP_KICK_RELEASE_FRAME or DROP_RELEASE_FRAME,
                     CAN_WALK: DROP_WALK_FRAME}.get(etype, last)
        elif role == 'finish_player_kill':
            frame = {GIVE_GRAB_DAMAGE: KILL_HIT_FRAME, GRAB_RELEASE: KILL_RELEASE_FRAME,
                     CAN_WALK: KILL_WALK_FRAME}.get(etype, last)
        elif role.startswith('finish_victim'):
            frame = 0 if frame == 0 else last - 1  # fall / lay down, then the release below
        out.append((min(frame, last), etype, value, pad, None))
    if role == 'finish_player':  # like the scalping finisher, on its first- and third-person tracks
        out.append((DROP_HEAD_FRAME, GRAB_DESTROY_HEAD, 1, 0, None))
    if role == 'finish_player_kill':  # the head comes off at the second hit only
        out.append((KILL_HIT_FRAME, GRAB_DESTROY_HEAD, 1, 0, None))
    if role.startswith('finish_victim'):
        if not any(struct.unpack('<HHihH', e)[1] == EVENT_FORCE_FALL for e in track['events']):
            raise ValueError('%s has no EVENT_FORCE_FALL' % name)
        release = last
        if role == 'finish_victim' and DROP_KICK_RELEASE_FRAME:
            release = DROP_KICK_RELEASE_FRAME + 2
        out.append((release, EVENT_GRAB_RELEASE, -1, 0, None))
    if not name.startswith('tpp_'):  # third-person tracks run on other players: no slow motion or rumble
        for frame, src, k in DROP_BB_CALLBACKS[role]:
            tm, etype, cb, value, pad = struct.unpack('<HHihH', bb_bank.track(src.encode())['events'][k])
            if etype != 0 or cb < 0:
                raise ValueError('%s event %d is not a callback' % (src, k))
            out.append((frame, 0, value, pad, bb_bank.cbs[cb]))
    if sound:  # value 1 like the slow motion and the rumbles of these tracks, which are heard (DL1's stab used 0)
        hits = (KILL_FIRST_HIT_FRAME, KILL_HIT_FRAME) if role == 'finish_player_kill' else (DROP_DAMAGE_FRAME,)
        for frame in hits:
            out.append((frame, 0, 1, 0, sound[1]))
        if role == 'finish_player_kill':
            out.append((KILL_HIT_FRAME, 0, 1, 0, bytes.fromhex(_CB_KILL_HIT)))
    return out


# ---------------------------------------------------------------------------------------------
# RP6L resource pack
# ---------------------------------------------------------------------------------------------
class RPack:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.raw = f.read()
        d = self.raw
        (self.magic, self.version, self.flags, nphys, nsec, nlog,
         names_size, self.logres, self.align) = struct.unpack_from('<4s8I', d, 0)
        if self.magic != b'RP6L':
            raise ValueError('not an RP6L pack')
        o = 36
        self.secs = [list(struct.unpack_from('<5I', d, o + 20 * i)) for i in range(nsec)]
        o += 20 * nsec
        self.phys = [list(struct.unpack_from('<3Ihh', d, o + 16 * i)) for i in range(nphys)]
        o += 16 * nphys
        self.logs = [list(struct.unpack_from('<3I', d, o + 12 * i)) for i in range(nlog)]
        o += 12 * nlog
        name_idx = struct.unpack_from('<%dI' % nlog, d, o)
        o += 4 * nlog
        self.names_blob = d[o:o + names_size]   # compiler layout: suffix-merged, not in logical order
        self.header_end = o + names_size
        self.names = [_cstr(self.names_blob, i)[0].decode('latin1') for i in name_idx]
        self.name_offset = dict(zip(self.names, name_idx))
        self._sec_cache = {}

    def section(self, s):
        if s not in self._sec_cache:
            bf, off, size, csize, cnt = self.secs[s]
            raw = self.raw[off:off + (csize or size)]
            data = zlib.decompress(raw) if csize else raw
            if len(data) != size:
                raise ValueError('section %d size mismatch' % s)
            self._sec_cache[s] = data
        return self._sec_cache[s]

    def resources(self):
        """[(name, type, high_byte, [part bytes...], [section index...])] in logical order."""
        out = []
        for i, (bf, _first_name, first_res) in enumerate(self.logs):
            cnt = bf & 0xFF
            parts, secs = [], []
            for p in range(first_res, first_res + cnt):
                pbf, off, size, _c, _r = self.phys[p]
                s = pbf & 0xFF
                parts.append(self.section(s)[off:off + size])
                secs.append(s)
            out.append((self.names[i], (bf >> 16) & 0xFF, bf >> 24, parts, secs))
        return out


SECTION_ALIGN = {TYPE_ANIMATION: 16, TYPE_ANIM_SCR: 4, TYPE_ANIM_SCR + 1: 4}


def write_rpack(orig, resources, out_path):
    """Rebuild a pack with orig's section table. Sections whose content is unchanged keep their
    original compressed bytes, so an unmodified rebuild is byte-identical to the original."""
    nsec = len(orig.secs)
    sec_entries = [[] for _ in range(nsec)]   # (phys index, bytes)
    phys, logs, names = [], [], []
    for li, (name, rtype, hi, parts, secs) in enumerate(resources):
        logs.append((hi << 24) | (rtype << 16) | len(parts))
        names.append(name)
        first = len(phys)
        for data, s in zip(parts, secs):
            sec_entries[s].append((len(phys), data))
            phys.append([(li << 16) | s, 0, len(data)])
        logs[-1] = (logs[-1], li, first)

    sec_blobs, sec_sizes = [], []
    for s in range(nsec):
        bf, _off, size, csize, cnt = orig.secs[s]
        align = SECTION_ALIGN.get(bf & 0xFF, 16)
        buf = bytearray()
        for pi, data in sec_entries[s]:
            phys[pi][1] = len(buf)
            buf += data
            buf += bytes((-len(buf)) % align)
        buf += bytes((-len(buf)) % align)
        if bytes(buf) == orig.section(s):
            blob = orig.raw[orig.secs[s][1]:orig.secs[s][1] + (csize or size)]
        else:
            blob = zlib.compress(bytes(buf), 9) if csize else bytes(buf)
        sec_blobs.append((blob, len(buf), len(sec_entries[s]), bool(csize)))

    names_blob = bytearray(orig.names_blob)
    name_idx = []
    for n in names:
        if n in orig.name_offset:
            name_idx.append(orig.name_offset[n])
        else:
            name_idx.append(len(names_blob))
            names_blob += n.encode('latin1') + b'\0'

    header_size = 36 + 20 * nsec + 16 * len(phys) + 12 * len(logs) + 4 * len(logs) + len(names_blob)
    out = bytearray(struct.pack('<4s8I', orig.magic, orig.version, orig.flags, len(phys), nsec, len(logs),
                                len(names_blob), len(logs), orig.align))
    data_off = header_size
    for s, (blob, usize, count, compressed) in enumerate(sec_blobs):
        bf, _o, _sz, _cs, cnt = orig.secs[s]
        out += struct.pack('<5I', bf, data_off, usize, len(blob) if compressed else 0,
                           (cnt & 0xFFFF0000) | count)
        data_off += len(blob)
    for pbf, off, size in phys:
        out += struct.pack('<3Ihh', pbf, off, size, 0, 0)
    for bf, li, first in logs:
        out += struct.pack('<3I', bf, li, first)
    out += struct.pack('<%dI' % len(name_idx), *name_idx)
    out += names_blob
    assert len(out) == header_size
    for blob, *_ in sec_blobs:
        out += blob
    with open(out_path, 'wb') as f:
        f.write(out)


# ---------------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', required=True, help='Dying Light install folder (contains DW\\)')
    ap.add_argument('--anims', required=True, help='folder containing the Bad Blood *_dlbg.anm2 files')
    ap.add_argument('--bb-scripts', help='folder containing Bad Blood\'s compiled banks (%s_part0x.bin...) '
                                         '(default: AnimationScr next to --anims)' % BB_BANK)
    ap.add_argument('--out', help='output rpack (default: <game>\\DW\\Data\\common_anims_PC.rpack.equip_anim_new)')
    ap.add_argument('--install', action='store_true', help='replace the game rpack with the result')
    ap.add_argument('--no-drop-attack', action='store_true',
                    help='keep DL1\'s stab for the attack while falling instead of Bad Blood\'s drop attack')
    ap.add_argument('--no-bb-port', action='store_true',
                    help='only the equip animations and special moves, not the rest of Bad Blood\'s tracks')
    ap.add_argument('--no-kill-version', action='store_true',
                    help='the blunt family of the attack while falling also plays the drop attack with the kick '
                         '(v20), instead of Bad Blood\'s two-hit kill version')
    ap.add_argument('--no-parry-reaction', action='store_true',
                    help='no Bad Blood step-back track (%s) in the human banks' % PARRY_NPC_TRACK)
    ap.add_argument('--parry-slowmo', action='store_true',
                    help='keep Bad Blood\'s slow-motion on the parry hit (PVPParry_Clash_Hit)')
    ap.add_argument('--no-parry-camera', action='store_true',
                    help='no PVPParry_Clash_HitCam tracks (camera jolt of the parry hit)')
    args = ap.parse_args()
    drop_attack = not args.no_drop_attack
    port = not args.no_bb_port
    kill_version = not args.no_kill_version

    def drop_role(tname):
        role = DROP_TRACKS[tname]
        return role if kill_version else role.replace('_kill', '')

    target = os.path.join(args.game, RPACK_REL)
    backup = target + BACKUP_SUFFIX
    out_path = args.out or target + '.equip_anim_new'
    if not os.path.isfile(target):
        fail('rpack not found: ' + target)

    # 1. pristine source
    if not os.path.isfile(backup):
        if b'fpp_knife_show' in open(target, 'rb').read():
            fail('the game rpack is already modified and no backup exists; verify game files in Steam first')
        shutil.copy2(target, backup)
        print('[BACKUP] ' + backup)
    src = RPack(backup)
    print('[SOURCE] %s  (%d resources, sha1 %s)' % (backup, len(src.names), hashlib.sha1(src.raw).hexdigest()[:12]))

    resources = src.resources()
    by_name = {r[0]: i for i, r in enumerate(resources)}

    bb_dir = args.bb_scripts or os.path.join(os.path.dirname(os.path.abspath(args.anims)), 'AnimationScr')
    if not os.path.isfile(os.path.join(bb_dir, BB_BANK + '_part00.bin')):
        fail('missing Bad Blood bank: ' + os.path.join(bb_dir, BB_BANK + '_part00.bin'))
    bb_banks = {}  # bank name without its resource number -> Bank
    for f in sorted(os.listdir(bb_dir)):
        if f.endswith('_part00.bin'):
            stem = os.path.join(bb_dir, f[:-len('_part00.bin')])
            bb_banks[f[:-len('_part00.bin')].split('_', 1)[1]] = Bank(open(stem + '_part00.bin', 'rb').read(),
                                                                     open(stem + '_part01.bin', 'rb').read())
    bb_bank = bb_banks[BB_BANK.split('_', 1)[1]]
    bb_names = [n.encode() for n in BB_TRACKS]
    for n in bb_names:
        if not bb_bank.track(n):
            fail('Bad Blood bank has no ' + n.decode())
    bb_anims = {bb_bank.track(n)['anm2'].decode() for n in bb_names}

    # 2. banks
    for bank_name in PLAYER_BANKS:
        if bank_name not in by_name:
            fail('bank %s missing from pack' % bank_name)
        i = by_name[bank_name]
        name, rtype, hi, parts, secs = resources[i]
        bank = Bank(parts[0], parts[1])
        if bank.serialize() != (parts[0], parts[1]):
            fail('bank %s does not round-trip; unknown format revision' % bank_name)
        existing = bank.names()
        added = []
        for tname, anim in TRACKS.items():
            key = tname.encode()
            if key in existing:
                # vanilla DL1 already defines it (never triggered without the plugin): keep it
                print('[NATIVE] %s: %s kept' % (bank_name, tname))
                continue
            prefix = None
            for end in ('_show', '_inspect'):
                if tname.endswith(end):
                    prefix = tname[:-len(end)] + '_'
            if prefix and not any(n.startswith(prefix.encode()) for n in existing):
                print('[SKIP]  %s: no %s* tracks in %s' % (tname, prefix, bank_name))
                continue
            bank.add_track(key, ANIMS[anim])
            added.append(tname)
        copied = []
        for n in bb_names:
            prefix = b'_'.join(n.split(b'_')[:2]) + b'_'
            if not any(x.startswith(prefix) for x in existing):
                print('[SKIP]  %s: no %s* tracks in %s' % (n.decode(), prefix.decode(), bank_name))
                continue
            bank.copy_track(bb_bank, n)
            copied.append(n.decode())
        print('[BB]    %-22s %d tracks copied from Bad Blood' % (bank_name, len(copied)))
        for tname, from_name in CLONED_TRACKS.items():
            if bank.track(tname.encode()) or not bank.track(from_name.encode()):
                print('[SKIP]  %s: not cloned in %s' % (tname, bank_name))
                continue
            bank.clone_track(from_name.encode(), tname.encode())
            print('[CLONE] %-22s %s from %s' % (bank_name, tname, from_name))
        for forbidden in (b'fpp_show', b'fpp_unarmed_show'):
            if forbidden in bank.names():
                fail('%s would catch every weapon' % forbidden.decode())
        p0, p1 = bank.serialize()
        resources[i] = (name, rtype, hi, [p0, p1], secs)
        print('[BANK]  %-22s +%d tracks (%s)' % (bank_name, len(added), ', '.join(added)))

    # 2b. attack while falling: Bad Blood's drop attack on the player and AI sides of the grab
    drop_banks = DROP_BANKS if drop_attack else ()
    for bank_name in drop_banks:
        if bank_name not in by_name:
            fail('bank %s missing from pack' % bank_name)
        i = by_name[bank_name]
        name, rtype, hi, parts, secs = resources[i]
        bank = Bank(parts[0], parts[1])
        if bank.serialize() != (parts[0], parts[1]):
            fail('bank %s does not round-trip; unknown format revision' % bank_name)
        sounds = drop_sounds(bank)  # read before the stab's own sounds are dropped below
        if any(bank.track(n.encode()) for n in DROP_SOUND_TRACKS) and not sounds:
            fail('%s: Dying Light\'s jump attack sounds not found' % bank_name)
        gp = bank.track(KILL_SOUND_SOURCE.encode())
        gp_ok = gp and any(cb >= 0 and bytes.fromhex(_CB_KILL_HIT)[4:] in bank.cbs[cb]
                           for _t, _e, cb, _v, _p in (struct.unpack('<HHihH', e) for e in gp['events']))
        if bank_name in PLAYER_BANKS and not gp_ok:
            fail('%s: Dying Light\'s ground pound impact sound not found' % bank_name)
        done, kills, variants = [], 0, []
        for tname in DROP_TRACKS:
            role = drop_role(tname)
            t = bank.track(tname.encode())
            if not t:
                continue
            start, end = drop_range(role)
            kind = DROP_SOUND_TRACKS.get(tname)
            phase = DFA_TRACKS.get(tname)
            if phase:  # first-person: the user's sounds (v34), random voice copies and one copy per weapon family
                ending = 'smash' if (role == 'finish_player_kill' or
                                     (tname.endswith('blunt') and phase == 'begin' and kill_version)) else 'kick'
                base = drop_attack_events(tname, t, role, bb_bank, None)
                default = []  # the ending's own impact sound when the weapon's family has no copy
                if kind:
                    hits = (KILL_FIRST_HIT_FRAME, KILL_HIT_FRAME) if ending == 'smash' else (DROP_DAMAGE_FRAME,)
                    default = [(f, sounds[kind][1]) for f in hits]
                for copy in dfa_names(tname):
                    v = int(copy[len(tname) + 2]) - 1
                    fam = copy[len(tname) + 4:]
                    bank.clone_track(tname.encode(), copy.encode())
                    bank.redefine_track(copy.encode(), drop_anim(role).encode(), start, end,
                                        dfa_events(base, ending, phase, v,
                                                   dfa_weapon(ending, fam) if fam else default))
                    variants.append(copy)
                bank.redefine_track(tname.encode(), drop_anim(role).encode(), start, end,
                                    dfa_events(base, ending, phase, 0, default))
            else:
                bank.redefine_track(tname.encode(), drop_anim(role).encode(), start, end,
                                    drop_attack_events(tname, t, role, bb_bank, sounds[kind] if kind else None))
            done.append(tname)
            kills += role.endswith('_kill')
        p0, p1 = bank.serialize()
        resources[i] = (name, rtype, hi, [p0, p1], secs)
        print('[DROP]  %-22s %d jump attack tracks now play the drop attack (%d of them the two-hit kill version), '
              '%d sound copies (voices x weapon families)' % (bank_name, len(done), kills, len(variants)))

    # 2c. the rest of Bad Blood's tracks (PORT_BANKS); the steps above take precedence
    handled = {n.encode() for n in list(TRACKS) + list(BB_TRACKS) + list(CLONED_TRACKS) + list(DROP_TRACKS)}
    ported = {}  # DL1 bank -> {track: Bad Blood bank}
    port_anims = set()
    for bb_name, targets in (PORT_BANKS.items() if port else ()):
        if bb_name not in bb_banks:
            fail('missing Bad Blood bank: ' + bb_name)
        src_bank = bb_banks[bb_name]
        for bank_name in targets:
            if bank_name not in by_name:
                fail('bank %s missing from pack' % bank_name)
            i = by_name[bank_name]
            name, rtype, hi, parts, secs = resources[i]
            bank = Bank(parts[0], parts[1])
            if bank.serialize() != (parts[0], parts[1]):
                fail('bank %s does not round-trip; unknown format revision' % bank_name)
            existing = bank.names()
            done, content, no_anim, dropped = [], 0, [], collections.Counter()
            for t in src_bank.tracks:
                n = t['name']
                if n in existing or n in handled:
                    continue
                if n.decode().startswith(PORT_SKIP):
                    content += 1
                    continue
                anm = t['anm2'].decode()
                if anm not in by_name and not os.path.isfile(os.path.join(args.anims, anm + '.anm2')):
                    no_anim.append(n.decode())
                    continue
                dropped.update(bank.copy_track(src_bank, n))
                done.append(n)
                port_anims.add(anm)
            ported.setdefault(bank_name, {}).update((n, bb_name) for n in done)
            p0, p1 = bank.serialize()
            resources[i] = (name, rtype, hi, [p0, p1], secs)
            print('[PORT]  %-22s +%d tracks from Bad Blood %s (%d cinematics/lobby left out)'
                  % (bank_name, len(done), bb_name, content))
            if dropped:
                print('        events DL1 does not have, dropped: %s'
                      % ', '.join('%d x%d' % kv for kv in sorted(dropped.items())))
            for n in no_anim:
                print('[SKIP]  %s: animation not in --anims' % n)

    # 2d. the parried man's step-back, a track of its own in the human banks
    parry_banks = () if args.no_parry_reaction else PARRY_NPC_BANKS
    for bank_name in parry_banks:
        if bank_name not in by_name:
            fail('bank %s missing from pack' % bank_name)
        i = by_name[bank_name]
        name, rtype, hi, parts, secs = resources[i]
        bank = Bank(parts[0], parts[1])
        if bank.track(PARRY_NPC_TRACK.encode()):
            fail('%s already has %s' % (bank_name, PARRY_NPC_TRACK))
        if not bank.track(PARRY_NPC_TEMPLATE):
            fail('%s has no %s (template)' % (bank_name, PARRY_NPC_TEMPLATE.decode()))
        bank.add_track(PARRY_NPC_TRACK.encode(), PARRY_NPC, PARRY_NPC_TEMPLATE)
        p0, p1 = bank.serialize()
        resources[i] = (name, rtype, hi, [p0, p1], secs)
        print('[PARRY] %-22s +%s (%s %g-%g at %g fps)' % (bank_name, PARRY_NPC_TRACK, PARRY_NPC_ANIM,
                                                           PARRY_NPC['start'], PARRY_NPC['end'], PARRY_NPC['fps']))

    # 2e. the parry hit, player side: no slow-motion, and the main-track camera jolt
    no_slowmo = set()   # (bank, track) whose slow-motion was dropped
    parry_cam = {}      # bank -> [track names added]
    for bank_name in PLAYER_BANKS:
        i = by_name[bank_name]
        name, rtype, hi, parts, secs = resources[i]
        bank = Bank(parts[0], parts[1])
        sound = None
        for t in bank.tracks:
            if not t['name'].endswith(PARRY_HIT_SUFFIX):
                continue
            keep = []
            for e in t['events']:
                tm, etype, cb, value, pad = struct.unpack('<HHihH', e)
                if cb >= 0 and is_slowmo(bank.cbs[cb]) and not args.parry_slowmo:
                    no_slowmo.add((bank_name, t['name']))
                    continue
                if cb >= 0 and PARRY_CAM_SOUND in bank.cbs[cb] and sound is None:
                    sound = (tm, value, bank.cbs[cb])
                keep.append(e)
            t['events'] = keep
        if not args.no_parry_camera and sound and bank.track(b'fpp_pvpparry_clash_hit'):
            for tname, (anim, tpl_name) in PARRY_CAM.items():
                tpl = bank.track(tpl_name)
                if tpl is None or tpl['anm2'].decode() != anim:
                    fail('%s: %s is not %s' % (bank_name, tpl_name.decode(), anim))
                if bank.track(tname.encode()):
                    fail('%s already has %s' % (bank_name, tname))
                loop, blend, fps, st, en = struct.unpack_from('<Iffff', tpl['rec'], 16)
                bank.add_track(tname.encode(), dict(anm2=anim, loop=loop, blend=0.1, fps=fps, start=st, end=en,
                                                    events=[(sound[0], 0, sound[1], sound[2].hex())]), tpl_name)
                parry_cam.setdefault(bank_name, []).append(tname)
        # light two-handed weapons (katana, bat): other parry hits to pick from (plugin ParryHitTwoHanded)
        if sound and bank.track(b'fpp_stick2close_pvpparry_clash_hit'):
            for tname, (anim, tpl_name, fps, st, en) in PARRY_HIT_2H.items():
                tpl = bank.track(tpl_name)
                if tpl is None or tpl['anm2'].decode() != anim:
                    fail('%s: %s is not %s' % (bank_name, tpl_name.decode(), anim))
                if bank.track(tname.encode()):
                    fail('%s already has %s' % (bank_name, tname))
                loop = struct.unpack_from('<I', tpl['rec'], 16)[0]
                bank.add_track(tname.encode(), dict(anm2=anim, loop=loop, blend=0.1, fps=fps, start=st, end=en,
                                                    events=[(sound[0], 0, sound[1], sound[2].hex())]), tpl_name)
                parry_cam.setdefault(bank_name, []).append(tname)
        p0, p1 = bank.serialize()
        resources[i] = (name, rtype, hi, [p0, p1], secs)
        print('[PARRY] %-22s slow-motion dropped from %d parry hit tracks, camera tracks: %s'
              % (bank_name, sum(1 for b, _ in no_slowmo if b == bank_name), ', '.join(parry_cam.get(bank_name, []))
                 or 'none'))

    # 3. animations (some tracks reuse animations that already ship with DL1)
    drop_anims = {drop_anim(drop_role(t)) for t in DROP_TRACKS} if drop_attack else set()
    parry_anims = {PARRY_NPC_ANIM} if parry_banks else set()
    anim_names = sorted(({a['anm2'] for a in ANIMS.values()} | bb_anims | drop_anims | port_anims | parry_anims)
                        - set(by_name))
    anim_secs = [r[4][0] for r in resources if r[1] == TYPE_ANIMATION]
    anim_sec, anim_hi = anim_secs[0], next(r[2] for r in resources if r[1] == TYPE_ANIMATION)
    for an in anim_names:
        path = os.path.join(args.anims, an + '.anm2')
        if not os.path.isfile(path):
            fail('missing animation: ' + path)
        data = open(path, 'rb').read()
        if data[:4] != b'ANM2' or struct.unpack_from('<H', data, 4)[0] != 0x2A:
            fail(an + ': unexpected ANM2 version')
        resources.append((an, TYPE_ANIMATION, anim_hi, [data], [anim_sec]))
    # keep the compiler's order: builder info, animations (sorted), animation scripts
    order = {255: 0, TYPE_ANIMATION: 1, TYPE_ANIM_SCR: 2}
    resources.sort(key=lambda r: (order.get(r[1], 3), r[0] if r[1] == TYPE_ANIMATION else ''))
    # (stable sort: non-animation resources keep their relative order)
    print('[ANIM]  +%d resources' % len(anim_names))

    # 4. write
    print('[WRITE] %s ...' % out_path)
    write_rpack(src, resources, out_path)

    # 5. verify
    new = RPack(out_path)
    new_res = {r[0]: r for r in new.resources()}
    modified = set(PLAYER_BANKS) | set(drop_banks) | set(ported) | set(parry_banks)
    for name, rtype, hi, parts, secs in src.resources():
        if name in modified:
            continue
        r = new_res.get(name)
        if r is None or r[1] != rtype or r[3] != parts:
            fail('verification: %s changed' % name)
    for an in anim_names:
        if new_res[an][3][0] != open(os.path.join(args.anims, an + '.anm2'), 'rb').read():
            fail('verification: %s' % an)
    def events(bank, t, remap=False):
        out = []
        for e in t['events']:
            tm, etype, cb, value, pad = struct.unpack('<HHihH', e)
            if remap:
                etype = BB_EVENT_REMAP.get(etype, etype)
                if etype is None:
                    continue
            out.append((tm, etype, value, pad, bank.cbs[cb] if cb >= 0 else None))
        return out

    def same_track(o, t, old, b):
        return o['rec'][4:48] == t['rec'][4:48] and o['anm2'] == t['anm2'] and events(old, o) == events(b, t)

    drop_names = {n.encode() for n in DROP_TRACKS} if drop_attack else set()
    for bank_name in sorted(modified):
        b = Bank(*new_res[bank_name][3])
        old = Bank(*next(r[3] for r in src.resources() if r[0] == bank_name))
        player = bank_name in PLAYER_BANKS
        mine = set(ported.get(bank_name, {}))
        if bank_name in parry_banks:
            t = b.track(PARRY_NPC_TRACK.encode())
            want_ev = [struct.pack('<HHihH', tm, et, -1, v, 0) for tm, et, v, _cb in PARRY_NPC['events']]
            if (t is None or t['anm2'] != PARRY_NPC_ANIM.encode() or t['events'] != want_ev or
                    struct.unpack_from('<Iffff', t['rec'], 16) != (PARRY_NPC['loop'], struct.unpack('<f', struct.pack(
                        '<f', PARRY_NPC['blend']))[0], PARRY_NPC['fps'], PARRY_NPC['start'], PARRY_NPC['end'])):
                fail('verification: %s/%s' % (bank_name, PARRY_NPC_TRACK))
            mine.add(PARRY_NPC_TRACK.encode())
        if player:
            mine |= {n.encode() for n in list(TRACKS) + list(CLONED_TRACKS)} | set(bb_names)
            for tname in parry_cam.get(bank_name, []):
                t = b.track(tname.encode())
                ev = events(b, t) if t else []
                if tname in PARRY_CAM:
                    ok = t and t['anm2'] == PARRY_CAM[tname][0].encode() and len(ev) == 1 and \
                        PARRY_CAM_SOUND in (ev[0][4] or b'')
                else:
                    anim, _tpl, fps, st, en = PARRY_HIT_2H[tname]
                    ok = t and t['anm2'] == anim.encode() and struct.unpack_from('<fff', t['rec'], 24) == \
                        (fps, st, en) and len(ev) == 1 and PARRY_CAM_SOUND in (ev[0][4] or b'')
                if not ok:
                    fail('verification: %s/%s' % (bank_name, tname))
                mine.add(tname.encode())
            for t in b.tracks:
                if t['name'].endswith(PARRY_HIT_SUFFIX) and not args.parry_slowmo and                         any(e[4] and is_slowmo(e[4]) for e in events(b, t)):
                    fail('verification: %s/%s still has its slow-motion' % (bank_name, t['name'].decode()))
        if bank_name in drop_banks:
            for n in DFA_TRACKS:
                base = b.track(n.encode())
                if base is None:
                    continue
                if any(e[4] and b'Speech_Attack_Heavy_Charge' in e[4] for e in events(b, base)):
                    fail('verification: %s/%s still has the old pounce speech' % (bank_name, n))
                for copy in dfa_names(n):
                    v = b.track(copy.encode())
                    if v is None or v['anm2'] != base['anm2'] or v['rec'][4:48] != base['rec'][4:48]:
                        fail('verification: %s/%s does not match %s' % (bank_name, copy, n))
                    voices = [e for e in events(b, v) if e[4] and b'playplayersound6' in e[4]]
                    if not voices and DFA_TRACKS[n] == 'finish':
                        fail('verification: %s/%s has no voice' % (bank_name, copy))
                    mine.add(copy.encode())
        extra = b.names() - old.names() - mine
        if extra:
            fail('verification: %s has unexpected tracks %s' % (bank_name, sorted(extra)[:5]))
        for o in old.tracks:
            t = b.track(o['name'])
            if t is None:
                fail('verification: %s/%s is gone' % (bank_name, o['name'].decode()))
            if o['name'] in drop_names and bank_name in drop_banks:
                role = drop_role(o['name'].decode())
                want = drop_anim(role).encode()
                if t['anm2'] != want or struct.unpack_from('<ff', t['rec'], 28) != drop_range(role):
                    fail('verification: %s/%s is not the drop attack' % (bank_name, o['name'].decode()))
            elif not (player and o['name'] in bb_names) and not same_track(o, t, old, b):
                fail('verification: original track %s/%s changed' % (bank_name, o['name'].decode()))
        if player:
            for tname, anim in TRACKS.items():
                t = b.track(tname.encode())
                if t and t['anm2'].decode() != ANIMS[anim]['anm2']:
                    fail('verification: %s/%s' % (bank_name, tname))
            for n in bb_names:
                t = b.track(n)
                if t and (t['anm2'] != bb_bank.track(n)['anm2'] or t['rec'][8:48] != bb_bank.track(n)['rec'][8:48]):
                    fail('verification: %s/%s differs from Bad Blood' % (bank_name, n.decode()))
            for tname, from_name in CLONED_TRACKS.items():
                t, f = b.track(tname.encode()), b.track(from_name.encode())
                if t and (t['anm2'] != f['anm2'] or t['rec'][4:48] != f['rec'][4:48] or
                          events(b, t) != events(b, f)):
                    fail('verification: %s/%s differs from %s' % (bank_name, tname, from_name))
        for n, bb_name in ported.get(bank_name, {}).items():
            t, bt = b.track(n), bb_banks[bb_name].track(n)
            want = events(bb_banks[bb_name], bt, remap=True)
            if (bank_name, n) in no_slowmo:
                want = [e for e in want if not (e[4] and is_slowmo(e[4]))]
            if (t is None or t['anm2'] != bt['anm2'] or t['rec'][8:48] != bt['rec'][8:48] or
                    events(b, t) != want):
                fail('verification: %s/%s differs from Bad Blood' % (bank_name, n.decode()))
    print('[OK]    %d resources verified, %d bytes' % (len(new.names), os.path.getsize(out_path)))

    if args.install:
        os.replace(out_path, target)
        print('[INSTALL] ' + target)
        print('          restore vanilla by copying %s over it (or Steam > Verify integrity)' % os.path.basename(backup))


if __name__ == '__main__':
    main()
