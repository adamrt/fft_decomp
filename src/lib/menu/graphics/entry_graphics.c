/* Build a menu entry's icon strip and animated cursor sprites, select their palettes
 * and crop their window geometry during opening and closing. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_window.h"
#include "fft/script/script.h"
#include "fft/sys/memory.h"
#include "fft/sys/thread.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* Twelve crop percentages, indexed by step. */
static const u16 s_menu_cursor_zoom_percentages[12] = { 10, 10, 60, 60, 90, 90, 95, 95, 100, 100, 100, 100 };

/* Four pieces for each header from MENU_ICON_HEADER_ABILITY_TURN_REFLECT through
 * MENU_ICON_HEADER_ABILITY, followed by the five single-icon header layouts. */
static image_layout_t s_menu_icon_strip_image_params[20]
    = { { { 0, 32, 26, 10 }, 12, -1 }, { { 156, 176, 22, 8 }, 107, -1 }, { { 184, 32, 16, 10 }, -415, -1 },
          { { 178, 176, 18, 8 }, 88, -1 }, { { 0, 32, 26, 10 }, 13, -1 }, { { 184, 32, 16, 10 }, 107, -1 },
          { { 156, 176, 22, 8 }, 123, -1 }, { { 178, 176, 18, 8 }, 86, -1 }, { { 0, 32, 26, 10 }, -512, -1 },
          { { 0, 152, 24, 8 }, 106, -1 }, { { 156, 176, 22, 8 }, 132, -1 }, { { 178, 176, 18, 8 }, 89, -1 },
          { { 0, 32, 26, 10 }, -512, -1 }, { { 156, 176, 22, 8 }, 107, -1 }, { { 184, 32, 16, 10 }, -415, -1 },
          { { 178, 176, 18, 8 }, 88, -1 }, { { 0, 32, 26, 10 }, 12, -1 }, { { 156, 176, 22, 8 }, 512, -1 },
          { { 184, 32, 16, 10 }, 512, -1 }, { { 178, 176, 18, 8 }, 512, -1 } };
static image_layout_t s_menu_single_icon_image_params[5]
    = { { { 0, 32, 26, 10 }, -512, -1 }, { { 120, 120, 24, 8 }, 3, -1 }, { { 64, 120, 26, 8 }, 3, -1 },
          { { 92, 120, 28, 8 }, 3, -1 }, { { 156, 176, 22, 8 }, 3, -1 } };

/* One cursor animation threshold and its signed screen offset. */
typedef struct menu_cursor_bob_entry {
    s8 threshold;
    s8 offset;
} menu_cursor_bob_entry_t;
typedef char menu_cursor_bob_entry_size_must_be_2[sizeof(menu_cursor_bob_entry_t) == 2 ? 1 : -1];

/* Idle and active cursor curves end at threshold 0. The idle curve uses entry 0
 * as its modulus; the active curve skips its first entry. */
static menu_cursor_bob_entry_t s_menu_cursor_bob_thresholds[8]
    = { { 46, 0 }, { 16, 0 }, { 18, 1 }, { 22, 2 }, { 28, 3 }, { 36, 2 }, { 46, 1 }, { 0, 0 } };
static menu_cursor_bob_entry_t s_menu_cursor_bob_active_thresholds[13] = { { 38, 0 }, { 2, 0 }, { 8, -2 }, { 10, 1 },
    { 12, 3 }, { 14, 5 }, { 16, 4 }, { 18, 3 }, { 24, 2 }, { 34, 1 }, { 36, 0 }, { 38, 0 }, { 0, 0 } };
static void copy_sprite_layout(const menu_entry_t* entry, SPRT* sprite, s32 unused_frame);

/* Publish the icon strip's text-image upload rectangle to the caller, build
 * the four menu sprites of the icon record, and place the icon sprites that
 * the strip's header selects. Only WORLD has the Menu header with an arrow. */
void menu_build_window_sprites(RECT* rect, menu_entry_t* param, menu_icon_record_t* record) {
    s32 kind;
    s32 index;
    /* Keep this halfword value separate from integer header-ID constants
     * to preserve the original register allocation. */
    u16 size;
    /* Eight untouched bytes preserve the original 0x40-byte stack frame. */
    u8 unused_scratch[8];

    thread_current_set_task(THREAD_TASK_MENU_WINDOW_BUILD);
    rect->x = param->vram_origin.x;
    rect->y = param->vram_origin.y;
    rect->w = param->inner_width >> 2;
    rect->h = param->inner_height;
    record->bob_timer = 0;
    record->bob_active = 0;
    menu_init_sprite_array(record->base.sprites, 4, getClut(960, 499));
    gfx_set_image_primitive_layout(record->base.sprites, &param->vram_origin, &param->window, &param->text_image);
    SetSemiTrans(&record->base.sprites[1], 0);
    SetSemiTrans(&record->base.sprites[2], 1);
    size = 0x10;
    record->base.sprites[1].w = size;
    record->base.sprites[1].h = size;
    record->base.sprites[2].w = size;
    record->base.sprites[2].h = size;
    record->base.sprites[1].u0 = 168;
    record->base.sprites[1].v0 = 0;
    record->base.sprites[2].u0 = 184;
    record->base.sprites[2].v0 = 0;
    kind = param->header_id;
    /* The range test below reads its own 16-bit copy of the kind. */
    index = (s16)kind;
#ifdef FFT_WORLD
    if (kind == MENU_ICON_HEADER_MENU_WITH_ARROW) {
        const image_layout_t* image_params;

        menu_init_sprite_array(record->icons[0], 1, getClut(960, 499));
        record->icons[0]->u0 = 48;
        record->icons[0]->v0 = 16;
        record->icons[0]->w = size;
        record->icons[0]->h = 8;
        image_params = param->context;
        record->icons[0]->x0 = image_params->source.h + param->window.x + 7;
        record->icons[0]->y0 = param->window.y - 1;
        gfx_set_image_primitive_layout(&record->base.sprites[3], &g_menu_texture_origin, &param->window,
            &s_menu_single_icon_image_params[MENU_ICON_HEADER_MENU]);
    } else
#endif
        if (kind < 5) {
        gfx_set_image_primitive_layout(
            &record->base.sprites[3], &g_menu_texture_origin, &param->window, &s_menu_single_icon_image_params[kind]);
    } else {
        /* The native test also accepts 10 through 15, beyond the five header groups. */
        if (index >= 5 && index < 0x10) {
            menu_init_sprite_array(record->icons[0], 1, getClut(960, 499));
            menu_init_sprite_array(record->icons[1], 1, getClut(960, 499));
            menu_init_sprite_array(record->icons[2], 1, getClut(960, 499));
            /* `kind` stays unscaled and the x4 is spelled `<< 2` inline. Written
             * `kind * 4 + n`, fold collapses it to one x48 whose 3-op synth is an
             * instruction short; `(kind << 2) + n` selects the target's 4-op form. */
            kind -= 5;
            gfx_set_image_primitive_layout(&record->base.sprites[3], &g_menu_texture_origin, &param->window,
                &s_menu_icon_strip_image_params[(kind << 2)]);
            gfx_set_image_primitive_layout(record->icons[0], &g_menu_texture_origin, &param->window,
                &s_menu_icon_strip_image_params[(kind << 2) + 1]);
            gfx_set_image_primitive_layout(record->icons[1], &g_menu_texture_origin, &param->window,
                &s_menu_icon_strip_image_params[(kind << 2) + 2]);
            gfx_set_image_primitive_layout(record->icons[2], &g_menu_texture_origin, &param->window,
                &s_menu_icon_strip_image_params[(kind << 2) + 3]);
        } else {
            record->icons[0] = 0;
            record->icons[1] = 0;
            record->icons[2] = 0;
        }
    }
    gfx_set_draw_mode_from_origin(&record->base.first_draw_mode, &param->vram_origin);
    SetDrawMode(&record->base.draw_mode, 0, 0, GetTPage(0, 2, 960, 256), &g_gfx_texture_window);
}

/* Give a menu sprite or quad the dimmed menu CLUT while the previous thread is running or
 * g_menu_input_lock_mode is 1, else the normal one. */
void menu_select_sprite_clut(void* packet) {
    s32 clut;
    texture_primitive_t* primitive = packet;

    if (thread_is_previous_running() || g_menu_input_lock_mode == 1) {
        clut = MENU_CLUT_DIMMED;
    } else {
        clut = MENU_CLUT_NORMAL;
    }
    primitive->sprt.clut = clut;
}

/* Select a menu sprite's CLUT as menu_select_icon_cluts does for its fourth
 * sprite: the dimmed one while the previous thread is running or g_menu_input_lock_mode is 1. */
void menu_select_icon_sprite_clut(SPRT* sprite) {
    s32 clut;

    if (thread_is_previous_running() || g_menu_input_lock_mode == 1) {
        clut = getClut(960, 497);
    } else {
        clut = getClut(960, 498);
    }
    sprite->clut = clut;
}

/* Choose the CLUTs of the four menu-frame sprites: the dimmed set while the
 * previous thread is running or g_menu_input_lock_mode is 1. */
void menu_select_icon_cluts(menu_icon_sprites_t* frame) {
    if (thread_is_previous_running() || g_menu_input_lock_mode == 1) {
        frame->sprites[0].clut = MENU_CLUT_DIMMED;
        frame->sprites[1].clut = getClut(960, 503);
        frame->sprites[2].clut = getClut(960, 504);
        frame->sprites[3].clut = getClut(960, 497);
    } else {
        frame->sprites[0].clut = MENU_CLUT_NORMAL;
        frame->sprites[1].clut = getClut(960, 501);
        frame->sprites[2].clut = getClut(960, 502);
        frame->sprites[3].clut = getClut(960, 498);
    }
}

/* Return the cursor's vertical animation offset for the current menu frame.
 *
 * The two signed threshold tables produce the idle and active cursor curves. */
s32 menu_get_cursor_bob_offset(s32 mode) {
    menu_cursor_bob_entry_t* entry;
    s32 counter = g_thread_contexts[g_thread_current_id].task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER];
    s32 threshold;

    if (mode == 0) {
        entry = s_menu_cursor_bob_thresholds;
        counter %= entry->threshold;
    } else if (mode == 1) {
        entry = s_menu_cursor_bob_active_thresholds;
    }

    /* Any other mode leaves entry unset. The first threshold is tested here
     * and again by the loop condition. */
    entry++;
    threshold = entry->threshold;
    if (threshold == 0) {
        return 0;
    }
    while (threshold != 0) {
        if (counter < threshold) {
            return entry->offset;
        }
        entry++;
        threshold = entry->threshold;
    }
    return 0;
}

/* Position the icon-list cursor sprites and animate the highlighted icon.
 *
 * The current thread's cursor bob task words hold the timer and the active
 * flag: the flag restarts at 2 while input is blocked and clears once the
 * timer reaches 27. The cursor sprites follow the selected row. */
void menu_update_icon_cursor_sprites(menu_entry_t* param, menu_icon_sprites_t* record, s32 frame, s32 cursor) {
    thread_t* thread = &g_threads[g_thread_current_id];
    s32 x;
    s32 y;

    if (cursor >= 0) {
        if (g_menu_cursor_bob_hold == 1) {
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] = 2;
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] = 0;
        }
        if (!thread_is_previous_running() && g_menu_input_lock_mode == 0) {
            if (thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] != 0
                && thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] >= 0x1B) {
                thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] = 0;
                thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] = 0;
            }
        } else if (thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] == 0) {
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] = 2;
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] = 0;
        }
        if (thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] != 0) {
            x = menu_get_cursor_bob_offset(1);
        } else {
            x = menu_get_cursor_bob_offset(0);
        }
        thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] += g_script_event_speed;
        x -= 12;
        y = cursor * 16 + 10;
        record->sprites[1].x0 = param->window.x + x;
        record->sprites[1].y0 = param->window.y + y;
        record->sprites[2].x0 = param->window.x + x + 2;
        record->sprites[2].y0 = param->window.y + y + 2;
    }
    if (g_script_event_speed == 2) {
        frame *= 2;
    }
    copy_sprite_layout(param, &record->sprites[0], frame);
    menu_zoom_sprite(param, &record->sprites[0], frame);
}

/* Copy a menu entry's window position and text-image UV and size to its sprite. */
static void copy_sprite_layout(const menu_entry_t* entry, SPRT* sprite, s32 unused_frame) {
    sprite->x0 = entry->window.x;
    sprite->y0 = entry->window.y;
    sprite->u0 = (entry->vram_origin.x & 0x3f) * 4;
    sprite->v0 = entry->vram_origin.y;
    sprite->w = entry->text_image.source.w;
    sprite->h = entry->text_image.source.h;
}

/* Scale the sprite about its center by the percentage of zoom step `step` (0-11; later steps
 * leave it alone), keeping position, texture coordinates and size even. */
void menu_zoom_sprite(const void* unused_source, SPRT* sprite, s32 step) {
    s32 scale;
    s32 offset;

    if (step < 12) {
        scale = s_menu_cursor_zoom_percentages[step];
        offset = sprite->w * scale / 200;
        sprite->x0 = sprite->w / 2 + sprite->x0 - offset;
        sprite->u0 = sprite->w / 2 + sprite->u0 - offset;
        sprite->x0 &= ~1;
        sprite->u0 &= ~1;
        offset = sprite->h * scale / 200;
        sprite->y0 = sprite->h / 2 + sprite->y0 - offset;
        sprite->w = sprite->w * scale / 100;
        sprite->v0 = sprite->h / 2 + sprite->v0 - offset;
        sprite->y0 &= ~1;
        sprite->v0 &= ~1;
        sprite->h = sprite->h * scale / 100;
        sprite->w &= 0xfe;
        sprite->h &= 0xfe;
    }
}

/*
 * Build a double-buffered draw-area pair whose rectangle is cropped to a
 * percentage of `geometry` about its center. Sources at x < 0x80 are moved
 * to the right-hand page (x + 0x80, y + 0x78); others are moved left.
 * Nonzero upper_half selects the buffer at y 0; zero selects y 240.
 */
void menu_build_scaled_draw_area_pair_swapped(
    scaled_draw_area_pair_t* packets, const RECT* geometry, s32 step, s32 upper_half) {
    s32 percent;
    s16 width;
    s16 height;
    s32 offset;

    if (g_script_event_speed == 2) {
        step *= 2;
    }
    if (step >= 12) {
        step = 11;
    }
    percent = s_menu_cursor_zoom_percentages[step];
    mem_copy_bytes_nonempty(&packets->rects[0], geometry, sizeof(*geometry));
    if (packets->rects[0].x < 0x80) {
        packets->rects[0].x += 128;
        packets->rects[0].y += 120;
    } else {
        packets->rects[0].x -= 128;
    }
    width = packets->rects[0].w;
    height = packets->rects[0].h;
    offset = width * percent / 200;
    packets->rects[0].x = width / 2 + packets->rects[0].x - offset;
    offset = height * percent / 200;
    packets->rects[0].y = height / 2 + packets->rects[0].y - offset;
    packets->rects[0].w = packets->rects[0].w * percent / 100;
    packets->rects[0].h = packets->rects[0].h * percent / 100;
    if (upper_half != 0) {
        packets->rects[1].y = 0;
    } else {
        packets->rects[1].y = 240;
        packets->rects[0].y += 240;
    }
    SetDrawArea(&packets->areas[0], &packets->rects[0]);
    SetDrawArea(&packets->areas[1], &packets->rects[1]);
}
