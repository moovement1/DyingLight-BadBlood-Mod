// equip_anim.asi — Dying Light 1 weapon equip animation plugin
//
// Makes weapon switching work like Dying Light: Bad Blood: the old weapon is swapped out instantly
// (no lower/raise lerp) and the new weapon's "Show" animation brings it up.
//
// How DL1 switches weapons (gamedll, build 24076292):
//   SetWeaponSlot puts the new weapon in the *requested* hand nodes (weaponMgr+0x16B0 / +0x16D0).
//   Every frame FUN_180BAEE40(weaponMgr, instant) calls BlendCompute(weaponMgr, hand, instant) for
//   both hands. BlendCompute lowers the hand weight (weaponMgr+0x17AC + hand*4) over 0.2 s, then
//   FUN_180BAEBE0 moves the requested item into the *active* node (+0x1630 + hand*0x20) and the
//   weight is raised again. With instant != 0 both durations are 0: swap and raise in one frame.
//
// How it works:
//   1. SetWeaponSlot succeeds with a new slot: remember the weapon manager and the item in hand.
//      If the requested weapon's AnimPrefix has a Show track (InstantPrefixes), force instant
//      switching for that manager.
//   2. Each AnimUpdate of the FPP animCtrl whose +0x50 is that manager: once the active item has
//      changed, resolve the state "Show". The engine resolver composes
//      "Fpp_" + <weapon AnimPrefix> + "_Show" itself (fpp_knife_show, fpp_stick2heavy_show, ...);
//      weapons without such a track resolve to the sentinel and are left alone.
//   3. Right after AnimUpdate the FPP vis updates its two hand tracks (vtable 0xAE8 / 0xAF0): they
//      copy the main track, then per-hand logic may replace it. For the anim's duration the plugin
//      finishes them like Bad Blood's Show/Hide handler (FUN_180D7C8C0: stateId = Show, blend -1,
//      speed 1, no loop). The main track (camera, body, jump/land) is left to the game, as in Bad
//      Blood: arm bones come from the hand tracks, everything else (camera, weapon holder bones the
//      equip anims do not key) from the weapon's own stand/move state.
//      On the first frame the hand nodes' restart flag (MultislotAnimNode +0x1C) is set, so a Show
//      that follows the same Show (two weapons with the same AnimPrefix) starts again from 0.
//      MainTrack=1 additionally plays the Show through AnimUpdate's first branch (weaponMgr action
//      state *(+0xBF8): +0x10 active, +0x38 phase, +0x44 stateId) — the v4/v5 behaviour.
//   4. Like Bad Blood, the weapon controllers ignore attack/aim input while the Show plays
//      (OnInput, vtable 0xB0 of WeaponFire/Melee/BowController).
//   5. Like Bad Blood, no Show when the weapon is put away during the switch (climbing, vaulting,
//      medkit...): BlendCompute then leaves the hand's target node (+0x1670 + hand*0x20) empty while
//      a weapon is requested. The weapon then changes directly; a Show already playing stops.
//   6. Bad Blood's special moves use code DL1 already has, gated by skills: hold attack with a light
//      weapon (ChargeAttack), with a heavy one (WhirlwindCharge), head stomp on a lying enemy
//      (StompLevel), attack while falling on an enemy (JumpAttackHit: with the mod's data, Bad Blood's
//      drop attack), ground pound with a heavy weapon (GroundPound). By default they need the skill, as
//      in the game; Unlock*=1 in the ini forces these player properties each frame.
//   7. During the attack while falling the camera follows the enemy like Bad Blood's (JumpAttackCamera):
//      from the contact until the grab ends, the player's look pitch is aimed at the enemy's chest.
//      Its impact blows the head off (JumpAttackHead): GRAB_DESTROY_HEAD acts even without the skill.
//      The ending depends on the weapon (JumpAttackKill): a two-handed one gets Bad Blood's two-hit kill version
//      (the head blows off at the second hit), the others the drop attack with the kick. The game refuses the move
//      with a heavy two-handed weapon; JumpAttackHeavy turns that one check off. A click in the air above an enemy
//      starts no swing before the move (JumpAttackNoSwing). Sounds (JumpAttackSound, v34): one of three voice variants
//      at random and the weapon's own hit sounds by its sound family (the data's "_V<n>" / "_V<n>_<family>" copies,
//      picked at name resolution).
//      In the two-hit ending the enemy is held further ahead of the player from the landing to the release, so a
//      long weapon's end hits the head (JumpAttackPushBack, metres; experimental, logged frame by frame).
//   8. Bow drawn long enough: the shot plays Bad Blood's charged shot (BowChargeTime), a state DL1's bow lacks.
//   9. Firearms pose the arms with their own per-hand layers on top of the animation tree (vis+0x2F38 weights,
//      FUN_180C00670); they are held off while a Show plays (FirearmShow), as the game itself does in the air.
//  10. Bad Blood's parry ([Parry] Parry=1, off by default: it changes gameplay): a key raises the guard
//      (PVPParry_<Clash|Nagewaza>_Activation / _Loop / _Recovery, Bad Blood's timings); during the Loop a melee hit
//      from one of Rais's men (HumanAI) in front is cancelled, the player plays PVPParry_Clash_Hit and the man takes a
//      kick. Bad Blood itself only parries other players; zombies are not parried here either. With ParryReaction the
//      kick's hit reaction is Bad Blood's step-back (reaction ParryHit, track m_npc_takedamageparryhit from the builder).
//
// The Show tracks, Bad Blood's other tracks and their .anm2 files are added to common_anims_PC.rpack
// by data\build_equip_rpack.py. Without them every Show lookup returns the sentinel and nothing plays.
//
// All game code is located by signature. If a required signature or a layout check fails the
// plugin logs it and stays off.
//
// Object layout (verified in gamedll):
//   SetWeaponSlot param_1 = weaponMgr  (+0x2A50 current slot, +0x16B0/+0x16D0 requested items)
//   weaponMgr vtable[0x798/8](mgr, hand) -> active item (node +0x1630 + hand*0x20)
//   weaponMgr + 0x1670 + hand*0x20: node of the item BlendCompute brings up (empty = weapon put away)
//   item+0x58 vtable[0x658/8] -> EngineStr* AnimPrefix
//   AnimUpdate    param_1 = animCtrl   (+0x40 IModelObject holder, +0x50 weaponMgr)
//   *(animCtrl+0x1A8)[i]: FPP anim tree built by vtable 0x8C8 (FUN_180C156A0): 0 MoveAnimNode,
//   1 main MultislotAnimNode (= vtable[0x8F0/8]()), 2 / 3 hand Multislot nodes, 4 / 5 ItemAnimNode
//   (weapon model, follows its hand node), 6 MimicAnimNode. Node +0xD8 -> track, +0x1C restart
//   flag, +0x24 playing stateId. Track: +0x10 stateId, +0x1C speed, +0x20 blend time, +0x2C loop
//   animCtrl + 0x182C int32 one-shot stateId (landing), + 0x1830 float timer (seconds)
//   animCtrl vtable[0xD38/8](animCtrl, &stateId) -> float duration
//   player properties (getter FUN_180D8CDE0): *(*(*(player+0xE58)+0xD0) + id*8) -> variable, value at
//   +8: StompLevel 0x608 (float, -1 = off), WhirlwindCharge 0x1D20, ChargeAttack 0x1D28 (bit 0)

#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <ctype.h>
#include <intrin.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "MinHook.h"

// ── Logging ───────────────────────────────────────────────────────────────────
static bool s_logEnabled = true;
static char s_logPath[MAX_PATH] = "equip_anim.log";

static void Log(const char* fmt, ...) {
    if (!s_logEnabled) return;
    char buf[512];
    va_list va; va_start(va, fmt); vsnprintf(buf, sizeof(buf), fmt, va); va_end(va);
    FILE* f = fopen(s_logPath, "a");
    if (f) { fputs(buf, f); fputs("\n", f); fclose(f); }
}

// installer.cpp: Bad Blood sounds into the sound bank, Parry / Inspect keys into Options > Controls
bool InstallModData(const char* asiDir, bool sounds, bool bindings, void (*log)(const char* fmt, ...));
static bool s_installSounds   = true;
static uint32_t s_tiredBreathDelayMs = 1000;  // General TiredBreathDelay: the out-of-breath sound waits this long after an attack
static bool s_installBindings = true;

// ── Config (equip_anim.ini next to the .asi) ─────────────────────────────────
static bool  s_enabled         = true;
static char  s_animName[64]    = "Show";
static bool  s_instantSwitch   = true;   // skip the lower/raise lerp for weapons with a Show track
static char  s_instantPrefixes[512] =
    "knife,stick,stick2close,stick2heavy,gnome,beretta,schofield,sixshooter,walker,singleshot,"
    "shotgun,shotgun_pa,shotgun_sa,m16,ak47,railgun,grenadelauncher,chainsaw,submachinegun,"
    "submachinegun_alt,crossbow,bow,fist,fistinfection,shield";
static float s_maxDuration     = 3.0f;
static char  s_inspectName[64] = "Inspect";  // General Inspect: state played when the weapon's key is pressed again
static bool  s_inspect         = true;
static const float kInspectMaxDuration = 6.0f;  // Bad Blood's examines last 2.8-4 s
static bool  s_handTracks      = true;   // play the Show on both hand tracks (Bad Blood)
static bool  s_mainTrack       = false;  // also play it on the main track (v4/v5, moves the camera)
static bool  s_blockAttacks    = true;   // weapon input ignored while the Show plays (Bad Blood)
static bool  s_unlockCharge    = false;  // hold attack with light weapons without the skill
static bool  s_unlockWhirlwind = false;  // hold attack with heavy weapons without the skill
static bool  s_unlockStomp     = false;  // head stomp on lying enemies without the skill
static bool  s_unlockJumpAttack  = false; // attack while falling on an enemy without the skill
static bool  s_unlockGroundPound = false; // ground pound with heavy weapons without the skill
static float s_groundPoundMinHeight = 3.0f; // with UnlockGroundPound: Bad Blood's value (DL1: 1.1), 0 = keep the game's
static bool  s_jumpAttackClick = true;   // a click in the air is enough, the button need not stay down
static bool  s_jumpAttackLog   = true;   // logs why the attack while falling starts or not
static bool  s_jumpCamera      = true;   // the camera follows the enemy during that move
static uint32_t s_jumpCameraMs = 1500;   // ... until this long after the landing (0 = until the move ends)
static bool  s_jumpHead        = false;  // its impact blows the head off even when the game's own check says no
static bool  s_jumpKill        = true;   // two-handed weapons get Bad Blood's two-hit kill version, others the kick
static bool  s_jumpHeavy       = true;   // the attack while falling also works with a heavy two-handed weapon
static bool  s_jumpNoSwing     = true;   // a click in the air above an enemy starts no swing before the move
static bool  s_jumpSounds      = true;   // the move's impact sound follows the weapon's damage type
static bool  s_jumpNoHandIK    = true;   // the game's left-hand IK (weapon's "HolderL") is off during the move
static float s_jumpPush        = 0.4f;   // two-hit ending: metres the enemy is moved away at the landing
static bool  s_firearmShow     = true;   // the firearm arm pose (vis+0x2F38) is off while a Show plays
static float s_bowChargeTime   = 1.0f;   // bow drawn this long (seconds) shoots Bad Blood's charged shot, 0 = off
static bool  s_parry           = false;  // Bad Blood's parry against Rais's men (changes gameplay: off unless asked)
static int   s_parryKey        = 0;      // virtual-key code, 0 = the game's Parry binding (ParryKey=GAME)
static int   s_inspectKey      = 0;      // virtual-key code, 0 = the game's Inspect weapon binding (InspectKey=GAME)
static bool  s_inspectKeyDown  = false;
// v40: Parry and Inspect are game actions, bound in Options > Controls (data\scripts\inputs\inputs_keyboard.scr of
// the mod's pak): two actions Dying Light names but never handles (player OnInput switch: default case)
static const uint32_t kActParry   = 0xBD;  // _ACTION_UNUSED
static const uint32_t kActInspect = 0xC4;  // _ACTION_ADMIRE_WEAPON
static float s_parryWindow     = 0.8f;   // f_dlbg_parry_min_time: the guard holds this long after the press
static float s_parryCooldown   = 0.5f;   // f_dlbg_parry_cooldown, from the end of the guard
static float s_parryRange      = 3.0f;   // Bad Blood: 3 m
static float s_parryAngle      = 60.0f;  // f_dlbg_parry_angle_max
static bool  s_parryStagger    = true;   // the parried man takes a kick from the player (recoils)
// bare hands (Nagewaza guard): the parried man is thrown with Dying Light's own judo throw (grab types 13-16, the
// NageWaza skill's tracks fpp_unarmed_begin/finishwins_nagewaza*, melee_fighter_a's victim tracks) instead of kicked
static bool  s_parryThrow      = false;
static int   s_parryThrowType  = 14;     // 13 nagewazaback, 14 nagewazafront, 15 nagewazaright, 16 nagewazaleft
static bool  s_parryThrown     = false;
// v45 bare hands: the enemy (Rais's man or an ordinary zombie) is shoved aside like Dying Light's grab break: the player
// plays FPP_Unarmed_FastFinishWins_Break_Grab, the enemy a grab-counter / heavy hit reaction from ParryShoveTracks
static bool  s_parryShove      = true;
// v46 bare hands: Dying Light's own Grapple (skill NageWaza, key Left Alt, action _ACTION_EXECUTE_NAGEWAZA 0x79) is
// pressed for the player right after the parried hit; the game then grabs and throws the enemy itself. If no grab
// started (skill not learned, enemy the game will not grab...), the shove above is done instead.
static bool  s_parryGrapple    = true;
static int   s_grappleAction   = 0x79;
static bool  s_grappleRelease  = false;  // the press was sent: release it on the next update
static bool  s_parryShoved     = false;
static char  s_parryShoveAnim[64]  = "FastFinishWins_Break_Grab";
static char  s_parryShoveTrack[512] =
    "m_zombie_grab_counter_left_01,m_zombie_grab_counter_right_01,m_zombie_grab_counter_left_02,"
    "m_zombie_grab_counter_right_04,m_melee_fighter_a_heavy_hitreaction_torso_left_01,"
    "m_melee_fighter_a_heavy_hitreaction_torso_right_01";  // the throw of the last parry started: no Hit animation, the grab plays
static float s_parryKickDamage = 1.0f;
static bool  s_parryReaction   = true;   // the man plays a step-back track as his hit reaction
// comma-separated, one picked at random each time: Dying Light's own kick-back of Rais's men (root motion: he steps
// back); m_npc_takedamageparryhit = Bad Blood's ParryHit (added to the human banks by the builder, played in place)
static char  s_parryReactTrack[256] = "m_melee_fighter_a_hitreaction_kick_hard_01";
enum { kReactTracksMax = 16 };
static char  s_reactTracks[kReactTracksMax][64];
static int   s_reactTrackN = 0;
static int   s_reactKickN  = 0;   // s_reactTracks[0, kickN): ParryReactionTrack (kick); [kickN, N): ParryShoveTracks
static bool  s_reactShove  = false;  // the pending reaction is a bare-hand shove (picks among the shove tracks)
static bool  s_parryMain       = true;   // phases also on the main track (their sounds / slow-mo events play there)
// light two-handed weapons (stick2close: katana, bat): which parry hit (data build_equip_rpack.py PARRY_HIT_2H):
// "2h" = the heavy two-handed one, "full" = Bad Blood's own with its contact frames, "" = Bad Blood's (20-40)
static char  s_parryHit2H[16]  = "2h";
static bool  s_parryKickClean  = true;  // the kick does not carry the man's weapon (no slicing sound / blood)
static bool  s_parryNoSprint   = true;  // no sprint (nor jump) while a parry phase plays: walking only
static bool  s_parryNoHandIK   = true;  // the game's own hand IK onto the weapon's "HolderL" is off while a parry phase plays
static char  s_showNoHandIK[256] = "crossbow";  // prefixes whose Show plays without that IK (General ShowNoHandIK)
static bool  s_parryCamera     = true;  // the Hit's main track plays PVPParry_Clash_HitCam (camera jolt) if it exists
static bool  s_parryDiag       = true;   // [Diag] lines: human hits on the player, AI hit reaction starts
static char  s_parryPrefixes[256] = "knife,stick,stick2close,stick2heavy,gnome,fist,fistinfection";

static HMODULE s_self = nullptr;

// "X", "MOUSE4", "MOUSE5", or a virtual-key code ("0x58", "88").
static int ParseKey(const char* s) {
    while (*s == ' ') s++;
    if (!*s || !_strnicmp(s, "GAME", 4)) return 0;
    if (!_stricmp(s, "MOUSE4")) return VK_XBUTTON1;
    if (!_stricmp(s, "MOUSE5")) return VK_XBUTTON2;
    if (!_stricmp(s, "MOUSE3")) return VK_MBUTTON;
    if (s[0] && (!s[1] || s[1] == ' ') && isalnum((unsigned char)s[0])) return toupper((unsigned char)s[0]);
    int v = (int)strtol(s, nullptr, 0);
    return v > 0 && v < 256 ? v : 'X';
}

static void LoadConfig() {
    char dir[MAX_PATH] = {};
    GetModuleFileNameA(s_self, dir, MAX_PATH);
    char* slash = strrchr(dir, '\\');
    if (slash) slash[1] = 0;
    char ini[MAX_PATH];
    snprintf(ini, sizeof(ini), "%sequip_anim.ini", dir);
    snprintf(s_logPath, sizeof(s_logPath), "%sequip_anim.log", dir);

    s_enabled       = GetPrivateProfileIntA("General", "Enabled", 1, ini) != 0;
    s_installSounds   = GetPrivateProfileIntA("Install", "InstallSounds", 1, ini) != 0;
    {
        char tb[32];
        GetPrivateProfileStringA("General", "TiredBreathDelay", "1.0", tb, sizeof(tb), ini);
        double v = atof(tb);
        s_tiredBreathDelayMs = (uint32_t)(v > 0 ? (v > 5 ? 5000 : v * 1000.0) : 0);
    }
    s_installBindings = GetPrivateProfileIntA("Install", "InstallBindings", 1, ini) != 0;
    s_logEnabled    = GetPrivateProfileIntA("General", "Log", 1, ini) != 0;
    s_instantSwitch = GetPrivateProfileIntA("General", "InstantSwitch", 1, ini) != 0;
    s_handTracks    = GetPrivateProfileIntA("General", "HandTracks", 1, ini) != 0;
    s_mainTrack     = GetPrivateProfileIntA("General", "MainTrack", 0, ini) != 0;
    s_blockAttacks  = GetPrivateProfileIntA("General", "BlockAttacks", 1, ini) != 0;
    s_unlockCharge    = GetPrivateProfileIntA("General", "UnlockCharge", 0, ini) != 0;
    s_unlockWhirlwind = GetPrivateProfileIntA("General", "UnlockWhirlwind", 0, ini) != 0;
    s_unlockStomp     = GetPrivateProfileIntA("General", "UnlockStomp", 0, ini) != 0;
    s_unlockJumpAttack  = GetPrivateProfileIntA("General", "UnlockJumpAttack", 0, ini) != 0;
    s_unlockGroundPound = GetPrivateProfileIntA("General", "UnlockGroundPound", 0, ini) != 0;
    char minHeight[32];
    GetPrivateProfileStringA("General", "GroundPoundMinHeight", "3.0", minHeight, sizeof(minHeight), ini);
    s_groundPoundMinHeight = (float)atof(minHeight);
    s_jumpAttackClick = GetPrivateProfileIntA("General", "JumpAttackClick", 1, ini) != 0;
    s_jumpAttackLog   = GetPrivateProfileIntA("General", "JumpAttackLog", 0, ini) != 0;
    s_jumpCamera      = GetPrivateProfileIntA("General", "JumpAttackCamera", 1, ini) != 0;
    char cameraTime[32];
    GetPrivateProfileStringA("General", "JumpAttackCameraTime", "1.5", cameraTime, sizeof(cameraTime), ini);
    s_jumpCameraMs = (uint32_t)(atof(cameraTime) > 0 ? atof(cameraTime) * 1000.0 : 0);
    s_jumpHead        = GetPrivateProfileIntA("General", "JumpAttackHead", 0, ini) != 0;
    s_jumpKill        = GetPrivateProfileIntA("General", "JumpAttackKill", 1, ini) != 0;
    s_jumpHeavy       = GetPrivateProfileIntA("General", "JumpAttackHeavy", 1, ini) != 0;
    s_jumpNoSwing     = GetPrivateProfileIntA("General", "JumpAttackNoSwing", 1, ini) != 0;
    s_jumpSounds      = GetPrivateProfileIntA("General", "JumpAttackSound", 1, ini) != 0;
    s_jumpNoHandIK    = GetPrivateProfileIntA("General", "JumpAttackNoHandIK", 1, ini) != 0;
    GetPrivateProfileStringA("General", "ShowNoHandIK", s_showNoHandIK, s_showNoHandIK, sizeof(s_showNoHandIK), ini);
    char push[32];
    GetPrivateProfileStringA("General", "JumpAttackPushBack", "0.4", push, sizeof(push), ini);
    s_jumpPush = (float)atof(push);
    if (s_jumpPush < 0.0f) s_jumpPush = 0.0f;
    if (s_jumpPush > 1.5f) s_jumpPush = 1.5f;
    s_firearmShow     = GetPrivateProfileIntA("General", "FirearmShow", 1, ini) != 0;
    char chargeTime[32];
    GetPrivateProfileStringA("General", "BowChargeTime", "1.0", chargeTime, sizeof(chargeTime), ini);
    s_bowChargeTime = (float)atof(chargeTime);
    s_parry = GetPrivateProfileIntA("Parry", "Parry", 1, ini) != 0;
    char val[64];
    GetPrivateProfileStringA("Parry", "ParryKey", "GAME", val, sizeof(val), ini);
    s_parryKey = ParseKey(val);
    GetPrivateProfileStringA("Parry", "ParryWindow", "0.8", val, sizeof(val), ini);
    s_parryWindow = (float)atof(val);
    if (s_parryWindow < 0.2f) s_parryWindow = 0.2f;
    if (s_parryWindow > 3.0f) s_parryWindow = 3.0f;
    GetPrivateProfileStringA("Parry", "ParryCooldown", "0.5", val, sizeof(val), ini);
    s_parryCooldown = (float)atof(val);
    if (s_parryCooldown < 0.0f) s_parryCooldown = 0.0f;
    GetPrivateProfileStringA("Parry", "ParryRange", "3.0", val, sizeof(val), ini);
    s_parryRange = (float)atof(val);
    GetPrivateProfileStringA("Parry", "ParryAngle", "60", val, sizeof(val), ini);
    s_parryAngle = (float)atof(val);
    if (s_parryAngle <= 0.0f || s_parryAngle > 180.0f) s_parryAngle = 60.0f;
    s_parryStagger = GetPrivateProfileIntA("Parry", "ParryStagger", 1, ini) != 0;
    s_parryThrow = GetPrivateProfileIntA("Parry", "ParryThrow", 0, ini) != 0;
    s_parryShove = GetPrivateProfileIntA("Parry", "ParryShove", 1, ini) != 0;
    s_parryGrapple = GetPrivateProfileIntA("Parry", "ParryGrapple", 1, ini) != 0;
    s_grappleAction = GetPrivateProfileIntA("Parry", "ParryGrappleAction", 0x79, ini);
    GetPrivateProfileStringA("Parry", "ParryShoveAnim", s_parryShoveAnim, s_parryShoveAnim, sizeof(s_parryShoveAnim), ini);
    GetPrivateProfileStringA("Parry", "ParryShoveTracks", s_parryShoveTrack, s_parryShoveTrack, sizeof(s_parryShoveTrack), ini);
    for (char* c = s_parryShoveTrack; *c; c++) *c = (char)tolower((unsigned char)*c);
    s_parryThrowType = GetPrivateProfileIntA("Parry", "ParryThrowType", 14, ini);
    if (s_parryThrowType < 13 || s_parryThrowType > 16) s_parryThrowType = 14;
    GetPrivateProfileStringA("Parry", "ParryKickDamage", "1.0", val, sizeof(val), ini);
    s_parryKickDamage = (float)atof(val);
    if (s_parryKickDamage < 0.0f) s_parryKickDamage = 0.0f;
    s_parryReaction = GetPrivateProfileIntA("Parry", "ParryReaction", 1, ini) != 0;
    GetPrivateProfileStringA("Parry", "ParryReactionTrack", s_parryReactTrack, s_parryReactTrack,
                             sizeof(s_parryReactTrack), ini);
    for (char* c = s_parryReactTrack; *c; c++) *c = (char)tolower((unsigned char)*c);
    s_reactTrackN = 0;
    for (int list = 0; list < 2; list++) {
        for (const char* p = list ? s_parryShoveTrack : s_parryReactTrack; *p && s_reactTrackN < kReactTracksMax;) {
            while (*p == ',' || *p == ' ' || *p == '\t') p++;
            size_t n = 0;
            while (p[n] && p[n] != ',' && p[n] != ' ' && p[n] != '\t') n++;
            if (n && n < sizeof(s_reactTracks[0])) {
                memcpy(s_reactTracks[s_reactTrackN], p, n);
                s_reactTracks[s_reactTrackN++][n] = 0;
            }
            p += n;
        }
        if (!list) s_reactKickN = s_reactTrackN;
    }
    if (!s_reactKickN) s_parryReaction = false;
    if (s_reactTrackN == s_reactKickN) s_parryShove = false;
    s_parryMain = GetPrivateProfileIntA("Parry", "ParryMainTrack", 1, ini) != 0;
    s_parryCamera = GetPrivateProfileIntA("Parry", "ParryCamera", 1, ini) != 0;
    s_parryKickClean = GetPrivateProfileIntA("Parry", "ParryKickClean", 1, ini) != 0;
    s_parryNoSprint  = GetPrivateProfileIntA("Parry", "ParryNoSprint", 1, ini) != 0;
    s_parryNoHandIK  = GetPrivateProfileIntA("Parry", "ParryNoHandIK", 1, ini) != 0;
    GetPrivateProfileStringA("Parry", "ParryHitTwoHanded", s_parryHit2H, s_parryHit2H, sizeof(s_parryHit2H), ini);
    s_parryDiag = GetPrivateProfileIntA("Parry", "ParryDebugLog", 0, ini) != 0;
    GetPrivateProfileStringA("Parry", "ParryPrefixes", s_parryPrefixes, s_parryPrefixes, sizeof(s_parryPrefixes), ini);
    GetPrivateProfileStringA("General", "AnimName", "Show", s_animName, sizeof(s_animName), ini);
    s_inspect = GetPrivateProfileIntA("General", "Inspect", 1, ini) != 0;
    {
        char k[64];
        GetPrivateProfileStringA("General", "InspectKey", "GAME", k, sizeof(k), ini);
        s_inspectKey = ParseKey(k);
    }
    GetPrivateProfileStringA("General", "InstantPrefixes", s_instantPrefixes, s_instantPrefixes,
                             sizeof(s_instantPrefixes), ini);
    char tmp[32];
    GetPrivateProfileStringA("General", "MaxDuration", "3.0", tmp, sizeof(tmp), ini);
    s_maxDuration = (float)atof(tmp);
    if (s_maxDuration <= 0.0f) s_maxDuration = 3.0f;
}

// ── Signature scanning ────────────────────────────────────────────────────────
static uintptr_t s_base = 0;
static uintptr_t s_textBegin = 0, s_textEnd = 0;
static uintptr_t s_rdataBegin = 0, s_rdataEnd = 0;

static bool FindSections(uintptr_t base) {
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt  = (IMAGE_NT_HEADERS64*)(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        uintptr_t b = base + sec->VirtualAddress, e = b + sec->Misc.VirtualSize;
        if (memcmp(sec->Name, ".text\0", 6) == 0)  { s_textBegin = b;  s_textEnd = e; }
        if (memcmp(sec->Name, ".rdata\0", 7) == 0) { s_rdataBegin = b; s_rdataEnd = e; }
    }
    return s_textBegin && s_rdataBegin;
}

static uintptr_t RipTarget(uintptr_t insn, int dispOffset, int insnLen) {
    return insn + insnLen + *(int32_t*)(insn + dispOffset);
}

// "48 8B ?? 05" style pattern over [begin, end) (default .text). Returns the match only if it is
// unique, or, with ripRef, the unique match whose rel32 at ripRef (instruction ending at ripRef+4)
// targets ripTarget.
static uintptr_t Scan(const char* pattern, int ripRef = -1, uintptr_t ripTarget = 0,
                      uintptr_t begin = 0, uintptr_t end = 0) {
    uint8_t bytes[128]; bool wild[128]; int n = 0;
    for (const char* p = pattern; *p && n < 128;) {
        if (*p == ' ') { p++; continue; }
        if (*p == '?') { wild[n] = true; bytes[n++] = 0; p += (p[1] == '?') ? 2 : 1; continue; }
        wild[n] = false; bytes[n++] = (uint8_t)strtoul(p, nullptr, 16); p += 2;
    }
    if (!begin) { begin = s_textBegin; end = s_textEnd; }
    uintptr_t found = 0;
    for (uintptr_t a = begin; a + n <= end; a++) {
        int i = 0;
        while (i < n && (wild[i] || *(uint8_t*)(a + i) == bytes[i])) i++;
        if (i != n) continue;
        if (ripRef >= 0 && RipTarget(a + ripRef, 0, 4) != ripTarget) continue;
        if (found) return 0;  // ambiguous
        found = a;
    }
    return found;
}

// Null-delimited string in .rdata.
static uintptr_t FindString(const char* s) {
    size_t n = strlen(s) + 1;
    for (uintptr_t a = s_rdataBegin + 1; a + n <= s_rdataEnd; a++)
        if (*(char*)(a - 1) == 0 && memcmp((void*)a, s, n) == 0) return a;
    return 0;
}

// True if `code` contains `bytes` within its first `len` bytes.
static bool CodeHas(uintptr_t code, size_t len, const char* bytes, size_t n) {
    for (size_t i = 0; i + n <= len; i++)
        if (memcmp((void*)(code + i), bytes, n) == 0) return true;
    return false;
}

// Writes `n` bytes over game code (used only for a jump made into a no-op).
static bool PatchCode(uintptr_t at, const void* bytes, size_t n) {
    DWORD old = 0;
    if (!VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)at, bytes, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
    return true;
}

// ── Game functions ────────────────────────────────────────────────────────────
typedef uint64_t (__fastcall* FnSetWeaponSlot)(void* weaponMgr, int newSlot, bool flag);
typedef uint64_t (__fastcall* FnAnimUpdate)(void* animCtrl);
typedef uint64_t (__fastcall* FnBlendCompute)(void* weaponMgr, int hand, char instant);
typedef int32_t* (__fastcall* FnResolveStateId)(void* animCtrl, int32_t* stateIdOut, void* nameStr, void* iModelObj, bool flag);
typedef void*    (__fastcall* FnGetAnimPrefix)(void* animCtrl, int slot);
typedef void     (__fastcall* FnHandTrack)(void* animCtrl);
typedef void     (__fastcall* FnWeaponInput)(void* ctrl, uint32_t action, float value, char flag);

static FnSetWeaponSlot  s_origSlot         = nullptr;
static FnAnimUpdate     s_origAnimUpdate   = nullptr;
static FnBlendCompute   s_origBlendCompute = nullptr;
static FnHandTrack      s_origHandOff      = nullptr;  // FPP vis vtable 0xAE8: hand track 3 (hand 1, weight +0x17B0)
static FnHandTrack      s_origHandMain     = nullptr;  // FPP vis vtable 0xAF0: hand track 2 (hand 0, weight +0x17AC)
static FnWeaponInput    s_origFireInput    = nullptr;  // WeaponFireController(Left/Right) vtable 0xB0
static FnWeaponInput    s_origMeleeInput   = nullptr;  // WeaponMeleeController vtable 0xB0
static FnWeaponInput    s_origBowInput     = nullptr;  // WeaponBowController vtable 0xB0
static FnResolveStateId s_resolve          = nullptr;
static FnGetAnimPrefix  s_getPrefix        = nullptr;
static int32_t**        s_sentinelPtr      = nullptr;  // engine global holding the invalid TAnimId
static void*            s_fppPrefixFn      = nullptr;  // FPP animCtrl vtable[0xAA0/8]: appends "Fpp_"
static int              s_handItemSlot     = -1;       // weaponMgr vtable slot: active item (0 = main, 1 = off)
static int              s_itemPrefixSlot   = -1;       // item+0x58 vtable slot: EngineStr* AnimPrefix
static bool             s_requestedNodesOk = false;    // weaponMgr+0x16B0/+0x16D0 confirmed in SetWeaponSlot
static bool             s_targetNodesOk    = false;    // weaponMgr+0x1670 confirmed in BlendCompute
static bool             s_canInstant       = false;
static int              s_actionOff        = 0;        // weaponMgr offset of the action state (0xBF8)

// ── Chrome Engine string struct ───────────────────────────────────────────────
struct EngineStr { const char* ptr; uint32_t length; uint32_t capacity; };

// ── State ─────────────────────────────────────────────────────────────────────
static void* volatile    s_pendingMgr    = nullptr;
static void* volatile    s_pendingItem   = nullptr;  // active item when the switch started
static volatile uint64_t s_pendingStart  = 0;
static volatile uint64_t s_pendingUntil  = 0;
static void* volatile    s_instantMgr    = nullptr;  // BlendCompute runs with instant=1 for this mgr...
static volatile uint64_t s_instantUntil  = 0;        // ...until this tick
static void* volatile    s_switchMgr     = nullptr;  // weapon manager of the last switch
static void* volatile    s_requestedItem = nullptr;  // weapon the current switch brings up
static volatile int      s_requestedHand = 0;        // ...in this hand (0 main, 1 off)
static volatile uint64_t s_hiddenAt      = 0;        // tick the weapon was put away during the switch
static void* volatile    s_showCtrl      = nullptr;  // FPP animCtrl playing the Show state...
static volatile int32_t  s_showId        = 0;
static volatile uint64_t s_showUntil     = 0;        // ...until this tick
static volatile uint64_t s_showArmedAt   = 0;
static volatile uint32_t s_showMs        = 0;
static volatile bool     s_showThisFrame = false;    // the Show drives the tracks this frame
static volatile int      s_showFrames    = 0;        // frames played
static volatile int      s_handFixes     = 0;        // hand-track updates that wanted their own state
static volatile int      s_inputBlocked  = 0;        // weapon input events dropped during the Show
static void* volatile    s_inspectMgr    = nullptr;  // the weapon's key was pressed again: inspect on this mgr
static volatile uint64_t s_inspectAt     = 0;
static volatile bool     s_showInspect   = false;    // the state playing is the inspect (input ends it)
static volatile bool     s_waitLogged    = false;
static volatile bool     s_showMain      = false;    // this state also drives the main track (MainTrack, parry)
static volatile bool     s_showMainOwn   = false;    // ...or rather this one (parry hit: the camera jolt)
static volatile int32_t  s_showMainId    = 0;
static volatile bool     s_showParry     = false;    // the state playing is a parry phase, not a Show
static volatile bool     s_showNoIK      = false;    // this Show's prefix is in ShowNoHandIK
static volatile uint64_t s_lastAttackPress = 0;      // last melee attack press (no parry in the middle of a swing)
static volatile int      s_showStopReason  = -1;     // why the last state stopped (kStopReason index), -1 = playing

static bool IsPtr(const void* p) {
    uintptr_t v = (uintptr_t)p;
    return v > 0x10000 && v < 0x000F000000000000ULL;
}

static int32_t Sentinel() { return **s_sentinelPtr; }

// The player's TPP body controller points at the same weaponMgr; only the FPP one has Show tracks.
static bool IsFppCtrl(void* animCtrl) {
    if (!s_fppPrefixFn) return true;
    __try { return (*(void***)animCtrl)[0xAA0 / 8] == s_fppPrefixFn; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Same main/off-hand choice as GetAnimPrefix (FUN_180C66230).
static void* PickHand(void* main, void* off) { return (off && !main) ? off : main; }

// Item the animation system treats as "in hand".
static void* ActiveItem(void* weaponMgr) {
    __try {
        auto get = (void*(__fastcall*)(void*, int))(*(void***)weaponMgr)[s_handItemSlot];
        void* off  = get(weaponMgr, 1);
        void* main = get(weaponMgr, 0);
        return PickHand(main, off);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

// Item SetWeaponSlot asked for (list nodes: [0] = list head, [1] = object).
static void* RequestedItem(void* weaponMgr, int* hand = nullptr) {
    __try {
        char* m = (char*)weaponMgr;
        void* main = *(void**)(m + 0x16B0) ? *(void**)(m + 0x16B8) : nullptr;
        void* off  = *(void**)(m + 0x16D0) ? *(void**)(m + 0x16D8) : nullptr;
        if (hand) *hand = (off && !main) ? 1 : 0;
        return PickHand(main, off);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static bool ItemPrefix(void* item, char* out, size_t outSize) {
    out[0] = 0;
    if (!IsPtr(item) || s_itemPrefixSlot < 0) return false;
    __try {
        void* comp = (char*)item + 0x58;
        auto ps = (EngineStr*)((void*(__fastcall*)(void*))(*(void***)comp)[s_itemPrefixSlot])(comp);
        if (!IsPtr(ps) || !IsPtr(ps->ptr) || ps->length >= outSize) return false;
        memcpy(out, ps->ptr, ps->length); out[ps->length] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool PrefixInList(const char* list, const char* prefix) {
    size_t n = strlen(prefix);
    if (!n) return false;
    for (const char* p = list; *p;) {
        while (*p == ' ' || *p == ',') p++;
        const char* e = p;
        while (*e && *e != ',') e++;
        const char* t = e;
        while (t > p && t[-1] == ' ') t--;
        if ((size_t)(t - p) == n && _strnicmp(p, prefix, n) == 0) return true;
        p = e;
    }
    return false;
}

static bool PrefixListed(const char* prefix) { return PrefixInList(s_instantPrefixes, prefix); }

// ── Firearm arm pose ──────────────────────────────────────────────────────────
// Dying Light poses the arms of a firearm with its own per-hand layers (Stand / Aim_Stand, noise, fire), not with the
// hand tracks: FPP vis vtable 0xAA8 (FUN_180BFD250) moves a weight per hand, vis+0x2F38 / +0x2F3C, towards 1 in
// 0.3 s while that hand holds a firearm (FUN_180C15210: pistols, revolvers, SMGs, rifles, shotguns, crossbow...) and
// sets both to 0 while climbing, jumping or falling. After the animation tree, FUN_180C00670 replaces every arm bone
// with lerp(bone, firearm pose, weight). So on the ground the firearm's stand covered the Show played on the hand
// tracks (seen only in the air), and after a firearm the weight took 0.3 s to fall, pulling the next weapon's Show
// towards the gun pose. While a Show plays both weights stay 0; afterwards the game raises them again in 0.3 s.
typedef void (__fastcall* FnFirearmArms)(void* vis);
static FnFirearmArms s_origFirearmArms = nullptr;
static int32_t       s_armPoseOff      = 0;      // vis+0x2F38
static bool          s_armPoseLogged   = false;  // one log line per Show
static int           s_armPoseLines    = 0;

static void HideFirearmPose(void* vis) {
    if (!s_armPoseOff) return;
    __try {
        float* w = (float*)((char*)vis + s_armPoseOff);
        if (!s_armPoseLogged && (w[0] > 0.0f || w[1] > 0.0f)) {
            s_armPoseLogged = true;
            if (s_armPoseLines++ < 60) Log("  firearm arm pose %.2f/%.2f held off during the Show", w[0], w[1]);
        }
        w[0] = 0.0f;
        w[1] = 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ── Player input (v40) ────────────────────────────────────────────────────────
// The player's OnInput(this = player + 0x8F0, action, value, flag) (FUN_180B980C0) gets every player action, the
// mod's two included: a press comes with value > 0, the release with 0. flag set: the game skips the press (slot keys).
typedef void (__fastcall* FnPlayerInput)(void* self, uint32_t action, float value, char flag);
static FnPlayerInput s_origPlayerInput = nullptr;
static void TryInspect(void* weaponMgr, const char* what, uintptr_t caller);
static bool          s_actParryDown    = false;
static bool          s_actInspectDown  = false;
static int           s_actLines        = 0;

static void __fastcall hkPlayerInput(void* self, uint32_t action, float value, char flag) {
    if (action == kActParry || action == kActInspect) {
        bool down = value > 0.0f;
        bool& state = action == kActParry ? s_actParryDown : s_actInspectDown;
        if (down != state && s_actLines < 200) {
            s_actLines++;
            Log("[Input] %s %s (value %.2f, flag %d)", action == kActParry ? "Parry" : "Inspect",
                down ? "pressed" : "released", value, flag);
        }
        bool pressed = down && !state && !flag;
        state = down;
        if (pressed && action == kActInspect && s_enabled && s_inspect)
            TryInspect((char*)self - 0x8F0, "Inspect key", (uintptr_t)_ReturnAddress());
    }
    s_origPlayerInput(self, action, value, flag);
}

static void __fastcall hkFirearmArms(void* vis) {
    s_origFirearmArms(vis);
    if (s_showCtrl == vis) HideFirearmPose(vis);
}

// A weapon switch is waiting for its Show. v40: one whose FPP ctrl never updates (the game's own switch while the
// level loads, RVA 0x4CDC14) stayed pending forever and refused every inspect / parry; past its 2 s it is dropped.
static bool SwitchPending() {
    if (!s_pendingMgr) return false;
    if (GetTickCount64() <= s_pendingUntil + 500) return true;
    s_pendingMgr = nullptr;
    s_instantMgr = nullptr;
    Log("  pending switch dropped: its weapon never became active");
    return false;
}

// ── Inspect request ───────────────────────────────────────────────────────────
// weaponMgr is the player (the input handler's this - 0x8F0); AnimUpdateShow starts it on the player's FPP ctrl.
static void TryInspect(void* weaponMgr, const char* what, uintptr_t caller) {
    const char* why = SwitchPending() ? "a switch is pending" : s_showCtrl ? (s_showParry ? "the guard is up" :
                      s_showInspect ? "already inspecting" : "the Show plays") : nullptr;
    if (!why) {
        s_inspectMgr = weaponMgr;
        s_inspectAt  = GetTickCount64();
    }
    Log("[Inspect] %s%s%s (from RVA 0x%llX)", what, why ? ", ignored: " : "", why ? why : "",
        (unsigned long long)(caller - s_base));
}

// ── SetWeaponSlot hook ────────────────────────────────────────────────────────
// Called when the switch starts: the old weapon is still active and the new one only requested.
static uint64_t __fastcall hkSetWeaponSlot(void* weaponMgr, int newSlot, bool flag) {
    uintptr_t caller = (uintptr_t)_ReturnAddress();
    int prevSlot = -1;
    __try { prevSlot = *(int*)((char*)weaponMgr + 0x2A50); } __except (EXCEPTION_EXECUTE_HANDLER) {}

    uint64_t ret = s_origSlot(weaponMgr, newSlot, flag);
    bool ok = (uint8_t)ret != 0;
    // v39 inspect: the slot keys (1-4) call SetWeaponSlot even for the slot already in hand (input handler,
    // FUN_180B98xxx: mov edx,<slot> / call SetWeaponSlot, no check); like Bad Blood, pressing it again inspects
    if (s_enabled && s_inspect && newSlot >= 0 && newSlot == prevSlot) {
        char what[64];
        sprintf_s(what, "slot %d pressed again", newSlot);
        TryInspect(weaponMgr, what, caller);
    }
    if (s_enabled && ok && newSlot >= 0 && newSlot != prevSlot) {
        uint64_t now = GetTickCount64();
        void* active    = s_handItemSlot >= 0 ? ActiveItem(weaponMgr) : nullptr;
        int requestedHand = 0;
        void* requested = s_requestedNodesOk ? RequestedItem(weaponMgr, &requestedHand) : nullptr;
        // switching back to the weapon that is still active (old one not lowered yet): show it again
        s_pendingItem   = (requested && requested == active) ? nullptr : active;
        s_switchMgr     = weaponMgr;
        s_requestedItem = requested;
        s_requestedHand = requestedHand;
        s_hiddenAt      = 0;
        s_pendingStart  = now;
        s_pendingUntil  = now + 2000;
        s_pendingMgr    = weaponMgr;

        char prefix[64] = "";
        bool instant = false;
        if (s_canInstant && s_origBlendCompute && ItemPrefix(requested, prefix, sizeof(prefix)) &&
            PrefixListed(prefix)) {
            s_instantUntil = now + 2000;
            s_instantMgr   = weaponMgr;
            instant = true;
        }
        Log("[SetWeaponSlot] mgr=%p slot %d -> %d, requested '%s'%s (from RVA 0x%llX)", weaponMgr, prevSlot,
            newSlot, prefix, instant ? " (instant)" : "", (unsigned long long)(caller - s_base));
    }
    return ret;
}

static void TraceShow(void* animCtrl, const char* prefix);

// The weapon in hand cuts (1), is blunt (0) or neither / unknown (-1), as FUN_180DCCAA0 decides it from the item
// component (item+0x58): vtable 0xD08 flags (0x10 cutting, 8 blunt), else vtable 0x988 damage type (0x12 BLUNT, 1 CUT).
static int WeaponCuts(char* player) {
    if (s_handItemSlot < 0 || !IsPtr(player)) return -1;
    __try {
        char* item = (char*)ActiveItem(player);
        if (!IsPtr(item)) return -1;
        void* comp = item + 0x58;
        void** vt = *(void***)comp;
        uint32_t flags = ((uint32_t(__fastcall*)(void*))vt[0xD08 / 8])(comp);
        if (flags & 0x10) return 1;
        if (flags & 0x08) return 0;
        int dt = ((int(__fastcall*)(void*))vt[0x988 / 8])(comp);
        return dt == 0x12 ? 0 : dt == 0x01 ? 1 : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// Resolve the Show state for the weapon currently in hand and start playing it.
static void ArmEquip(void* animCtrl, bool inspect = false) {
    const char* animName = inspect ? s_inspectName : s_animName;
    float maxDuration = inspect ? kInspectMaxDuration : s_maxDuration;
    char prefix[64] = "?";
    if (s_getPrefix) {
        __try {
            auto ps = (EngineStr*)s_getPrefix(animCtrl, -1);
            if (IsPtr(ps) && IsPtr(ps->ptr) && ps->length < sizeof(prefix)) {
                memcpy(prefix, ps->ptr, ps->length); prefix[ps->length] = 0;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    void* sub40 = (char*)animCtrl + 0x40;
    void* iModelObj = nullptr;
    __try {
        void** vt = *(void***)sub40;
        iModelObj = ((void*(__fastcall*)(void*))vt[1])(sub40);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("  ERR: IModelObject threw"); return; }
    if (!IsPtr(iModelObj)) { Log("  ERR: no IModelObject"); return; }

    EngineStr es = { animName, (uint32_t)strlen(animName), (uint32_t)strlen(animName) };
    int32_t sentinel = Sentinel();
    int32_t stateId = sentinel;
    __try { s_resolve(animCtrl, &stateId, &es, iModelObj, false); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("  ERR: resolver threw"); return; }
    char* player = nullptr;
    __try { player = *(char**)((char*)animCtrl + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    int cuts = WeaponCuts(player);
    if (stateId == sentinel) {
        Log("  prefix '%s': no Fpp_%s_%s track, skipped", prefix, prefix, animName);
        return;
    }

    float duration = 0.0f;
    __try {
        void** vt = *(void***)animCtrl;
        duration = ((float(__fastcall*)(void*, int32_t*))vt[0xD38 / 8])(animCtrl, &stateId);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("  ERR: duration threw"); return; }
    if (!(duration > 0.0f && duration <= maxDuration)) {
        Log("  prefix '%s': bad duration %.3f, skipped", prefix, duration);
        return;
    }

    uint64_t now = GetTickCount64();
    s_showId        = stateId;
    s_showMs        = (uint32_t)(duration * 1000.0f);
    s_showArmedAt   = now;
    s_showUntil     = now + s_showMs;
    s_showFrames    = 0;
    s_handFixes     = 0;
    s_inputBlocked  = 0;
    s_waitLogged    = false;
    s_showThisFrame = false;
    s_showMain      = s_mainTrack;
    s_showMainOwn   = false;
    s_showParry     = false;
    s_showInspect   = inspect;
    s_showNoIK      = PrefixInList(s_showNoHandIK, prefix);
    s_showCtrl      = animCtrl;
    s_armPoseLogged = false;
    Log("  prefix '%s': Fpp_%s_%s id=0x%X %.3fs (%s weapon)", prefix, prefix, animName, stateId, duration,
        cuts == 1 ? "cutting" : cuts == 0 ? "blunt" : "other");
    if (s_origFirearmArms) HideFirearmPose(animCtrl);  // also drops the previous firearm's pose at once
    TraceShow(animCtrl, prefix);
}

static const char* const kStopReason[] = { "done", "weapon put away", "game action took over",
                                           "game action never ended" };

static void StopShow(void* animCtrl, int reason) {
    s_showCtrl      = nullptr;
    s_showThisFrame = false;
    s_showStopReason = reason;
    if (s_showParry) {
        if (reason) Log("  [Parry] phase stopped: %s after %d frames", kStopReason[reason], s_showFrames);
    } else {
        Log("  %s %s: %d frames in %llu ms", s_showInspect ? "Inspect" : "Show", kStopReason[reason], s_showFrames,
            (unsigned long long)(GetTickCount64() - s_showArmedAt));
        if (s_handFixes) Log("    %d hand-track updates had their own state", s_handFixes);
        if (s_inputBlocked) Log("    %d weapon input events ignored", s_inputBlocked);
    }
    // MainTrack: a landing one-shot started during the Show did not count down: drop it
    if (s_showMain) {
        __try {
            int32_t* oneShot = (int32_t*)((char*)animCtrl + 0x182C);
            if (*oneShot != Sentinel()) *oneShot = Sentinel();
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
}

// True if the game's own action state (medkit, interaction...) is active.
static bool GameActionActive(char* action, int32_t* gameId) {
    __try {
        if (!action[0x10]) return false;
        *gameId = *(int32_t*)(action + 0x44 + *(int32_t*)(action + 0x38) * 0xC);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
}

// MainTrack: runs AnimUpdate with the weapon manager's action state set to "Show, phase 0" so that
// its first, top-priority branch plays the Show state on the main track.
struct ActionState { uint8_t active; int32_t phase; int32_t id0; };

static void BeginShow(char* action, ActionState* saved) {
    __try {
        saved->active = action[0x10];
        saved->phase  = *(int32_t*)(action + 0x38);
        saved->id0    = *(int32_t*)(action + 0x44);
        *(int32_t*)(action + 0x44) = s_showMainOwn ? s_showMainId : s_showId;
        *(int32_t*)(action + 0x38) = 0;
        action[0x10] = 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static void EndShow(char* action, const ActionState* saved) {
    __try {
        action[0x10] = saved->active;
        *(int32_t*)(action + 0x38) = saved->phase;
        *(int32_t*)(action + 0x44) = saved->id0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ── Skill-gated moves ─────────────────────────────────────────────────────────
static bool s_unlockChargeOk = false, s_unlockWhirlwindOk = false, s_unlockStompOk = false;
static bool s_unlockJumpAttackOk = false, s_unlockGroundPoundOk = false;
static bool s_unlockLogged = false, s_unlockFailLogged = false;
static char** s_propsGlobal = nullptr;   // the game's global property holder, read from the stomp getter

// Variable behind a player property, same path as the game's getters.
static char* PropertyVar(char* props, int offset) {
    char* var = *(char**)(props + offset);
    return IsPtr(var) ? var : nullptr;
}

// Same choice as the game's getters (FUN_180D8CDE0). PlayerDI's vtable+0x9C8 returns false, so the
// player reads the global holder and its own +0xE58 stays null.
static char* PropertyHolder(char* player) {
    if (player[0x50] && !((bool(__fastcall*)(void*))(*(void***)player)[0x9C8 / 8])(player))
        return *s_propsGlobal;
    return *(char**)(player + 0xE58);
}

static void ApplyUnlocks(void* animCtrl) {
    __try {
        char* player = *(char**)((char*)animCtrl + 0x50);
        if (!IsPtr(player)) return;
        char* holder = PropertyHolder(player);
        char** propsPtr = IsPtr(holder) ? *(char***)(holder + 0xD0) : nullptr;
        if (!IsPtr(propsPtr) || !IsPtr(*propsPtr)) {
            if (!s_unlockFailLogged && !s_unlockLogged) {
                s_unlockFailLogged = true;
                Log("Skills not reachable yet: player %p, flag %d, holder %p", player, player[0x50], holder);
            }
            return;
        }
        char* props = *propsPtr;

        char* charge      = s_unlockChargeOk      ? PropertyVar(props, 0x1D28) : nullptr;
        char* whirlwind   = s_unlockWhirlwindOk   ? PropertyVar(props, 0x1D20) : nullptr;
        char* stomp       = s_unlockStompOk       ? PropertyVar(props, 0x608)  : nullptr;
        char* jumpAttack  = s_unlockJumpAttackOk  ? PropertyVar(props, 0x1E00) : nullptr;
        char* groundPound = s_unlockGroundPoundOk ? PropertyVar(props, 0x1100) : nullptr;
        char* minHeight   = s_unlockGroundPoundOk ? PropertyVar(props, 0x1128) : nullptr;
        if (!s_unlockLogged) {
            s_unlockLogged = true;
            Log("Skills before unlock: ChargeAttack %d, WhirlwindCharge %d, StompLevel %.0f, "
                "JumpAttackHit %d, GroundPound %.0f, GroundPoundMinHeight %.1f",
                charge ? (charge[8] & 1) : -1, whirlwind ? (whirlwind[8] & 1) : -1,
                stomp ? *(float*)(stomp + 8) : -99.0f, jumpAttack ? (jumpAttack[8] & 1) : -1,
                groundPound ? *(float*)(groundPound + 8) : -99.0f, minHeight ? *(float*)(minHeight + 8) : -99.0f);
        }
        if (charge)     charge[8] |= 1;
        if (whirlwind)  whirlwind[8] |= 1;
        if (stomp && *(float*)(stomp + 8) < 1.0f) *(float*)(stomp + 8) = 1.0f;  // StompFinisher_Level1
        if (jumpAttack) jumpAttack[8] |= 1;
        if (groundPound && *(float*)(groundPound + 8) < 1.0f) *(float*)(groundPound + 8) = 1.0f;
        if (minHeight && s_groundPoundMinHeight > 0.0f) *(float*)(minHeight + 8) = s_groundPoundMinHeight;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ── Track trace ───────────────────────────────────────────────────────────────
// After a contact in the air, and during a firearm's Show: logs what the FPP tracks and the grab controller
// (player+0xBB8) do for 5 s, one line per change. A track id is the index of the track in the sorted
// anims_player bank; -1 means the name did not resolve. Hands: wanted (track +0x10) / playing (node +0x24).
static char*    s_tracePlayer = nullptr;
static uint64_t s_traceStart  = 0;
static int      s_traceLines  = 0;
static int      s_showTraces  = 0;
static int32_t  s_traceLast[10] = {};
static char* TrackOf(void* holder);

static void TraceStart(char* player) {
    s_tracePlayer = player;
    s_traceStart = GetTickCount64();
    memset(s_traceLast, 0, sizeof(s_traceLast));
}

// Firearm Shows (the pistol's is not seen in game): trace the first 10.
static void TraceShow(void* animCtrl, const char* prefix) {
    static const char* const kMelee[] = { "knife", "stick", "stick2close", "stick2heavy", "gnome", "fist",
                                          "fistinfection", "shield", nullptr };
    if (!s_logEnabled || s_showTraces >= 10 || s_traceLines >= 400) return;
    for (const char* const* m = kMelee; *m; m++)
        if (_stricmp(prefix, *m) == 0) return;
    s_showTraces++;
    __try { TraceStart(*(char**)((char*)animCtrl + 0x50)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { s_tracePlayer = nullptr; }
}

static void TraceJump(void* animCtrl) {
    __try {
        uint64_t now = GetTickCount64();
        if (now - s_traceStart > 5000 || s_traceLines >= 400 || !IsFppCtrl(animCtrl)) return;
        char* player = *(char**)((char*)animCtrl + 0x50);
        if (player != s_tracePlayer) return;
        void* mainHolder = ((void*(__fastcall*)(void*))(*(void***)animCtrl)[0x8F0 / 8])(animCtrl);
        char* holders = *(char**)((char*)animCtrl + 0x1A8);
        char* node0 = *(char**)(holders + 0x10);
        char* node1 = *(char**)(holders + 0x18);
        char* main  = TrackOf(mainHolder);
        char* hand0 = TrackOf(node0);
        char* hand1 = TrackOf(node1);
        char* grab  = *(char**)(player + 0xBB8);
        void** vt   = *(void***)player;
        int32_t cur[10] = {
            *(int32_t*)(main + 0x10), *(int32_t*)((char*)mainHolder + 0x24), *(int32_t*)(hand0 + 0x10),
            *(int32_t*)(hand1 + 0x10), grab[0x10], *(int32_t*)(grab + 0xCC),
            ((int(__fastcall*)(void*))vt[0x368 / 8])(player), ((int(__fastcall*)(void*))vt[0x370 / 8])(player),
            *(int32_t*)(node0 + 0x24), *(int32_t*)(node1 + 0x24) };
        if (memcmp(cur, s_traceLast, sizeof(cur)) == 0) return;
        memcpy(s_traceLast, cur, sizeof(cur));
        s_traceLines++;
        float buf[16];
        float* pos = ((float*(__fastcall*)(void*, float*))vt[0x270 / 8])(player, buf);
        Log("  +%llu ms: main 0x%X (playing 0x%X), hands 0x%X/0x%X (playing 0x%X/0x%X), grab active %d, phase %d, "
            "type %d, set %d, y %.2f", (unsigned long long)(now - s_traceStart), cur[0], cur[1], cur[2], cur[3],
            cur[8], cur[9], cur[4], cur[5], cur[6], cur[7], pos[1]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ── Camera during the attack while falling ────────────────────────────────────
// Bad Blood's PvP grab keeps the view on the victim. DL1's player grab sets the camera pitch to 0 on its
// first frame and leaves it there, so the drop attack shows the horizon. From the contact until the grab of
// type 7 / 8 ends, the plugin points the look pitch at the enemy's chest every frame, smoothed: eye = FPP
// model bone "head", target = enemy bone "spine2" (the enemy object is its own IModelObject, as in the AI
// code at FUN_1805EC4D0). Without bones: player position + 1.6 m / enemy position + 0.6 m.
// Look pitch (degrees, negative = down): player+0x1170 (aim, read by the melee code) and +0x1178 (camera,
// integrated from the mouse by FUN_180BA1350). Offsets read from the look setter FUN_180BA1C00.
typedef int    (__fastcall* FnBoneId)(void* model, const char* name);   // IModelObject::GetElementOrBoneElementID
typedef float* (__fastcall* FnBonePos)(void* model, float* out, int id); // IModelObject::GetElementWorldPos
static FnBoneId  s_boneId       = nullptr;
static FnBonePos s_bonePos      = nullptr;
static int32_t  s_pitchOff[2]   = {};
static char*    s_holdPlayer    = nullptr;  // attack while falling running: the camera follows s_holdTarget
static char*    s_holdTarget    = nullptr;
static int      s_holdBone      = -1;       // enemy chest bone, -1 = none
static void*    s_eyeModel      = nullptr;  // FPP model whose "head" bone is s_eyeBone
static int      s_eyeBone       = -1;
static float    s_holdPitch     = 0.0f;
static uint64_t s_holdStart     = 0;
static LARGE_INTEGER s_holdTick = {};
static bool     s_holdSeen      = false;    // the grab became active
static int32_t  s_holdPhase     = 0;        // its phase then (Begin, in the air)
static uint64_t s_holdLandAt    = 0;        // the phase changed (FinishWins): landed on the enemy
static int      s_holdLines     = 0;
static uint64_t s_holdLogAt     = 0;
// JumpAttackPushBack: Bad Blood's two-hit ending is made for a one-handed weapon; with a long two-handed one the shaft
// hits the head and the weapon's end the ground (v23 test). v24 moved the enemy once at the landing, along the line
// between the two positions: the v24 log shows that line was only 0.10 m long (no real direction) and the game put both
// bodies back on the same spot right after (distance 0.00 until the end). The grab start (FUN_180D2F1D0) hands the
// player to the enemy (enemy vtable 0x508), which keeps itself on the player. Now the enemy is put back every frame,
// from the landing until the grab ends, at the player's landing spot + this many metres along the player's facing at
// the landing (camera yaw, player+0x1174), reached in 0.25 s (IControlObject::SetWorldPosition / GetWorldPosition on
// enemy+0x18, engine exports; the height stays the enemy's own).
typedef void   (__fastcall* FnSetWorldPos)(void* controlObject, const float* pos);
typedef float* (__fastcall* FnGetWorldPos)(void* controlObject, float* out);  // vec3 by value: hidden return pointer
static FnSetWorldPos s_setWorldPos = nullptr;
static FnGetWorldPos s_getWorldPos = nullptr;
static bool     s_pushOn        = false;    // landed in the two-hit ending: the enemy is held ahead
static float    s_pushAnchor[2] = {};       // player's landing spot (x, z)
static float    s_pushDir[2]    = {};       // player's facing at the landing (x, z)
static int      s_pushLogged    = 0;
static uint64_t s_pushLogAt     = 0;
static bool     s_camGiven      = false;    // JumpAttackCameraTime reached: the camera is the player's again

static float* PositionOf(char* obj, float* out);

static float FlatDistance(char* a, char* b) {
    float pa[4], pb[4];
    PositionOf(a, pa);
    PositionOf(b, pb);
    float dx = pb[0] - pa[0], dz = pb[2] - pa[2];
    return sqrtf(dx * dx + dz * dz);
}

static void PushStart(char* player, uint64_t now) {
    float pp[4];
    PositionOf(player, pp);
    float yaw = *(float*)(player + s_pitchOff[1] - 4) / 57.29578f;  // camera yaw, just before the camera pitch
    s_pushAnchor[0] = pp[0];
    s_pushAnchor[1] = pp[2];
    s_pushDir[0] = cosf(yaw);
    s_pushDir[1] = sinf(yaw);
    s_pushOn = true;
    s_pushLogged = 0;
    if (s_holdLines < 80) {
        s_holdLines++;
        Log("  +%llu ms: landed, enemy held %.2f m ahead for the long weapon: player %.2f %.2f, facing %.0f deg, "
            "distance %.2f", (unsigned long long)(now - s_holdStart), s_jumpPush, pp[0], pp[2], yaw * 57.29578f,
            FlatDistance(player, s_holdTarget));
    }
}

// Every frame after AnimUpdate while the grab runs: the logged "before" says where the game left the enemy.
static void PushHold(char* player, uint64_t now) {
    float ramp = (float)(now - s_holdLandAt) / 250.0f;
    if (ramp > 1.0f) ramp = 1.0f;
    float d = s_jumpPush * ramp;
    float before[4], after[4];
    s_getWorldPos(s_holdTarget + 0x18, before);
    float want[3] = { s_pushAnchor[0] + s_pushDir[0] * d, before[1], s_pushAnchor[1] + s_pushDir[1] * d };
    s_setWorldPos(s_holdTarget + 0x18, want);
    s_getWorldPos(s_holdTarget + 0x18, after);
    if ((s_pushLogged < 3 || now >= s_pushLogAt) && s_holdLines < 80) {  // the first 3 frames, then every 250 ms
        s_pushLogged++;
        s_pushLogAt = now + 250;
        s_holdLines++;
        float pp[4];
        PositionOf(player, pp);
        Log("  +%llu ms: push %.2f m: enemy %.2f %.2f -> %.2f %.2f (now %.2f %.2f), player %.2f %.2f, distance %.2f",
            (unsigned long long)(now - s_holdStart), d, before[0], before[2], want[0], want[2], after[0], after[2],
            pp[0], pp[2], FlatDistance(player, s_holdTarget));
    }
}

static int FindBone(void* model, const char* const* names) {
    if (!s_boneId) return -1;
    for (; *names; names++) {
        int id = s_boneId(model, *names);
        if (id >= 0) return id;
    }
    return -1;
}

static float* PositionOf(char* obj, float* out) {
    return ((float*(__fastcall*)(void*, float*))(*(void***)obj)[0x270 / 8])(obj, out);
}

static bool Near(const float* a, const float* b, float d) {
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z < d * d;
}

// Enemy chest; false = 0.6 m above its position (no bone, or the bone is far from the object).
static bool TargetPoint(float* out) {
    float pos[4];
    PositionOf(s_holdTarget, pos);
    if (s_holdBone >= 0) {
        s_bonePos(s_holdTarget, out, s_holdBone);
        if (Near(out, pos, 4.0f)) return true;
    }
    out[0] = pos[0]; out[1] = pos[1] + 0.6f; out[2] = pos[2];
    return false;
}

// Player's eye: the FPP model's "head" bone; false = 1.6 m above the player's position.
static bool EyePoint(void* animCtrl, char* player, float* out) {
    float pos[4];
    PositionOf(player, pos);
    char* holder = (char*)animCtrl + 0x40;
    void* model = ((void*(__fastcall*)(void*))(*(void***)holder)[1])(holder);
    if (model != s_eyeModel) {
        static const char* const kHead[] = { "head", nullptr };
        s_eyeModel = model;
        s_eyeBone = IsPtr(model) ? FindBone(model, kHead) : -1;
    }
    if (s_eyeBone >= 0) {
        s_bonePos(model, out, s_eyeBone);
        if (Near(out, pos, 3.0f)) return true;
    }
    out[0] = pos[0]; out[1] = pos[1] + 1.6f; out[2] = pos[2];
    return false;
}

static void HoldPitchStart(char* ctrl, char* target, uint64_t now) {
    __try {
        static const char* const kChest[] = { "spine2", "spine1", "spine", "pelvis", nullptr };
        char* player = (char*)((void*(__fastcall*)(void*))(*(void***)ctrl)[0x20 / 8])(ctrl);
        s_holdBone = FindBone(target, kChest);
        s_holdPitch = *(float*)(player + s_pitchOff[1]);
        s_holdTarget = target;
        s_holdPlayer = player;
        s_holdStart = now;
        s_holdLogAt = 0;
        s_holdSeen = false;
        s_holdLandAt = 0;
        s_pushOn = false;
        s_camGiven = false;
        QueryPerformanceCounter(&s_holdTick);
        if (s_holdLines < 80) {
            s_holdLines++;
            Log("  camera follows %p (chest bone %d), pitch %.0f at the contact", target, s_holdBone, s_holdPitch);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { s_holdPlayer = nullptr; }
}

// After AnimUpdate: aims the pitch at the enemy while the jump attack grab (type 7 / 8) runs, until
// JumpAttackCameraTime after the landing (the enemy is still sliding away from the kick).
static void HoldPitch(void* animCtrl) {
    __try {
        if (!IsFppCtrl(animCtrl)) return;
        char* player = *(char**)((char*)animCtrl + 0x50);
        if (player != s_holdPlayer) return;
        uint64_t now = GetTickCount64();
        int type = ((int(__fastcall*)(void*))(*(void***)player)[0x368 / 8])(player);
        char* grab = *(char**)(player + 0xBB8);
        bool active = grab[0x10] && (type == 7 || type == 8);
        if (active) {
            int32_t phase = *(int32_t*)(grab + 0xCC);
            if (!s_holdSeen) s_holdSeen = true, s_holdPhase = phase;
            else if (!s_holdLandAt && phase != s_holdPhase) s_holdLandAt = now;
            if (s_holdLandAt && type == 8 && s_jumpPush > 0.0f && s_setWorldPos) {
                if (!s_pushOn) PushStart(player, now);
                PushHold(player, now);
            }
        }
        bool given = s_holdLandAt && s_jumpCameraMs && now - s_holdLandAt >= s_jumpCameraMs;
        bool over = (!active && (s_holdSeen || now - s_holdStart > 500)) || now - s_holdStart > 6000;
        if (over || given) {
            if (s_holdLines < 80 && !s_camGiven) {
                s_holdLines++;
                Log("  +%llu ms: camera released at %.0f deg (%s)", (unsigned long long)(now - s_holdStart),
                    s_holdPitch, given && !over ? "time after the landing" : "move over");
            }
            s_camGiven = true;
            if (over || !s_pushOn) {  // the push goes on until the grab ends, the camera is the player's again
                if (s_pushOn && s_holdLines < 80) {
                    s_holdLines++;
                    Log("  +%llu ms: grab over, enemy let go %.2f m from the player",
                        (unsigned long long)(now - s_holdStart), FlatDistance(player, s_holdTarget));
                }
                s_pushOn = false;
                s_holdPlayer = nullptr;
            }
            return;
        }
        float eye[4], tgt[4];
        bool eyeBone = EyePoint(animCtrl, player, eye);
        bool tgtBone = TargetPoint(tgt);
        float dx = tgt[0] - eye[0], dy = tgt[1] - eye[1], dz = tgt[2] - eye[2];
        float want = atan2f(dy, sqrtf(dx * dx + dz * dz)) * 57.29578f;
        if (want < -85.0f) want = -85.0f;
        if (want > 30.0f) want = 30.0f;
        LARGE_INTEGER tick, freq;
        QueryPerformanceCounter(&tick);
        QueryPerformanceFrequency(&freq);
        float dt = (float)(tick.QuadPart - s_holdTick.QuadPart) / (float)freq.QuadPart;
        s_holdTick = tick;
        if (dt > 0.1f) dt = 0.1f;
        s_holdPitch += (want - s_holdPitch) * (1.0f - expf(-dt * 10.0f));  // reaches the target in ~0.3 s
        float* cam = (float*)(player + s_pitchOff[1]);
        if (now >= s_holdLogAt && s_holdLines < 80) {
            s_holdLines++;
            s_holdLogAt = now + 250;
            Log("  +%llu ms: eye %.2f %.2f %.2f (%s), enemy %.2f %.2f %.2f (%s), distance %.2f, game %.0f, camera %.0f -> %.0f",
                (unsigned long long)(now - s_holdStart), eye[0], eye[1], eye[2], eyeBone ? "head" : "position",
                tgt[0], tgt[1], tgt[2], tgtBone ? "chest" : "position", FlatDistance(player, s_holdTarget), *cam,
                want, s_holdPitch);
        }
        *(float*)(player + s_pitchOff[0]) = s_holdPitch;
        *cam = s_holdPitch;
    } __except (EXCEPTION_EXECUTE_HANDLER) { s_holdPlayer = nullptr; }
}

// ── Out-of-breath sound after the attack (v43, to-do item 7) ──────────────────
// The player's speech FUN_180C6A890 (vtable 0xB60 of the player classes: player, speech type, int, bool, 3 floats,
// int, float) plays type 0x23 "Speech_Breath_Stamina_Low" (names: FUN_180BF65C0) as soon as an attack drains the
// stamina, over the attack's own shout. With TiredBreathDelay, when a melee attack was pressed less than that long
// ago, the call is held and made again from AnimUpdate (game thread) TiredBreathDelay after the last attack press.
typedef uint32_t (__fastcall* FnPlayerSpeech)(void* player, int type, int a3, char a4, float a5, float a6, float a7,
                                              int a8, float a9);
static FnPlayerSpeech s_origPlayerSpeech = nullptr;
static const int kSpeechBreathStaminaLow = 0x23;
struct HeldSpeech { void* player; int type, a3; char a4; float a5, a6, a7; int a8; float a9; uint64_t since; };
static HeldSpeech     s_heldBreath;
static volatile bool  s_breathHeld   = false;
static bool           s_breathReplay = false;
static int            s_breathLines  = 0;

static uint32_t __fastcall hkPlayerSpeech(void* player, int type, int a3, char a4, float a5, float a6, float a7,
                                          int a8, float a9) {
    if (type == kSpeechBreathStaminaLow && !s_breathReplay && s_enabled && s_tiredBreathDelayMs) {
        uint64_t now = GetTickCount64(), press = s_lastAttackPress;
        if (press && now - press < s_tiredBreathDelayMs) {
            if (!s_breathHeld) {
                s_heldBreath = { player, type, a3, a4, a5, a6, a7, a8, a9, now };
                s_breathHeld = true;
                if (s_breathLines++ < 40)
                    Log("[Breath] out-of-breath sound %llu ms after the attack press: held until %u ms after it",
                        (unsigned long long)(now - press), s_tiredBreathDelayMs);
            }
            return 0;
        }
    }
    return s_origPlayerSpeech(player, type, a3, a4, a5, a6, a7, a8, a9);
}

static void BreathUpdate() {
    if (!s_breathHeld) return;
    uint64_t now = GetTickCount64(), press = s_lastAttackPress;
    if (now - s_heldBreath.since > 6000) {  // the attacks went on too long: dropped, the game asks again
        s_breathHeld = false;
        Log("[Breath] held out-of-breath sound dropped (attacks kept going)");
        return;
    }
    if (press && now - press < s_tiredBreathDelayMs) return;  // another attack: later again
    s_breathHeld = false;
    HeldSpeech h = s_heldBreath;
    s_breathReplay = true;
    __try { s_origPlayerSpeech(h.player, h.type, h.a3, h.a4, h.a5, h.a6, h.a7, h.a8, h.a9); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    s_breathReplay = false;
    if (s_breathLines++ < 40) Log("[Breath] out-of-breath sound played %llu ms after it was asked",
                                  (unsigned long long)(now - h.since));
}

// ── AnimUpdate hook ───────────────────────────────────────────────────────────
static uint64_t AnimUpdateShow(void* animCtrl) {
    if ((s_unlockChargeOk || s_unlockWhirlwindOk || s_unlockStompOk || s_unlockJumpAttackOk ||
         s_unlockGroundPoundOk) && IsFppCtrl(animCtrl))
        ApplyUnlocks(animCtrl);

    void* inspectMgr = s_inspectMgr;
    if (inspectMgr && IsFppCtrl(animCtrl)) {
        void* mgr = nullptr;
        __try { mgr = *(void**)((char*)animCtrl + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (mgr == inspectMgr) {
            s_inspectMgr = nullptr;
            if (!s_showCtrl && !SwitchPending() && GetTickCount64() - s_inspectAt < 500) {
                s_switchMgr = mgr;  // whose weapon input ends the inspect
                ArmEquip(animCtrl, true);
            }
        }
    }

    void* pending = s_pendingMgr;
    if (pending || s_showCtrl == animCtrl) {
        void* mgr = nullptr;
        __try { mgr = *(void**)((char*)animCtrl + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) {}

        // Wait until the new weapon is the active item: then the resolver sees its AnimPrefix and
        // the equip anim starts when the new weapon appears.
        if (pending && mgr == pending && IsFppCtrl(animCtrl)) {
            uint64_t now = GetTickCount64();
            if (now > s_pendingUntil) {
                s_pendingMgr = nullptr;
                s_instantMgr = nullptr;
                Log("  new weapon never became active, skipped");
            } else if (s_handItemSlot < 0) {
                s_pendingMgr = nullptr;
                ArmEquip(animCtrl);
            } else {
                void* item = ActiveItem(mgr);
                if (item && item != s_pendingItem) {
                    s_pendingMgr = nullptr;
                    Log("  active %p after %llu ms", item, (unsigned long long)(now - s_pendingStart));
                    if (s_hiddenAt)
                        // Bad Blood: no Show when the hands were busy (climb, vault, medkit...)
                        Log("  weapon was put away during the switch: no Show (like Bad Blood)");
                    else
                        ArmEquip(animCtrl);
                    // keep instant mode one more moment so the raise is skipped too
                    if (s_instantMgr == mgr) s_instantUntil = now + 100;
                }
            }
        }

        if (s_showCtrl == animCtrl && IsPtr(mgr)) {
            uint64_t now = GetTickCount64();
            int reason = 0;
            if (s_hiddenAt >= s_showArmedAt) reason = 1;
            else if (now < s_showUntil) {
                char* action = nullptr;
                __try { action = *(char**)((char*)mgr + s_actionOff); } __except (EXCEPTION_EXECUTE_HANDLER) {}
                int32_t gameId = 0;
                if (IsPtr(action) && !GameActionActive(action, &gameId)) {
                    s_showFrames++;
                    s_showThisFrame = true;
                    if (!s_showMain) return s_origAnimUpdate(animCtrl);
                    ActionState saved;
                    BeginShow(action, &saved);
                    uint64_t ret = s_origAnimUpdate(animCtrl);
                    EndShow(action, &saved);
                    return ret;
                }
                if (s_showFrames == 0 && now - s_showArmedAt < 300) {
                    // a game action still runs (e.g. the old weapon's): start once it ends
                    s_showUntil = now + s_showMs;
                    s_showThisFrame = false;
                    if (!s_waitLogged) { Log("  game action 0x%X active, Show waits", gameId); s_waitLogged = true; }
                    return s_origAnimUpdate(animCtrl);
                }
                reason = s_showFrames ? 2 : 3;
                if (s_showFrames) Log("  game action 0x%X started", gameId);
            }
            StopShow(animCtrl, reason);
        }
    }
    return s_origAnimUpdate(animCtrl);
}

static void ParryUpdate(void* animCtrl);
static bool GameHasFocus();
static bool PlayerGrabActive(char* player);

// InspectKey set (or the menu keys missing): the plugin reads the key itself, as the game's Inspect weapon action would
static void InspectKeyUpdate(void* animCtrl) {
    if (!IsFppCtrl(animCtrl)) return;
    bool down = GameHasFocus() && (GetAsyncKeyState(s_inspectKey) & 0x8000) != 0;
    bool pressed = down && !s_inspectKeyDown;
    s_inspectKeyDown = down;
    if (!pressed) return;
    void* player = nullptr;
    __try { player = *(void**)((char*)animCtrl + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (player) TryInspect(player, "Inspect key (read by the plugin)", (uintptr_t)_ReturnAddress());
}

static uint64_t __fastcall hkAnimUpdate(void* animCtrl) {
    if (s_breathHeld && IsFppCtrl(animCtrl)) BreathUpdate();
    if (s_inspectKey && s_enabled && s_inspect) InspectKeyUpdate(animCtrl);
    if (s_parry) ParryUpdate(animCtrl);
    uint64_t ret = AnimUpdateShow(animCtrl);
    if (s_tracePlayer) TraceJump(animCtrl);
    if (s_holdPlayer) HoldPitch(animCtrl);
    return ret;
}

// ── Hand track hooks ──────────────────────────────────────────────────────────
// FUN_180BFF760 / FUN_180BFF450: copy the main track into hand track 3 / 2, then per-hand logic
// (carried objects, per-hand one-shots, hand weight). While the Show plays, finish like Bad Blood's
// FUN_180D7C8C0 does for its hand tracks: Show state, blend -1 (track default), speed 1, no loop.
static char* TrackOf(void* holder) { return IsPtr(holder) ? *(char**)((char*)holder + 0xD8) : nullptr; }

// MultislotAnimNode::NeedsUpdate (FUN_1810BCB60) re-applies the track when its stateId differs from
// the playing one (+0x24) or when the restart flag +0x1C is set; the apply (FUN_1810C32D0) clears it.
static void RestartNode(void* holder) { if (IsPtr(holder)) *((char*)holder + 0x1C) = 1; }

static void ApplyHandShow(void* animCtrl, int holderOff, const char* which) {
    __try {
        auto mainHolder = ((void*(__fastcall*)(void*))(*(void***)animCtrl)[0x8F0 / 8])(animCtrl);
        char* main  = TrackOf(mainHolder);
        char* holders = *(char**)((char*)animCtrl + 0x1A8);
        void* handHolder = IsPtr(holders) ? *(void**)(holders + holderOff) : nullptr;
        char* hand  = TrackOf(handHolder);
        if (!IsPtr(main) || !IsPtr(hand)) return;
        int32_t vanilla = *(int32_t*)(hand + 0x10), mainId = *(int32_t*)(main + 0x10);
        if (vanilla != mainId && vanilla != s_showId && !s_showParry) {
            if (s_handFixes++ == 0)
                Log("  %s hand track had its own state 0x%X (main 0x%X), forced to Show", which, vanilla,
                    mainId);
        }
        *(uint64_t*)(hand + 0x08) = *(uint64_t*)(main + 0x08);
        memcpy(hand + 0x10, main + 0x10, 0x1C);  // +0x10 .. +0x2B
        hand[0x2C] = main[0x2C];
        hand[0x2E] = main[0x2E];
        hand[0x2D] = 1;
        *(int32_t*)(hand + 0x10) = s_showId;
        *(float*)(hand + 0x20)   = -1.0f;
        *(float*)(hand + 0x1C)   = 1.0f;
        hand[0x2C] = 0;
        if (s_showFrames == 1) {
            RestartNode(handHolder);
            if (s_showMain && holderOff == 0x18) RestartNode(mainHolder);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static void __fastcall hkHandOff(void* animCtrl) {
    s_origHandOff(animCtrl);
    if (s_showThisFrame && s_showCtrl == animCtrl) ApplyHandShow(animCtrl, 0x18, "off-hand (1)");
}

static void __fastcall hkHandMain(void* animCtrl) {
    s_origHandMain(animCtrl);
    if (s_showThisFrame && s_showCtrl == animCtrl) ApplyHandShow(animCtrl, 0x10, "main-hand (0)");
}

// ── Weapon input hooks ────────────────────────────────────────────────────────
// Bad Blood's weapon controllers return from OnInput while the weapon is shown or hidden
// (weaponMgr+0x1CB8/+0x1CB9, e.g. BB FUN_180C77EA0), so no attack or aim starts during the Show.
// DL1 has the same OnInput(ctrl, action, value, flag) at vtable 0xB0; the owner is vtable[0x20/8].
// Releases (value 0) and the movement actions BB lets through (0-3, 0x32-0x35) still pass.
static bool ShowBlocksInput(void* ctrl, uint32_t action, float value) {
    if (!s_showCtrl || !s_showFrames || value == 0.0f || action < 4 || action - 0x32 < 4) return false;
    if (GetTickCount64() >= s_showUntil) return false;
    void* owner = nullptr;
    __try { owner = ((void*(__fastcall*)(void*))(*(void***)ctrl)[0x20 / 8])(ctrl); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (owner != s_switchMgr) return false;
    if (s_showInspect) {  // an attack / aim ends the inspect at once and goes through
        if (s_showUntil > GetTickCount64()) {
            s_showUntil = GetTickCount64();
            Log("  weapon input 0x%X ends the inspect", action);
        }
        return false;
    }
    if (s_inputBlocked++ == 0) Log("  weapon input 0x%X ignored during the Show", action);
    return true;
}

// ── Attack while falling ──────────────────────────────────────────────────────
// Same code in both games: the move starts when the player touches an enemy (FUN_180DCBC50, from the
// collision callback) while the gate FUN_180DC4900 passes. The gate wants a charge stance (+0x328) or an
// attack started in the air with the button still down (+0x770, action 0x45). A click released before the
// contact fails it, so with JumpAttackClick a press in the air counts as a charge stance until landing.
typedef char  (__fastcall* FnJumpCheck)(void* ctrl);
typedef char  (__fastcall* FnJumpTarget)(void* ctrl, void* target);
typedef void  (__fastcall* FnJumpHit)(void* ctrl, void* target, void* a3, void* a4);
typedef int   (__fastcall* FnJumpWeapon)(void* ctrl);
typedef float (__fastcall* FnActionValue)(void* ctrl, int action);

static FnJumpCheck   s_origJumpGate   = nullptr;  // FUN_180DC4900
static FnJumpTarget  s_origJumpTarget = nullptr;  // FUN_180DC6B30
static FnJumpHit     s_origJumpHit    = nullptr;  // FUN_180DCBC50
static FnJumpCheck   s_jumpAir        = nullptr;  // FUN_180DC64F0: skill, in the air for 0.2 s
static FnJumpWeapon  s_jumpWeapon     = nullptr;  // FUN_180DCCAA0: 7 cutting, 8 blunt, -1 not allowed
static FnJumpWeapon  s_origJumpWeapon = nullptr;  // its trampoline when JumpAttackKill hooks it
static FnActionValue s_actionValue    = nullptr;  // FUN_180D5EB70
static FnJumpCheck   s_jumpReady      = nullptr;  // FUN_180DCC270: gate open and the aimed enemy is a valid target
typedef void  (__fastcall* FnJumpSearch)(void* ctrl);
static FnJumpSearch  s_jumpSearch     = nullptr;  // FUN_180DC9B70: picks the enemy below (ctrl+0xA0, position +0x144)
static int      s_swingsSkipped = 0;
static char*    s_airPressCtrl  = nullptr;
static uint64_t s_airPressTime  = 0;
static uint64_t s_lastContact   = 0;
static int      s_lastGate      = -1;
static void*    s_lastTarget    = nullptr;
static int      s_lastTargetOk  = -1;
static int      s_targetLines   = 0;
static int      s_jumpLogLines  = 0;

static void LogJumpState(char* ctrl, const char* what) {
    if (!s_jumpAttackLog || s_jumpLogLines >= 300) return;
    s_jumpLogLines++;
    __try {
        char* player = (char*)((void*(__fastcall*)(void*))(*(void***)ctrl)[0x20 / 8])(ctrl);
        float buf[16];
        float* pos = ((float*(__fastcall*)(void*, float*))(*(void***)player)[0x270 / 8])(player, buf);
        // the gate wants an item in hand 0, none in hand 1 (vtable 0x798, as the gate calls it)
        auto hand = (char*(__fastcall*)(void*, int))(*(void***)player)[0x798 / 8];
        char* item = hand(player, 0);
        int itemType = -1;
        if (IsPtr(item)) itemType = ((int(__fastcall*)(void*))(*(void***)(item + 0x58))[0x1C0 / 8])(item + 0x58);
        Log("  %s: item 0x%X, off-hand %d, air+skill %d, weapon %d, stance %d, air attack %d, hold %.2f, state %d, "
            "next %d, hand %d, cooldown %.2f, busy %d, y %.2f, fall start %.2f", what, itemType, hand(player, 1) != nullptr,
            s_jumpAir(ctrl) != 0, s_jumpWeapon(ctrl),
            *(int32_t*)(ctrl + 0x328), ctrl[0x770] != 0, s_actionValue(ctrl, 0x45), *(int32_t*)(ctrl + 0x110),
            *(int32_t*)(ctrl + 0x11C), *(int32_t*)(*(char**)(player + 0xC58) + 0x38),
            *(float*)(*(char**)(player + 0x1380) + 0x5C), *(*(char**)(player + 0xBB8) + 0x10) != 0,
            pos[1], *(float*)(player + 0x1228));
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static char __fastcall hkJumpGate(char* ctrl) {
    bool pressed = s_airPressCtrl == ctrl;
    int32_t* stance = (int32_t*)(ctrl + 0x328);
    int32_t saved = *stance;
    if (pressed && saved == 0) *stance = 1;
    char passed = s_origJumpGate(ctrl);
    *stance = saved;
    if (pressed && !passed && GetTickCount64() - s_airPressTime > 300 && !s_jumpAir(ctrl)) {
        s_airPressCtrl = nullptr;
        pressed = false;
        LogJumpState(ctrl, "landed");
    }
    if ((pressed || ctrl[0x770]) && (passed != 0) != (s_lastGate == 1)) {
        s_lastGate = passed != 0;
        LogJumpState(ctrl, passed ? "gate open" : "gate closed");
    }
    return passed;
}

static char __fastcall hkJumpTarget(char* ctrl, char* target) {
    char ok = s_origJumpTarget(ctrl, target);
    if (s_jumpAttackLog && target && (target != s_lastTarget || (ok != 0) != (s_lastTargetOk == 1)) &&
        (s_airPressCtrl == ctrl || ctrl[0x770]) && s_jumpLogLines < 300 && s_targetLines < 6) {
        s_lastTarget = target;
        s_lastTargetOk = ok != 0;
        s_targetLines++;
        s_jumpLogLines++;
        __try {
            float buf[16];
            float* pos = ((float*(__fastcall*)(void*, float*))(*(void***)target)[0x270 / 8])(target, buf);
            Log("  target %p: %s, its y %.2f", target, ok ? "valid" : "rejected", pos[1]);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return ok;
}

// ── Which ending: the kick, or Bad Blood's two-hit kill ───────────────────────
// The contact FUN_180DCBC50 asks FUN_180DCCAA0 for the grab type (7 cutting weapon, 8 blunt) and hands it to the
// enemy (vtable 0x2E8), whose anim graph parameter grab_type becomes deadly_finish / deadly_finish_blunt. With the
// mod's data the two families differ by their ending: 7 = drop attack with the kick, 8 = Bad Blood's kill version
// (two hits, the head blows off at the second). JumpAttackKill picks the family from the weapon in hand instead of its
// damage type: 8 for a two-handed weapon (EItemType 0xF heavy, 0x10 two-handed close, 0x11 two-handed: item+0x58
// vtable 0x1C0, as FUN_180BFF450 / FUN_180C15210 read it), 7 for the others. The log also writes the enemy's skin
// (IModelObject::GetSkinName, engine export).
struct TtlString { char* ptr; uint32_t len; uint32_t cap; };  // ttl::string_base<char>
typedef TtlString* (__fastcall* FnGetSkinName)(const void* model, TtlString* out);
static FnGetSkinName s_getSkinName = nullptr;
static void (__cdecl* s_crtFree)(void*) = nullptr;  // the game's CRT heap (ucrtbase), not this plugin's static CRT
static char* volatile s_hitTarget = nullptr;        // enemy of the contact being handled

// The game frees the returned string with the CRT free after each call (e.g. at 0x180BBCE40).
static bool SkinName(const void* model, char* out, size_t n) {
    out[0] = 0;
    if (!s_getSkinName || !s_crtFree || !IsPtr(model)) return false;
    TtlString s = {};
    __try { s_getSkinName(model, &s); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    bool ok = false;
    __try {
        if (IsPtr(s.ptr) && s.len < n) { memcpy(out, s.ptr, s.len); out[s.len] = 0; ok = true; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (IsPtr(s.ptr)) s_crtFree(s.ptr);
    return ok;
}

// EItemType of the weapon in hand (0xC knife, 0xD one-handed, 0xF two-handed heavy, 0x10 two-handed close...), -1 = none.
static int HandItemType(char* player) {
    if (s_handItemSlot < 0) return -1;
    __try {
        char* item = (char*)ActiveItem(player);
        if (!IsPtr(item)) return -1;
        void* comp = item + 0x58;
        return ((int(__fastcall*)(void*))(*(void***)comp)[0x1C0 / 8])(comp);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// Impact sound (JumpAttackSound): each family's first-person finish track sounds like its usual weapon (7 the kick:
// cutting, 8 the two hits: blunt); the mod's data has a copy "<track>_snd<other>" with the other sound. When the
// weapon's own damage type (what FUN_180DCCAA0 returns for it: 7 cutting, 8 blunt) differs from the family it was
// given, the grab's state names ("<phase>_JumpAttack[Blunt]", resolved through ResolveStateId by FUN_180C722B0)
// are resolved with that suffix first.
static volatile int s_jumpOwnType = -1;  // the weapon's own grab type at the last contact
static volatile int s_jumpFamily  = -1;  // the grab type the enemy got

// v34 sounds: at the contact the plugin picks one of the data's three voice variants at random ("_V1".."_V3") and reads
// the weapon's sound family, the inventory field AiHitSound (params +0x228, lower case, e.g. "machete"), returned by
// vtable 0xA70 of the item's component +0x58 (the same class as its damage type, vtable 0x988; checked by the getter's
// bytes "mov rax,[rcx+0x228]; ret"). The finish tracks have a copy per family "_V<n>_<family>" with its hit sounds.
static char          s_jumpSndFamily[32] = "";
static volatile int  s_jumpVoice = 0;
static uint64_t      s_jumpPickAt = 0;
// v36: the voice is chosen when the move's first state is resolved (the fall, "Begin_JumpAttack[Blunt]", plays
// before the contact, where v34 drew it: the fall had the previous move's voice) and rotates instead of a random draw
// (the user heard the same kick voice every time): kick 1 -> 2 -> 3, smash ("...Blunt") 1 -> 2 (variant 3 removed by
// the user; its data copies stay unused).
static const int     kJumpVoices[2] = { 3, 2 };  // kick, smash
static int           s_jumpVoiceNext[2] = { 0, 0 };
static uint64_t      s_jumpVoiceAt = 0;
static void* volatile    s_jumpAnimCtrl  = nullptr;  // FPP animCtrl playing the move...
static volatile uint64_t s_jumpAnimUntil = 0;        // ...until about this tick (JumpAttackNoHandIK)

static void JumpPickSounds(char* player) {
    uint64_t now = GetTickCount64();
    if (now - s_jumpPickAt < 2000) return;  // asked on every frame of the contact: one pick per move
    s_jumpPickAt = now;
    char fam[32] = "";
    const char* why = "no item in hand";
    __try {
        // the item in hand as the game's jump attack check gets it (player vtable 0x798, hand 0, else hand 1);
        // ActiveItem() wants the weapon manager, not this object (v34 test: family '?')
        auto hand = (char*(__fastcall*)(void*, int))(*(void***)player)[0x798 / 8];
        char* item = hand(player, 0);
        if (!IsPtr(item)) item = hand(player, 1);
        if (IsPtr(item)) {
            why = "item component has no AiHitSound getter";
            // the item's component is an ItemDescWithContext (vtable 0x181563750) whose 0xA70 forwards to the
            // ItemDesc at +8 ("mov rcx,[rcx+8]; mov rax,[rcx]; jmp [rax+0xA70]"); ItemDescMelee / Weapon /
            // Firearm... have the getter itself (v34 test 2)
            void* comp = item + 0x58;
            // the jmp has a REX.W prefix (48 FF A0 70 0A 00 00, checked in the DLL: v34 test 3); both forms accepted
            static const uint8_t forwardRex[] = { 0x48, 0x8B, 0x49, 0x08, 0x48, 0x8B, 0x01, 0x48, 0xFF, 0xA0, 0x70, 0x0A, 0x00, 0x00 };
            static const uint8_t forward[] = { 0x48, 0x8B, 0x49, 0x08, 0x48, 0x8B, 0x01, 0xFF, 0xA0, 0x70, 0x0A, 0x00, 0x00 };
            static const uint8_t getter[] = { 0x48, 0x8B, 0x81, 0x28, 0x02, 0x00, 0x00, 0xC3 };
            const uint8_t* fn = nullptr;
            for (int depth = 0; depth < 4 && IsPtr(comp); depth++) {
                void** vtc = *(void***)comp;
                fn = IsPtr(vtc) ? (const uint8_t*)vtc[0xA70 / 8] : nullptr;
                if (!IsPtr((void*)fn) || (memcmp(fn, forwardRex, sizeof(forwardRex)) != 0 &&
                                          memcmp(fn, forward, sizeof(forward)) != 0)) break;
                comp = *(void**)((char*)comp + 8);
            }
            if (IsPtr((void*)fn) && memcmp(fn, getter, sizeof(getter)) != 0)
                why = "item component has no AiHitSound getter (slot bytes differ)";
            if (IsPtr((void*)fn) && memcmp(fn, getter, sizeof(getter)) == 0) {
                why = "AiHitSound empty or unexpected";
                const char* const* str = ((const char* const* (__fastcall*)(void*))fn)(comp);
                if (IsPtr((void*)str) && IsPtr((void*)*str)) {
                    uint32_t len = *(const uint32_t*)((const char*)str + 8);
                    const char* p = *str;
                    bool ok = len > 0 && len < sizeof(fam);
                    for (uint32_t i = 0; ok && i < len; i++) {
                        char c = (char)tolower((unsigned char)p[i]);
                        ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
                        fam[i] = c;
                    }
                    fam[ok ? len : 0] = 0;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { fam[0] = 0; why = "exception"; }
    memcpy(s_jumpSndFamily, fam, sizeof(fam));
    if (s_jumpAttackLog && s_jumpLogLines < 300) {
        s_jumpLogLines++;
        Log("  sounds: voice variant %d, weapon sound family '%s'%s%s", s_jumpVoice, fam[0] ? fam : "?",
            fam[0] ? "" : " - ", fam[0] ? "" : why);
    }
}

static int __fastcall hkJumpWeapon(void* ctrl) {
    int type = s_origJumpWeapon(ctrl);
    char* target = s_hitTarget;
    if (!target || (type != 7 && type != 8)) return type;
    s_jumpOwnType = s_jumpFamily = type;
    char* player = nullptr;
    __try { player = (char*)((void*(__fastcall*)(void*))(*(void***)ctrl)[0x20 / 8])(ctrl); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (s_jumpSounds && player) JumpPickSounds(player);
    if (!s_jumpKill) return type;  // JumpAttackKill=0: the game's own ending (the weapon's damage type)
    int itemType = -1;
    __try { itemType = HandItemType(player); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (itemType < 0) return type;  // weapon unknown: its damage type picks, as in v21 data
    bool twoHanded = itemType >= 0xF && itemType <= 0x11;
    int want = twoHanded ? 8 : 7;
    s_jumpFamily = want;
    // also asked by the gate on every frame of contact: one line per enemy and second
    static char* lastTarget = nullptr;
    static uint64_t lastLog = 0;
    uint64_t now = GetTickCount64();
    if (s_jumpAttackLog && s_jumpLogLines < 300 && (target != lastTarget || now - lastLog > 1000)) {
        lastTarget = target;
        lastLog = now;
        char skin[96];
        bool named = SkinName(target, skin, sizeof(skin));
        s_jumpLogLines++;
        Log("  weapon type 0x%X%s, enemy skin '%s': %s (grab type %d, the weapon's %d: %s impact sound)", itemType,
            twoHanded ? " (two-handed)" : "", named ? skin : "?",
            twoHanded ? "Bad Blood's kill version, two hits" : "drop attack with the kick", want, type,
            type == 8 ? "blunt" : "cutting");
    }
    return want;
}

static void __fastcall hkJumpHit(char* ctrl, void* target, void* a3, void* a4) {
    uint64_t now = GetTickCount64();
    bool log = s_jumpAttackLog && now - s_lastContact > 250;
    bool hold = s_pitchOff[0] && !s_holdPlayer;
    if ((log || hold) && s_jumpAir(ctrl)) {
        char passed = hkJumpGate(ctrl);
        char ok = s_origJumpTarget(ctrl, target);
        if (log) {
            s_lastContact = now;
            if (s_jumpLogLines < 300) {
                s_jumpLogLines++;
                Log("Contact in the air with %p: gate %d, target %d%s", target, passed != 0, ok != 0,
                    passed && ok ? ", the move starts" : "");
            }
            if (passed && ok && s_traceLines < 400) {
                __try { TraceStart((char*)((void*(__fastcall*)(void*))(*(void***)ctrl)[0x20 / 8])(ctrl)); }
                __except (EXCEPTION_EXECUTE_HANDLER) { s_tracePlayer = nullptr; }
            }
        }
        if (passed && ok && hold) HoldPitchStart(ctrl, (char*)target, now);
    }
    s_hitTarget = s_origJumpWeapon ? (char*)target : nullptr;
    s_origJumpHit(ctrl, target, a3, a4);
    s_hitTarget = nullptr;
}

// GrabController anim events (vtable 0xC0, FUN_180D26750): GRAB_DESTROY_HEAD (622) only acts while the
// controller's byte +0xDC is set. Its update FUN_180D24280 clears it for grab types 7-16 unless a player value
// (vtable 0xA20, id 128) reaches 0.7, so the attack while falling (types 7 / 8) gets it back for that event.
typedef void (__fastcall* FnGrabEvent)(char* grab, char* ev);
static FnGrabEvent s_origGrabEvent = nullptr;
static int32_t     s_headFlagOff   = 0;
static int         s_headLines     = 0;

// GRAB_DESTROY_HEAD makes FUN_180D26BF0 hit the head of the grabbed model (grab+0x98 when grab+0x90 is set) with the
// item "FinisherFront_Item": the skin turns into its *_No_Head / *_Head_Smashed_In_Half variant when the head goes.
// The log writes the skin before and after each event (JumpAttackLog), JumpAttackHead also forces the flag.
static void __fastcall hkGrabEvent(char* grab, char* ev) {
    bool head = false;
    int type = -1;
    char flag = 0, before[96] = "";
    void* victim = nullptr;
    __try {
        if (*(int32_t*)ev == 3 && *(uint16_t*)(*(char**)(ev + 0x18) + 2) == 622) {
            char* player = (char*)((void*(__fastcall*)(void*))(*(void***)grab)[0x20 / 8])(grab);
            type = ((int(__fastcall*)(void*))(*(void***)player)[0x368 / 8])(player);
            if (type == 7 || type == 8) {
                head = true;
                flag = grab[s_headFlagOff];
                if (s_jumpHead) grab[s_headFlagOff] = 1;
                if (*(void**)(grab + 0x90)) victim = *(void**)(grab + 0x98);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (head && s_jumpAttackLog) SkinName(victim, before, sizeof(before));
    s_origGrabEvent(grab, ev);
    if (head && s_jumpAttackLog && s_headLines < 40) {
        char after[96] = "";
        SkinName(victim, after, sizeof(after));
        s_headLines++;
        Log("  +%llu ms: GRAB_DESTROY_HEAD, grab type %d, flag %d%s: skin '%s' -> '%s'",
            (unsigned long long)(GetTickCount64() - s_holdStart), type, flag, s_jumpHead ? " (forced to 1)" : "",
            before, after);
    }
}

static void __fastcall hkFireInput(void* ctrl, uint32_t action, float value, char flag) {
    if (!ShowBlocksInput(ctrl, action, value)) s_origFireInput(ctrl, action, value, flag);
}
// JumpAttackNoSwing: the press in the air starts a swing (OnInput 0x9F -> FUN_180DC65F0), and holding the button turns
// it into the hold stance; the attack while falling only replaces it at the contact. With JumpAttackClick the press
// already opens the gate (hkJumpGate), so the game can be asked at once what it would find on the next frame: its
// target search for this move (FUN_180DC9B70, run each frame by FUN_180DB9F70 while the gate is open) and its check
// FUN_180DCC270 (gate open, enemy below, the fall started at least 1.8 m above its feet). When an enemy is there the
// press is not passed on: no swing and no hold stance, the move starts at the contact. Otherwise the swing plays.
static bool JumpReadyNow(char* ctrl) {
    __try {
        s_jumpSearch(ctrl);
        return s_jumpReady(ctrl) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void __fastcall hkMeleeInput(void* ctrl, uint32_t action, float value, char flag) {
    if ((s_blockAttacks || s_showParry) && ShowBlocksInput(ctrl, action, value)) return;
    if (action == 0x9F && value > 0.0f) s_lastAttackPress = GetTickCount64();
    if (action != 0x9F || value != 1.0f || !s_jumpAir || !s_jumpAir(ctrl)) {  // _ACTION_ATTACK_TRIGGER_R in the air
        s_origMeleeInput(ctrl, action, value, flag);
        return;
    }
    uint64_t now = GetTickCount64();
    bool first = now - s_airPressTime > 500;
    if (first) {
        s_lastGate = -1;
        s_lastTarget = nullptr;
        s_targetLines = 0;
    }
    bool click = s_jumpAttackClick && s_origJumpGate;
    bool checked = click && s_jumpNoSwing && s_jumpReady && s_jumpSearch;
    if (checked) {
        char* prevCtrl = s_airPressCtrl;
        uint64_t prevTime = s_airPressTime;
        s_airPressCtrl = (char*)ctrl;  // the gate sees the press, as on the next frames
        s_airPressTime = now;
        if (JumpReadyNow((char*)ctrl)) {
            s_swingsSkipped++;
            if (first) LogJumpState((char*)ctrl, "attack pressed in the air above an enemy: no swing, the move waits "
                                                  "for the contact");
            return;
        }
        s_airPressCtrl = prevCtrl;  // the swing runs as before the change
        s_airPressTime = prevTime;
    }
    s_origMeleeInput(ctrl, action, value, flag);
    if (first) LogJumpState((char*)ctrl, checked ? "attack pressed in the air, no enemy in reach below: normal swing"
                                                 : "attack pressed in the air");
    s_airPressTime = now;
    if (click) s_airPressCtrl = (char*)ctrl;
}
static void __fastcall hkBowInput(void* ctrl, uint32_t action, float value, char flag) {
    if (!ShowBlocksInput(ctrl, action, value)) s_origBowInput(ctrl, action, value, flag);
}

// ── Parry (Bad Blood) ─────────────────────────────────────────────────────────
// Bad Blood (PlayerGrabAttackController, BB vtable 0x17B1860): the parry key (_ACTION_PARRY) starts the state
// "PVPParry_<type>_<phase>" (FUN_180C43640), type 1 Clash (a weapon in hand), 2 Nagewaza (knife, EItemType 0xC, or bare
// hands), 3 Shield (BB-only Parry_Shield item); phases 1 Activation -> 2 Loop at the end of its animation -> 3 Recovery
// once f_dlbg_parry_min_time (0.8 s after the press) is over, then f_dlbg_parry_cooldown (0.5 s). Only the Loop parries
// (FUN_180C44A70): a melee hit (damage type in mask 0x4F002: CUT, PUNCH1-3, PUNCH_KO, BLUNT) from within 3 m and
// f_dlbg_parry_angle_max (60 deg) of the facing. The parried attack does no damage, the parrying player plays phase 4
// Hit (sharp_metal, ActivateSlowMo(0.3, 0, 0.2)) and the attacker gets the reaction ParryHit and loses stamina.
// Bad Blood only checks this when the attacker is another PLAYER (FUN_180D59F60, vtable 0x690): AI hits are never
// parried. Here the same rules apply to Rais's men (attacker class HumanAI), zombies are not parried.
// Dying Light: the player's TakeDamage is PlayerDI vtable(this+0x18) slot 0x88, FUN_180BA56D0(player+0x18, SDamageInfo*):
// +0x08 attacker IGSObject (object+0x28), +0x18 damage, +0x2C hit direction, +0x38 mesh element, +0x3C damage type.
// Returning without calling it cancels the hit, as its own early returns do. The recoil reuses its reflect block
// (copy FUN_1802CF5F0, attacker = player+0x28, then GiveDamage FUN_180BA96C0(player, HumanAI, copy, 0, 0, -1)) with
// the damage type KICK (0x23), the hit Dying Light's kick gives.
typedef void  (__fastcall* FnTakeDamage)(char* self, char* dmg);
typedef void* (__cdecl*    FnDynCast)(void* obj, long vfDelta, void* srcType, void* dstType, int isRef);
typedef void* (__fastcall* FnCopyDamage)(void* dst, const void* src);
typedef void  (__fastcall* FnGiveDamage)(void* player, void* target, void* dmg, float delay, uint64_t a5, int a6);
static FnTakeDamage s_origTakeDamage = nullptr;
static FnDynCast    s_dynCast        = nullptr;
static void*        s_tdIGSObject    = nullptr;
static void*        s_tdHumanAI      = nullptr;
static FnCopyDamage s_copyDamage     = nullptr;
static FnGiveDamage s_giveDamage     = nullptr;

enum { PARRY_NONE, PARRY_ACTIVATION, PARRY_LOOP, PARRY_RECOVERY, PARRY_HIT };
static const char* const kParryPhase[] = { "None", "Activation", "Loop", "Recovery", "Hit" };
static const char* const kParryType[]  = { "?", "Clash", "Nagewaza", "Shield" };
static volatile int  s_parryPhase      = PARRY_NONE;
static int           s_parryType       = 1;
static void*         s_parryCtrl       = nullptr;  // FPP animCtrl playing the parry
static char* volatile s_parryPlayer    = nullptr;
static uint64_t      s_parryPressAt    = 0;
static uint64_t      s_parryPhaseEnd   = 0;
static uint64_t      s_parryReadyAt    = 0;        // cooldown
static bool          s_parryKeyDown    = false;
static volatile bool s_parryHitPending = false;    // TakeDamage parried a hit: the next frame plays Hit
static int           s_parryLines      = 0;
static uint64_t      s_parryRefusedLog = 0;
// the parried man's step-back (ParryReaction): the hit reaction entry lookup (hooked), the man the kick went to,
// until his hit reaction starts...
typedef void* (__fastcall* FnHitReactionSelect)(char* module, int type, int damage, int side, int part, int dir, int sev);
static FnHitReactionSelect s_origHitSelect = nullptr;
static char* volatile    s_reactPendingAi = nullptr;
static volatile uint64_t s_reactPendingAt = 0;
// ...then the man playing it, until this tick
static char* volatile    s_reactAi        = nullptr;
static volatile uint64_t s_reactUntil     = 0;
static const uint64_t    kReactStartMs    = 1500;  // the reaction has to start this soon after the kick
static const uint64_t    kReactMaxMs      = 4000;  // longer than the track (60 frames at 27 fps = 2.2 s)

static void ParryLog(const char* fmt, ...) {
    if (s_parryLines >= 400) return;
    s_parryLines++;
    char buf[400];
    va_list va; va_start(va, fmt); vsnprintf(buf, sizeof(buf), fmt, va); va_end(va);
    Log("[Parry] %s", buf);
}

static bool GameHasFocus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// Resolves "Fpp_<AnimPrefix>_<name>" (then "Fpp_<name>", "Fpp_Unarmed_<name>") and plays it like a Show.
static bool PlayParryState(void* animCtrl, char* player, const char* name, float* duration) {
    void* sub40 = (char*)animCtrl + 0x40;
    void* iModelObj = nullptr;
    int32_t sentinel = Sentinel(), stateId = sentinel;
    float d = 0.0f;
    __try {
        iModelObj = ((void*(__fastcall*)(void*))(*(void***)sub40)[1])(sub40);
        if (!IsPtr(iModelObj)) return false;
        EngineStr es = { name, (uint32_t)strlen(name), (uint32_t)strlen(name) };
        s_resolve(animCtrl, &stateId, &es, iModelObj, false);
        if (stateId == sentinel) return false;
        d = ((float(__fastcall*)(void*, int32_t*))(*(void***)animCtrl)[0xD38 / 8])(animCtrl, &stateId);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!(d > 0.0f && d <= 5.0f)) return false;
    uint64_t now = GetTickCount64();
    s_showId        = stateId;
    s_showMs        = (uint32_t)(d * 1000.0f);
    s_showArmedAt   = now;
    s_showUntil     = now + s_showMs;
    s_showFrames    = 0;
    s_handFixes     = 0;
    s_inputBlocked  = 0;
    s_waitLogged    = true;
    s_showThisFrame = false;
    s_showMain      = s_parryMain;
    s_showMainOwn   = false;
    s_showParry     = true;
    s_showStopReason = -1;
    s_switchMgr     = player;  // ShowBlocksInput: no attack starts during the parry
    s_showCtrl      = animCtrl;
    *duration = d;
    return true;
}

static char s_parryPrefix[64] = "";  // AnimPrefix of the weapon the guard was raised with

static bool ParryPhase(void* animCtrl, char* player, int phase, uint64_t now) {
    char name[64];
    int type = phase == PARRY_HIT ? 1 : s_parryType;  // Bad Blood has no Nagewaza Hit (its success is a PvP throw)
    snprintf(name, sizeof(name), "PVPParry_%s_%s", kParryType[type], kParryPhase[phase]);
    float d = 0.0f;
    bool played = false;
    if (phase == PARRY_HIT && s_parryHit2H[0] && !_stricmp(s_parryPrefix, "stick2close")) {
        char alt[80];
        snprintf(alt, sizeof(alt), "%s%s", name, s_parryHit2H);
        played = PlayParryState(animCtrl, player, alt, &d);
        if (played) snprintf(name, sizeof(name), "%s", alt);
        else ParryLog("%s: no track, Bad Blood's", alt);
    }
    if (!played && !PlayParryState(animCtrl, player, name, &d)) {
        ParryLog("%s: no track", name);
        return false;
    }
    s_parryPhase = phase;
    if (phase == PARRY_HIT && s_parryCamera && s_parryMain) {
        // the main track (camera bone) plays Dying Light's weapon-collision jolt, the arms keep Clash_Hit
        // its sound follows the weapon: HitCam = sharp_metal (blade), HitCamBlunt = a heavy wooden knock (bat...)
        int cuts = WeaponCuts(player);
        const char* names[2] = { cuts == 0 ? "PVPParry_Clash_HitCamBlunt" : "PVPParry_Clash_HitCam",
                                 "PVPParry_Clash_HitCam" };
        int32_t sentinel = Sentinel(), camId = sentinel;
        const char* used = nullptr;
        for (int k = 0; k < 2 && camId == sentinel; k++) {
            __try {
                void* sub40 = (char*)animCtrl + 0x40;
                void* iModelObj = ((void*(__fastcall*)(void*))(*(void***)sub40)[1])(sub40);
                EngineStr es = { names[k], (uint32_t)strlen(names[k]), (uint32_t)strlen(names[k]) };
                if (IsPtr(iModelObj)) s_resolve(animCtrl, &camId, &es, iModelObj, false);
            } __except (EXCEPTION_EXECUTE_HANDLER) { camId = sentinel; }
            if (camId != sentinel) used = names[k];
        }
        if (camId != sentinel) {
            s_showMainId  = camId;
            s_showMainOwn = true;
        }
        ParryLog("  camera jolt %s (%s weapon)", used ? used : "missing (PVPParry_Clash_HitCam not in the data)",
                 cuts == 1 ? "cutting" : cuts == 0 ? "blunt" : "other");
    }
    if (phase == PARRY_LOOP) {
        uint64_t windowEnd = s_parryPressAt + (uint64_t)(s_parryWindow * 1000.0f);
        s_parryPhaseEnd = windowEnd > now ? windowEnd : now;
        if (s_showUntil > s_parryPhaseEnd) s_showUntil = s_parryPhaseEnd;  // the guard ends with the window
    } else {
        s_parryPhaseEnd = s_showUntil;
    }
    ParryLog("%s %.2f s (+%llu ms after the press)", name, d, (unsigned long long)(now - s_parryPressAt));
    return true;
}

static void ParryEnd(const char* why, uint64_t now, bool cooldown, bool stopAnim = false) {
    if (cooldown) s_parryReadyAt = now + (uint64_t)(s_parryCooldown * 1000.0f);
    if (why) ParryLog("ended: %s", why);
    if (stopAnim && s_showParry && s_showCtrl) {
        s_showCtrl = nullptr;
        s_showThisFrame = false;
    }
    s_parryPhase = PARRY_NONE;
    s_parryHitPending = false;
    s_parryThrown = false;
    s_parryShoved = false;
    s_parryPlayer = nullptr;
}

// Why the parry cannot start now (nullptr = it can), and its type.
static const char* ParryRefusal(void* animCtrl, char* player, uint64_t now, int* type, char* prefix, size_t n) {
    if (now < s_parryReadyAt) return "cooldown";
    if (s_showCtrl || SwitchPending()) return "a weapon switch / Show is playing";
    if (now - s_lastAttackPress < 600) return "a swing is in progress";
    char* action = nullptr;
    int32_t gameId = 0;
    __try { action = *(char**)(player + s_actionOff); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (!IsPtr(action) || GameActionActive(action, &gameId)) return "a game action is running";
    prefix[0] = 0;
    __try {
        auto ps = (EngineStr*)s_getPrefix(animCtrl, -1);
        if (IsPtr(ps) && IsPtr(ps->ptr) && ps->length < n) { memcpy(prefix, ps->ptr, ps->length); prefix[ps->length] = 0; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    void* item = s_handItemSlot >= 0 ? ActiveItem(player) : nullptr;
    bool bare = !item || !prefix[0] || !_stricmp(prefix, "unarmed");
    if (!bare && !PrefixInList(s_parryPrefixes, prefix)) return "the item in hand cannot parry (ParryPrefixes)";
    // Bad Blood gives a knife the unarmed Nagewaza guard (hands only, the knife out of sight); at the user's request
    // (2026-11-12) knives and daggers take the one-handed Clash guard instead, the weapon staying in hand
    bool fists = !_stricmp(prefix, "fist") || !_stricmp(prefix, "fistinfection");
    *type = (bare || fists) ? 2 : 1;
    return nullptr;
}

// ParryNoSprint: the mission scripts' BlockJumpAndSprint (node vtable 0x1816E62F0, setter FUN_180B20EC0) sets a byte
// +0x2F00 of the local player ([[[G+0x540]+0xB8]+0x58], G = the global at RVA 0x1C16348, +0xB8's +0x50 non-null);
// the sprint check FUN_180D4A8C0 (after reading action 0x11 _ACTION_SPRINT) and FUN_180D4E960 refuse while it is
// non-zero. The plugin raises it during the parry phases and puts back what was there.
static uintptr_t     s_sprintBlockGlobal = 0;  // G, from the setter's "mov rax,[rip+G]"
static uint8_t*      s_sprintBlockAt     = nullptr;  // the byte the plugin raised
static uint8_t       s_sprintBlockOld    = 0;

static uint8_t* SprintBlockByte() {
    if (!s_sprintBlockGlobal) return nullptr;
    __try {
        char* g = *(char**)s_sprintBlockGlobal;
        if (!IsPtr(g)) return nullptr;
        char* a = *(char**)(g + 0x540);
        if (!IsPtr(a)) return nullptr;
        char* b = *(char**)(a + 0xB8);
        if (!IsPtr(b) || !*(void**)(b + 0x50)) return nullptr;
        char* pl = *(char**)(b + 0x58);
        return IsPtr(pl) ? (uint8_t*)(pl + 0x2F00) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static void ParrySprintBlock(bool want) {
    if (want && !s_sprintBlockAt) {
        uint8_t* at = SprintBlockByte();
        if (!at) return;
        __try { s_sprintBlockOld = *at; *at = 1; s_sprintBlockAt = at; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return; }
        ParryLog("  sprint and jump blocked during the parry (was %d)", s_sprintBlockOld);
    } else if (!want && s_sprintBlockAt) {
        uint8_t* at = s_sprintBlockAt;
        s_sprintBlockAt = nullptr;
        if (at != SprintBlockByte()) return;  // another player object (level change): leave it alone
        __try { *at = s_sprintBlockOld; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        ParryLog("  sprint allowed again");
    }
}

// ParryNoHandIK: the player's first-person Vis has its own hand IK, FUN_180C81190(vis, hand), a virtual called every
// frame for each hand. For hand 1 it takes the body's "L_HandHolder", the item model *(vis+0x1020) and that mesh's
// element "HolderL" (hand 0: "R_HandHolder", *(vis+0x1028), "Holder"); when the mesh has the element and the gate
// FUN_180C80CA0 passes, it moves the arm (FUN_18113DD40) so that the hand's holder point lands on it, with the weight
// vis+0x1708+hand*12 (then its target +4 and its speed +8, smoothed by FUN_180139840). Dying Light's two-handed
// animations already hold that point (0.006 m away in the stand pose), Bad Blood's guard does not: its hands sit
// elsewhere on the weapon, the IK drags an arm 6-8 cm and one hand closes on air. Which weapons: only the meshes that
// have "HolderL" - wn_axe_b (tribal axe) has it, wn_hammer_big_b (bulava) names it "holder_l", so the IK never ran
// there and its guard looked right (v35 tests 1-4 looked for the difference in the meshes' shafts: there is none, the
// holder frames and the shafts of both are the same). While a parry phase plays the hook leaves the IK out for the
// left hand; after the guard the game's weight goes back up by itself.
typedef void (__fastcall* FnHandIKStep)(void* vis, int hand);
static FnHandIKStep s_origHandIKStep = nullptr;

// v36: the same IK also pulled the left hand during the death from above with a two-handed weapon (the gate
// FUN_180C80CA0 keeps it during a grab only when FUN_180BCD080 gives item type 0xF) and during the crossbow's Show
// (wn_crossbow_f / dlc_wn_crossbow_a have "holderl"; Bad Blood's shotgun draw holds the weapon elsewhere: the hand went
// through it until the Show ended): JumpAttackNoHandIK, ShowNoHandIK.
static void __fastcall hkHandIKStep(void* vis, int hand) {
    if (hand == 1) {
        const char* what = nullptr;
        uint64_t now = GetTickCount64();
        if (s_parryNoHandIK && s_parryPhase != PARRY_NONE && vis == s_parryCtrl) what = "guard";
        else if (s_jumpNoHandIK && vis == s_jumpAnimCtrl && now < s_jumpAnimUntil) what = "death from above";
        else if (s_showNoIK && vis == s_showCtrl && !s_showParry) what = "Show";
        if (what) {
            float* w = (float*)((char*)vis + 0x1708 + hand * 12);  // weight, target, speed
            static const char* lastWhat = nullptr;
            static uint64_t lastAt = 0;
            if (what != lastWhat || now - lastAt > 1500)
                Log("  the game's left-hand IK (HolderL) is off for this %s (its weight was %.2f)", what, w[0]);
            lastWhat = what;
            lastAt = now;
            w[0] = w[1] = w[2] = 0.0f;
            return;
        }
    }
    s_origHandIKStep(vis, hand);
}

static void ParryUpdate(void* animCtrl) {
    if (!IsFppCtrl(animCtrl)) return;
    if (s_parryNoSprint) ParrySprintBlock(s_parryPhase != PARRY_NONE);
    char* player = nullptr;
    __try { player = *(char**)((char*)animCtrl + 0x50); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (!IsPtr(player)) return;
    uint64_t now = GetTickCount64();
    if (s_grappleRelease) {
        s_grappleRelease = false;
        __try { s_origPlayerInput(player + 0x8F0, (uint32_t)s_grappleAction, 0.0f, 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        ParryLog("  grapple released, grab %d", PlayerGrabActive(player));
    }
    bool focus = GameHasFocus();
    if (!focus) s_actParryDown = false;  // a release lost with the focus
    bool down = focus && (s_parryKey ? (GetAsyncKeyState(s_parryKey) & 0x8000) != 0 : s_actParryDown);
    bool pressed = down && !s_parryKeyDown;
    s_parryKeyDown = down;
    char* kicked = s_reactPendingAi;
    if (kicked && now - s_reactPendingAt > kReactStartMs) {
        s_reactPendingAi = nullptr;
        ParryLog("  the kicked man %p started no hit reaction (the game's reactions were off for him)", kicked);
    }

    if (s_parryPhase != PARRY_NONE && animCtrl == s_parryCtrl) {
        if (s_pendingMgr) { ParryEnd("weapon switch", now, true, true); return; }
        if (!s_showParry || (s_showCtrl != animCtrl && s_showStopReason != 0)) {
            ParryEnd("the game took the animation over", now, true);
            return;
        }
        // s_showCtrl cleared with reason 0: the phase's animation just ended, handled below like its end time
        if (s_parryHitPending && s_parryThrown) {  // the grab plays the throw on both sides
            ParryEnd("the enemy is grabbed (the game's grapple)", now, true, true);
            return;
        }
        if (s_parryHitPending && s_parryShoved) {  // bare hands: Dying Light's grab break, no clash, no camera jolt
            s_parryHitPending = false;
            float d = 0.0f;
            if (PlayParryState(animCtrl, player, s_parryShoveAnim, &d)) {
                s_parryPhase = PARRY_HIT;
                s_parryPhaseEnd = s_showUntil;
                ParryLog("shove: %s %.2f s (+%llu ms after the press)", s_parryShoveAnim, d,
                         (unsigned long long)(now - s_parryPressAt));
            } else {
                ParryLog("shove: no track %s, Bad Blood's Hit instead", s_parryShoveAnim);
                if (!ParryPhase(animCtrl, player, PARRY_HIT, now)) ParryPhase(animCtrl, player, PARRY_RECOVERY, now);
            }
            return;
        }
        if (s_parryHitPending) {
            s_parryHitPending = false;
            if (!ParryPhase(animCtrl, player, PARRY_HIT, now)) ParryPhase(animCtrl, player, PARRY_RECOVERY, now);
            return;
        }
        switch (s_parryPhase) {
        case PARRY_ACTIVATION:
            if (now >= s_parryPhaseEnd && !ParryPhase(animCtrl, player, PARRY_LOOP, now)) ParryEnd("no Loop track", now, true);
            break;
        case PARRY_LOOP:
            if (now >= s_parryPhaseEnd) {
                if (!ParryPhase(animCtrl, player, PARRY_RECOVERY, now)) ParryEnd("guard down", now, true);
                s_parryReadyAt = s_parryPhaseEnd + (uint64_t)(s_parryCooldown * 1000.0f);
            } else if (now >= s_showUntil) {
                ParryPhase(animCtrl, player, PARRY_LOOP, now);  // Loop animation shorter than the window: again
            }
            break;
        default:  // Recovery, Hit
            if (now >= s_parryPhaseEnd) ParryEnd(nullptr, now, false);
            break;
        }
        return;
    }
    if (!pressed || s_parryPhase != PARRY_NONE) return;

    int type = 1;
    char prefix[64] = "";
    const char* why = ParryRefusal(animCtrl, player, now, &type, prefix, sizeof(prefix));
    if (why) {
        if (now - s_parryRefusedLog > 1000) { s_parryRefusedLog = now; ParryLog("key pressed, no parry: %s", why); }
        return;
    }
    s_parryType = type;
    snprintf(s_parryPrefix, sizeof(s_parryPrefix), "%s", prefix);
    s_parryCtrl = animCtrl;
    s_parryPressAt = now;
    s_parryHitPending = false;
    ParryLog("key pressed with '%s' in hand: %s", prefix[0] ? prefix : "nothing", kParryType[type]);
    if (!ParryPhase(animCtrl, player, PARRY_ACTIVATION, now) && !ParryPhase(animCtrl, player, PARRY_LOOP, now)) {
        ParryEnd("no track (data not installed?)", now, false);
        return;
    }
    s_parryPlayer = player;
}

// Flat (x, z) unit vector from a to b; false if they are at the same place.
static bool FlatDir(const float* a, const float* b, float* out) {
    float x = b[0] - a[0], z = b[2] - a[2], l = sqrtf(x * x + z * z);
    if (l < 1e-4f) return false;
    out[0] = x / l; out[1] = z / l;
    return true;
}

// MSVC RTTI class name of a polymorphic object (".?AVHumanAI@@"), for the log; "?" if unreadable.
static const char* RttiName(void* obj) {
    __try {
        if (!IsPtr(obj) || !IsPtr(*(void**)obj)) return "?";
        char* col = ((char**)*(void**)obj)[-1];
        if (!IsPtr(col) || *(uint32_t*)col != 1) return "?";
        char* base = col - *(uint32_t*)(col + 0x14);
        char* td = base + *(uint32_t*)(col + 0x0C);
        return td + 0x10;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return "?"; }
}

// The parried man takes a kick from the player (Dying Light's own reflect path, damage type KICK).
// The copy of his hit also keeps its +0x10 (the object the hit came with; his weapon gave the kick a blade's slicing
// sound and blood): ParryKickClean sets it to the player, as the attacker (+0x08).
// The parried man is thrown: the grab start every grab goes through (the attack while falling calls it from its contact
// FUN_180DCBC50 with types 7 / 8), the man's vtable 0x2E8 = FUN_180ECCA60(man, 1, player, type). It asks the man
// (vtable 0x7C0) and the player (vtable 0x310) whether the grab may start and returns 1 when it started; types 7-16
// skip its grab-break check. 13-16 are the NageWaza throws (AI anim graph grab_type nagewazaback/front/right/left).
static bool ParryThrow(char* player, char* human) {
    int ok = 0;
    __try {
        void** vt = *(void***)human;
        ok = (int)(uint8_t)((uint64_t(__fastcall*)(void*, char, void*, int))vt[0x2E8 / 8])(human, 1, player,
                                                                                             s_parryThrowType);
        ParryLog("  grapple (grab type %d %s, vtable RVA 0x%llX, start RVA 0x%llX): %s", s_parryThrowType,
                 s_parryThrowType == 15 ? "right" : s_parryThrowType == 16 ? "left" : s_parryThrowType == 13 ? "back" : "front",
                 (unsigned long long)((uintptr_t)vt - s_base), (unsigned long long)((uintptr_t)vt[0x2E8 / 8] - s_base),
                 ok ? "started" : "refused by the game, shove instead");
    } __except (EXCEPTION_EXECUTE_HANDLER) { ParryLog("  ERR: the throw threw, kick instead"); ok = 0; }
    return ok != 0;
}

static void ParryKick(char* player, char* human, const char* dmg, bool shove = false) {
    alignas(16) static char kick[0x200];
    __try {
        memset(kick, 0, sizeof(kick));
        s_copyDamage(kick, dmg);
        void* with = *(void**)(kick + 0x10);
        ParryLog("  the man's hit: +0x08 %s, +0x10 %p %s, flags 0x%X", RttiName(*(void**)(kick + 0x08)), with,
                 RttiName(with), *(uint32_t*)(kick + 0x54));
        *(char**)(kick + 0x08) = player + 0x28;
        if (s_parryKickClean) *(char**)(kick + 0x10) = player + 0x28;
        *(float*)(kick + 0x18) = s_parryKickDamage;
        *(int32_t*)(kick + 0x3C) = 0x23;  // KICK
        float* dir = (float*)(kick + 0x2C);  // the hit now travels from the player to the man
        dir[0] = -dir[0]; dir[1] = -dir[1]; dir[2] = -dir[2];
        if (s_boneId) {
            static const char* const kChest[] = { "spine2", "spine1", "spine", "pelvis", nullptr };
            int elem = FindBone(human, kChest);
            if (elem >= 0) *(int32_t*)(kick + 0x38) = elem;
        }
        if ((shove || s_parryReaction) && s_origHitSelect) {  // before the kick: its reaction may start inside GiveDamage
            s_reactPendingAt = GetTickCount64();
            s_reactPendingAi = human;
            s_reactShove = shove;
        }
        s_giveDamage(player, human, kick, 0.0f, 0, -1);
        ParryLog("  the %s takes a %s (%.1f damage)", shove ? "enemy" : "man", shove ? "shove (kick hit)" : "kick",
                 s_parryKickDamage);
    } __except (EXCEPTION_EXECUTE_HANDLER) { ParryLog("  ERR: the kick threw"); }
}

static const char* DamageTypeName(int t) {
    switch (t) {
    case 0x01: return "CUT";    case 0x02: return "BULLET"; case 0x0C: return "PUNCH1"; case 0x0D: return "PUNCH2";
    case 0x0E: return "PUNCH3"; case 0x0F: return "PUNCH_KO"; case 0x10: return "ARROW"; case 0x12: return "BLUNT";
    case 0x13: return "BITE";   case 0x14: return "PUSH";   case 0x1F: return "RAM";    case 0x20: return "PUNCH_BLOCKED";
    case 0x23: return "KICK";   default:   return "other";
    }
}

// v30 diagnostics (a man pushed aside when he attacks, parry or not): hits from humans outside the guard, and every
// hit reaction start of an AI (hkHitReactionSelect)
static int s_diagLines = 0;
static void DiagLog(const char* fmt, ...) {
    if (!s_parryDiag || s_diagLines >= 300) return;
    s_diagLines++;
    char buf[400];
    va_list va; va_start(va, fmt); vsnprintf(buf, sizeof(buf), fmt, va); va_end(va);
    Log("[Diag] %s", buf);
}

// [Diag]: damage the player gives (FUN_180BA96C0, also its kick) to a human, with the calling code
static FnGiveDamage s_origGiveDamage = nullptr;
static void __fastcall hkGiveDamage(void* player, void* target, void* dmg, float delay, uint64_t a5, int a6) {
    const char* cls = RttiName(target);
    if (strstr(cls, "HumanAI") && IsPtr(dmg)) {
        __try {
            char* d = (char*)dmg;
            DiagLog("the player damages %s %p: %s %.1f, with %s (call from RVA 0x%llX)", cls, target,
                    DamageTypeName(*(int32_t*)(d + 0x3C)), *(float*)(d + 0x18), RttiName(*(void**)(d + 0x10)),
                    (unsigned long long)((uintptr_t)_ReturnAddress() - s_base));
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    s_origGiveDamage(player, target, dmg, delay, a5, a6);
}

static bool AiHasTrack(char* ai, const char* track);

// The complete object of a polymorphic subobject (MSVC RTTI: the vtable's locator gives the subobject's offset).
static char* CompleteObject(char* obj) {
    __try {
        if (!IsPtr(obj) || !IsPtr(*(void**)obj)) return nullptr;
        char* col = ((char**)*(void**)obj)[-1];
        if (!IsPtr(col) || *(uint32_t*)col != 1) return nullptr;
        return obj - *(int32_t*)(col + 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

// An enemy the bare-hand parry can shove: its animation bank has one of ParryShoveTracks (ordinary zombies have the
// grab-counter reactions, Rais's men the heavy ones; demolishers, goons... have none and are left alone)
static bool CanShove(char* ai) {
    for (int i = s_reactKickN; i < s_reactTrackN; i++)
        if (AiHasTrack(ai, s_reactTracks[i])) return true;
    return false;
}

// The player's grab (player+0xBB8, byte +0x10 = active), as the drop attack's trace reads it.
static bool PlayerGrabActive(char* player) {
    __try {
        char* grab = *(char**)(player + 0xBB8);
        return IsPtr(grab) && grab[0x10] != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Presses the game's Grapple for the player (OnInput, this = player + 0x8F0) and says whether a grab started.
static bool ParryGrapple(char* player) {
    if (!s_origPlayerInput) { ParryLog("  grapple: player input not hooked, shove instead"); return false; }
    bool before = PlayerGrabActive(player), after = false;
    __try {
        s_origPlayerInput(player + 0x8F0, (uint32_t)s_grappleAction, 1.0f, 0);
        s_grappleRelease = true;
        after = PlayerGrabActive(player);
    } __except (EXCEPTION_EXECUTE_HANDLER) { ParryLog("  ERR: the grapple press threw"); }
    int type = -1;
    __try { type = ((int(__fastcall*)(void*))(*(void***)player)[0x368 / 8])(player); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    ParryLog("  grapple (action 0x%X): %s (grab %d -> %d, type %d)", s_grappleAction,
             !before && after ? "the game grabs the enemy" : "no grab started, shove instead", before, after, type);
    return !before && after;
}

static void __fastcall hkTakeDamage(char* self, char* dmg) {
    char* player = self - 0x18;
    if (s_parryPhase == PARRY_NONE || player != s_parryPlayer || !IsPtr(dmg)) {
        if (s_parryDiag && IsPtr(dmg)) {
            __try {
                char* igs = *(char**)(dmg + 0x08);
                char* human = IsPtr(igs) ? (char*)s_dynCast(igs, 0, s_tdIGSObject, s_tdHumanAI, 0) : nullptr;
                if (human) DiagLog("the player takes a %s hit (%.1f) from HumanAI %p, no guard",
                                   DamageTypeName(*(int32_t*)(dmg + 0x3C)), *(float*)(dmg + 0x18), human);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        s_origTakeDamage(self, dmg);
        return;
    }
    bool parried = false;
    __try {
        char* igs = *(char**)(dmg + 0x08);
        int type = *(int32_t*)(dmg + 0x3C);
        char* human = IsPtr(igs) ? (char*)s_dynCast(igs, 0, s_tdIGSObject, s_tdHumanAI, 0) : nullptr;
        float damage = *(float*)(dmg + 0x18);
        bool shove = s_parryType == 2 && (s_parryShove || s_parryGrapple);
        bool zombie = false;
        if (!human && shove && IsPtr(igs) && type != 0x02 && type != 0x10) {  // bare hands: zombies too (not shots)
            char* ai = CompleteObject(igs);
            if (ai && CanShove(ai)) { human = ai; zombie = true; }
            else ParryLog("%s hit (%.1f) from %s during %s: not shoved (no shove track in its animations)",
                          DamageTypeName(type), damage, ai ? RttiName(ai) : "?", kParryPhase[s_parryPhase]);
        }
        if (!human) {
            if (!shove || !IsPtr(igs))
                ParryLog("%s hit (%.1f) from a non-human (zombie, fall, ...) during %s: not parried", DamageTypeName(type),
                         damage, kParryPhase[s_parryPhase]);
        } else {
            float pp[4], hp[4], fwd[4], dir[2], face[2];
            PositionOf(player, pp);
            PositionOf(human, hp);
            ((float*(__fastcall*)(void*, float*))(*(void***)player)[0xB8 / 8])(player, fwd);
            float dx = hp[0] - pp[0], dz = hp[2] - pp[2], dist = sqrtf(dx * dx + dz * dz);
            float angle = 0.0f;
            float fp[3] = { 0, 0, 0 };
            if (FlatDir(pp, hp, dir) && FlatDir(fp, fwd, face))
                angle = acosf(fmaxf(-1.0f, fminf(1.0f, dir[0] * face[0] + dir[1] * face[1]))) * 57.29578f;
            bool melee = zombie || (type < 0x13 && ((0x4F002u >> type) & 1));
            const char* no = s_parryPhase != PARRY_LOOP ? "not in the guard (Loop)" : s_parryHitPending ? "already parried one"
                           : !melee ? "not a melee hit" : dist > s_parryRange ? "too far"
                           : angle > s_parryAngle ? "not in front" : nullptr;
            ParryLog("%s hit (%.1f, flags 0x%X) from %s %p at %.2f m, %.0f deg, during %s: %s", DamageTypeName(type),
                     damage, *(uint32_t*)(dmg + 0x54), zombie ? RttiName(human) : "HumanAI", human, dist, angle,
                     kParryPhase[s_parryPhase], no ? no : "PARRIED");
            if (!no) {
                parried = true;
                s_parryHitPending = true;
                float side = face[0] * dir[1] - face[1] * dir[0];
                if (shove && s_parryGrapple) s_parryThrowType = side > 0.0f ? 16 : 15;
                if (shove && s_parryGrapple && ParryThrow(player, human)) {
                    s_parryThrown = true;  // the game's grab plays on both sides: the guard animation stops
                } else if (shove && s_copyDamage && s_giveDamage) {
                    s_parryShoved = true;
                    ParryKick(player, human, dmg, true);
                } else {
                    s_parryThrown = s_parryType == 2 && s_parryThrow && !zombie && ParryThrow(player, human);
                    if (!s_parryThrown && s_parryStagger && s_copyDamage && s_giveDamage) ParryKick(player, human, dmg);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { ParryLog("ERR: reading the hit threw"); }
    if (!parried) s_origTakeDamage(self, dmg);
}

// ── The parried man's step-back (Bad Blood's reaction ParryHit) ───────────────
// Rais's men pick their hit reaction from data, Data("hit_reaction:<pose>:<type>:<item>:<damage>:<side>:<part>:<dir>:
// <severity>", -2, "<track>", -1, 1) in data\ai\human\*.scr. Their HitReactionModule (AI module 15, vtable 0x181455B98)
// update FUN_1802A6F20 asks FUN_1802A7E20(module, type +0x90, damage type +0x84, attacker side +0x88, body part +0x80,
// direction +0x7C, severity +0x8C) for the entry (attractor, preset, then human_data tables: FUN_180643CD0) and plays it
// with FUN_180173770 (call at reaction start), then asks again each frame while it plays. module+0x40 = the AI.
// Entry: { u32 pick, i32 mode (<0 in turn), sub** subs, u32 count, u32 capacity }. Sub (0x50 bytes, ctor FUN_18021F3D0):
// +0x00/+0x08 vtables, +0x10/+0x14 -2 = timings taken from the animation, +0x18 animation events read (FUN_18021FA40,
// with the AI's anim bind), +0x1C -1 = any body variant, +0x28 EngineStr track name (looked up in the AI's bank each
// time it plays), +0x38/+0x40/+0x44 the events read, +0x48 1. Right after a parry the plugin answers the module's two
// calls (not the reaction-type probes of FUN_18067718E...) with its own entry naming ParryReactionTrack, when that
// man's bank has it, and makes the reaction a plain "pain" one (not "parallel", which keeps the attack going).
enum { HIT_REACTION_PAIN = 1 };
static const char* const kHitReactionType[] = {
    "none", "pain", "parallel", "counter_attack", "react_on_block", "counter_attack_from_stand", "counter_push",
    "counter_combo", "counter_berserk", "counter_360", "humanity", "confused", "counter_grab", "react_on_tackle",
    "react_on_wrestle_kick", "react_on_ground_pound", "react_on_slide", "react_on_charge", "in_dodge_reaction" };
typedef void* (__fastcall* FnGetAnimBind)(void* model);
static uintptr_t           s_hitSelectStartRet = 0;  // return address of the call at the reaction's start
static uintptr_t           s_hitSelectPlayRet  = 0;  // ...and of the one made each frame while it plays
static FnGetAnimBind       s_getAnimBind       = nullptr;
struct HitReactionEntry { uint32_t pick; int32_t mode; void** subs; uint32_t count; uint32_t capacity; uint8_t pad[0x30]; };
// one sub per ParryReactionTrack name (each keeps the events the game read for its track); the entry holds the one
// picked for the current reaction
alignas(16) static uint8_t s_reactSub[kReactTracksMax][0x50];
static void*            s_reactSubs[1] = { s_reactSub[0] };
static HitReactionEntry s_reactEntry   = {};
static bool             s_reactBuilt   = false;

// The plugin's entry, built from the first vanilla entry seen (its sub gives the vtables).
static bool BuildReactEntry(void* vanilla) {
    if (s_reactBuilt) return true;
    uint8_t tpl[0x50];
    __try {
        auto e = (HitReactionEntry*)vanilla;
        if (!IsPtr(e) || !IsPtr(e->subs) || e->count == 0 || e->count > 256) return false;
        char* v = (char*)e->subs[0];
        if (!IsPtr(v) || !IsPtr(*(void**)v) || !IsPtr(*(void**)(v + 8))) return false;
        memcpy(tpl, v, sizeof(tpl));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    for (int i = 0; i < s_reactTrackN; i++) {
        uint8_t* sub = s_reactSub[i];
        memcpy(sub, tpl, sizeof(tpl));
        *(float*)(sub + 0x10)    = -2.0f;
        *(float*)(sub + 0x14)    = -2.0f;
        sub[0x18]                = 0;
        *(int32_t*)(sub + 0x1C)  = -1;
        auto name = (EngineStr*)(sub + 0x28);
        name->ptr      = s_reactTracks[i];
        name->length   = (uint32_t)strlen(s_reactTracks[i]);
        name->capacity = name->length;
        *(void**)(sub + 0x38)    = nullptr;
        *(uint32_t*)(sub + 0x40) = 0;
        *(uint32_t*)(sub + 0x44) = 0;
    }
    s_reactEntry.pick     = 0;
    s_reactEntry.mode     = -1;
    s_reactEntry.subs     = s_reactSubs;
    s_reactEntry.count    = 1;
    s_reactEntry.capacity = 1;
    s_reactBuilt = true;
    return true;
}

// The man's animation bank has the track (else the module would play an unknown name).
static bool AiHasTrack(char* ai, const char* track) {
    if (!s_getAnimBind) return false;
    __try {
        void* bind = s_getAnimBind(ai);  // the AI is its own IModelObject (FUN_180173770 passes it to FUN_18021FA40)
        if (!IsPtr(bind)) return false;
        int32_t sentinel = Sentinel(), id = sentinel;
        EngineStr es = { track, (uint32_t)strlen(track), (uint32_t)strlen(track) };
        ((void(__fastcall*)(void*, int32_t*, EngineStr*))(*(void***)bind)[0x148 / 8])(bind, &id, &es);
        return id != sentinel;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void* __fastcall hkHitReactionSelect(char* module, int type, int damage, int side, int part, int dir, int sev) {
    void* entry = s_origHitSelect(module, type, damage, side, part, dir, sev);
    uintptr_t ret = (uintptr_t)_ReturnAddress();
    bool start = ret == s_hitSelectStartRet;
    if (!start && ret != s_hitSelectPlayRet) return entry;
    char* ai = nullptr;
    __try { ai = *(char**)(module + 0x40); } __except (EXCEPTION_EXECUTE_HANDLER) { return entry; }
    uint64_t now = GetTickCount64();
    if (!start) return ai == s_reactAi && now < s_reactUntil ? &s_reactEntry : entry;
    if (s_parryDiag) {
        char names[160] = "";
        __try {
            auto e = (HitReactionEntry*)entry;
            if (IsPtr(e) && IsPtr(e->subs))
                for (uint32_t i = 0; i < e->count && i < 3; i++) {
                    auto es = (EngineStr*)((char*)e->subs[i] + 0x28);
                    if (IsPtr(es->ptr) && es->length < 64)
                        snprintf(names + strlen(names), sizeof(names) - strlen(names), "%s%.*s", i ? ", " : "",
                                 (int)es->length, es->ptr);
                }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        DiagLog("AI %p hit reaction starts: %s, damage %d, side %d, part %d, dir %d, severity %d -> %s", ai,
                type >= 0 && type <= 18 ? kHitReactionType[type] : "?", damage, side, part, dir, sev,
                names[0] ? names : "(no entry)");
    }
    if (ai == s_reactAi) s_reactAi = nullptr;  // a new reaction replaces the step-back
    if (!s_reactPendingAi || now - s_reactPendingAt > kReactStartMs) return entry;
    if (ai != s_reactPendingAi) {
        ParryLog("  hit reaction of another AI %p (the kicked man is %p), left alone", ai, s_reactPendingAi);
        return entry;
    }
    s_reactPendingAi = nullptr;
    int has[kReactTracksMax], n = 0;
    const char* no = !BuildReactEntry(entry) ? "no vanilla entry to copy yet, the game's reaction plays" : nullptr;
    if (!no) {
        int lo = s_reactShove ? s_reactKickN : 0, hi = s_reactShove ? s_reactTrackN : s_reactKickN;
        for (int i = lo; i < hi; i++)
            if (AiHasTrack(ai, s_reactTracks[i])) has[n++] = i;
        if (!n) no = s_reactShove ? "no ParryShoveTracks track is in its animation bank"
                                  : "no ParryReactionTrack is in this man's animation bank (data not installed?)";
    }
    int pick = n ? has[(now / 7) % n] : 0;
    ParryLog("  the man's hit reaction starts +%llu ms after the kick (%s, damage %d, side %d, part %d, dir %d, "
             "severity %d, entry %p): %s", (unsigned long long)(now - s_reactPendingAt),
             type >= 0 && type <= 18 ? kHitReactionType[type] : "?", damage, side, part, dir, sev, entry,
             no ? no : s_reactTracks[pick]);
    if (no) return entry;
    s_reactSubs[0] = s_reactSub[pick];
    __try { *(int32_t*)(module + 0x90) = HIT_REACTION_PAIN; } __except (EXCEPTION_EXECUTE_HANDLER) {}
    s_reactAi = ai;
    s_reactUntil = now + kReactMaxMs;
    return &s_reactEntry;
}

// ── Bow charged shot (Bad Blood) ──────────────────────────────────────────────
// Bad Blood's bow shoots with state 5 "ShootCharged" instead of 4 "Shoot" when the string was drawn long
// enough (BB FUN_180C68840: charge >= 0.9, the charge follows the draw time scaled by the Begin animation).
// DL1's bow has no such state (0 Stand, 1 Begin, 2 Cancel, 3 Ready, 4 Shoot, 5 Reload, 6 PutArrow): its
// OnInput calls SetState(ctrl, 4) (FUN_180D9C680, state at ctrl+0x20) when fire is released in state 1. The
// plugin times state 1; after a long enough draw the bow's "[Aim_]Shoot" is resolved as "[Aim_]ShootCharged"
// (fpp_bow_[aim_]shootcharged, from the mod's data) until the state changes, and the state's cached duration
// (ctrl+0x4C + state*4, filled when the bow is taken out, FUN_180D9BD30) is scaled to the charged animation.
// The charged arrow's extra damage and effect (Bad Blood's arrow parameter set 3) are not ported.
typedef void (__fastcall* FnBowSetState)(char* ctrl, int state);
static FnBowSetState    s_origBowSetState = nullptr;
static FnResolveStateId s_origResolve     = nullptr;
static int              s_bowStateOff     = 0;  // ctrl+0x20
static int              s_bowDurOff       = 0;  // ctrl+0x4C
static char*            s_bowDrawCtrl     = nullptr;
static uint64_t         s_bowDrawStart    = 0;
static char* volatile   s_bowCharged      = nullptr;  // controller playing a charged shot
static uint64_t         s_bowChargedAt    = 0;
static float            s_bowShootDur     = 0.0f;     // cached Shoot duration, restored afterwards
static bool             s_bowDurPatched   = false;

static float* BowShootDuration(char* ctrl) { return (float*)(ctrl + s_bowDurOff + 4 * 4); }

static void EndChargedShot() {
    char* ctrl = s_bowCharged;
    s_bowCharged = nullptr;
    if (ctrl && s_bowDurPatched) {
        __try { *BowShootDuration(ctrl) = s_bowShootDur; } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    s_bowDurPatched = false;
}

static void __fastcall hkBowSetState(char* ctrl, int state) {
    __try {
        int old = *(int32_t*)(ctrl + s_bowStateOff);
        if (s_bowCharged == ctrl && state != 4) EndChargedShot();
        uint64_t now = GetTickCount64();
        if (state == 1 && old != 1) {
            s_bowDrawCtrl = ctrl;
            s_bowDrawStart = now;
        } else if (state == 4 && old == 1 && ctrl == s_bowDrawCtrl) {
            uint64_t held = now - s_bowDrawStart;
            if (held >= (uint64_t)(s_bowChargeTime * 1000.0f)) {
                EndChargedShot();
                s_bowCharged = ctrl;
                s_bowChargedAt = now;
            }
            Log("[Bow] shot after a %llu ms draw: %s", (unsigned long long)held, s_bowCharged ? "charged" : "normal");
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    s_origBowSetState(ctrl, state);
}

static float StateDuration(void* animCtrl, int32_t* id) {
    void** vt = *(void***)animCtrl;
    return ((float(__fastcall*)(void*, int32_t*))vt[0xD38 / 8])(animCtrl, id);
}

// "<phase>_JumpAttack" (family 7) or "<phase>_JumpAttackBlunt" (family 8) of the weapon's other damage type: the
// same name with "_SndBlunt" / "_SndCut" (see s_jumpOwnType). nullptr when the family's own track fits.
// v34: "<phase>_JumpAttack[Blunt]" is resolved as "..._V<n>_<family>" (finish: the voice variant and the weapon's hit
// sounds), then "..._V<n>" (begin, or a family without a copy: the ending's own impact sound), else the plain name.
static int32_t* ResolveJumpSound(void* animCtrl, int32_t* id, void* nameStr, void* iModel, bool flag) {
    const EngineStr* name = (const EngineStr*)nameStr;
    if (!IsPtr(name) || !IsPtr(name->ptr) || name->length < 10 || name->length > 96) return nullptr;
    bool match = false, blunt = false;
    static const char* const ends[] = { "JumpAttackBlunt", "JumpAttack" };
    for (const char* end : ends) {
        size_t n = strlen(end);
        if (!match && name->length >= n && _strnicmp(name->ptr + name->length - n, end, n) == 0) {
            match = true;
            blunt = end[10] != 0;
        }
    }
    if (!match || !IsFppCtrl(animCtrl)) return nullptr;
    bool begin = name->length > 5 && _strnicmp(name->ptr, "Begin", 5) == 0;
    uint64_t now = GetTickCount64();
    s_jumpAnimCtrl = animCtrl;
    uint64_t until = now + (begin ? 1500 : 2700);  // the fall waits for the landing; the finish tracks last 2.5 s
    if (until > s_jumpAnimUntil) s_jumpAnimUntil = until;
    if (!s_jumpSounds) return nullptr;
    // a new move: its fall, or a finish long after the last pick (a move that started without the fall state)
    if ((begin && now - s_jumpVoiceAt > 1500) || (!begin && now - s_jumpVoiceAt > 4000)) {
        int k = blunt ? 1 : 0;
        s_jumpVoice = 1 + s_jumpVoiceNext[k];
        s_jumpVoiceNext[k] = (s_jumpVoiceNext[k] + 1) % kJumpVoices[k];
        s_jumpVoiceAt = now;
        if (s_jumpAttackLog && s_jumpLogLines < 300) {
            s_jumpLogLines++;
            Log("  sounds: %s voice variant %d (of %d, in turn)", blunt ? "smash" : "kick", s_jumpVoice, kJumpVoices[k]);
        }
    }
    int voice = s_jumpVoice;
    if (voice < 1) return nullptr;
    char fam[32];
    memcpy(fam, s_jumpSndFamily, sizeof(fam));
    fam[sizeof(fam) - 1] = 0;
    char buf[160];
    for (int pass = fam[0] ? 0 : 1; pass < 2; pass++) {
        int len = pass == 0 ? snprintf(buf, sizeof(buf), "%.*s_V%d_%s", (int)name->length, name->ptr, voice, fam)
                            : snprintf(buf, sizeof(buf), "%.*s_V%d", (int)name->length, name->ptr, voice);
        if (len <= 0 || len >= (int)sizeof(buf)) continue;
        EngineStr es = { buf, (uint32_t)len, (uint32_t)len };
        int32_t* ret = s_origResolve(animCtrl, id, &es, iModel, flag);
        if (*id == **s_sentinelPtr) continue;
        static char lastLogged[160] = "";
        if (s_jumpAttackLog && IsFppCtrl(animCtrl) && strcmp(lastLogged, buf) != 0 && s_jumpLogLines < 300) {
            s_jumpLogLines++;
            strcpy_s(lastLogged, buf);
            Log("  sounds: '%s'%s", buf, pass == 1 && fam[0] ? " (no copy for this weapon family)" : "");
        }
        return ret;
    }
    return nullptr;
}

static int32_t* __fastcall hkResolve(void* animCtrl, int32_t* id, void* nameStr, void* iModel, bool flag) {
    if (s_jumpSounds || s_jumpNoHandIK) {
        int32_t* ret = nullptr;
        __try { ret = ResolveJumpSound(animCtrl, id, nameStr, iModel, flag); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (ret) return ret;
    }
    if (s_bowCharged) {
        __try {
            if (GetTickCount64() - s_bowChargedAt > 3000) EndChargedShot();  // the state change was missed
            const EngineStr* name = (const EngineStr*)nameStr;
            const char* sub = nullptr;
            if (s_bowCharged && IsPtr(name) && IsPtr(name->ptr)) {
                if (name->length == 9 && _strnicmp(name->ptr, "Aim_Shoot", 9) == 0) sub = "Aim_ShootCharged";
                else if (name->length == 5 && _strnicmp(name->ptr, "Shoot", 5) == 0) sub = "ShootCharged";
            }
            if (sub) {
                EngineStr es = { sub, (uint32_t)strlen(sub), (uint32_t)strlen(sub) };
                int32_t* ret = s_origResolve(animCtrl, id, &es, iModel, flag);
                if (*id != **s_sentinelPtr) {
                    if (!s_bowDurPatched && IsFppCtrl(animCtrl)) {
                        int32_t charged = *id, shoot = 0;
                        s_origResolve(animCtrl, &shoot, nameStr, iModel, flag);
                        float dc = StateDuration(animCtrl, &charged), ds = StateDuration(animCtrl, &shoot);
                        float* slot = BowShootDuration(s_bowCharged);
                        if (shoot != **s_sentinelPtr && ds > 0.0f && dc > 0.0f) {
                            s_bowShootDur = *slot;
                            *slot = s_bowShootDur * dc / ds;
                            s_bowDurPatched = true;
                            Log("[Bow] %s plays (%.2f s instead of %.2f s)", sub, dc, ds);
                        }
                        *id = charged;
                    }
                    return ret;
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return s_origResolve(animCtrl, id, nameStr, iModel, flag);
}

// ── BlendCompute hook ─────────────────────────────────────────────────────────
// FUN_180BAEEC0(weaponMgr, hand, instant): per-frame hand switch. instant=1 makes the lower and
// raise durations 0, so the requested weapon becomes active in the same frame.
// It also picks the item the hand brings up (target node +0x1670 + hand*0x20). An empty target while
// the switched-to weapon is requested means the hands are busy (climbing, vaulting, medkit...):
// the weapon is put away, the same condition that makes Bad Blood switch without its Show.
static uint64_t __fastcall hkBlendCompute(void* weaponMgr, int hand, char instant) {
    if (weaponMgr == s_instantMgr) {
        if (GetTickCount64() < s_instantUntil) instant = 1;
        else s_instantMgr = nullptr;
    }
    uint64_t ret = s_origBlendCompute(weaponMgr, hand, instant);
    if (s_targetNodesOk && s_requestedItem && hand == s_requestedHand && weaponMgr == s_switchMgr &&
        (s_pendingMgr || s_showCtrl)) {
        __try {
            char* m = (char*)weaponMgr + hand * 0x20;
            void* requested = *(void**)(m + 0x16B0) ? *(void**)(m + 0x16B8) : nullptr;
            if (requested == s_requestedItem && !*(void**)(m + 0x1670) && !s_hiddenAt) {
                s_hiddenAt = GetTickCount64();
                Log("  weapon put away (hand %d busy)", hand);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return ret;
}

// ── Init ──────────────────────────────────────────────────────────────────────
struct Sig { const char* name; const char* pattern; uintptr_t* out; bool required; };

static bool ResolveGame() {
    uintptr_t slot = 0, anim = 0, resolve = 0, blend = 0, prefix = 0, durWrite = 0, sentinelRef = 0;
    Sig sigs[] = {
        { "SetWeaponSlot",
          "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 54 41 56 41 57 48 83 EC 20 "
          "45 0F B6 F8 8B EA 48 8B D9 E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8D 48 58 48 8B 40 58 FF 90 C0 01 00 00",
          &slot, true },
        { "AnimUpdate",
          "48 89 5C 24 20 55 56 57 48 8B EC 48 83 EC 50 48 8B 01 48 8B F1 FF 90 F0 08 00 00 "
          "48 8B B8 D8 00 00 00 48 8B CF 48 8B 07",
          &anim, true },
        { "ResolveStateId",
          "40 55 56 57 41 57 48 83 EC 48 49 8B E9 4D 8B F8 48 8B FA 48 8B F1 4D 85 C9 0F 84 ?? ?? ?? ?? "
          "49 8B C9 FF 15 ?? ?? ?? ??",
          &resolve, true },
        // landing anim: call [rax+0xD38] ; movss [rbx+0x1830], xmm0  (checks both offsets)
        { "DurationWrite", "FF 90 38 0D 00 00 F3 0F 11 83 30 18 00 00", &durWrite, true },
        // one-shot consumer: mov rax,[rip+x] ; mov ecx,[rsi+0x182C] ; cmp ecx,[rax]
        { "SentinelRef", "48 8B 05 ?? ?? ?? ?? 8B 8E 2C 18 00 00 3B 08", &sentinelRef, true },
        // also checks the 0.2 s default lower time load and the instant test (r8b)
        { "BlendCompute",
          "48 8B C4 44 88 40 18 89 50 10 48 89 48 08 55 57 41 54 48 8D A8 18 FF FF FF 48 81 EC D0 01 00 00 "
          "0F 29 78 98 48 8B F9 44 0F 29 88 78 FF FF FF 0F 57 FF 44 0F 29 98 58 FF FF FF "
          "F3 44 0F 10 1D ?? ?? ?? ?? 4C 63 E2 45 84 C0 74 06 45 0F 57 C9 EB 04 45 0F 28 CB 80 79 50 00",
          &blend, false },
        { "GetAnimPrefix",
          "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B 59 50 8B FA 48 8B E9 83 FA FF 75",
          &prefix, false },
    };
    bool ok = true;
    for (auto& s : sigs) {
        *s.out = Scan(s.pattern);
        if (*s.out) Log("  %-15s RVA 0x%llX", s.name, (unsigned long long)(*s.out - s_base));
        else Log("  %-15s %s", s.name, s.required ? "NOT FOUND" : "not found (optional)");
        if (!*s.out && s.required) ok = false;
    }
    if (!ok) return false;

    // FUN_180BF8170: lea rsi,[rip+"Fpp_"] ; strlen ; append. Its Tpp_ twin differs only by the string.
    uintptr_t fppStr = FindString("Fpp_");
    if (fppStr)
        s_fppPrefixFn = (void*)Scan("48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B FA 48 8D 35 ?? ?? ?? ?? "
                                    "48 C7 C3 FF FF FF FF", 0x15, fppStr);
    if (s_fppPrefixFn) Log("  FppPrefix       RVA 0x%llX", (unsigned long long)((uintptr_t)s_fppPrefixFn - s_base));
    else Log("  FppPrefix       not found (optional) - controller filter off");

    s_sentinelPtr = (int32_t**)RipTarget(sentinelRef, 3, 7);
    __try {
        if (!IsPtr(*s_sentinelPtr)) { Log("ERROR: sentinel pointer invalid"); return false; }
        Log("  sentinel        0x%X", **s_sentinelPtr);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("ERROR: sentinel unreadable"); return false; }

    s_resolve   = (FnResolveStateId)resolve;
    s_getPrefix = (FnGetAnimPrefix)prefix;

    // AnimUpdate's first branch: mov rdx,[rax+0xBF8] ; cmp byte [rdx+0x10],0 ; jz ;
    // movsxd rax,[rdx+0x38] ; lea rcx,[rax+rax*2] ; mov eax,[rdx+rcx*4+0x44] ; mov [rdi+0x10],eax
    uintptr_t actionBranch = Scan("48 8B 90 ?? ?? 00 00 80 7A 10 00 74 ?? 48 63 42 38 48 8D 0C 40 8B 44 8A 44 89 47 10",
                                  -1, 0, anim, anim + 0x120);
    if (!actionBranch) { Log("ERROR: AnimUpdate action-state branch not found"); return false; }
    s_actionOff = *(int32_t*)(actionBranch + 3);
    Log("  ActionState     weaponMgr+0x%X", s_actionOff);

    // GetAnimPrefix+0x2F: call [rax+imm32] — weaponMgr's active item getter;
    // GetAnimPrefix+0xC6: call [rax+imm32] on item+0x58 — the item's AnimPrefix getter
    if (prefix && *(uint16_t*)(prefix + 0x2F) == 0x90FF) {
        s_handItemSlot = *(int32_t*)(prefix + 0x31) / 8;
        Log("  HandItem        vtable+0x%X", s_handItemSlot * 8);
    } else {
        Log("  HandItem        not found - equip anim fires at switch start");
    }
    if (prefix && *(uint16_t*)(prefix + 0xC6) == 0x90FF) {
        s_itemPrefixSlot = *(int32_t*)(prefix + 0xC8) / 8;
        Log("  ItemPrefix      vtable+0x%X", s_itemPrefixSlot * 8);
    }
    // SetWeaponSlot: lea rcx,[rbx+0x16B0] and cmp [rbx+0x16D0],r12 (requested hand nodes)
    s_requestedNodesOk = CodeHas(slot, 0x2B0, "\x48\x8D\x8B\xB0\x16\x00\x00", 7) &&
                         CodeHas(slot, 0x2B0, "\x4C\x39\xA3\xD0\x16\x00\x00", 7);
    // BlendCompute: lea rcx,[r14+0x1670] ; call (sets the hand's target node, r14 = mgr + hand*0x20)
    s_targetNodesOk = blend && s_requestedNodesOk &&
                      CodeHas(blend, 0x800, "\x49\x8D\x8E\x70\x16\x00\x00\xE8", 8);
    s_canInstant = s_instantSwitch && blend && s_requestedNodesOk && s_itemPrefixSlot >= 0;
    Log("  InstantSwitch   %s", s_canInstant ? "on" : (s_instantSwitch ? "unavailable" : "off"));
    Log("  BusyCheck       %s", s_targetNodesOk ? "on (target nodes +0x1670)" : "unavailable");

    // FPP vis hand tracks (vtable 0xAE8 / 0xAF0): mov rax,[rcx+0x1A8] ; mov rdx,[rax+0x18/0x10] ;
    // mov reg,[rdx+0xD8] — the offsets ApplyHandShow uses are part of the patterns
    uintptr_t handOff = 0, handMain = 0;
    if (s_handTracks) {
        handOff  = Scan("48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 40 48 8B 81 A8 01 00 00 "
                        "4C 8B F1 0F 29 74 24 30 0F 29 7C 24 20 48 8B 50 18 48 8B BA D8 00 00 00");
        handMain = Scan("48 89 5C 24 10 48 89 6C 24 18 56 57 41 56 48 83 EC 70 48 8B 81 A8 01 00 00 "
                        "48 8B F9 0F 29 74 24 60 0F 29 7C 24 50 44 0F 29 44 24 40 48 8B 50 10 48 8B B2 D8 00 00 00");
        if (handOff && handMain)
            Log("  HandTracks      RVA 0x%llX / 0x%llX", (unsigned long long)(handOff - s_base),
                (unsigned long long)(handMain - s_base));
        else
            Log("  HandTracks      not found (optional)");
    } else {
        Log("  HandTracks      off");
    }
    if (!handOff || !handMain) {
        handOff = handMain = 0;
        s_mainTrack = true;  // without hand tracks the Show can only play on the main track
    }
    Log("  MainTrack       %s", s_mainTrack ? "on (Show also on the main track)" : "off (like Bad Blood)");

    // weapon controllers' OnInput (vtable 0xB0)
    uintptr_t fireIn = 0, meleeIn = 0, bowIn = 0;
    if (s_blockAttacks) {
        fireIn  = Scan("48 89 5C 24 10 48 89 6C 24 18 57 48 83 EC 30 80 79 10 00 41 0F B6 E9 0F 29 74 24 20 "
                       "8B FA 0F 28 F2 48 8B D9 0F 84");
        bowIn   = Scan("45 84 C9 0F 85 ?? ?? ?? ?? 48 89 5C 24 08 57 48 83 EC 30 8B FA 0F 29 74 24 20 "
                       "0F 28 F2 48 8B D9 44 38 49 10 0F 84");
    }
    if (s_blockAttacks || s_jumpAttackClick || s_jumpAttackLog || s_parry)
        meleeIn = Scan("48 89 5C 24 10 57 48 83 EC 30 80 79 10 00 8B DA 0F 29 74 24 20 48 8B F9 0F 28 F2 "
                       "75 58 81 FA 9F 00 00 00 74 08 81 FA D4");
    if (s_blockAttacks) {
        Log("  BlockAttacks    fire %s, melee %s, bow %s", fireIn ? "on" : "not found",
            meleeIn ? "on" : "not found", bowIn ? "on" : "not found");
    } else {
        Log("  BlockAttacks    off");
    }

    // layout of the skill properties, checked on the code that reads them
    uintptr_t stompGetter = Scan("40 53 48 83 EC 20 48 8B 01 FF 50 20 48 8B D8 80 78 50 00 74 17 48 8B 10 48 8B C8 "
                                 "FF 92 C8 09 00 00 84 C0 48 8B 05 ?? ?? ?? ?? 74 07 48 8B 83 58 0E 00 00 "
                                 "48 8B 80 D0 00 00 00 48 8B 08 48 8B 81 08 06 00 00");
    uintptr_t chargeGate  = Scan("48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 30 48 8B 01 48 8B F1 "
                                 "FF 50 20 48 8B D8 80 78 50 00 74 17 48");
    bool gateOk = chargeGate && CodeHas(chargeGate, 0x150, "\x28\x1D\x00\x00", 4) &&
                  CodeHas(chargeGate, 0x150, "\x20\x1D\x00\x00", 4);
    uintptr_t jumpGate = Scan("40 53 48 83 EC 40 48 8B 01 48 8B D9 FF 50 20 48 8D 48 18 FF 15 ?? ?? ?? ?? "
                              "48 8B C8 48 8B 10 FF 92 B0 00 00 00 48 85 C0 0F 84");
    uintptr_t poundGate = Scan("0F 57 F6 48 89 74 24 40 48 8B 08 48 8B 81 00 11 00 00 0F 2F 70 08 0F 83");
    if (stompGetter)  // mov rax,[rip+disp] at +35, next instruction at +42
        s_propsGlobal = (char**)(stompGetter + 42 + *(int32_t*)(stompGetter + 38));
    s_unlockChargeOk      = s_unlockCharge && gateOk && stompGetter;
    s_unlockWhirlwindOk   = s_unlockWhirlwind && gateOk && stompGetter;
    s_unlockStompOk       = s_unlockStomp && stompGetter;
    s_unlockJumpAttackOk  = s_unlockJumpAttack && stompGetter && jumpGate &&
                            CodeHas(jumpGate, 0x100, "\x48\x8B\x81\x00\x1E\x00\x00\xF6\x40\x08\x01", 11);
    s_unlockGroundPoundOk = s_unlockGroundPound && stompGetter && poundGate &&
                            CodeHas(poundGate, 0x140, "\xBA\x25\x02\x00\x00", 5);
    Log("  Unlocks         charge %s, whirlwind %s, stomp %s, jump attack %s, ground pound %s",
        s_unlockChargeOk ? "on" : (s_unlockCharge ? "not found" : "off"),
        s_unlockWhirlwindOk ? "on" : (s_unlockWhirlwind ? "not found" : "off"),
        s_unlockStompOk ? "on" : (s_unlockStomp ? "not found" : "off"),
        s_unlockJumpAttackOk ? "on" : (s_unlockJumpAttack ? "not found" : "off"),
        s_unlockGroundPoundOk ? "on" : (s_unlockGroundPound ? "not found" : "off"));

    uintptr_t jumpCheck = 0, jumpTarget = 0, jumpHit = 0, jumpWeaponFn = 0;
    if (s_jumpAttackClick || s_jumpAttackLog || s_jumpCamera || s_jumpKill || s_jumpHeavy || s_jumpNoSwing) {
        jumpCheck  = Scan("48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 8B 01 48 8B D9 0F 29 74 24 20 FF 50 20 "
                          "33 D2 48 8B C8 4C 8B 00 41 FF 90");
        jumpTarget = Scan("48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 60 0F 29 74 24 50 48 8B DA 0F 29 7C 24 40 "
                          "48 8B F1 44 0F 29 44 24 30 48 85 D2");
        jumpHit    = Scan("48 89 5C 24 10 48 89 74 24 18 4C 89 74 24 20 55 48 8D 6C 24 D0 48 81 EC 30 01 00 00 "
                          "48 8B 01 4C 8B F2 48 8B F1 FF 50 20");
        uintptr_t weapon = Scan("48 89 5C 24 10 48 89 6C 24 18 56 48 83 EC 20 48 8B F1 BD FF FF FF FF E8 ?? ?? ?? ?? "
                                "48 8B 16 48 8B CE 8B D8 FF 52 20 8B");
        uintptr_t action = Scan("48 89 5C 24 08 57 48 83 EC 20 48 8B 01 8B FA 48 8B D9 FF 50 20 48 85 C0 74 22 "
                                "48 8B 03 48 8B CB FF 50 20 8B D7 48 8B C8");
        if (jumpGate && jumpCheck && jumpTarget && jumpHit && weapon && action && meleeIn) {
            s_jumpAir     = (FnJumpCheck)jumpGate;
            s_jumpWeapon  = (FnJumpWeapon)weapon;
            s_actionValue = (FnActionValue)action;
            jumpWeaponFn  = weapon;
        } else {
            jumpCheck = jumpTarget = jumpHit = 0;
        }
        // FUN_180DCC270 calls FUN_180DC64F0 (in the air) at +0x22 and the gate at +0x2E
        uintptr_t ready = jumpCheck && s_jumpNoSwing
            ? Scan("40 53 48 83 EC 20 48 8B 01 48 8B D9 FF 50 20 48 8B C8 48 8B 10 FF 92 78 08 00 00 84 C0 75 5F "
                   "48 8B CB E8 ?? ?? ?? ?? 84 C0 74 53 48 8B CB E8") : 0;
        uintptr_t search = ready
            ? Scan("48 8B C4 48 89 58 18 55 56 41 54 41 55 41 57 48 81 EC E0 00 00 00 0F 29 78 B8 45 33 ED "
                   "44 0F 29 40 A8 48 8B F1") : 0;
        if (ready && search && RipTarget(ready + 35, 0, 4) == jumpGate && RipTarget(ready + 47, 0, 4) == jumpCheck) {
            s_jumpReady  = (FnJumpCheck)ready;
            s_jumpSearch = (FnJumpSearch)search;
        }
        if (s_jumpNoSwing)
            Log("  JumpAttackNoSwing %s", !s_jumpReady ? "not found" : s_jumpAttackClick
                ? "on (a click in the air above an enemy starts no swing)" : "off (needs JumpAttackClick=1)");
        // gate FUN_180DC4900: call FUN_180DC1540 (EItemType in hand) ; cmp eax,0xF ; jz fail -> the jz becomes a nop
        uintptr_t heavy = jumpCheck && s_jumpHeavy
            ? Scan("E8 ?? ?? ?? ?? 83 F8 0F 74 16 48 8B 03 48 8B CB FF 50 20 80 B8", -1, 0, jumpCheck, jumpCheck + 0x200)
            : 0;
        if (s_jumpHeavy) {
            bool ok = heavy && PatchCode(heavy + 8, "\x66\x90", 2);
            Log("  JumpAttackHeavy %s", ok ? "on (the gate's heavy weapon check is skipped)" : "not found");
        }
        // look setter FUN_180BA1C00(player, dir, notify): movss [rbp+aim pitch] at +0x4D, [rbp+camera pitch] at +0x77
        uintptr_t look = s_jumpCamera ? Scan("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 F3 0F 10 0A "
                                             "41 0F B6 F8 F3 0F 10 42 08 48 8B DA 0F 29 74 24") : 0;
        if (jumpCheck && look && CodeHas(look + 0x4D, 4, "\xF3\x0F\x11\x85", 4) &&
            CodeHas(look + 0x77, 4, "\xF3\x0F\x11\x85", 4)) {
            int32_t aim = *(int32_t*)(look + 0x51), cam = *(int32_t*)(look + 0x7B);
            if (aim > 0 && aim < 0x4000 && cam > 0 && cam < 0x4000) {
                s_pitchOff[0] = aim;
                s_pitchOff[1] = cam;
            }
        }
        HMODULE engine = GetModuleHandleA("engine_x64_rwdi.dll");
        if (s_pitchOff[0] && engine) {
            s_boneId  = (FnBoneId)GetProcAddress(engine, "?GetElementOrBoneElementID@IModelObject@@QEBAHPEBD@Z");
            s_bonePos = (FnBonePos)GetProcAddress(engine, "?GetElementWorldPos@IModelObject@@QEBA?AVvec3@@H@Z");
            if (!s_boneId || !s_bonePos) s_boneId = nullptr, s_bonePos = nullptr;
        }
        if (s_pitchOff[0] && engine && s_jumpPush > 0.0f) {  // applied by the camera code (HoldPitch) after the landing
            s_setWorldPos = (FnSetWorldPos)GetProcAddress(engine, "?SetWorldPosition@IControlObject@@QEAAXAEBVvec3@@@Z");
            s_getWorldPos = (FnGetWorldPos)GetProcAddress(engine, "?GetWorldPosition@IControlObject@@QEBA?AVvec3@@XZ");
            if (!s_setWorldPos || !s_getWorldPos) s_setWorldPos = nullptr, s_getWorldPos = nullptr;
        }
        if (s_jumpPush > 0.0f)
            Log("  JumpAttackPushBack %s", s_setWorldPos ? "on (two-hit ending, held every frame until the release)"
                                                         : "not found (needs JumpAttackCamera=1)");
        char camera[64];
        if (s_pitchOff[0]) snprintf(camera, sizeof(camera), "follows the enemy (pitch +0x%X/+0x%X, bones %s)",
                                    s_pitchOff[0], s_pitchOff[1], s_boneId ? "on" : "not found");
        else snprintf(camera, sizeof(camera), "%s", s_jumpCamera ? "not found" : "off");
        Log("  JumpAttack      click %s, log %s, camera %s", jumpCheck && s_jumpAttackClick ? "on" : "off",
            jumpCheck && s_jumpAttackLog ? "on" : "off", camera);
        // enemy skin for JumpAttackKill and the head log; the string comes back on the game's CRT heap
        HMODULE ucrt = GetModuleHandleA("ucrtbase.dll");
        if (engine && ucrt && (s_jumpKill || s_jumpAttackLog)) {
            s_getSkinName = (FnGetSkinName)GetProcAddress(engine, "?GetSkinName@IModelObject@@QEBA?AV?$string_base@D@ttl@@XZ");
            s_crtFree     = (void(__cdecl*)(void*))GetProcAddress(ucrt, "free");
            if (!s_getSkinName || !s_crtFree) s_getSkinName = nullptr, s_crtFree = nullptr;
        }
        if (!jumpCheck || s_handItemSlot < 0) jumpWeaponFn = 0;
        if (s_jumpKill) Log("  JumpAttackKill  %s", jumpWeaponFn ? "two-handed weapons (item types 0xF-0x11)"
                                                                 : "not found (the damage type picks the ending)");
        if (!s_jumpKill && !s_jumpSounds) jumpWeaponFn = 0;  // JumpAttackSound also needs it (the weapon at contact)
    }

    // GrabController anim events: cmp ax==611 / 622 (mov ecx,0x26E at +0x34), cmp byte [rbx+flag],0 at +0x3F
    uintptr_t grabEvent = s_jumpHead || (s_jumpAttackLog && s_getSkinName)
                        ? Scan("48 89 5C 24 08 57 48 83 EC 20 83 3A 03 48 8B FA 48 8B D9 0F 85 ?? ?? ?? ?? "
                               "48 8B 42 18 B9 63 02 00 00 66 39 48 02 75 0C") : 0;
    if (grabEvent && CodeHas(grabEvent + 0x34, 5, "\xB9\x6E\x02\x00\x00", 5) && CodeHas(grabEvent + 0x3F, 2, "\x80\xBB", 2)) {
        int32_t off = *(int32_t*)(grabEvent + 0x41);
        if (off > 0 && off < 0x1000) s_headFlagOff = off;
    }
    if (!s_headFlagOff) grabEvent = 0;
    Log("  JumpAttackHead  %s%s", s_jumpHead ? (grabEvent ? "forced" : "not found") : "game's check",
        grabEvent && s_jumpAttackLog ? ", logged" : "");

    // FPP vis vtable 0xAA8 FUN_180BFD250: mov [rbx+w],rsi (both weights 0 in the air) and lea rdi,[rbx+w] (per-hand
    // ramp); the bone pass FUN_180C00670 reads the same weights: comiss xmm7,[rcx+rsi*4+w]
    uintptr_t firearmArms = 0;
    if (s_firearmShow) {
        uintptr_t f = Scan("40 53 41 56 48 81 EC 88 00 00 00 0F 29 74 24 70 48 8B D9 0F 29 7C 24 60 FF 15 ?? ?? ?? ?? "
                           "48 8B 43 40 48 8D 4B 40 0F 28 F0 FF 50 10 48 8B C8 FF 15 ?? ?? ?? ?? 0F 57 FF 0F 2E C7 0F 84");
        int32_t off = 0;
        for (int i = 0; f && i < 0x180 && !off; i++)
            if (memcmp((void*)(f + i), "\x48\x89\xB3", 3) == 0) off = *(int32_t*)(f + i + 3);
        char lea[7] = { '\x48', '\x8D', '\xBB' };
        memcpy(lea + 3, &off, 4);
        char bonePat[32];
        snprintf(bonePat, sizeof(bonePat), "0F 2F BC B1 %02X %02X %02X %02X", off & 0xFF, (off >> 8) & 0xFF,
                 (off >> 16) & 0xFF, (off >> 24) & 0xFF);
        if (off > 0 && off < 0x10000 && CodeHas(f, 0x180, lea, 7) && Scan(bonePat)) {
            firearmArms = f;
            s_armPoseOff = off;
        }
        if (firearmArms) Log("  FirearmShow     RVA 0x%llX, arm pose weights vis+0x%X", (unsigned long long)(f - s_base), off);
        else Log("  FirearmShow     not found - firearm Shows only visible in the air");
    }

    // bow SetState FUN_180D9C680: mov eax,[rcx+state] ; mov ebx,edx ; mov [rcx+state+4],eax (previous state);
    // bow OnActivate FUN_180D9BD30: lea rsi,[rdi+durations] before its 7-state duration loop
    uintptr_t bowState = 0;
    if (s_bowChargeTime > 0.0f) {
        bowState = Scan("48 89 5C 24 08 57 48 83 EC 20 8B 41 ?? 8B DA 89 41 ?? 48 8B F9 48 8B 01 FF 50 30");
        uintptr_t durLoop = Scan("41 8B EF 48 89 B4 24 80 00 00 00 48 8D 77 ?? 0F 29 74 24 40");
        if (bowState && durLoop && *(uint8_t*)(bowState + 17) == *(uint8_t*)(bowState + 12) + 4) {
            s_bowStateOff = *(uint8_t*)(bowState + 12);
            s_bowDurOff = *(uint8_t*)(durLoop + 14);
            Log("  BowCharged      on after %.2f s (state +0x%X, durations +0x%X)", s_bowChargeTime,
                s_bowStateOff, s_bowDurOff);
        } else {
            bowState = 0;
            Log("  BowCharged      not found");
        }
    }

    // Parry: the player's TakeDamage FUN_180BA56D0 and, inside it, the reflect block: __RTDynamicCast(attacker, IGSObject,
    // HumanAI), the SDamageInfo copy FUN_1802CF5F0 and GiveDamage FUN_180BA96C0 (call 54 bytes after the copy's lea rdx)
    uintptr_t takeDamage = 0, hitSelect = 0, handIKStep = 0;
    if (s_parry) {
        takeDamage = Scan("48 89 54 24 10 55 41 56 41 57 48 8D AC 24 60 FE FF FF 48 81 EC A0 02 00 00 4C 8B F1 "
                          "44 0F 29 9C 24 20 02 00 00");
        uintptr_t cast = Scan("48 8B 4C 24 78 4C 8D 0D ?? ?? ?? ?? 4C 8D 05 ?? ?? ?? ?? 44 89 64 24 20 33 D2 "
                              "E8 ?? ?? ?? ?? 48 8B D8 48 85 C0 74 ?? 48 8B 8E");
        uintptr_t give = cast ? Scan("48 8D 54 24 70 48 8D 4D 60 E8 ?? ?? ?? ?? 48 8D 46 28 C7 44 24 28 FF FF FF FF",
                                     -1, 0, cast, cast + 0x100) : 0;
        bool found = takeDamage && cast && give && *(uint8_t*)(give + 54) == 0xE8 && s_getPrefix && s_actionOff;
        if (found) {
            s_tdHumanAI   = (void*)(cast + 12 + *(int32_t*)(cast + 8));
            s_tdIGSObject = (void*)(cast + 19 + *(int32_t*)(cast + 15));
            s_dynCast     = (FnDynCast)(cast + 31 + *(int32_t*)(cast + 27));
            s_copyDamage  = (FnCopyDamage)(give + 14 + *(int32_t*)(give + 10));
            s_giveDamage  = (FnGiveDamage)(give + 59 + *(int32_t*)(give + 55));
            __try {
                found = strcmp((char*)s_tdHumanAI + 0x10, ".?AVHumanAI@@") == 0 &&
                        strcmp((char*)s_tdIGSObject + 0x10, ".?AVIGSObject@@") == 0;
            } __except (EXCEPTION_EXECUTE_HANDLER) { found = false; }
        }
        HMODULE engine = GetModuleHandleA("engine_x64_rwdi.dll");
        if (found && engine && !s_boneId)
            s_boneId = (FnBoneId)GetProcAddress(engine, "?GetElementOrBoneElementID@IModelObject@@QEBAHPEBD@Z");
        // ParryReaction: the hit reaction entry lookup FUN_1802A7E20 and its two calls in the HitReactionModule update
        // FUN_1802A6F20 (start: then "mov rcx, rsi"; while it plays: then "mov rcx, rbp")
        if (found && s_parryReaction && s_parryStagger) {
            hitSelect = Scan("44 89 4C 24 20 89 54 24 10 48 81 EC 98 00 00 00 41 83 F8 FF 75 0A 33 C0 48 81 C4 98 00 00 00 C3");
            uintptr_t s1 = hitSelect ? Scan("8B 45 7C 89 44 24 28 8B 85 80 00 00 00 89 44 24 20 E8 ?? ?? ?? ?? 48 8B CE 4C 8B D0",
                                            18, hitSelect) : 0;
            uintptr_t s2 = hitSelect ? Scan("8B 45 7C 89 44 24 28 8B 85 80 00 00 00 89 44 24 20 E8 ?? ?? ?? ?? 48 8B CD",
                                            18, hitSelect) : 0;
            if (engine)
                s_getAnimBind = (FnGetAnimBind)GetProcAddress(engine, "?GetAnimBind@IModelObject@@QEAAPEAVIAnimBind@@XZ");
            if (hitSelect && s1 && s2 && s1 != s2 && s_getAnimBind) {
                s_hitSelectStartRet = s1 + 22;
                s_hitSelectPlayRet  = s2 + 22;
                Log("  ParryReaction   '%s' (hit reaction lookup RVA 0x%llX, calls +0x%llX / +0x%llX)", s_parryReactTrack,
                    (unsigned long long)(hitSelect - s_base), (unsigned long long)(s1 - s_base),
                    (unsigned long long)(s2 - s_base));
            } else {
                Log("  ParryReaction   not found (lookup %d, calls %d %d, GetAnimBind %d): the game's own reaction",
                    hitSelect != 0, s1 != 0, s2 != 0, s_getAnimBind != nullptr);
                hitSelect = 0;
            }
        }
        if (!found) {
            takeDamage = 0;
            s_parry = false;
            Log("  Parry           not found, off");
        } else {
            Log("  Parry           key 0x%X, TakeDamage RVA 0x%llX, GiveDamage RVA 0x%llX, guard %.2f s, cooldown %.2f s, "
                "%.1f m, %.0f deg, recoil %s, %s", s_parryKey, (unsigned long long)(takeDamage - s_base),
                (unsigned long long)((uintptr_t)s_giveDamage - s_base), s_parryWindow, s_parryCooldown, s_parryRange,
                s_parryAngle, s_parryStagger ? "kick" : "off", s_parryMain ? "main + hand tracks" : "hand tracks only");
            if (!s_parryKey) Log("  Parry           key: the game's Parry binding (action 0x%X)", kActParry);
            if (s_parryNoSprint) {
                // BlockJumpAndSprint's setter: mov rax,[rip+G]; [+0x540]; [+0xB8]; +0x50 set; [+0x58] -> byte +0x2F00 = 1
                uintptr_t setter = Scan("48 8B 05 ?? ?? ?? ?? 48 8B 80 40 05 00 00 48 85 C0 74 ?? 48 8B 80 B8 00 00 00 "
                                        "48 85 C0 74 ?? 48 83 78 50 00 74 ?? 48 8B 50 58 48 85 D2 74 ?? C6 82 00 2F 00 00 01");
                if (setter) {
                    s_sprintBlockGlobal = RipTarget(setter, 3, 7);
                    Log("  ParryNoSprint   on (BlockJumpAndSprint setter RVA 0x%llX, global RVA 0x%llX)",
                        (unsigned long long)(setter - s_base), (unsigned long long)(s_sprintBlockGlobal - s_base));
                } else {
                    s_parryNoSprint = false;
                    Log("  ParryNoSprint   setter not found, off");
                }
            }
        }
    }

    if (!s_parry) s_parryNoHandIK = false;
    if (s_parryNoHandIK || s_jumpNoHandIK || s_showNoHandIK[0]) {
        // FUN_180C81190, the first-person Vis's hand IK (per hand, every frame): push rbp / rsi / r15,
        // lea rbp,[rsp-40h], sub rsp,140h, movaps [rsp+F0h],xmm8, mov rsi,rcx, movsxd r15,edx, call [IAT]
        handIKStep = Scan("40 55 56 41 57 48 8D 6C 24 C0 48 81 EC 40 01 00 00 44 0F 29 84 24 F0 00 00 00 "
                          "48 8B F1 4C 63 FA FF 15");
        if (handIKStep) {
            Log("  NoHandIK        the game's hand IK (RVA 0x%llX) off during: %s%s%s%s",
                (unsigned long long)(handIKStep - s_base), s_parryNoHandIK ? "the guard, " : "",
                s_jumpNoHandIK ? "the death from above, " : "", s_showNoHandIK[0] ? "the Show of: " : "",
                s_showNoHandIK);
        } else {
            s_parryNoHandIK = s_jumpNoHandIK = false;
            s_showNoHandIK[0] = 0;
            Log("  NoHandIK        the game's hand IK not found, off");
        }
    }

    if (MH_Initialize() != MH_OK) { Log("ERROR: MH_Initialize"); return false; }
    if (handIKStep && MH_CreateHook((void*)handIKStep, (void*)hkHandIKStep, (void**)&s_origHandIKStep) != MH_OK)
        Log("  NoHandIK        hook failed");
    // v43: the out-of-breath sound waits for the end of the attack
    if (s_tiredBreathDelayMs) {
        uintptr_t speech = Scan("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 81 EC 30 01 00 00 "
                                "8B 9C 24 78 01 00 00 41 0F B6 E9 45 8B F0 8B FA 48 8B F1 83 FB 03");
        if (speech && MH_CreateHook((void*)speech, (void*)hkPlayerSpeech, (void**)&s_origPlayerSpeech) == MH_OK)
            Log("  TiredBreath     out-of-breath sound %u ms after an attack (player speech RVA 0x%llX)",
                s_tiredBreathDelayMs, (unsigned long long)(speech - s_base));
        else
            Log("  TiredBreath     player speech %s: the out-of-breath sound plays at once",
                speech ? "hook failed" : "not found");
    }
    // v40: Parry / Inspect bindings of Options > Controls
    if ((s_parry && !s_parryKey) || s_inspect) {
        uintptr_t playerIn = Scan("48 8B C4 55 56 41 54 41 55 41 57 48 8D 68 A1 48 81 EC F0 00 00 00 0F 29 70 C8 45 33 E4 "
                                  "0F 29 78 B8 45 0F B6 F9 0F 28 F2 44 8B EA 48 8B F1 0F 57 FF 83 FA 15");
        if (playerIn && MH_CreateHook((void*)playerIn, (void*)hkPlayerInput, (void**)&s_origPlayerInput) == MH_OK) {
            Log("  Bindings        player input RVA 0x%llX: Parry action 0x%X%s, Inspect action 0x%X",
                (unsigned long long)(playerIn - s_base), kActParry, s_parryKey ? " (unused: ParryKey set)" : "",
                kActInspect);
        } else {
            Log("  Bindings        player input %s: the game's Parry / Inspect bindings do nothing",
                playerIn ? "hook failed" : "not found");
            if (s_parry && !s_parryKey) { s_parryKey = 'X'; Log("  Parry           key X instead"); }
        }
    }
    if (MH_CreateHook((void*)slot, (void*)hkSetWeaponSlot, (void**)&s_origSlot) != MH_OK ||
        MH_CreateHook((void*)anim, (void*)hkAnimUpdate,    (void**)&s_origAnimUpdate) != MH_OK) {
        Log("ERROR: MH_CreateHook"); return false;
    }
    if ((s_canInstant || s_targetNodesOk) &&
        MH_CreateHook((void*)blend, (void*)hkBlendCompute, (void**)&s_origBlendCompute) != MH_OK) {
        Log("WARN: BlendCompute hook failed, InstantSwitch and busy check disabled");
        s_origBlendCompute = nullptr;
        s_canInstant = s_targetNodesOk = false;
    }
    if (handOff && handMain &&
        (MH_CreateHook((void*)handOff,  (void*)hkHandOff,  (void**)&s_origHandOff)  != MH_OK ||
         MH_CreateHook((void*)handMain, (void*)hkHandMain, (void**)&s_origHandMain) != MH_OK)) {
        Log("WARN: hand track hooks failed, Show on the main track");
        MH_RemoveHook((void*)handOff);
        MH_RemoveHook((void*)handMain);
        s_mainTrack = true;
    }
    if (fireIn  && MH_CreateHook((void*)fireIn,  (void*)hkFireInput,  (void**)&s_origFireInput)  != MH_OK)
        Log("WARN: fire input hook failed");
    if (meleeIn && MH_CreateHook((void*)meleeIn, (void*)hkMeleeInput, (void**)&s_origMeleeInput) != MH_OK)
        Log("WARN: melee input hook failed");
    if (bowIn   && MH_CreateHook((void*)bowIn,   (void*)hkBowInput,   (void**)&s_origBowInput)   != MH_OK)
        Log("WARN: bow input hook failed");
    if (jumpCheck && s_origMeleeInput &&
        (MH_CreateHook((void*)jumpCheck,  (void*)hkJumpGate,   (void**)&s_origJumpGate)   != MH_OK ||
         MH_CreateHook((void*)jumpTarget, (void*)hkJumpTarget, (void**)&s_origJumpTarget) != MH_OK ||
         MH_CreateHook((void*)jumpHit,    (void*)hkJumpHit,    (void**)&s_origJumpHit)    != MH_OK)) {
        Log("WARN: jump attack hooks failed");
        MH_RemoveHook((void*)jumpCheck);
        MH_RemoveHook((void*)jumpTarget);
        MH_RemoveHook((void*)jumpHit);
        s_origJumpGate = nullptr;
        s_jumpAir = nullptr;
    }
    if (jumpWeaponFn && s_origJumpHit) {
        if (MH_CreateHook((void*)jumpWeaponFn, (void*)hkJumpWeapon, (void**)&s_origJumpWeapon) == MH_OK)
            s_jumpWeapon = s_origJumpWeapon;  // the plugin's own calls (log) skip the hook
        else {
            Log("WARN: jump attack ending hook failed, the weapon picks the ending");
            s_origJumpWeapon = nullptr;
        }
    }
    if (grabEvent && MH_CreateHook((void*)grabEvent, (void*)hkGrabEvent, (void**)&s_origGrabEvent) != MH_OK) {
        Log("WARN: grab event hook failed, the head stays on");
        s_origGrabEvent = nullptr;
    }
    if (firearmArms && MH_CreateHook((void*)firearmArms, (void*)hkFirearmArms, (void**)&s_origFirearmArms) != MH_OK) {
        Log("WARN: firearm arm pose hook failed");
        s_origFirearmArms = nullptr;
    }
    // ResolveStateId: the charged bow shot and the impact sound of the attack while falling
    bool bowHooked = bowState && MH_CreateHook((void*)bowState, (void*)hkBowSetState, (void**)&s_origBowSetState) == MH_OK;
    if (bowState && !bowHooked) Log("WARN: bow charged shot hook failed");
    bool jumpSound = s_jumpSounds && s_origJumpWeapon;
    if (bowHooked || jumpSound) {
        if (MH_CreateHook((void*)resolve, (void*)hkResolve, (void**)&s_origResolve) != MH_OK) {
            Log("WARN: state name hook failed: no charged bow shot, the attack while falling keeps its ending's sound");
            if (bowHooked) MH_RemoveHook((void*)bowState);
            s_origResolve = nullptr;
            jumpSound = false;
        } else {
            s_resolve = s_origResolve;  // the plugin's own lookups skip the hook
        }
    }
    if (s_jumpSounds) Log("  JumpAttackSound %s", jumpSound ? "voice variants in turn (kick 3, smash 2) + the weapon's sound family"
                                                            : "off (the jump attack hooks were not found)");
    if (!jumpSound) s_jumpSounds = false;
    if (takeDamage && MH_CreateHook((void*)takeDamage, (void*)hkTakeDamage, (void**)&s_origTakeDamage) != MH_OK) {
        Log("WARN: parry hook failed, parry off");
        s_parry = false;
        s_origTakeDamage = nullptr;
    }
    if (hitSelect && s_origTakeDamage &&
        MH_CreateHook((void*)hitSelect, (void*)hkHitReactionSelect, (void**)&s_origHitSelect) != MH_OK) {
        Log("WARN: parry reaction hook failed, the game's own reaction");
        s_origHitSelect = nullptr;
    }
    if (s_parryDiag && s_giveDamage && s_origTakeDamage &&
        MH_CreateHook((void*)s_giveDamage, (void*)hkGiveDamage, (void**)&s_origGiveDamage) != MH_OK) {
        Log("WARN: damage diagnostics hook failed");
    }
    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) { Log("ERROR: MH_EnableHook"); return false; }
    return true;
}

static DWORD WINAPI InitThread(LPVOID) {
    for (int i = 0; i < 600 && !s_base; i++) {
        s_base = (uintptr_t)GetModuleHandleW(L"gamedll_x64_rwdi.dll");
        if (!s_base) Sleep(100);
    }
    if (!s_base) { Log("ERROR: gamedll not found"); return 0; }
    Log("gamedll base: %p  anim='%s' instantSwitch=%d", (void*)s_base, s_animName, (int)s_instantSwitch);
    if (!s_enabled) { Log("disabled in equip_anim.ini"); return 0; }
    if (!FindSections(s_base)) { Log("ERROR: .text/.rdata not found"); return 0; }

    if (ResolveGame()) Log("Hooks enabled");
    else Log("ERROR: game version not supported, plugin inactive");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        s_self = hInst;
        DisableThreadLibraryCalls(hInst);
        LoadConfig();
        FILE* f = fopen(s_logPath, "w");  // fresh log per session
        if (f) fclose(f);
        // before the game opens its sound banks and data packs
        if (s_enabled) {
            char dir[MAX_PATH] = {};
            GetModuleFileNameA(hInst, dir, MAX_PATH);
            char* slash = strrchr(dir, '\\');
            if (slash) slash[1] = 0;
            // without the menu keys (pak not writable, InstallBindings=0 on an unpatched pak...) the game never sends
            // the Parry / Inspect weapon actions: the plugin then reads X and Y itself
            if (!InstallModData(dir, s_installSounds, s_installBindings, Log)) {
                if (!s_parryKey)   { s_parryKey = 'X';   Log("  Keys            no Parry key in the menu: X is read by the plugin (ParryKey)"); }
                if (!s_inspectKey) { s_inspectKey = 'Y'; Log("  Keys            no Inspect weapon key in the menu: Y is read by the plugin (InspectKey)"); }
            }
        }
        CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
