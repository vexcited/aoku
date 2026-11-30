#include <aoku/difficulty.h>

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                \
    }                                                            \
  } while (0)

// lazer's DifficultyCalculatorTest.CHECK_PRECISION.
static constexpr double PRECISION = 0.00001;

static aoku_beatmap load(const char *name) {
  char path[512];
  aoku_beatmap b;

  snprintf(path, sizeof path, "%s/%s.osu", AOKU_TEST_DATA, name);
  CHECK(aoku_beatmap_load(&b, path) == AOKU_OK);
  return b;
}

static aoku_mods with(aoku_mod mod) {
  aoku_mods m;

  aoku_mods_init(&m);
  aoku_mod_toggle(&m, mod, true);
  return m;
}

static void rates(const char *name, const aoku_mods *m, double stars,
                  uint32_t combo) {
  aoku_beatmap b = load(name);
  aoku_difficulty_attributes a;

  CHECK(aoku_difficulty(&b, m, &a));

  if (fabs(a.stars - stars) > PRECISION || a.max_combo != combo) {
    fprintf(stderr, "%s: %.17g stars and %u combo, lazer has %.17g and %u\n",
            name, a.stars, a.max_combo, stars, combo);
    failures++;
  }

  aoku_beatmap_free(&b);
}

// OsuDifficultyCalculatorTest.
static void lazer(void) {
  static const struct {
    const char *name;
    double stars, double_time;
    uint32_t combo;
  } cases[] = {
    {"diffcalc-test", 6.5243170265483581, 9.4677607900646308, 239},
    {"zero-length-sliders", 1.3280410795791415, 1.6856612715618886, 54},
    {"very-fast-slider", 0.40867325147697559, 0.53588473186572561, 4},
    {"nan-slider", 0.87058175794353554, NAN, 6},
    {"801165", 6.3059767387139756, NAN, 2359},
  };

  aoku_mods dt = with(AOKU_MOD_DT);
  aoku_mods cl = with(AOKU_MOD_CL);

  for (size_t i = 0; i < countof(cases); i++) {
    rates(cases[i].name, nullptr, cases[i].stars, cases[i].combo);

    if (!isnan(cases[i].double_time)) {
      rates(cases[i].name, &dt, cases[i].double_time, cases[i].combo);
      rates(cases[i].name, &cl, cases[i].stars, cases[i].combo);
    }
  }
}

static aoku_difficulty_attributes rate(const aoku_beatmap *b,
                                       const aoku_mods *m) {
  aoku_difficulty_attributes a;

  CHECK(aoku_difficulty(b, m, &a));
  return a;
}

// the beatmap given is only read, prepared or not.
static void untouched(void) {
  aoku_beatmap b = load("diffcalc-test");
  aoku_mods hr = with(AOKU_MOD_HR);
  aoku_mods mr = with(AOKU_MOD_MR);
  aoku_mods none;

  aoku_mods_init(&none);
  aoku_difficulty_attributes cold = rate(&b, nullptr);

  CHECK(!b.prepared);
  aoku_beatmap_prepare(&b);

  aoku_object objects[b.nobjects];
  aoku_slider sliders[b.nsliders];
  aoku_control controls[b.ncontrols];
  aoku_stats stats = {b.cs, b.ar, b.od, b.hp};

  memcpy(objects, b.objects, sizeof objects);
  memcpy(sliders, b.sliders, sizeof sliders);
  memcpy(controls, b.controls, sizeof controls);

  aoku_difficulty_attributes warm = rate(&b, nullptr);
  aoku_difficulty_attributes empty = rate(&b, &none);

  rate(&b, &hr);
  rate(&b, &mr);
  CHECK(cold.stars == warm.stars && warm.stars == empty.stars);
  CHECK(!memcmp(objects, b.objects, sizeof objects));
  CHECK(!memcmp(sliders, b.sliders, sizeof sliders));
  CHECK(!memcmp(controls, b.controls, sizeof controls));
  CHECK(b.cs == stats.cs && b.ar == stats.ar && b.od == stats.od);
  CHECK(b.hp == stats.hp);
  aoku_beatmap_free(&b);
}

// what each mod the skills read does to them.
static void mods(void) {
  aoku_beatmap b = load("diffcalc-test");
  aoku_difficulty_attributes nm = rate(&b, nullptr);

  CHECK(isnan(nm.flashlight));
  CHECK(nm.circles + nm.sliders + nm.spinners == b.nobjects);
  CHECK(nm.aim > 0 && nm.speed > 0 && nm.reading > 0);

  aoku_mods m = with(AOKU_MOD_FL);
  aoku_difficulty_attributes fl = rate(&b, &m);

  CHECK(fl.flashlight > 0 && fl.stars > nm.stars);
  CHECK(fl.aim == nm.aim && fl.speed == nm.speed);

  m = with(AOKU_MOD_AP);

  aoku_difficulty_attributes ap = rate(&b, &m);

  CHECK(ap.aim == 0 && ap.speed < nm.speed && ap.reading < nm.reading);

  m = with(AOKU_MOD_RX);

  aoku_difficulty_attributes rx = rate(&b, &m);

  CHECK(rx.speed == 0 && rx.aim < nm.aim && rx.reading < nm.reading);

  m = with(AOKU_MOD_TD);

  aoku_difficulty_attributes td = rate(&b, &m);

  CHECK(td.aim < nm.aim && td.speed == nm.speed);

  m = with(AOKU_MOD_HT);

  aoku_difficulty_attributes ht = rate(&b, &m);

  CHECK(ht.stars < nm.stars && ht.max_combo == nm.max_combo);

  // hidden only makes it harder to read.
  m = with(AOKU_MOD_HD);

  aoku_difficulty_attributes hd = rate(&b, &m);

  CHECK(hd.reading > nm.reading && hd.aim == nm.aim);

  // they make up their objects from a seed, aoku rates them as if off.
  m = with(AOKU_MOD_TP);
  CHECK(rate(&b, &m).stars == nm.stars);
  m = with(AOKU_MOD_RD);
  CHECK(rate(&b, &m).stars == nm.stars);
  aoku_beatmap_free(&b);
}

static bool same(const aoku_beatmap *b, const aoku_mods *x,
                 const aoku_mods *y) {
  aoku_difficulty_attributes a = rate(b, x);
  aoku_difficulty_attributes c = rate(b, y);

  return a.stars == c.stars && a.max_combo == c.max_combo;
}

// the stats and the rate, as aoku_mods makes them.
static void stats(void) {
  aoku_beatmap b = load("diffcalc-test");
  aoku_difficulty_attributes nm = rate(&b, nullptr);
  aoku_mods hr = with(AOKU_MOD_HR);
  aoku_mods ez = with(AOKU_MOD_EZ);
  aoku_difficulty_attributes hard = rate(&b, &hr);

  CHECK(hard.stars > nm.stars && hard.max_combo == nm.max_combo);
  CHECK(rate(&b, &ez).stars < nm.stars);

  // a setting left empty follows the beatmap.
  aoku_mods da = with(AOKU_MOD_DA);

  aoku_mod_set(&da, AOKU_MOD_DA, AOKU_DA_CS, 4);
  CHECK(rate(&b, &da).stars == nm.stars);
  aoku_mod_set(&da, AOKU_MOD_DA, AOKU_DA_CS, 7);
  CHECK(rate(&b, &da).aim > nm.aim);

  // hard rock is a vertical mirror with its stats.
  aoku_stats s = aoku_mods_stats(&hr, (aoku_stats){b.cs, b.ar, b.od, b.hp});
  aoku_mods flip = with(AOKU_MOD_MR);

  aoku_mod_set(&flip, AOKU_MOD_MR, AOKU_MR_AXES, 1);
  aoku_mod_toggle(&flip, AOKU_MOD_DA, true);
  aoku_mod_set(&flip, AOKU_MOD_DA, AOKU_DA_CS, s.cs);
  aoku_mod_set(&flip, AOKU_MOD_DA, AOKU_DA_HP, s.hp);
  aoku_mod_set(&flip, AOKU_MOD_DA, AOKU_DA_OD, s.od);
  aoku_mod_set(&flip, AOKU_MOD_DA, AOKU_DA_AR, s.ar);
  CHECK(fabs(rate(&b, &flip).stars - hard.stars) < PRECISION);

  aoku_mods dt = with(AOKU_MOD_DT);
  aoku_mods nc = with(AOKU_MOD_NC);
  aoku_mods ht = with(AOKU_MOD_HT);
  aoku_mods dc = with(AOKU_MOD_DC);

  CHECK(same(&b, &dt, &nc));
  CHECK(same(&b, &ht, &dc));

  // a ramp is rated at the rate it starts with.
  aoku_mods wu = with(AOKU_MOD_WU);
  aoku_mods wd = with(AOKU_MOD_WD);

  aoku_mod_set(&wu, AOKU_MOD_WU, AOKU_WU_INITIAL, 1.5);
  aoku_mod_set(&wd, AOKU_MOD_WD, AOKU_WD_INITIAL, 0.75);
  CHECK(same(&b, &wu, &dt));
  CHECK(same(&b, &wd, &ht));
  aoku_beatmap_free(&b);
}

// OsuDifficultyCalculatorTest.TestTimedExtended.
static void timed_lazer(void) {
  static const struct {
    double time, stars;
    uint32_t combo;
  } cases[] = {
    {500, 0, 1},
    {1000, 0.16948857823852109, 2},
    {1500, 0.26606949612932967, 3},
    {2000, 0.35775631754708426, 4},
    {2500, 0.56319343599556226, 5},
    {17000, 5.6685465406782036, 62},
    {18000, 5.7272669362777702, 63},
    {18125, 5.7347762555961532, 64},
    {61500, 6.5240565852553738, 160},
    {70000, 6.5240609777925842, 176},
    {74600, 6.5240617806983261, 195},
  };

  aoku_beatmap b = load("diffcalc-test");
  aoku_timed_attributes *t;
  uint32_t n;

  CHECK(aoku_difficulty_timed(&b, nullptr, nullptr, &t, &n));

  for (size_t i = 0; i < countof(cases); i++) {
    // lazer keys them by time, the last of a time is the one it keeps.
    const aoku_difficulty_attributes *a = nullptr;

    for (uint32_t j = 0; j < n; j++) {
      if (t[j].time == cases[i].time) {
        a = &t[j].attributes;
      }
    }

    CHECK(a);

    if (a && (fabs(a->stars - cases[i].stars) > PRECISION ||
              a->max_combo != cases[i].combo)) {
      fprintf(stderr, "at %g: %.17g stars and %u combo, lazer has %.17g, %u\n",
              cases[i].time, a->stars, a->max_combo, cases[i].stars,
              cases[i].combo);
      failures++;
    }
  }

  // what the counter takes: the rating at a time, else the last before it,
  // the first when none is.
  CHECK(aoku_timed_at(t, n, t[0].time - 1) == &t[0]);
  CHECK(aoku_timed_at(t, n, t[n - 1].time + 1) == &t[n - 1]);
  CHECK(aoku_timed_at(t, n, 1000)->time == 1000);
  CHECK(aoku_timed_at(t, n, 1250)->time == 1000);
  CHECK(!aoku_timed_at(t, 0, 0));

  // flashlight weighs by the objects of the whole beatmap all along.
  aoku_mods fl = with(AOKU_MOD_FL);
  aoku_timed_attributes *lit;
  uint32_t nlit;

  CHECK(aoku_difficulty_timed(&b, &fl, nullptr, &lit, &nlit) && nlit == n);

  for (uint32_t j = 1; j < nlit; j++) {
    CHECK(lit[j].attributes.flashlight >= lit[j - 1].attributes.flashlight);
  }

  free(lit);
  free(t);
  aoku_beatmap_free(&b);
}

// the rating up to the last object is the whole beatmap's, and the ones
// before it come in order.
static void timed(void) {
  static const char *const NAMES[] = {"diffcalc-test", "zero-length-sliders",
                                      "very-fast-slider", "801165"};
  aoku_mods dt = with(AOKU_MOD_DT);
  aoku_mods fl = with(AOKU_MOD_FL);
  const aoku_mods *mods[] = {nullptr, &dt, &fl};

  for (size_t i = 0; i < countof(NAMES); i++) {
    aoku_beatmap b = load(NAMES[i]);

    for (size_t k = 0; k < countof(mods); k++) {
      aoku_difficulty_attributes whole = rate(&b, mods[k]);
      aoku_timed_attributes *t;
      uint32_t n;

      CHECK(aoku_difficulty_timed(&b, mods[k], nullptr, &t, &n));
      CHECK(n == b.nobjects);

      if (!n) {
        continue;
      }

      const aoku_difficulty_attributes *last = &t[n - 1].attributes;

      if (memcmp(last, &whole, sizeof whole)) {
        fprintf(stderr, "%s: %.17g stars timed, %.17g whole\n", NAMES[i],
                last->stars, whole.stars);
        failures++;
      }

      for (uint32_t j = 1; j < n; j++) {
        CHECK(t[j].attributes.max_combo >= t[j - 1].attributes.max_combo);
        CHECK(t[j].attributes.circles + t[j].attributes.sliders +
                t[j].attributes.spinners ==
              j + 1);
      }

      free(t);
    }

    aoku_beatmap_free(&b);
  }

  // one that is told to stop gives up.
  aoku_beatmap b = load("801165");
  volatile bool stop = true;
  aoku_timed_attributes *t;
  uint32_t n;

  CHECK(!aoku_difficulty_timed(&b, nullptr, &stop, &t, &n) && !t && !n);
  aoku_beatmap_free(&b);
}

int main(void) {
  lazer();
  timed();
  timed_lazer();
  untouched();
  mods();
  stats();

  if (failures) {
    fprintf(stderr, "%d failed\n", failures);
    return 1;
  }

  puts("ok");
  return 0;
}
