/* Formation draws its zodiac backdrop and resolves the party sprites and portraits used by menu panels. The scrolling
 * text thread also exposes its redraw request here. */

#include "fft/game/character_identity.h"
#include "fft/game/job.h"
#include "fft/game/party.h"
#include "fft/game/party_unit.h"
#include "fft/gfx/portrait.h"
#include "fft/gfx/zodiac.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/party/formation.h"
#include "fft/script/script.h"
#include "fft/sys/thread.h"
#include "psx/libgte.h"
#include "psx/types.h"

static POLY_FT4 s_formation_view_quads[2][30];

static zodiac_draw_context_t s_zodiac_backdrop
    = { 0, 128, 1, 2 * ONE, 2 * ONE, { 0, 0, 0, 0, 0, 0, 0, 0 }, { { 0, 1, 128, 0, 0, 1, 0, 1 }, { 0, 0 } } };
/* Portrait index per resolved sprite sheet. */
static u16 s_portraits_by_sheet[212] = { 0, 0, 1, 2, 3, 120, 121, 4, 122, 123, 124, 125, 5, 6, 126, 7, 127, 13, 9, 10,
    11, 12, 19, 13, 129, 14, 15, 130, 16, 131, 23, 17, 133, 18, 19, 134, 135, 136, 137, 138, 18, 14, 20, 139, 21, 141,
    142, 20, 21, 140, 22, 0, 23, 0, 0, 0, 0, 0, 141, 142, 143, 0, 144, 0, 145, 0, 0, 146, 0, 147, 0, 0, 24, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68,
    69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 0, 81, 82, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 113, 114, 115, 116, 117, 118,
    119, 0, 0 };

/* Thread that draws the zodiac backdrop each frame, zooming it from double size down to normal
 * (1/16 per VSync of the event speed) unless parameter 1 starts it at normal size, until
 * parameter 3 asks it to stop. */
void zodiac_backdrop_thread(void) {
    s32 frame;

    if (g_formation_screen_active != 0) {
        s_zodiac_backdrop.offset.position.x = 0;
        s_zodiac_backdrop.offset.position.y = 8;
    } else {
        s_zodiac_backdrop.offset.position.x = 256;
        s_zodiac_backdrop.offset.position.y = 128;
    }
    if (thread_current_get_parameter_1() == 0) {
        s_zodiac_backdrop.scale_x = 2 * ONE;
        s_zodiac_backdrop.scale_y = 2 * ONE;
    } else {
        s_zodiac_backdrop.scale_x = ONE;
        s_zodiac_backdrop.scale_y = ONE;
    }
    for (frame = 0;; frame++) {
        s_zodiac_backdrop.ot = g_formation_ordering_table;
        if (s_zodiac_backdrop.scale_x > ONE) {
            s32 step = g_script_event_speed << 8;
            s_zodiac_backdrop.scale_x -= step;
            s_zodiac_backdrop.scale_y -= step;
        }
        s_zodiac_backdrop.brightness = g_menu_screen_brightness_red;
        zodiac_build_primitives(&s_zodiac_backdrop, s_formation_view_quads[frame & 1]);
        thread_yield();
        if (thread_current_get_parameter_3() != 0) {
            thread_current_exit();
        }
    }
}

/*
 * Compute the formation sprite palette index of a party unit; the caller
 * turns it into the CLUT at (320 + (index % 4) * 16, 224 + index / 4).
 *
 * Generic male/female identities derive their sheet from the job (the same
 * sheet numbering portrait_build_poly uses); other selectors take the
 * job's spritesheet. Monster sprites from 0x3e on have three palettes each,
 * and the job's portrait palette picks one. `job` is only loaded for
 * selectors other than the generic humans, so this step assumes no other
 * unit's sprite reaches 0x3e.
 */
s32 formation_get_party_unit_palette_index(s32 party_index) {
    party_unit_t* unit = party_unit_get(party_index);
    const job_data_t* job;
    s32 portrait;
    s32 product;
    s32 palette_base;

    if (unit->sprite_set >= CHARACTER_IDENTITY_SELECTOR_FIRST) {
        if (unit->sprite_set == CHARACTER_IDENTITY_GENERIC_MALE) {
            s32 base = (unit->job_id - JOB_ID_SQUIRE) * 2;
            portrait = base + JOB_SHEET_GENERIC_MALE_BASE;
            if (unit->job_id == JOB_ID_MIME) {
                portrait = base + JOB_SHEET_GENERIC_MALE_MIME_BASE;
            }
        } else if (unit->sprite_set == CHARACTER_IDENTITY_GENERIC_FEMALE) {
            s32 base = (unit->job_id - JOB_ID_SQUIRE) * 2;
            portrait = base + JOB_SHEET_GENERIC_FEMALE_BASE;
            if (unit->job_id == JOB_ID_MIME) {
                portrait = base + JOB_SHEET_GENERIC_FEMALE_MIME_BASE;
            }
        } else {
            job = job_get_data(unit->job_id);
            portrait = job->spritesheet_id;
        }
        if (unit->job_id == JOB_ID_BARD) {
            portrait = JOB_SHEET_BARD;
        }
        if (unit->job_id == JOB_ID_DANCER) {
            portrait = JOB_SHEET_DANCER;
        }
    } else {
        portrait = unit->sprite_set;
    }
    portrait = s_portraits_by_sheet[portrait];
    if (unit->sprite_set == CHARACTER_IDENTITY_ENTD_NONE) {
        portrait = 0;
    }
    if (unit->sprite_set == CHARACTER_IDENTITY_MONSTER) {
        portrait |= job->job_portrait_palette << 10;
    }
    portrait &= 0xFF;
    if (portrait == 0x18) {
        return 0x7A;
    }
    if (portrait >= WLDFACE_FIRST_MONSTER_PORTRAIT) {
        portrait = g_formation_monster_sprite_table[portrait - WLDFACE_FIRST_MONSTER_PORTRAIT];
    } else if (unit->sprite_set & CHARACTER_IDENTITY_HIGH_BIT_MASK) {
        portrait -= 1;
    }
    if (portrait >= 0x3E) {
        /* The bytes build the palette index in these steps. */
        portrait -= 0x3E;
        product = portrait * 3;
        palette_base = job->job_portrait_palette + 0x3E;
        portrait = product + palette_base;
    }
    return portrait;
}

/* Resolve a party member's portrait code: bits 0-9 select the portrait,
 * and for monsters bits 10-11 carry the job's portrait palette. */
s32 portrait_get_party_unit_code(s32 party_index) {
    party_unit_t* party_unit = party_unit_get(party_index);
    const job_data_t* job_data;
    u32 sprite_set;
    s32 sprite_sheet;
    s32 portrait_code;

    sprite_set = party_unit->sprite_set;
    sprite_sheet = sprite_set;
    if (sprite_set >= CHARACTER_IDENTITY_SELECTOR_FIRST) {
        if (sprite_set == CHARACTER_IDENTITY_GENERIC_MALE) {
            sprite_sheet = (party_unit->job_id - JOB_ID_SQUIRE) * 2 + JOB_SHEET_GENERIC_MALE_BASE;
            if (party_unit->job_id == JOB_ID_MIME) {
                sprite_sheet -= 2;
            }
        } else if (sprite_set == CHARACTER_IDENTITY_GENERIC_FEMALE) {
            sprite_sheet = (party_unit->job_id - JOB_ID_SQUIRE) * 2 + JOB_SHEET_GENERIC_FEMALE_BASE;
            if (party_unit->job_id == JOB_ID_MIME) {
                sprite_sheet -= 2;
            }
        } else {
            job_data = job_get_data(party_unit->job_id);
            sprite_sheet = job_data->spritesheet_id;
        }
        if (party_unit->job_id == JOB_ID_BARD) {
            sprite_sheet = JOB_SHEET_BARD;
        }
        if (party_unit->job_id == JOB_ID_DANCER) {
            sprite_sheet = JOB_SHEET_DANCER;
        }
    }

    portrait_code = s_portraits_by_sheet[sprite_sheet];
    sprite_set = party_unit->sprite_set;
    if (sprite_set == CHARACTER_IDENTITY_ENTD_NONE) {
        portrait_code = 0;
    }
    if (sprite_set == CHARACTER_IDENTITY_MONSTER) {
        portrait_code |= job_data->job_portrait_palette << 10;
    }
    return portrait_code;
}

/* Ask the scrolling text list thread in thread_id to redraw its page. */
void menu_screen_thread_request_redraw(s32 thread_id) {
    g_threads[thread_id].task_words[MENU_LIST_THREAD_WORD_REDRAW_REQUEST] = 1;
}
