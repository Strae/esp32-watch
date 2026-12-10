/* Tests of the fork's life cycle (docs/en/apps/Tamagochi.md, section 2):
 * health, critical state, recovery, death, diary, rebirth, grace after absences,
 * game clock (invalid or backwards RTC, daylight saving), restarts and v4 -> v5 migration.
 * Simulated clock, no hardware. `make test` or `make asan`. */
#include "world.h"
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("  FALLITO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define SECTION(n) printf("%s\n", n)
#define NOON (T0 + 12 * 3600)
#define HOUR 3600LL

static pet_state_t fresh(uint32_t seed)
{
    uint8_t key[PET_KEY_LEN];
    pet_state_t s;
    make_key(key, seed);
    pet_init(&s, key, T0);
    return s;
}

static pet_state_t baby(uint32_t seed, int64_t now)
{
    pet_state_t s = fresh(seed);
    s.stage = PET_BABY;
    s.born_s = s.hatch_s = now - 3600;
    s.last_s = s.last_action_s = now;
    s.next_wish_s = PET_NEVER;
    return s;
}

/* The device stays on and steps every 15 minutes until `until`. touch_every > 0:
 * the user pets it (present) but neither feeds nor cares for it. */
static int64_t idle(pet_state_t *s, int64_t t, int64_t until, int64_t touch_every)
{
    int64_t next_touch = touch_every > 0 ? t + touch_every : PET_NEVER;
    while (t < until && !s->dead) {
        t += 900;
        pet_step(s, t);
        if (t >= next_touch) { pet_touch(s, t, (uint32_t)(t * 1000)); next_touch += touch_every; }
    }
    return t;
}

static bool roundtrip(pet_state_t *s, uint32_t seq)
{
    uint8_t buf[PET_SAVE_MAX];
    size_t n = pet_save(s, seq, buf, sizeof buf);
    pet_state_t back;
    if (n == 0 || pet_load(&back, buf, n, NULL) != PET_LOAD_OK) return false;
    /* in-memory fields are not saved: the rest must match */
    back.utc_off_s = s->utc_off_s;
    *s = back;
    return true;
}

static void test_name(void)
{
    SECTION("nome");
    pet_state_t s = fresh(1);
    size_t n = strlen(s.name);
    CHECK(n >= 4 && n <= 6 && s.name[0] >= 'A' && s.name[0] <= 'Z', "nome di 2-3 sillabe: '%s'", s.name);
    char again[PET_NAME_LEN];
    pet_make_name(s.view_seed, again);
    CHECK(strcmp(again, s.name) == 0, "stabile dal seme");
    int diff = 0;
    for (uint32_t i = 2; i < 40; i++) { pet_state_t o = fresh(i); diff += strcmp(o.name, s.name) != 0; }
    CHECK(diff >= 34, "nomi vari (%d/38 diversi)", diff);
}

static void test_health_basics(void)
{
    SECTION("salute: consumo, recupero e stato critico");
    pet_state_t s = baby(10, NOON);
    CHECK(pet_health(&s) == 100 && !pet_is_critical(&s) && !pet_is_dead(&s), "nasce in salute");
    s.satiety = 10 * PET_ONE;
    pet_step(&s, NOON + 60);
    for (int m = 2; m <= 60; m++) pet_step(&s, NOON + m * 60);
    CHECK(pet_health(&s) == 98, "fame: -2/h (%d)", pet_health(&s));
    s.satiety = 80 * PET_ONE; s.hygiene = 80 * PET_ONE;
    s.health = 50 * PET_ONE;
    for (int m = 61; m <= 120; m++) pet_step(&s, NOON + m * 60);
    CHECK(pet_health(&s) >= 53 && pet_health(&s) <= 54, "senza cause recupera 4/h (%d)", pet_health(&s));

    pet_state_t c = baby(11, NOON);
    c.health = (PET_CRIT_PTS + 1) * PET_ONE;
    c.sick = 1; c.sick_since_s = NOON;
    for (int m = 1; m <= 30; m++) pet_step(&c, NOON + m * 60);
    uint32_t ev = pet_take_events(&c);
    CHECK(pet_is_critical(&c) && (ev & EVT_CRITICAL), "malato con salute bassa: critico");
    CHECK(pet_want(&c, NOON + 1800) == WANT_MEDICINE && pet_mood(&c, NOON + 1800) == MOOD_SICK, "chiede la medicina");
    CHECK(pet_can_play(&c, GAME_CATCH, NOON + 1800) == PLAY_SICK, "critico: niente minigiochi");
    CHECK(pet_crit_left_s(&c, NOON + 1800) > 23 * HOUR, "24 h prima della scadenza");
}

static void test_recovery(void)
{
    SECTION("recupero con cure appropriate");
    pet_state_t s = baby(20, NOON);
    s.health = 5 * PET_ONE; s.sick = 1; s.sick_since_s = NOON; s.satiety = 10 * PET_ONE;
    s.coins = 100;
    pet_step(&s, NOON + 60);
    CHECK(pet_is_critical(&s), "critico");
    int64_t t = NOON + 120;
    CHECK(pet_feed(&s, ITEM_MEDICINE, t) == FEED_OK && !s.sick, "medicina: guarito");
    CHECK(pet_health(&s) >= 28, "la medicina rialza la salute (%d)", pet_health(&s));
    CHECK(pet_feed(&s, ITEM_STEW, t) == FEED_OK, "mangia");
    pet_take_events(&s);
    for (int m = 1; m <= 4 * 60 && pet_is_critical(&s); m++) pet_step(&s, t + m * 60);
    CHECK(!pet_is_critical(&s) && (pet_take_events(&s) & EVT_RECOVERED), "esce dal critico");
    CHECK(pet_feed(&s, ITEM_MEDICINE, t + 5 * HOUR) == FEED_NOT_SICK, "guarito: la medicina non serve");
}

static void test_death_rebirth(void)
{
    SECTION("morte con l'utente presente, diario e nuovo uovo");
    pet_state_t s = baby(30, NOON);
    s.stage = PET_JUVENILE; s.level = 4; s.coins = 77; s.acc_owned = 1u << ACC_BOW; s.album = 0x0042;
    s.generation = 2;
    char name[PET_NAME_LEN];
    memcpy(name, s.name, sizeof name);
    /* no food, but the user pets it every 2 hours: present, so no grace */
    int64_t t = idle(&s, NOON, NOON + 10 * DAY, 2 * HOUR);
    CHECK(pet_is_dead(&s), "muore");
    CHECK(s.end_cause == END_HUNGER, "di fame (%d)", s.end_cause);
    CHECK(s.died_s > s.born_s && s.died_s <= t, "ora della morte");
    int64_t days = (s.died_s - NOON) / DAY;
    CHECK(days >= 3 && days <= 6, "trascurato a lungo: %lld giorni", (long long)days);
    const pet_memory_t *m = pet_memory(&s, 0);
    CHECK(m && strcmp(m->name, name) == 0 && m->stage == PET_JUVENILE && m->generation == 2 && m->cause == END_HUNGER &&
          m->end_s == s.died_s && m->born_s == s.born_s, "ricordo nel diario");
    CHECK(pet_feed(&s, ITEM_BREAD, t) == FEED_DEAD && pet_can_play(&s, GAME_CATCH, t) == PLAY_DEAD &&
          !pet_wash(&s, t) && !pet_nap(&s, t) && pet_touch(&s, t, 1) == REACT_NONE, "da morto non si interagisce");
    CHECK(pet_want(&s, t) == WANT_NONE && pet_next_scan_s(&s, t, true, 80) == PET_NEVER, "niente richieste ne scansioni");
    pet_view_t v;
    CHECK(pet_view(&s, t, 0, &v) == ANIM_SLEEP && v.expr == EXPR_SLEEP, "vista ferma");
    pet_step(&s, t + DAY);
    pet_catch_up(&s, t + 9 * DAY);
    CHECK(pet_is_dead(&s) && s.last_s == t + 9 * DAY, "il tempo passa senza effetti");
    CHECK(roundtrip(&s, 3) && pet_is_dead(&s) && s.diary_n == 1, "la morte si salva");
    CHECK(!pet_new_generation(&s, t + 9 * DAY), "nuova generazione solo da vivo");
    uint32_t coins = s.coins;
    CHECK(pet_rebirth(&s, t + 9 * DAY), "nuovo uovo");
    CHECK(s.stage == PET_EGG && !s.dead && pet_health(&s) == 100 && s.generation == 3 && s.coins == coins && coins >= 77 &&
          pet_acc_owned(&s, ACC_BOW) && s.album == 0x0042 && s.diary_n == 1 && s.level == 1, "conserva monete, accessori, album e diario");
    CHECK(strcmp(s.name, name) != 0, "nuovo nome '%s'", s.name);
    CHECK(!pet_rebirth(&s, t + 9 * DAY), "rinascita solo da morto");
}

static void test_sickness_death(void)
{
    SECTION("morte per malattia trascurata");
    pet_state_t s = baby(35, NOON);
    s.poops = 3; s.hygiene = 5 * PET_ONE; s.health = 40 * PET_ONE;
    /* the user feeds it but neither washes it nor gives medicine */
    for (int64_t t = NOON; t < NOON + 8 * DAY && !s.dead; t += 900) {
        s.satiety = 80 * PET_ONE;
        pet_step(&s, t);
        if (t % (2 * HOUR) == 0) pet_touch(&s, t, (uint32_t)t);
    }
    CHECK(pet_is_dead(&s), "muore");
    CHECK(s.end_cause == END_SICKNESS || s.end_cause == END_DIRT, "malattia o sporco (%d)", s.end_cause);
}

static void test_grace(void)
{
    SECTION("grazia dopo un'assenza");
    /* no interaction: the deadline arrives but the pet waits for the return */
    pet_state_t s = baby(40, NOON);
    int64_t t = idle(&s, NOON, NOON + 9 * DAY, 0);
    CHECK(!pet_is_dead(&s) && pet_is_critical(&s) && pet_crit_left_s(&s, t) == 0, "scaduto ma vivo in attesa");
    pet_state_t lazy = s, good = s;
    /* comes back, looks and does nothing */
    pet_user_seen(&lazy, t);
    CHECK(pet_in_grace(&lazy, t) && (pet_take_events(&lazy) & EVT_GRACE), "finestra di grazia");
    CHECK(pet_crit_left_s(&lazy, t) == 3 * HOUR, "3 ore");
    pet_user_seen(&lazy, t + HOUR);
    CHECK(lazy.grace_until_s == t + 3 * HOUR, "una sola grazia per episodio");
    idle(&lazy, t, t + 4 * HOUR, 0);
    CHECK(pet_is_dead(&lazy) && lazy.died_s >= t + 3 * HOUR, "senza cure muore a fine grazia");
    /* comes back and cures it */
    good.coins = 100;
    CHECK(pet_feed(&good, ITEM_MEDICINE, t) == FEED_OK && pet_in_grace(&good, t), "la prima azione apre la grazia");
    pet_feed(&good, ITEM_STEW, t + 60);
    pet_feed(&good, ITEM_BREAD, t + 120);
    pet_wash(&good, t + 180);
    idle(&good, t + 180, t + 6 * HOUR, 0);
    CHECK(!pet_is_dead(&good) && !pet_is_critical(&good), "curato in tempo: salvo (salute %d)", pet_health(&good));

    /* device off for a week while critical */
    pet_state_t off = baby(41, NOON);
    off.health = 10 * PET_ONE; off.satiety = 10 * PET_ONE;
    pet_step(&off, NOON + 60);
    CHECK(pet_is_critical(&off), "critico prima dello spegnimento");
    pet_catch_up(&off, NOON + 7 * DAY);
    CHECK(!pet_is_dead(&off), "al riavvio dopo l'assenza non e morto");
    pet_user_seen(&off, NOON + 7 * DAY);
    CHECK(pet_in_grace(&off, NOON + 7 * DAY), "grazia al ritorno");

    /* critical but with time left: grace is not needed and not consumed */
    pet_state_t early = baby(42, NOON);
    early.health = 10 * PET_ONE; early.last_action_s = NOON - DAY;
    pet_step(&early, NOON + 60);
    pet_user_seen(&early, NOON + 120);
    CHECK(pet_is_critical(&early) && !early.grace_used, "c'e tempo: nessuna grazia");
}

static void test_clock(void)
{
    SECTION("orologio di gioco: monotono, RTC invalido o arretrato");
    pet_clock_t c = {0};
    uint32_t mono = 5000;
    int64_t g = pet_clock(&c, NOON, NOON + 600, true, mono);
    CHECK(g == NOON + 600 && !c.held, "avvio con RTC valido: segue l'RTC");
    g = pet_clock(&c, NOON, NOON + 660, true, mono + 60000);
    CHECK(g == NOON + 660, "avanza");
    /* the RTC goes back a day (set by hand): the game does not go back */
    g = pet_clock(&c, NOON, NOON - DAY, true, mono + 120000);
    CHECK(g == NOON + 720 && c.held, "RTC arretrato: tempo monotono (%lld)", (long long)(g - NOON));
    g = pet_clock(&c, NOON, NOON - DAY + 60, true, mono + 180000);
    CHECK(g == NOON + 780, "continua col contatore monotono");
    /* the RTC is right again: resume from the RTC, the stretch already counted is not repeated */
    g = pet_clock(&c, NOON, NOON + 840, true, mono + 240000);
    CHECK(g == NOON + 840 && !c.held, "RTC di nuovo valido: riprende");
    /* small backwards drift: tolerated without holding */
    g = pet_clock(&c, NOON, NOON + 800, true, mono + 250000);
    CHECK(g == NOON + 850 && !c.held, "deriva tollerata, mai indietro");
    g = pet_clock(&c, NOON, 0, false, mono + 251500);
    CHECK(g == NOON + 851, "RTC non affidabile: solo monotono, millisecondi conservati");

    /* reboot with lost RTC (2000-01-01): no retroactive step, then network time */
    pet_state_t b = baby(51, NOON);
    pet_step(&b, NOON + 300);
    CHECK(roundtrip(&b, 1), "salvato");
    pet_clock_t cb = {0};
    int64_t lost = 946684800LL;
    g = pet_clock(&cb, b.last_s, lost, false, 1000);
    CHECK(g == NOON + 300 && cb.held, "RTC invalido: riparte da last_s");
    pet_step(&b, g);
    int sat0 = pet_need(&b, NEED_FOOD);
    g = pet_clock(&cb, b.last_s, lost + 600, true, 601000);
    CHECK(g == NOON + 900 && cb.held, "RTC valido ma nel passato: resta sospeso");
    pet_step(&b, g);
    g = pet_clock(&cb, b.last_s, NOON + 6 * HOUR, true, 602000);
    CHECK(g == NOON + 6 * HOUR && !cb.held, "SNTP: riferimento valido");
    pet_step(&b, g);
    CHECK(pet_need(&b, NEED_FOOD) < sat0 && b.last_s == NOON + 6 * HOUR, "l'assenza si applica dal riferimento valido");
    pet_clock_reset(&cb);
    g = pet_clock(&cb, b.last_s, NOON + 5 * HOUR, true, 0);
    CHECK(g == b.last_s && cb.held, "nuova sessione con RTC dietro last_s: riparte da last_s");

    /* interval applied once only, even with a restart after applying it */
    pet_state_t once = baby(52, NOON);
    once.health = 60 * PET_ONE; once.satiety = 10 * PET_ONE;
    pet_catch_up(&once, NOON + 10 * HOUR);
    int h1 = pet_health(&once);
    pet_state_t copy = once;
    CHECK(roundtrip(&copy, 2), "salvato dopo il recupero");
    pet_clock_t cc = {0};
    int64_t g2 = pet_clock(&cc, copy.last_s, NOON + 10 * HOUR, true, 0);
    pet_step(&copy, g2);
    CHECK(pet_health(&copy) == h1 && copy.last_s == NOON + 10 * HOUR, "riavvio: nessun doppio conteggio");
    /* restart before saving: resume from the last valid state and apply it once */
    pet_state_t pre = baby(52, NOON);
    pre.health = 60 * PET_ONE; pre.satiety = 10 * PET_ONE;
    CHECK(roundtrip(&pre, 1), "stato prima dell'assenza");
    pet_catch_up(&pre, NOON + 10 * HOUR);
    CHECK(pet_health(&pre) == h1, "stesso risultato");

    /* daylight saving: game time is UTC, night follows the time zone */
    pet_state_t d = baby(53, NOON);
    pet_set_utc_offset(&d, 3600);                        /* CET */
    CHECK(pet_is_night(&d, T0 + 22 * HOUR) && !pet_is_night(&d, T0 + 21 * HOUR), "notte alle 23 locali (22 UTC)");
    pet_set_utc_offset(&d, 7200);                        /* CEST */
    CHECK(pet_is_night(&d, T0 + 21 * HOUR) && !pet_is_night(&d, T0 + 20 * HOUR), "con l'ora legale alle 21 UTC");
    CHECK(pet_local_s(&d, T0 + 21 * HOUR) == T0 + 23 * HOUR, "ora locale per lo schermo");
    pet_set_utc_offset(&d, 0);
    CHECK(pet_is_night(&d, T0 + 23 * HOUR), "fuso 0 = comportamento upstream");
    int64_t ns = pet_next_scan_s(&d, T0 + 23 * HOUR, true, 80);
    pet_set_utc_offset(&d, 3600);
    int64_t ns1 = pet_next_scan_s(&d, T0 + 22 * HOUR, true, 80);
    CHECK(ns == T0 + DAY + 8 * HOUR && ns1 == T0 + DAY + 7 * HOUR, "scansioni dalle 08 locali");
}

static void test_migration(void)
{
    SECTION("salvataggio v5: migrazione e validazione");
    pet_state_t s = fresh(60);
    world_t w = { .rng = 3, .outing_pct = 50 };
    run_days(&s, &w, &ACTIVE, 6);
    uint8_t v4[PET_SAVE_MAX], v5[PET_SAVE_MAX];
    size_t l4 = pet_save_version(&s, 9, 4, v4, sizeof v4);
    pet_state_t m;
    CHECK(pet_load(&m, v4, l4, NULL) == PET_LOAD_OK, "carica una partita v4");
    CHECK(m.stage == s.stage && m.coins == s.coins && m.album == s.album && m.xp == s.xp && m.branch == s.branch &&
          m.generation == s.generation && m.acc_owned == s.acc_owned, "conserva progressi, forme e monete");
    CHECK(pet_health(&m) == 100 && !m.dead && m.diary_n == 0 && strcmp(m.name, s.name) == 0, "viva, in salute, stesso nome");
    size_t l5 = pet_save(&m, 10, v5, sizeof v5);
    CHECK(l5 > l4 && l5 <= PET_SAVE_MAX, "v5 %zu B (v4 %zu B)", l5, l4);

    /* full diary: maximum size */
    pet_state_t f = s;
    for (int i = 0; i < PET_DIARY_MAX + 3; i++) {
        f.health = 0; f.crit_since_s = f.last_s - 2 * DAY; f.last_action_s = f.last_s;
        pet_step(&f, f.last_s + 60);
        CHECK(pet_is_dead(&f), "muore %d", i);
        pet_rebirth(&f, f.last_s);
        f.stage = PET_BABY;
    }
    size_t lf = pet_save(&f, 11, v5, sizeof v5);
    CHECK(f.diary_n == PET_DIARY_MAX && lf > 0 && lf <= PET_SAVE_MAX, "diario pieno: %zu B su %d", lf, PET_SAVE_MAX);
    CHECK(pet_load(&m, v5, lf, NULL) == PET_LOAD_OK && m.diary_n == PET_DIARY_MAX && m.diary[0].generation == f.diary[0].generation,
          "il diario si ricarica");

    /* the watch's real v2 save arrives alive */
    uint8_t real[PET_SAVE_MAX];
    FILE *fp = fopen("fixtures/watch_v2_a.bin", "rb");
    size_t lr = fp ? fread(real, 1, sizeof real, fp) : 0;
    if (fp) fclose(fp);
    CHECK(lr > 0 && pet_load(&m, real, lr, NULL) == PET_LOAD_OK && pet_health(&m) == 100 && m.name[0], "fixture v2 -> v5");

    /* valori fuori intervallo rifiutati */
    pet_state_t bad = s;
    bad.health = PET_MAX + 1;
    size_t lb = pet_save(&bad, 1, v5, sizeof v5);
    CHECK(pet_load(&m, v5, lb, NULL) == PET_LOAD_BAD, "salute fuori intervallo");
    bad = s; bad.name[PET_NAME_LEN - 1] = 'x';
    lb = pet_save(&bad, 1, v5, sizeof v5);
    CHECK(pet_load(&m, v5, lb, NULL) == PET_LOAD_BAD, "nome senza terminatore");

    /* interrupted write: the last valid copy remains */
    pet_state_t a = s, b = s;
    pet_step(&b, s.last_s + 120);
    uint8_t ca[PET_SAVE_MAX], cb[PET_SAVE_MAX];
    size_t la = pet_save(&a, 20, ca, sizeof ca), lbb = pet_save(&b, 21, cb, sizeof cb);
    pet_state_t g;
    CHECK(pet_load_ab(&g, ca, la, cb, lbb / 2) == 0 && g.last_s == a.last_s, "copia B a meta: si usa A");
}

static void test_lifecycle_bots(void)
{
    SECTION("ciclo completo e operazioni casuali con la morte");
    /* no care since hatching: it dies, rebirth, and the new pet grows with active care */
    pet_state_t s = fresh(70);
    int64_t t = T0 + 9 * HOUR;
    for (int m = 1; m <= 3; m++) pet_step(&s, t + m * 60);
    t += 180;
    CHECK(s.stage == PET_BABY, "schiude");
    t = idle(&s, t, t + 12 * DAY, 3 * HOUR);
    CHECK(pet_is_dead(&s), "abbandonato con l'utente presente: muore");
    int64_t day0 = (t / DAY + 1) * DAY;
    pet_rebirth(&s, day0);
    world_t w = { .rng = 8, .outing_pct = 40 };
    pet_state_t r = s;
    r.last_s = day0;
    /* run_days starts from T0: move the new pet onto its own calendar */
    int64_t shift = day0 - T0;
    r.born_s -= shift; r.last_s -= shift; r.last_action_s -= shift; r.last_poop_s -= shift; r.last_novel_s -= shift;
    outcome_t o = run_days(&r, &w, &ACTIVE, 8);
    CHECK(o.day_adult > 0 && !pet_is_dead(&r) && r.generation == 1 && r.diary_n == 1, "rinato, cresce fino all'adulto (giorno %d)", o.day_adult);

    uint32_t rng = 4242;
    int rebirths = 0;
    for (int run = 0; run < 150; run++) {
        pet_state_t p = baby(500 + (uint32_t)run, NOON);
        int64_t tt = NOON;
        pet_clock_t clk = {0};
        for (int i = 0; i < 600; i++) {
            rng = rng * 1664525u + 1013904223u;
            switch ((rng >> 12) % 10) {
            case 0: tt += (int64_t)(rng % 200000); pet_catch_up(&p, tt); break;
            case 1: tt += 900; pet_step(&p, tt); break;
            case 2: pet_feed(&p, (pet_item_t)(rng % ITEM_COUNT), tt); break;
            case 3: pet_touch(&p, tt, (uint32_t)tt); break;
            case 4: pet_user_seen(&p, tt); break;
            case 5: if (pet_rebirth(&p, tt)) rebirths++; break;
            case 6: pet_set_utc_offset(&p, (int32_t)(rng % 7) * 1800 - 3600); break;
            case 7: {
                int64_t g = pet_clock(&clk, p.last_s, tt - (int64_t)(rng % 5000), rng & 1, (uint32_t)tt * 1000u);
                if (g >= tt) tt = g;
                break;
            }
            case 8: if (rng & 64) pet_clock_reset(&clk); else pet_wash(&p, tt); break;
            default:
                if ((rng & 15) == 0) tt = idle(&p, tt, tt + 2 * DAY, 2 * HOUR);   /* trascurato con l'utente presente */
                else { tt += 3600 * (int64_t)(rng % 20); pet_step(&p, tt); }
                break;
            }
            if (p.health < 0 || p.health > PET_MAX || (p.dead && pet_is_critical(&p)) || p.diary_n > PET_DIARY_MAX) {
                CHECK(false, "invariante (run %d op %d)", run, i);
                return;
            }
            if (i % 40 == 0 && !roundtrip(&p, (uint32_t)i)) { CHECK(false, "non si ricarica (run %d op %d)", run, i); return; }
        }
    }
    printf("    %d rinascite nelle operazioni casuali\n", rebirths);
    CHECK(rebirths > 0, "la morte e raggiungibile e reversibile con un nuovo uovo");
}

int main(void)
{
    test_name();
    test_health_basics();
    test_recovery();
    test_death_rebirth();
    test_sickness_death();
    test_grace();
    test_clock();
    test_migration();
    test_lifecycle_bots();
    printf("%d controlli, %d falliti\n", checks, fails);
    return fails != 0;
}
