// Language picker (fork esp32-watch): the button with the language code on the Apps screen
// opens it. It lists the files of /sdcard/lang (pet_i18n.h) by name, plus "Testo originale"
// (the texts as written in the code). A choice is saved and the watch restarts, so every
// screen is built again in the new language. Runs in tools/uisim (no restart there).
#include <stdio.h>
#include <string.h>

#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "pet_priv.h"

#define BG 0x1a1c2c
#define INK 0xf4f4f4
#define DIM 0x94b0c2
#define GOLD 0xffcd75
#define ITEM 0x262b44
#define CURRENT 0x1f7a8c

static lv_obj_t *s_scr, *s_list, *s_msg;
static i18n_lang_t s_langs[I18N_MAX_LANGS];

static void on_pick(lv_event_t *e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    lv_label_set_text(s_msg, T("Riavvio..."));
    lv_refr_now(NULL);   // the message is on screen before the restart
    lang_select(i < 0 ? "" : s_langs[i].code);
}

static void item(const char *text, bool current, int idx)
{
    lv_obj_t *b = lv_button_create(s_list);
    lv_obj_set_size(b, 300, 54);
    lv_obj_set_style_bg_color(b, lv_color_hex(current ? CURRENT : ITEM), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x3b5dc9), LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_add_event_cb(b, on_pick, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &pet_font_m, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(INK), 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
}

static void build(void)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *t = lv_label_create(s_scr);
    lv_obj_set_style_text_font(t, &pet_font_l, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(GOLD), 0);
    lv_label_set_text(t, T("Lingua"));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);
    s_msg = lv_label_create(s_scr);
    lv_obj_set_style_text_font(s_msg, &pet_font_s, 0);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(DIM), 0);
    lv_obj_set_style_text_align(s_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_msg, 320);
    lv_label_set_long_mode(s_msg, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_msg, LV_ALIGN_TOP_MID, 0, 72);
    s_list = lv_obj_create(s_scr);
    lv_obj_set_size(s_list, 340, 380);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 104);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_all(s_list, 6, 0);
    lv_obj_set_style_pad_bottom(s_list, 60, 0);
    lv_obj_set_style_pad_row(s_list, 10, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
}

void lang_app_open(void)
{
    if (!s_scr) {
        build();
    }
    lv_obj_clean(s_list);
    const char *dir = lang_dir();
    const int n = dir ? i18n_list(dir, s_langs, I18N_MAX_LANGS) : 0;
    const char *cur = i18n_current();
    for (int i = 0; i < n; i++) {
        item(s_langs[i].name, !strcmp(cur, s_langs[i].code), i);
    }
    item(T("Testo originale"), !cur[0], -1);
    lv_label_set_text(s_msg, !dir ? T("Inserisci una microSD con la cartella lang")
                             : n ? ""
                                 : T("Nessuna lingua nella cartella lang della microSD"));
    lv_screen_load(s_scr);
}
