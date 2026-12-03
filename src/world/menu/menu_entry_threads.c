/* Entry value announcement, clamped icon lists, entry cursor quads, the number, labeled number and text entry threads,
 * signed numbers and entry chains. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/party/formation.h"
#include "fft/script/script.h"
#include "fft/sys/memory.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/message.h"
#include "fft/text/text.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

/* numeric entry and list state */
extern s16* g_menu_screen_entry_text_id_tables[]; /* 16-bit tables selected by entry select_text_table */
extern s32 g_menu_screen_number_entry_digit_steps[9];
static u32* s_screen_list_controller_input;

static void draw_signed_number(s32 value, s32 digits, u8* image, glyph_blit_t* pen);

/* Select's help-text thread: take the menu entry's selected row (for table kinds 2 and
 * -1, the next running menu thread's entry), look up its text id and show it in a dialog,
 * then unlock menu input and restore the saved input state. */
void menu_screen_help_text_thread(void) {
    menu_entry_t* entry = (menu_entry_t*)thread_current_get_parameter_1();
    thread_t* thread;
    s32 kind = entry->select_text_table;
    s32 index;
    s32 value;
    s32 next;

    if (kind == 2 || kind == -1) {
        next = g_thread_current_id + 1;
        thread = &g_threads[next];
        while (1) {
            if (thread->is_running != 0) {
                entry = (menu_entry_t*)thread->function_parameter_1;
                if (entry->select_text_table != -1) {
                    break;
                }
            }
            thread++;
        }
        kind = entry->select_text_table;
    }
    index = entry->selected_index;
    if (kind == 0x11) {
        menu_text_layout_t* layout = entry->context;

        value = layout->text_ids[0][index];
        value &= TEXT_ID_ENTRY_MASK;
        if (value == 0x2B) {
            value = 0x63;
        }
        value |= 0x8000;
    } else {
        value = g_menu_screen_entry_text_id_tables[kind][index];
    }
    g_sound_pending_sfx_id = SOUND_SFX_WINDOW_OPEN;
    thread_set_parameters(
        g_thread_current_id, DIALOG_BOX_TYPE_HELP | DIALOG_OPTIONS_SELECT_HELP | DIALOG_POSITION_CENTER, value, 0);
    message_dialog_thread();
    g_menu_screen_new_buttons = 0;
    g_menu_input_lock_mode = 0;
    script_load_event_input_state((menu_input_state_t*)&g_menu_screen_new_buttons);
    thread_current_exit();
}

/* Menu icon list thread with a clamped cursor: builds the text image once,
 * steps the cursor while the previous thread is idle and submits the four
 * icon sprites of the alternating record each frame. Up steps the cursor up,
 * but the Down test is inverted (a retail bug, QUIRKS.md): the cursor moves
 * down on every frame the Down bit is clear, until it reaches max_row_index. */
void menu_screen_clamped_icon_list_thread(void) {
    RECT rect;
    menu_icon_record_t records[2];
    menu_entry_t* entry;
    u8* buffer;
    s32 i;
    s32 cursor;
    menu_icon_record_t* record;
    menu_icon_sprites_t* sprites;

    s_screen_list_controller_input = script_get_controller_input_pointer(0);
    entry = (menu_entry_t*)thread_current_get_parameter_1();
    cursor = entry->selected_index;
    record = &records[0];
    if (cursor == -1) {
        cursor = 0;
    }
    menu_build_window_sprites(&rect, entry, record);
    mem_copy_bytes_nonempty(&records[1], record, sizeof(records[1]));
    buffer = menu_build_window_frame_image(entry->inner_width, entry->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
    g_menu_window_text_pen.stride = entry->inner_width;
    menu_text_set_origin(8, 9);
    g_menu_text_palette_offset = 0;
    text_render_entry_to_image(entry->text_id, buffer, &g_menu_window_text_pen);
    LoadImage(&rect, buffer);
    for (i = 0;; i++) {
        record = &records[i & 1];
        thread_yield();
        if (i == 0) {
            menu_free_memory(buffer);
        }
        entry->selected_index = cursor;
        if (menu_poll_thread_close(s_screen_list_controller_input) != 0) {
            break;
        }
        if (thread_is_previous_running() == 0) {
            if ((*s_screen_list_controller_input & PSX_PAD_UP) && cursor != 0) {
                cursor--;
            }
            if (!(*s_screen_list_controller_input & PSX_PAD_DOWN) && cursor != entry->max_row_index) {
                cursor++;
            }
            menu_handle_confirm_input(entry, cursor);
            menu_handle_cancel_input(entry);
        }
        sprites = &record->base;
        menu_select_icon_cluts(sprites);
        menu_update_icon_cursor_sprites(entry, &record->base, i, cursor);
        gfx_draw_or_append_gpu_primitive(&sprites->sprites[3].tag);
        gfx_draw_or_append_gpu_primitive(&sprites->sprites[2].tag);
        gfx_draw_or_append_gpu_primitive(&sprites->sprites[1].tag);
        gfx_draw_or_append_gpu_primitive(&sprites->draw_mode);
    }
    thread_yield();
    thread_current_exit();
}

/* Place a number entry's bobbing digit cursor and its shadow over digit cursor (counted from the
 * right edge), freezing the bob while input belongs to another thread. */
static void place_digit_cursor(menu_entry_t* entry, POLY_FT4* quad, POLY_FT4* shadow, s32 unused, s32 cursor) {
    thread_t* thread = &g_threads[g_thread_current_id];
    s32 x;
    s32 y;

    if (cursor >= 0) {
        if (g_menu_cursor_bob_hold == 1) {
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] = 2;
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] = 0;
        }
        if (thread_is_previous_running() == 0 && g_menu_input_lock_mode == 0) {
            if (thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] != 0
                && thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] >= 27) {
                thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] = 0;
                thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] = 0;
            }
        } else if (thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] == 0) {
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] = 2;
            thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] = 0;
        }
        if (thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_ACTIVE] != 0) {
            y = menu_get_cursor_bob_offset(1);
        } else {
            y = menu_get_cursor_bob_offset(0);
        }
        thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] += g_script_event_speed;
        x = -(cursor + 1) * 6;
        y -= 23;
        setXY4(quad, entry->window.x + (entry->inner_width + x) - 19, entry->window.y - y + 4,
            entry->window.x + (entry->inner_width + x) - 3, entry->window.y - y + 4,
            entry->window.x + (entry->inner_width + x) - 19, entry->window.y - y + 20,
            entry->window.x + (entry->inner_width + x) - 3, entry->window.y - y + 20);
        setXY4(shadow, entry->window.x + (entry->inner_width + x) - 17, entry->window.y - y + 6,
            entry->window.x + (entry->inner_width + x) - 1, entry->window.y - y + 6,
            entry->window.x + (entry->inner_width + x) - 17, entry->window.y - y + 22,
            entry->window.x + (entry->inner_width + x) - 1, entry->window.y - y + 22);
    }
}

/* Numeric entry thread: edits the 16-bit value at entry->value one decimal digit
 * at a time within the range bound at entry->context. Left/right move the digit cursor, up/down
 * step the value by the g_menu_screen_number_entry_digit_steps step of that digit (clamped to the range),
 * and a changed value is redrawn as a signed number in the window. When the
 * cancel/confirm handlers change the 32-bit input mask, a -1 left in the value
 * restores the original; otherwise the value is stored and the range's
 * on_confirm callback runs. */
void menu_screen_number_entry_thread(void) {
    RECT rect;
    menu_icon_record_t records[2];
    POLY_FT4 cursor_quads[2];
    POLY_FT4 shadow_quads[2];
    menu_screen_number_range_t* range;
    u8* buffer;
    s16 original;
    s32 digits;
    thread_t* thread;
    s32* parameter;
    menu_entry_t* entry;
    s16 value;
    s32 i;
    s32 j;
    s32 digit;
    s32 redraw;
    u32 input;
    menu_icon_sprites_t* record;
    POLY_FT4* cursor_quad;
    POLY_FT4* shadow_quad;
    s32* stride;

    s_screen_list_controller_input = script_get_controller_input_pointer(0);
    /* A direct pen pointer folds both member-address adjustments and changes scheduling. */
    stride = &g_menu_window_text_pen.stride;
    thread = &g_threads[g_thread_current_id];
    /* Reading the entry through a parameter pointer keeps the original load order. */
    parameter = &thread->function_parameter_1;
    entry = (menu_entry_t*)*parameter;
    range = entry->context;
    digits = text_count_decimal_digits(range->bounds.max);

    /* Start from the stored value, or from the minimum when it is out of range. */
    {
        s16* result = entry->value;
        original = *result;
        value = original;
        if (value < range->bounds.min || range->bounds.max < value) {
            value = range->bounds.min;
        }
    }

    menu_build_window_sprites(&rect, entry, &records[0]);
    mem_copy_bytes_nonempty(&records[1], &records[0], sizeof(records[1]));

    /* One digit cursor and translucent shadow per frame buffer. */
    for (j = 0; j < 2; j++) {
        menu_init_default_poly_ft4(&cursor_quads[j]);
        SetSemiTrans(&cursor_quads[j], 0);
        cursor_quads[j].tpage = GetTPage(0, 0, 960, 256);
        cursor_quads[j].clut = getClut(960, 501);
        cursor_quads[j].u0 = 183;
        cursor_quads[j].u1 = 183;
        cursor_quads[j].u2 = 167;
        cursor_quads[j].u3 = 167;
        cursor_quads[j].v0 = 0;
        cursor_quads[j].v1 = 16;
        cursor_quads[j].v2 = 0;
        cursor_quads[j].v3 = 16;
        menu_init_default_poly_ft4(&shadow_quads[j]);
        SetSemiTrans(&shadow_quads[j], 1);
        shadow_quads[j].tpage = GetTPage(0, 2, 960, 256);
        shadow_quads[j].clut = getClut(960, 502);
        shadow_quads[j].u0 = 199;
        shadow_quads[j].u1 = 199;
        shadow_quads[j].u2 = 183;
        shadow_quads[j].u3 = 183;
        shadow_quads[j].v0 = 0;
        shadow_quads[j].v1 = 16;
        shadow_quads[j].v2 = 0;
        shadow_quads[j].v3 = 16;
    }

    /* Draw the first value; redraw = 1 frees this image after the first wait. The (8, 9) origin goes
     * unused here; the labeled twin draws its label there. */
    digit = 0;
    buffer = menu_build_window_frame_image(entry->inner_width, entry->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
    *stride = entry->inner_width;
    menu_text_set_origin(8, 9);
    menu_text_set_origin(entry->inner_width - digits * 6 - 16, 9);
    draw_signed_number(value, digits, buffer, (glyph_blit_t*)((u8*)stride - offsetof(glyph_blit_t, stride)));
    LoadImage(&rect, buffer);
    redraw = 1;

    for (i = 0;; i++) {
        record = &records[i & 1].base;
        {
            s16* result = entry->value;
            *result = value;
        }
        thread_wait_frames(1);
        /* A redrawn image is freed a frame late, after its upload has run. */
        if (redraw == 1) {
            redraw = 0;
            menu_free_memory(buffer);
        }
        if (menu_poll_thread_close(s_screen_list_controller_input) != 0) {
            break;
        }

        /* The handlers consume the input bits they act on, so a changed mask means one of them ran.
         * A cancel leaves -1 in the result, which restores the original value. */
        input = *s_screen_list_controller_input;
        menu_handle_cancel_input(entry);
        menu_handle_confirm_input(entry, 0);
        if (input != *s_screen_list_controller_input) {
            s16* result = entry->value;
            if (*result == -1) {
                *result = original;
            } else {
                menu_screen_number_range_t* current_range;

                /* The original reloads the range from the entry here. */
                *result = value;
                current_range = entry->context;
                current_range->on_confirm();
            }
        }

        /* Digit 0 is the ones digit, so right moves the cursor toward it. Up and down step by the
         * cursor digit's place value, clamped to the range. */
        if (thread[-1].is_running == 0) {
            if ((*s_screen_list_controller_input & PSX_PAD_RIGHT) && digit > 0) {
                digit--;
            }
            if ((*s_screen_list_controller_input & PSX_PAD_LEFT) && digit < digits - 1) {
                digit++;
            }
            if (*s_screen_list_controller_input & PSX_PAD_UP) {
                if (value <= range->bounds.max - g_menu_screen_number_entry_digit_steps[digit]) {
                    value += g_menu_screen_number_entry_digit_steps[digit];
                } else {
                    value = range->bounds.max;
                }
                redraw = 1;
            }
            if (*s_screen_list_controller_input & PSX_PAD_DOWN) {
                if (value >= range->bounds.min + g_menu_screen_number_entry_digit_steps[digit]) {
                    value -= g_menu_screen_number_entry_digit_steps[digit];
                } else {
                    value = range->bounds.min;
                }
                redraw = 1;
            }
        }

        if (redraw == 1) {
            buffer = menu_build_window_frame_image(
                entry->inner_width, entry->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
            *stride = entry->inner_width;
            menu_text_set_origin(entry->inner_width - digits * 6 - 16, 9);
            draw_signed_number(value, digits, buffer, (glyph_blit_t*)((u8*)stride - offsetof(glyph_blit_t, stride)));
            LoadImage(&rect, buffer);
        }

        /* The cursor and its shadow switch to dimmed CLUTs while the thread before this one runs. */
        cursor_quad = &cursor_quads[i & 1];
        shadow_quad = &shadow_quads[i & 1];
        place_digit_cursor(entry, cursor_quad, shadow_quad, i, digit);
        menu_select_sprite_clut(cursor_quad);
        menu_select_sprite_clut(shadow_quad);
        if (thread_is_previous_running() == 0) {
            cursor_quad->clut = getClut(960, 501);
            shadow_quad->clut = getClut(960, 502);
        } else {
            cursor_quad->clut = getClut(960, 503);
            shadow_quad->clut = getClut(960, 504);
        }

        menu_update_icon_cursor_sprites(entry, record, i, -1);
        menu_select_icon_cluts(record);
        gfx_draw_or_append_gpu_primitive(&cursor_quads[i & 1]);
        gfx_draw_or_append_gpu_primitive(&shadow_quads[i & 1]);
        gfx_draw_or_append_gpu_primitive(&record->sprites[0]);
        gfx_draw_or_append_gpu_primitive(record);
    }

    thread_yield();
    thread_current_exit();
}

/*
 * Labeled numeric entry thread: menu_screen_number_entry_thread with a text label.
 *
 * Draws entry->text_id left of the number and edits the 16-bit value at
 * entry->value one decimal digit at a time within the range bound at entry->context. The value is
 * written back each frame only while g_formation_screen_active is set. The initial label is
 * measured in pixels and each redraw in character columns (times 6).
 * i is shared by the quad setup loop and the frame loop, as in the target.
 */
void menu_screen_labeled_number_entry_thread(void) {
    RECT rect;
    menu_icon_record_t record;
    POLY_FT4 cursor_quads[2];
    POLY_FT4 shadow_quads[2];
    text_dimensions_t label_size;
    menu_screen_number_range_t* range;
    u8* buffer;
    s16 original;
    s32 digits;
    thread_t* thread;
    menu_entry_t* entry;
    s16 value;
    s32 i;
    s32 digit;
    s32 redraw;
    u32 input;
    POLY_FT4* cursor_quad;
    POLY_FT4* shadow_quad;

    s_screen_list_controller_input = script_get_controller_input_pointer(0);
    thread = &g_threads[g_thread_current_id];
    /* Read the first thread payload as a menu entry; using the named field
     * moves the input-pointer store after the thread and entry loads. */
    entry = *(menu_entry_t**)thread;
    range = entry->context;
    digits = text_count_decimal_digits(range->bounds.max);

    /* Start from the stored value, or from the minimum when it is out of range. */
    {
        s16* result = entry->value;
        original = *result;
        value = original;
        if (value < range->bounds.min || range->bounds.max < value) {
            value = range->bounds.min;
        }
    }

    menu_build_window_sprites(&rect, entry, &record);

    /* One digit cursor and translucent shadow per frame buffer. */
    for (i = 0; i < 2; i++) {
        menu_init_default_poly_ft4(&cursor_quads[i]);
        SetSemiTrans(&cursor_quads[i], 0);
        cursor_quads[i].tpage = GetTPage(0, 0, 960, 256);
        cursor_quads[i].clut = getClut(960, 501);
        cursor_quads[i].u0 = 183;
        cursor_quads[i].u1 = 183;
        cursor_quads[i].u2 = 167;
        cursor_quads[i].u3 = 167;
        cursor_quads[i].v0 = 0;
        cursor_quads[i].v1 = 16;
        cursor_quads[i].v2 = 0;
        cursor_quads[i].v3 = 16;
        menu_init_default_poly_ft4(&shadow_quads[i]);
        SetSemiTrans(&shadow_quads[i], 1);
        shadow_quads[i].tpage = GetTPage(0, 2, 960, 256);
        shadow_quads[i].clut = getClut(960, 502);
        shadow_quads[i].u0 = 199;
        shadow_quads[i].u1 = 199;
        shadow_quads[i].u2 = 183;
        shadow_quads[i].u3 = 183;
        shadow_quads[i].v0 = 0;
        shadow_quads[i].v1 = 16;
        shadow_quads[i].v2 = 0;
        shadow_quads[i].v3 = 16;
    }

    /* Draw the label and the first value; redraw = 1 frees this image after the first wait. The
     * origin after the label is overridden at once by the right-aligned number's. */
    digit = 0;
    buffer = menu_build_window_frame_image(entry->inner_width, entry->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
    g_menu_window_text_pen.stride = entry->inner_width;
    text_measure_pixels(&label_size.width, &label_size.rows, text_find_entry(entry->text_id));
    menu_text_set_origin(8, 9);
    text_render_entry_to_image(entry->text_id, buffer, &g_menu_window_text_pen);
    menu_text_set_origin((u16)label_size.width + 8, 9);
    menu_text_set_origin(entry->inner_width - digits * 6 - 16, 9);
    draw_signed_number(value, digits, buffer, &g_menu_window_text_pen);
    LoadImage(&rect, buffer);
    redraw = 1;

    for (i = 0;; i++) {
        if (g_formation_screen_active != 0) {
            s16* result = entry->value;
            *result = value;
        }
        thread_wait_frames(1);
        /* A redrawn image is freed a frame late, after its upload has run. */
        if (redraw == 1) {
            menu_free_memory(buffer);
            redraw = 0;
        }
        if (menu_poll_thread_close(s_screen_list_controller_input) != 0) {
            break;
        }

        /* The handlers consume the input bits they act on, so a changed mask means one of them ran.
         * A cancel leaves -1 in the result, which restores the original value. */
        input = *s_screen_list_controller_input;
        menu_handle_cancel_input(entry);
        menu_handle_confirm_input(entry, 0);
        if (input != *s_screen_list_controller_input) {
            s16* result = entry->value;
            if (*result == -1) {
                *result = original;
            } else {
                menu_screen_number_range_t* current_range;

                /* The original reloads the range from the entry here. */
                *result = value;
                current_range = entry->context;
                current_range->on_confirm();
            }
        }

        /* Digit 0 is the ones digit, so right moves the cursor toward it. Up and down step by the
         * cursor digit's place value, clamped to the range. */
        if (thread[-1].is_running == 0) {
            if ((*s_screen_list_controller_input & PSX_PAD_RIGHT) && digit > 0) {
                digit--;
            }
            if ((*s_screen_list_controller_input & PSX_PAD_LEFT) && digit < digits - 1) {
                digit++;
            }
            if (*s_screen_list_controller_input & PSX_PAD_UP) {
                if (value <= range->bounds.max - g_menu_screen_number_entry_digit_steps[digit]) {
                    value += g_menu_screen_number_entry_digit_steps[digit];
                } else {
                    value = range->bounds.max;
                }
                redraw = 1;
            }
            if (*s_screen_list_controller_input & PSX_PAD_DOWN) {
                if (value >= range->bounds.min + g_menu_screen_number_entry_digit_steps[digit]) {
                    value -= g_menu_screen_number_entry_digit_steps[digit];
                } else {
                    value = range->bounds.min;
                }
                redraw = 1;
            }
        }

        /* A redraw measures the label in character columns (times 6), the setup above in pixels. */
        if (redraw == 1) {
            buffer = menu_build_window_frame_image(
                entry->inner_width, entry->inner_height, &rect, MENU_WINDOW_FRAME_BUILD);
            g_menu_window_text_pen.stride = entry->inner_width;
            text_measure_columns(&label_size.width, &label_size.rows, text_find_entry(entry->text_id));
            menu_text_set_origin(8, 9);
            text_render_entry_to_image(entry->text_id, buffer, &g_menu_window_text_pen);
            menu_text_set_origin((u16)label_size.width * 6 + 8, 9);
            menu_text_set_origin(entry->inner_width - digits * 6 - 16, 9);
            draw_signed_number(value, digits, buffer, &g_menu_window_text_pen);
            LoadImage(&rect, buffer);
        }

        /* The cursor and its shadow switch to dimmed CLUTs while the thread before this one runs. */
        cursor_quad = &cursor_quads[i & 1];
        shadow_quad = &shadow_quads[i & 1];
        place_digit_cursor(entry, cursor_quad, shadow_quad, i, digit);
        menu_select_sprite_clut(cursor_quad);
        menu_select_sprite_clut(shadow_quad);
        if (thread_is_previous_running() == 0) {
            cursor_quad->clut = getClut(960, 501);
            shadow_quad->clut = getClut(960, 502);
        } else {
            cursor_quad->clut = getClut(960, 503);
            shadow_quad->clut = getClut(960, 504);
        }

        menu_update_icon_cursor_sprites(entry, &record.base, i, -1);
        menu_select_icon_cluts(&record.base);
        gfx_draw_or_append_gpu_primitive(&cursor_quads[i & 1]);
        gfx_draw_or_append_gpu_primitive(&shadow_quads[i & 1]);
        gfx_draw_or_append_gpu_primitive(&record.base.sprites[0]);
        gfx_draw_or_append_gpu_primitive(&record);
    }

    thread_yield();
    thread_current_exit();
}

/*
 * Draw a signed decimal number right-aligned in `digits` columns of 6 pixels
 * starting at the pen, least significant digit first, with a minus glyph drawn
 * before the digits when the value is negative. Glyphs are TEXT_GLYPH_BYTES
 * apart in the font block at g_text_glyph_bitmap_data; the minus is glyph 237.
 *
 * `digits` arrives as a full 32-bit value and only its low byte is used.
 */
static void draw_signed_number(s32 value, s32 digits, u8* image, glyph_blit_t* pen) {
    s32 original = value;
    s32 i;

    pen->rect.x += ((u8)digits - 1) * 6;
    if (original < 0) {
        value = -value;
        pen->rect.x += 6;
    }
    for (i = 0; i < (u8)digits; i++) {
        text_render_glyph_to_4bpp_image(g_text_glyph_bitmap_data + (value % 10) * TEXT_GLYPH_BYTES, image, pen, 0);
        pen->rect.x -= 6;
        value /= 10;
    }
    if (original < 0) {
        text_render_glyph_to_4bpp_image(g_text_glyph_bitmap_data + 237 * TEXT_GLYPH_BYTES, image, pen, 0);
    }
}

/* Reopen a chain of menu entries, each in the thread slot below the previous one, following each
 * entry's selected row action until a number-entry window is started or the action is not a menu
 * index. */
void menu_screen_start_entry_chain(u32 index, s32 thread) {
    menu_entry_t* entry;

    do {
        entry = &g_menu_thread_menu_data[index];
        thread_start(thread, entry->thread_entry);
        thread_set_parameters(thread, (s32)entry, 0, 0);
        if (entry->thread_entry == menu_screen_labeled_number_entry_thread
            || entry->thread_entry == menu_screen_number_entry_thread) {
            return;
        }
        index = entry->row_actions[entry->selected_index];
        thread--;
    } while (index < 1000);
}

/* Menu thread body: runs the entry's text binding hook, starts the text
 * thread for it, then idles until input arrives or the previous thread's
 * third parameter is raised. */
void menu_screen_text_entry_thread(void) {
    thread_t* thread = &g_threads[g_thread_current_id];
    menu_entry_t* entry = (menu_entry_t*)thread->function_parameter_1;
    menu_text_binding_t* binding;
    s32 text_thread;
    u16 header_id;
    s32 speaker_id;
    u16 text_id;
    menu_text_binding_t* prepare_binding;

    prepare_binding = entry->context;
    prepare_binding->prepare();
    s_screen_list_controller_input = script_get_controller_input_pointer(0);
    text_id = entry->text_id;
    header_id = entry->header_id;
    binding = entry->context;
    text_thread = binding->text_thread_id;
    speaker_id = binding->speaker_id;
    thread_start(text_thread, message_dialog_thread);
    thread_set_parameters(text_thread, header_id, text_id, speaker_id);
    thread_wait_inactive(text_thread);
    *s_screen_list_controller_input = PSX_PAD_CIRCLE;
    while (1) {
        menu_handle_confirm_input(entry, 0);
        if (menu_poll_thread_close(s_screen_list_controller_input) != 0) {
            break;
        }
        if (thread[-1].function_parameter_3 != 0) {
            break;
        }
        thread_wait_frames(1);
    }
    thread_current_exit();
}

/* Resize the child entry that the current thread's menu entry opens from its
 * first row action to fit a decimal number, keeping its right edge fixed. */
void menu_screen_fit_child_entry_to_digits(void) {
    menu_entry_t* entry = (menu_entry_t*)g_threads[g_thread_current_id].function_parameter_1;
    u32 index = entry->row_actions[0];
    s32 digits;
    s32 value;
    s32 width;
    s32 old_width;
    s32 margin;

    if (index < 1000) {
        entry = &g_menu_thread_menu_data[index];
        /* Retail bug (QUIRKS.md): `value` is never set, so the callee counts the digits of a
         * stale $a0. Nothing calls this function. */
        digits = text_count_decimal_digits(value);
        width = digits * 6;
        margin = (digits & 1) * 2 + 24;
        width += margin;
        old_width = entry->inner_width;
        entry->inner_width = width;
        entry->window.w = width;
        entry->text_image.source.w = width;
        entry->window.x -= width - old_width;
    }
}
