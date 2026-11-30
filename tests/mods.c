#include <aoku/mods.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                \
    }                                                            \
  } while (0)

#define ON(mod) AOKU_MOD_BIT(AOKU_MOD_##mod)

static bool near(double a, double b) {
  return fabs(a - b) < 1e-9;
}

static aoku_mods with(uint64_t on) {
  aoku_mods m;

  aoku_mods_init(&m);
  m.on = on;
  return m;
}

static bool writes(const aoku_mods *m, const char *expected) {
  char text[1024];
  size_t len = aoku_mods_json(m, text, sizeof text);

  if (len != strlen(expected) || strcmp(text, expected)) {
    fprintf(stderr, "wrote %s\n want %s\n", text, expected);
    return false;
  }

  return true;
}

static bool reads(aoku_mods *m, const char *json) {
  return aoku_mods_parse(m, json, strlen(json));
}

// reads what lazer wrote, then writes it back the same.
static bool round_trips(const char *json) {
  aoku_mods m;

  return reads(&m, json) && writes(&m, json);
}

static void describes_every_mod(void) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    const aoku_mod_info *info = &aoku_mod_infos[mod];

    CHECK(info->acronym && info->name && info->description);
    CHECK(aoku_mod_of(info->acronym, strlen(info->acronym)) == mod);
    CHECK(!(info->incompatible & AOKU_MOD_BIT(mod)));
    CHECK(info->nsettings <= AOKU_MOD_SETTINGS);

    for (uint8_t i = 0; i < info->nsettings; i++) {
      const aoku_setting *s = &info->settings[i];

      CHECK(s->label && s->description && s->key);
      CHECK(s->kind != AOKU_SETTING_CHOICE || s->nchoices == s->max + 1);
    }

    for (uint8_t i = info->nsettings; i < AOKU_MOD_SETTINGS; i++) {
      CHECK(!info->settings[i].label);
    }

    // lazer checks both ways, and both ways agree.
    for (uint8_t other = 0; other < AOKU_MOD_COUNT; other++) {
      bool them = aoku_mod_infos[other].incompatible & AOKU_MOD_BIT(mod);

      CHECK(them == (bool)(info->incompatible & AOKU_MOD_BIT(other)));
    }
  }

  CHECK(aoku_mod_of("hd", 2) == AOKU_MOD_HD);
  CHECK(aoku_mod_of("sv2", 3) == AOKU_MOD_SV2);
  CHECK(aoku_mod_of("4K", 2) == AOKU_MOD_COUNT);
  CHECK(aoku_mod_of("H", 1) == AOKU_MOD_COUNT);

  const aoku_setting *style = &aoku_mod_infos[AOKU_MOD_AD].settings[1];

  CHECK(style->nchoices == 10 && style->fallback == 1);
  CHECK(!strcmp(style->choices[1], "Gravity"));
  CHECK(!strcmp(aoku_mod_infos[AOKU_MOD_AC].settings[1].choices[0],
                "Maximum achievable"));
  CHECK(
    !strcmp(aoku_mod_infos[AOKU_MOD_RD].settings[AOKU_RD_SEED].key, "seed"));
}

static void toggles(void) {
  aoku_mods m;

  aoku_mods_init(&m);
  aoku_mod_toggle(&m, AOKU_MOD_HR, true);
  aoku_mod_toggle(&m, AOKU_MOD_HD, true);
  aoku_mod_toggle(&m, AOKU_MOD_EZ, true);
  CHECK(m.on == (ON(HD) | ON(EZ)));

  aoku_mod_toggle(&m, AOKU_MOD_DT, true);
  aoku_mod_toggle(&m, AOKU_MOD_HT, true);
  CHECK(m.on == (ON(HD) | ON(EZ) | ON(HT)));

  // hidden takes the approach circles traceable needs.
  aoku_mod_toggle(&m, AOKU_MOD_TC, true);
  CHECK(m.on == (ON(EZ) | ON(HT) | ON(TC)));

  // accuracy challenge fails, extra lives would not.
  aoku_mod_toggle(&m, AOKU_MOD_AC, true);
  CHECK(m.on == (ON(HT) | ON(TC) | ON(AC)));

  aoku_mod_toggle(&m, AOKU_MOD_AC, false);
  CHECK(m.on == (ON(HT) | ON(TC)));

  m = with(ON(NF) | ON(HD) | ON(RX) | ON(SO));
  aoku_mod_toggle(&m, AOKU_MOD_AT, true);
  CHECK(m.on == (ON(NF) | ON(HD) | ON(AT)));
  m = with(ON(NF) | ON(HD) | ON(AP) | ON(SG) | ON(MG));
  aoku_mod_toggle(&m, AOKU_MOD_AT, true);
  CHECK(m.on == (ON(NF) | ON(HD) | ON(AT)));

  // sudden death fails, which no fail forbids.
  aoku_mod_toggle(&m, AOKU_MOD_SD, true);
  CHECK(m.on == (ON(HD) | ON(AT) | ON(SD)));

  // cinema is an autoplay that cannot fail.
  aoku_mod_toggle(&m, AOKU_MOD_CN, true);
  CHECK(m.on == (ON(HD) | ON(CN)));
  aoku_mod_toggle(&m, AOKU_MOD_CN, true);
  CHECK(m.on == (ON(HD) | ON(CN)));

  // depth is incompatible with every mod adjusting visibility.
  m = with(ON(HD) | ON(DT));
  aoku_mod_toggle(&m, AOKU_MOD_DP, true);
  CHECK(m.on == (ON(DT) | ON(DP)));

  CHECK(aoku_mods_compatible(0));
  CHECK(aoku_mods_compatible(ON(HD) | ON(DT) | ON(HR) | ON(FL)));
  CHECK(aoku_mods_compatible(ON(HD) | ON(GR)));
  CHECK(!aoku_mods_compatible(ON(HR) | ON(EZ)));
  CHECK(!aoku_mods_compatible(ON(GR) | ON(DF)));
  CHECK(!aoku_mods_compatible(ON(TP) | ON(TC)));
  CHECK(!aoku_mods_compatible(ON(AT) | ON(WG)));
  // wiggle only names lazer's autoplay of the osu! ruleset, not cinema.
  CHECK(aoku_mods_compatible(ON(CN) | ON(WG)));
  CHECK(!aoku_mods_compatible(ON(TD) | ON(CN)));
  CHECK(!aoku_mods_compatible(ON(WU) | ON(AS)));
}

static void sets(void) {
  aoku_mods m;
  double *dt = m.values[AOKU_MOD_DT];
  double *wg = m.values[AOKU_MOD_WG];
  double *wu = m.values[AOKU_MOD_WU];
  double *da = m.values[AOKU_MOD_DA];

  aoku_mods_init(&m);
  CHECK(dt[AOKU_DT_SPEED] == 1.5 && !dt[AOKU_DT_PITCH]);
  CHECK(isnan(da[AOKU_DA_CS]) && isnan(m.values[AOKU_MOD_TP][AOKU_TP_SEED]));
  CHECK(m.values[AOKU_MOD_PF][AOKU_PF_RESTART] == 1);
  CHECK(m.values[AOKU_MOD_AD][AOKU_AD_STYLE] == 1);
  // its precision is a float, 0.100000001490116 to a decimal.
  CHECK(wg[AOKU_WG_STRENGTH] == 1.00000001490116);
  CHECK(!aoku_mod_customised(&m, AOKU_MOD_WG));

  // a decimal 101.5 steps, rounded to the even one.
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, 1.015);
  CHECK(dt[AOKU_DT_SPEED] == 1.02);
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, 1.234);
  CHECK(dt[AOKU_DT_SPEED] == 1.23);
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, 3);
  CHECK(dt[AOKU_DT_SPEED] == 2);
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, NAN);
  CHECK(dt[AOKU_DT_SPEED] == 2);
  CHECK(aoku_mod_customised(&m, AOKU_MOD_DT));
  aoku_mod_reset(&m, AOKU_MOD_DT);
  CHECK(dt[AOKU_DT_SPEED] == 1.5 && !aoku_mod_customised(&m, AOKU_MOD_DT));

  aoku_mod_set(&m, AOKU_MOD_WG, AOKU_WG_STRENGTH, 1.5);
  CHECK(wg[AOKU_WG_STRENGTH] == 1.50000002235174);

  aoku_mod_set(&m, AOKU_MOD_EZ, AOKU_EZ_RETRIES, 3.7);
  CHECK(m.values[AOKU_MOD_EZ][AOKU_EZ_RETRIES] == 4);
  aoku_mod_set(&m, AOKU_MOD_MR, AOKU_MR_AXES, 7);
  CHECK(m.values[AOKU_MOD_MR][AOKU_MR_AXES] == 2);
  aoku_mod_set(&m, AOKU_MOD_RD, AOKU_RD_SEED, 1234);
  CHECK(m.values[AOKU_MOD_RD][AOKU_RD_SEED] == 1234);
  aoku_mod_set(&m, AOKU_MOD_RD, AOKU_RD_SEED, NAN);
  CHECK(isnan(m.values[AOKU_MOD_RD][AOKU_RD_SEED]));

  // the ramp never stays still.
  aoku_mod_set(&m, AOKU_MOD_WU, AOKU_WU_INITIAL, 1.6);
  CHECK(wu[AOKU_WU_INITIAL] == 1.6 && wu[AOKU_WU_FINAL] == 1.61);
  aoku_mod_set(&m, AOKU_MOD_WU, AOKU_WU_FINAL, 0.51);
  CHECK(wu[AOKU_WU_INITIAL] == 0.5 && wu[AOKU_WU_FINAL] == 0.51);

  // starting muted takes a combo to end at.
  aoku_mod_set(&m, AOKU_MOD_MU, AOKU_MU_COMBO, 0);
  aoku_mod_set(&m, AOKU_MOD_MU, AOKU_MU_INVERSE, 1);
  CHECK(m.values[AOKU_MOD_MU][AOKU_MU_COMBO] == 1);

  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_CS, 5.55);
  CHECK(da[AOKU_DA_CS] == 5.6f);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, 11);
  CHECK(da[AOKU_DA_AR] == 10);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_EXTENDED, 1);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, 11);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_OD, -5);
  CHECK(da[AOKU_DA_AR] == 11 && da[AOKU_DA_OD] == 0);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, -5);
  CHECK(da[AOKU_DA_AR] == -5);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_EXTENDED, 0);
  CHECK(da[AOKU_DA_AR] == 0 && da[AOKU_DA_CS] == 5.6f);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, NAN);
  CHECK(isnan(da[AOKU_DA_AR]));
}

static void multiplies(void) {
  aoku_stats base = {.cs = 4, .ar = 9, .od = 8, .hp = 5};
  aoku_mods m = with(0);

  CHECK(aoku_mods_multiplier(&m, base) == 1);

  m = with(ON(HD) | ON(DT));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.2792));
  m = with(ON(HD) | ON(HR) | ON(DT) | ON(NF));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.5 * 1.09 * 1.23 * 1.04));

  // blinds take hidden into theirs, and wiggle is left with nothing.
  m = with(ON(HD) | ON(BL));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.24));
  m = with(ON(HD) | ON(WG) | ON(BL));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.24));
  m = with(ON(HD) | ON(WG));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.02));
  m = with(ON(TC) | ON(BL));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.24));
  m = with(ON(TC));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.02));

  m = with(ON(HD) | ON(DF));
  aoku_mod_set(&m, AOKU_MOD_DF, AOKU_DF_SCALE, 3);
  CHECK(near(aoku_mods_multiplier(&m, base), 1.02 * 0.98));
  aoku_mod_set(&m, AOKU_MOD_HD, AOKU_HD_ONLY_APPROACH, 1);
  CHECK(near(aoku_mods_multiplier(&m, base), 1.0 * 0.98));

  m = with(ON(FL) | ON(FR));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.1));
  m = with(ON(FL));
  aoku_mod_set(&m, AOKU_MOD_FL, AOKU_FL_SIZE, 1.5);
  CHECK(near(aoku_mods_multiplier(&m, base), 1.1));
  aoku_mod_set(&m, AOKU_MOD_FL, AOKU_FL_COMBO_SIZE, 0);
  CHECK(near(aoku_mods_multiplier(&m, base), 1.02));

  m = with(ON(EZ));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.8));
  aoku_mod_set(&m, AOKU_MOD_EZ, AOKU_EZ_RETRIES, 5);
  CHECK(near(aoku_mods_multiplier(&m, base), 0.5));
  aoku_mod_set(&m, AOKU_MOD_EZ, AOKU_EZ_RETRIES, 10);
  CHECK(near(aoku_mods_multiplier(&m, base), 0.4));

  m = with(ON(HT));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.55));
  m = with(ON(DT));
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, 1.2);
  CHECK(near(aoku_mods_multiplier(&m, base), 1.082));
  m = with(ON(NC));
  CHECK(near(aoku_mods_multiplier(&m, base), 1.23));

  m = with(ON(DA));
  CHECK(near(aoku_mods_multiplier(&m, base), 1));
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_CS, 5);
  CHECK(near(aoku_mods_multiplier(&m, base), 0.5));
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, 10);
  CHECK(near(aoku_mods_multiplier(&m, base), 0.25));

  // 0.8 of where it starts, 0.2 of where it ends.
  m = with(ON(WU));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.8 * 1.0 + 0.2 * 1.23));
  m = with(ON(WD));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.8 * 0.55 + 0.2 * 1.0));

  m = with(ON(CL));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.985));
  aoku_mod_set(&m, AOKU_MOD_CL, AOKU_CL_NOTE_LOCK, 0);
  CHECK(near(aoku_mods_multiplier(&m, base), 0.96));

  m = with(ON(MG));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.4));
  m = with(ON(TP) | ON(SY));
  CHECK(near(aoku_mods_multiplier(&m, base), 0.01 * 0.99));
}

static void changes_the_map(void) {
  aoku_stats base = {.cs = 4, .ar = 9, .od = 8, .hp = 5};
  aoku_mods m = with(0);
  aoku_stats s = aoku_mods_stats(&m, base);

  CHECK(s.cs == 4 && s.ar == 9 && s.od == 8 && s.hp == 5);

  m = with(ON(HR));
  s = aoku_mods_stats(&m, base);
  CHECK(s.cs == 5.2f && s.ar == 10 && s.od == 10 && fabsf(s.hp - 7) < 1e-6f);

  m = with(ON(EZ));
  s = aoku_mods_stats(&m, base);
  CHECK(s.cs == 2 && s.ar == 4.5f && s.od == 4 && s.hp == 2.5f);

  m = with(ON(EZ) | ON(TP));
  s = aoku_mods_stats(&m, base);
  CHECK(s.ar == 2.25f);

  // hard rock caps it before target practice halves it.
  m = with(ON(HR) | ON(TP));
  s = aoku_mods_stats(&m, base);
  CHECK(s.ar == 5);

  m = with(ON(DA));
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_CS, 7);
  s = aoku_mods_stats(&m, base);
  CHECK(s.cs == 7 && s.ar == 9 && s.od == 8 && s.hp == 5);

  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_EXTENDED, 1);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, 10.5);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_HP, 0);
  s = aoku_mods_stats(&m, base);
  CHECK(s.cs == 7 && s.ar == 10.5f && s.od == 8 && s.hp == 0);
}

static void rates_ranks_and_bits(void) {
  aoku_mods m = with(0);

  CHECK(aoku_mods_rate(&m) == 1 && aoku_mods_ranked(&m));
  CHECK(aoku_mods_legacy(&m) == 0);

  m = with(ON(DT));
  CHECK(aoku_mods_rate(&m) == 1.5);
  m = with(ON(HT));
  CHECK(aoku_mods_rate(&m) == 0.75);
  m = with(ON(WD));
  CHECK(aoku_mods_rate(&m) == 1);
  aoku_mod_set(&m, AOKU_MOD_WD, AOKU_WD_INITIAL, 1.5);
  CHECK(aoku_mods_rate(&m) == 1.5);
  m = with(ON(AS));
  aoku_mod_set(&m, AOKU_MOD_AS, AOKU_AS_INITIAL, 0.8);
  CHECK(aoku_mods_rate(&m) == 0.8);

  m = with(ON(HD) | ON(DT) | ON(HR) | ON(SD) | ON(FL) | ON(TD));
  CHECK(aoku_mods_ranked(&m));
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_PITCH, 1);
  aoku_mod_set(&m, AOKU_MOD_SD, AOKU_SD_RESTART, 1);
  CHECK(aoku_mods_ranked(&m));
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, 1.4);
  CHECK(!aoku_mods_ranked(&m));
  aoku_mod_reset(&m, AOKU_MOD_DT);
  aoku_mod_set(&m, AOKU_MOD_FL, AOKU_FL_FOLLOW_DELAY, 240);
  CHECK(!aoku_mods_ranked(&m));

  m = with(ON(NC));
  aoku_mod_set(&m, AOKU_MOD_NC, AOKU_NC_SPEED, 1.4);
  CHECK(!aoku_mods_ranked(&m));
  m = with(ON(MU) | ON(PF) | ON(AC) | ON(AL));
  aoku_mod_set(&m, AOKU_MOD_MU, AOKU_MU_INVERSE, 1);
  aoku_mod_set(&m, AOKU_MOD_PF, AOKU_PF_RESTART, 0);
  CHECK(aoku_mods_ranked(&m));
  m = with(ON(HD) | ON(CL));
  CHECK(!aoku_mods_ranked(&m));
  m = with(ON(DA));
  CHECK(!aoku_mods_ranked(&m));

  m = with(ON(HD) | ON(DT));
  CHECK(aoku_mods_legacy(&m) == 72);
  m = with(ON(NC) | ON(PF));
  CHECK(aoku_mods_legacy(&m) == (512 | 64 | 16384 | 32));
  m = with(ON(CN));
  CHECK(aoku_mods_legacy(&m) == (4194304 | 2048));
  m = with(ON(TP) | ON(AP) | ON(SO) | ON(TD) | ON(SV2));
  CHECK(aoku_mods_legacy(&m) == (8388608 | 8192 | 4096 | 4 | 536870912));
  m = with(ON(EZ) | ON(NF) | ON(HT) | ON(RX) | ON(FL));
  CHECK(aoku_mods_legacy(&m) == (2 | 1 | 256 | 128 | 1024));
  // lazer has no bit for these.
  m = with(ON(DC) | ON(TC) | ON(BL) | ON(RD) | ON(MR));
  CHECK(aoku_mods_legacy(&m) == 0);
}

static void writes_as_lazer(void) {
  aoku_mods m = with(0);

  CHECK(writes(&m, "[]"));

  // as they are in a realm of lazer.
  m = with(ON(HD));
  CHECK(writes(&m, "[{\"acronym\":\"HD\"}]"));
  m = with(ON(MU));
  aoku_mod_set(&m, AOKU_MOD_MU, AOKU_MU_INVERSE, 1);
  CHECK(writes(&m, "[{\"acronym\":\"MU\",\"settings\":{\"inverse_muting\":"
                   "true}}]"));
  m = with(ON(MU));
  aoku_mod_set(&m, AOKU_MOD_MU, AOKU_MU_HIT_SOUNDS, 0);
  CHECK(writes(&m, "[{\"acronym\":\"MU\",\"settings\":{\"affects_hit_"
                   "sounds\":false}}]"));

  m = with(ON(HR) | ON(DT));
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_SPEED, 1.2);
  aoku_mod_set(&m, AOKU_MOD_DT, AOKU_DT_PITCH, 1);
  CHECK(writes(&m, "[{\"acronym\":\"HR\"},{\"acronym\":\"DT\",\"settings\":"
                   "{\"speed_change\":1.2,\"adjust_pitch\":true}}]"));

  // the settings of a subclass come first, whatever lazer shows first.
  m = with(ON(DA));
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_EXTENDED, 1);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_HP, 3);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_AR, 11);
  aoku_mod_set(&m, AOKU_MOD_DA, AOKU_DA_CS, 5.5);
  CHECK(writes(&m, "[{\"acronym\":\"DA\",\"settings\":{\"circle_size\":5.5,"
                   "\"approach_rate\":11.0,\"drain_rate\":3.0,"
                   "\"extended_limits\":true}}]"));

  m = with(ON(FL));
  aoku_mod_set(&m, AOKU_MOD_FL, AOKU_FL_FOLLOW_DELAY, 240);
  aoku_mod_set(&m, AOKU_MOD_FL, AOKU_FL_SIZE, 1.5);
  CHECK(writes(&m, "[{\"acronym\":\"FL\",\"settings\":{\"follow_delay\":"
                   "240.0,\"size_multiplier\":1.5}}]"));

  m = with(ON(PF));
  aoku_mod_set(&m, AOKU_MOD_PF, AOKU_PF_RESTART, 0);
  CHECK(writes(&m, "[{\"acronym\":\"PF\",\"settings\":{\"restart\":false}}]"));

  m = with(ON(RD));
  aoku_mod_set(&m, AOKU_MOD_RD, AOKU_RD_SEED, 1234);
  aoku_mod_set(&m, AOKU_MOD_RD, AOKU_RD_SHARPNESS, 5);
  CHECK(writes(&m, "[{\"acronym\":\"RD\",\"settings\":{\"angle_sharpness\":"
                   "5.0,\"seed\":1234}}]"));

  m = with(ON(AC) | ON(AD) | ON(WG));
  aoku_mod_set(&m, AOKU_MOD_AC, AOKU_AC_MINIMUM, 0.95);
  aoku_mod_set(&m, AOKU_MOD_AC, AOKU_AC_MODE, 1);
  aoku_mod_set(&m, AOKU_MOD_AD, AOKU_AD_STYLE, 0);
  aoku_mod_set(&m, AOKU_MOD_WG, AOKU_WG_STRENGTH, 1.5);
  CHECK(writes(&m, "[{\"acronym\":\"AC\",\"settings\":{\"minimum_accuracy\":"
                   "0.95,\"accuracy_judge_mode\":1}},{\"acronym\":\"WG\","
                   "\"settings\":{\"strength\":1.50000002235174}},"
                   "{\"acronym\":\"AD\",\"settings\":{\"style\":0}}]"));

  m = with(ON(GR) | ON(BM) | ON(SV2));
  aoku_mod_set(&m, AOKU_MOD_GR, AOKU_GR_SCALE, 0.75);
  aoku_mod_set(&m, AOKU_MOD_BM, AOKU_BM_SIZE, 12.5);
  CHECK(writes(&m, "[{\"acronym\":\"GR\",\"settings\":{\"start_scale\":0.75}"
                   "},{\"acronym\":\"BM\",\"settings\":{\"max_cursor_size\":"
                   "12.5}},{\"acronym\":\"SV2\"}]"));

  char small[8];

  m = with(ON(HD) | ON(DT));
  CHECK(aoku_mods_json(&m, small, sizeof small) == 35);
  CHECK(!strcmp(small, "[{\"acro"));
  CHECK(aoku_mods_json(&m, nullptr, 0) == 35);
}

static void reads_as_lazer(void) {
  aoku_mods m;

  CHECK(round_trips("[{\"acronym\":\"HD\"}]"));
  CHECK(round_trips("[{\"acronym\":\"MU\",\"settings\":{\"inverse_muting\":"
                    "true}}]"));
  CHECK(round_trips("[{\"acronym\":\"MU\",\"settings\":{\"affects_hit_"
                    "sounds\":false}}]"));
  CHECK(round_trips("[{\"acronym\":\"HR\"},{\"acronym\":\"DT\",\"settings\":"
                    "{\"speed_change\":1.2,\"adjust_pitch\":true}}]"));
  CHECK(round_trips("[{\"acronym\":\"DA\",\"settings\":{\"circle_size\":5.5,"
                    "\"approach_rate\":11.0,\"drain_rate\":3.0,"
                    "\"extended_limits\":true}}]"));
  CHECK(round_trips("[{\"acronym\":\"RD\",\"settings\":{\"angle_sharpness\":"
                    "5.0,\"seed\":1234}}]"));
  CHECK(round_trips("[{\"acronym\":\"WG\",\"settings\":{\"strength\":"
                    "1.50000002235174}}]"));
  CHECK(round_trips("[{\"acronym\":\"WU\",\"settings\":{\"initial_rate\":"
                    "1.2,\"final_rate\":1.8,\"adjust_pitch\":false}}]"));

  // a score without mods.
  CHECK(reads(&m, "") && m.on == 0);
  CHECK(reads(&m, "null") && m.on == 0);
  CHECK(reads(&m, " [ ] ") && m.on == 0);

  // mods of other rulesets are skipped, the acronym is read as lazer does.
  CHECK(reads(&m, "[{\"acronym\":\"4K\"},{\"acronym\":\"hd\"}]"));
  CHECK(m.on == ON(HD));
  CHECK(reads(&m, "[{\"acronym\":\"\\u0048D\"},{\"acronym\":null},"
                  "{\"acronym\":\"DTX\"},{}]"));
  CHECK(m.on == ON(HD));

  CHECK(reads(&m, "[\n  {\n    \"settings\": {\"foo\": [1, {\"a\": \"}\"}], "
                  "\"speed_change\": 1.3},\n    \"acronym\": \"DT\"\n  }\n]"));
  CHECK(m.on == ON(DT) && m.values[AOKU_MOD_DT][AOKU_DT_SPEED] == 1.3);

  // read as lazer sets a bindable from it.
  CHECK(reads(&m, "[{\"acronym\":\"DT\",\"settings\":{\"speed_change\":3,"
                  "\"adjust_pitch\":1}},{\"acronym\":\"MR\",\"settings\":"
                  "{\"reflection\":7}},{\"acronym\":\"EZ\",\"settings\":"
                  "{\"retries\":2.5}}]"));
  CHECK(m.values[AOKU_MOD_DT][AOKU_DT_SPEED] == 2);
  CHECK(m.values[AOKU_MOD_DT][AOKU_DT_PITCH] == 1);
  CHECK(m.values[AOKU_MOD_MR][AOKU_MR_AXES] == 0);
  CHECK(m.values[AOKU_MOD_EZ][AOKU_EZ_RETRIES] == 2);

  // a difficulty is taken up to its extended limits, which come after it.
  CHECK(reads(&m, "[{\"acronym\":\"DA\",\"settings\":{\"approach_rate\":"
                  "-12,\"circle_size\":null}}]"));
  CHECK(m.values[AOKU_MOD_DA][AOKU_DA_AR] == -10);
  CHECK(isnan(m.values[AOKU_MOD_DA][AOKU_DA_CS]));

  // the ramp still never stays still.
  CHECK(reads(&m, "[{\"acronym\":\"WU\",\"settings\":{\"initial_rate\":1.6}}"
                  "]"));
  CHECK(m.values[AOKU_MOD_WU][AOKU_WU_FINAL] == 1.61);

  CHECK(reads(&m, "[{\"acronym\":\"TP\",\"settings\":null}]"));
  CHECK(m.on == ON(TP));

  // what lazer cannot read changes nothing.
  CHECK(!reads(&m, "[{\"acronym\":\"HD\"}"));
  CHECK(!reads(&m, "{\"acronym\":\"HD\"}"));
  CHECK(!reads(&m, "[1]"));
  CHECK(!reads(&m, "[{\"acronym\":\"HD\"}] x"));
  CHECK(!reads(&m, "[{\"acronym\":\"DT\",\"settings\":[]}]"));
  CHECK(m.on == ON(TP));
}

int main(void) {
  describes_every_mod();
  toggles();
  sets();
  multiplies();
  changes_the_map();
  rates_ranks_and_bits();
  writes_as_lazer();
  reads_as_lazer();

  if (failures) {
    fprintf(stderr, "%d failed\n", failures);
    return 1;
  }

  puts("ok");
  return 0;
}
