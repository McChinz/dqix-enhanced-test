/* written by tools/android/gen_direct.py (addresses only; USA ones) */
#pragma once

void hle_OS_SaveContext(Cpu* c);
void hle_OS_LoadContext(Cpu* c);
void hle_OS_IrqHandler_ThreadSwitch(Cpu* c);
void wrap_glyph_tiled(Cpu* c);
void wrap_glyph_plain(Cpu* c);
void wrap_memcpy(Cpu* c);
void wrap_net_frame(Cpu* c);
void wrap_net_linked(Cpu* c);
void wrap_net_leave(Cpu* c);
void wrap_look_items(Cpu* c);
void wrap_fill_items(Cpu* c);
void wrap_part_name(Cpu* c);
void wrap_model_check(Cpu* c);
void wrap_model_parts(Cpu* c);
void wrap_party_frame(Cpu* c);
void wrap_first_strike(Cpu* c);
void wrap_firststrike(Cpu* c);
void wrap_crit_roll(Cpu* c);
void wrap_damage(Cpu* c);
void wrap_toughdmg(Cpu* c);
void wrap_battle_setup(Cpu* c);
void wrap_self_action(Cpu* c);
void wrap_res_factor(Cpu* c);
void wrap_res_stun(Cpu* c);
void wrap_res_blunt(Cpu* c);
void wrap_res_poison(Cpu* c);
void wrap_res_snooze(Cpu* c);
void wrap_res_sap(Cpu* c);
void wrap_res_fuddle(Cpu* c);
void wrap_res_paralysis(Cpu* c);
void wrap_res_spooky(Cpu* c);
void wrap_res_dazzle(Cpu* c);
void wrap_res_whack(Cpu* c);
void wrap_res_whack2(Cpu* c);
void wrap_drops(Cpu* c);
void wrap_eye(Cpu* c);
void wrap_weapon(Cpu* c);
void wrap_battle_rewards(Cpu* c);
void wrap_lowlvl(Cpu* c);
void wrap_lowexp(Cpu* c);
void wrap_enccheck(Cpu* c);
void wrap_noflee(Cpu* c);
void wrap_forcebtl(Cpu* c);
void wrap_legacystats(Cpu* c);
void wrap_legacylevel(Cpu* c);
void wrap_forcebgm(Cpu* c);
void wrap_actrecalc(Cpu* c);
void wrap_animdelta(Cpu* c);
void wrap_btlmgr(Cpu* c);

/* always there: the game's thread switches */
static const DirectHook DIRECT_HLE[] = {
    { -1, 0x020c7d34u, hle_OS_SaveContext, "OS_SaveContext" },
    { -1, 0x020c7d80u, hle_OS_LoadContext, "OS_LoadContext" },
    { -1, 0x01ff8068u, hle_OS_IrqHandler_ThreadSwitch, "OS_IrqHandler_ThreadSwitch" },
};
/* the runtime's hooks around the game's own functions (wrap.txt), outermost first */
static const DirectHook DIRECT_WRAP[] = {
    { -1, 0x0205b36cu, wrap_glyph_tiled, "glyph_tiled" },
    { -1, 0x02045864u, wrap_glyph_plain, "glyph_plain" },
    { -1, 0x02001a40u, wrap_memcpy, "memcpy" },
    { -1, 0x0202b2f0u, wrap_net_frame, "net_frame" },
    { -1, 0x0202bc8cu, wrap_net_linked, "net_linked" },
    { -1, 0x0202c21cu, wrap_net_leave, "net_leave" },
    { -1, 0x02072afcu, wrap_look_items, "look_items" },
    { -1, 0x020deef4u, wrap_fill_items, "fill_items" },
    { -1, 0x02072e94u, wrap_part_name, "part_name" },
    { 17, 0x0218f5a4u, wrap_model_check, "model_check" },
    { 17, 0x021b3e14u, wrap_model_parts, "model_parts" },
    { 17, 0x0218e8c8u, wrap_party_frame, "party_frame" },
    { 17, 0x021970a0u, wrap_first_strike, "first_strike" },
    { 0, 0x02156cc4u, wrap_crit_roll, "crit_roll" },
    { 24, 0x021e6a90u, wrap_damage, "damage" },
    { 0, 0x02165490u, wrap_battle_setup, "battle_setup" },
    { 24, 0x021da670u, wrap_self_action, "self_action" },
    { 0, 0x02156b38u, wrap_res_factor, "res_factor" },
    { 24, 0x021e2bd0u, wrap_res_stun, "res_stun" },
    { 24, 0x021e2ebcu, wrap_res_blunt, "res_blunt" },
    { 24, 0x021e303cu, wrap_res_poison, "res_poison" },
    { 24, 0x021e33a4u, wrap_res_snooze, "res_snooze" },
    { 24, 0x021e3594u, wrap_res_sap, "res_sap" },
    { 24, 0x021e386cu, wrap_res_fuddle, "res_fuddle" },
    { 24, 0x021e3a34u, wrap_res_paralysis, "res_paralysis" },
    { 24, 0x021e3d88u, wrap_res_spooky, "res_spooky" },
    { 24, 0x021e43e0u, wrap_res_dazzle, "res_dazzle" },
    { 24, 0x021e4604u, wrap_res_whack, "res_whack" },
    { 24, 0x021e05fcu, wrap_res_whack2, "res_whack2" },
    { 23, 0x021f454cu, wrap_drops, "drops" },
    { 24, 0x021dfe9cu, wrap_eye, "eye" },
    { 24, 0x021e4c04u, wrap_weapon, "weapon" },
    { 23, 0x021f5150u, wrap_battle_rewards, "battle_rewards" },
    { -1, 0x0202053cu, wrap_lowlvl, "lowlvl" },
    { 23, 0x021f4098u, wrap_lowexp, "lowexp" },
    { 17, 0x02196430u, wrap_enccheck, "enccheck" },
    { -1, 0x0208a91cu, wrap_noflee, "noflee" },
    { 0, 0x0215d414u, wrap_forcebtl, "forcebtl" },
    { -1, 0x0201b5d8u, wrap_legacystats, "legacystats" },
    { 0, 0x02159dbcu, wrap_legacylevel, "legacylevel" },
    { -1, 0x0209c480u, wrap_forcebgm, "forcebgm" },
    { 24, 0x021eb5d0u, wrap_actrecalc, "actrecalc" },
    { -1, 0x02010218u, wrap_animdelta, "animdelta" },
    { 0, 0x02163524u, wrap_btlmgr, "btlmgr" },
};
static void direct_original(Cpu* c, int i);
void wrap_glyph_tiled_orig(Cpu* c) { direct_original(c, 0); }
void wrap_glyph_plain_orig(Cpu* c) { direct_original(c, 1); }
void wrap_memcpy_orig(Cpu* c) { direct_original(c, 2); }
void wrap_net_frame_orig(Cpu* c) { direct_original(c, 3); }
void wrap_net_linked_orig(Cpu* c) { direct_original(c, 4); }
void wrap_net_leave_orig(Cpu* c) { direct_original(c, 5); }
void wrap_look_items_orig(Cpu* c) { direct_original(c, 6); }
void wrap_fill_items_orig(Cpu* c) { direct_original(c, 7); }
void wrap_part_name_orig(Cpu* c) { direct_original(c, 8); }
void wrap_model_check_orig(Cpu* c) { direct_original(c, 9); }
void wrap_model_parts_orig(Cpu* c) { direct_original(c, 10); }
void wrap_party_frame_orig(Cpu* c) { direct_original(c, 11); }
void wrap_first_strike_orig(Cpu* c) { wrap_firststrike(c); }
void wrap_firststrike_orig(Cpu* c) { direct_original(c, 12); }
void wrap_crit_roll_orig(Cpu* c) { direct_original(c, 13); }
void wrap_damage_orig(Cpu* c) { wrap_toughdmg(c); }
void wrap_toughdmg_orig(Cpu* c) { direct_original(c, 14); }
void wrap_battle_setup_orig(Cpu* c) { direct_original(c, 15); }
void wrap_self_action_orig(Cpu* c) { direct_original(c, 16); }
void wrap_res_factor_orig(Cpu* c) { direct_original(c, 17); }
void wrap_res_stun_orig(Cpu* c) { direct_original(c, 18); }
void wrap_res_blunt_orig(Cpu* c) { direct_original(c, 19); }
void wrap_res_poison_orig(Cpu* c) { direct_original(c, 20); }
void wrap_res_snooze_orig(Cpu* c) { direct_original(c, 21); }
void wrap_res_sap_orig(Cpu* c) { direct_original(c, 22); }
void wrap_res_fuddle_orig(Cpu* c) { direct_original(c, 23); }
void wrap_res_paralysis_orig(Cpu* c) { direct_original(c, 24); }
void wrap_res_spooky_orig(Cpu* c) { direct_original(c, 25); }
void wrap_res_dazzle_orig(Cpu* c) { direct_original(c, 26); }
void wrap_res_whack_orig(Cpu* c) { direct_original(c, 27); }
void wrap_res_whack2_orig(Cpu* c) { direct_original(c, 28); }
void wrap_drops_orig(Cpu* c) { direct_original(c, 29); }
void wrap_eye_orig(Cpu* c) { direct_original(c, 30); }
void wrap_weapon_orig(Cpu* c) { direct_original(c, 31); }
void wrap_battle_rewards_orig(Cpu* c) { direct_original(c, 32); }
void wrap_lowlvl_orig(Cpu* c) { direct_original(c, 33); }
void wrap_lowexp_orig(Cpu* c) { direct_original(c, 34); }
void wrap_enccheck_orig(Cpu* c) { direct_original(c, 35); }
void wrap_noflee_orig(Cpu* c) { direct_original(c, 36); }
void wrap_forcebtl_orig(Cpu* c) { direct_original(c, 37); }
void wrap_legacystats_orig(Cpu* c) { direct_original(c, 38); }
void wrap_legacylevel_orig(Cpu* c) { direct_original(c, 39); }
void wrap_forcebgm_orig(Cpu* c) { direct_original(c, 40); }
void wrap_actrecalc_orig(Cpu* c) { direct_original(c, 41); }
void wrap_animdelta_orig(Cpu* c) { direct_original(c, 42); }
void wrap_btlmgr_orig(Cpu* c) { direct_original(c, 43); }

/* where each overlay's code is (the rest is data, which changes once it runs): id, first, end */
static const uint32_t DIRECT_OVL[][3] = {
    { 0, 0x021536e0u, 0x021838a4u },
    { 1, 0x021536e0u, 0x02164b74u },
    { 2, 0x021536e0u, 0x0216c96cu },
    { 3, 0x021536e0u, 0x0217fc78u },
    { 4, 0x021536e0u, 0x02170348u },
    { 5, 0x021536e0u, 0x0215cbd4u },
    { 6, 0x021536e0u, 0x0215ff54u },
    { 8, 0x021842a0u, 0x0218b300u },
    { 9, 0x021842a0u, 0x0218a95cu },
    { 10, 0x021842a0u, 0x02184a6cu },
    { 11, 0x021842a0u, 0x02188904u },
    { 12, 0x021842a0u, 0x0218af74u },
    { 13, 0x021842a0u, 0x02187d88u },
    { 14, 0x021842a0u, 0x02189598u },
    { 15, 0x0218b5a0u, 0x02193cd0u },
    { 16, 0x0218b5a0u, 0x0219c514u },
    { 17, 0x0218b5a0u, 0x021d7310u },
    { 19, 0x0218b5a0u, 0x0218c290u },
    { 20, 0x0218b5a0u, 0x0218dba8u },
    { 21, 0x0218b5a0u, 0x0218bbc4u },
    { 23, 0x021d8a40u, 0x021fd510u },
    { 24, 0x021d8a40u, 0x021fe6c8u },
    { 25, 0x021d8a40u, 0x021ef398u },
    { 26, 0x021d8a40u, 0x021de6a0u },
    { 27, 0x021d8a40u, 0x021dd8b8u },
    { 28, 0x021d8a40u, 0x021d9a80u },
    { 29, 0x021d90ecu, 0x021d90fcu },
    { 30, 0x021d8a40u, 0x021d9c5cu },
    { 31, 0x02200160u, 0x02249664u },
    { 33, 0x022a2180u, 0x022a29e4u },
    { 34, 0x022a2180u, 0x022a2a30u },
};

/* calls whose 3D carries a tag (tags.txt): the call's address, the tag */
static const uint32_t DIRECT_TAGS[][2] = {
    { 0x02096e20u, 1 },
    { 0x02096ed0u, 1 },
    { 0x02096f1cu, 1 },
    { 0x02096f50u, 1 },
};
/* instructions replaced (patches.txt): overlay, address, the new word */
static const uint32_t DIRECT_PATCH[][3] = {
    { 34, 0x022a2878u, 0xe1a00000u },
};
