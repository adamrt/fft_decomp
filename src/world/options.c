/* WORLD's copy of the Options screen entry and the game options thread. */

#include "fft/battle/at_list.h"
#include "fft/battle/crystal.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/menu/option.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/sys/input.h"
#include "fft/sys/memory.h"
#include "fft/sys/sound.h"
#include "fft/sys/suzuki.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "fft/world/tutorial.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

/* Unpacks the configured options into the options-menu value table, then runs one Options screen:
 * OPTION_SCREEN_GAME_OPTIONS runs option_game_options_thread in the thread slot before this one
 * and exits once it ends, OPTION_SCREEN_AT_LIST starts the AT list and OPTION_SCREEN_CRYSTAL_PICKUP the
 * crystal pickup threads.
 *
 * The Initialize row initially shows Initialize if all 13 options equal their
 * reference values, otherwise Customize. */
void option_entrypoint(s32 mode) {
    menu_entry_t* entry = (menu_entry_t*)thread_current_get_parameter_1();
    game_options_fields_t options = g_game_options.fields;
    s32 i;
    s32 last_mode;

    g_option_values[GAME_OPTION_CURSOR_MOVEMENT] = options.cursor_movement;
    g_option_values[GAME_OPTION_CURSOR_REPEAT_SPEED] = options.cursor_repeat_speed;
    g_option_values[GAME_OPTION_MULTI_HEIGHT_CURSOR_SPEED] = options.multi_height_cursor_speed;
    g_option_values[GAME_OPTION_FINGER_CURSOR_REPEAT_SPEED] = options.finger_cursor_repeat_speed;
    g_option_values[GAME_OPTION_MESSAGE_DISPLAY_SPEED] = options.message_display_speed;
    g_option_values[GAME_OPTION_NAVIGATION_MESSAGES] = options.navigation_messages;
    g_option_values[GAME_OPTION_ABILITY_NAMES] = options.ability_names;
    g_option_values[GAME_OPTION_EFFECT_MESSAGES] = options.effect_messages;
    g_option_values[GAME_OPTION_DISPLAY_GAINED_EXP_JP] = options.display_gained_exp_jp;
    g_option_values[GAME_OPTION_TARGET_FLASHING] = options.target_flashing;
    g_option_values[GAME_OPTION_SHOW_UNEQUIPPABLE_ITEMS] = options.show_unequippable_items;
    g_option_values[GAME_OPTION_MAX_EQUIP_AT_JOB_CHANGE] = options.max_equip_at_job_change;
    g_option_values[GAME_OPTION_SOUND_MODE] = options.sound_mode;
    g_option_values[GAME_OPTION_INITIALIZE] = 1;
    for (i = 0; i < GAME_OPTION_COUNT; i++) {
        if (g_option_values[i] != g_option_reference_values[i]) {
            g_option_values[GAME_OPTION_INITIALIZE] = 0;
        }
    }
    g_menu_modal_open = 0;
    g_unit_panel_hide_numeric_values = 0;
    /* The target keeps this constant in a callee-saved register across the
     * mode 0 and mode 1 calls, so it is its own variable. */
    last_mode = OPTION_SCREEN_CRYSTAL_PICKUP;
    if (mode == OPTION_SCREEN_GAME_OPTIONS) {
        tutorial_pulse_wait_value(SCRIPT_TUTORIAL_WAIT_GAME_OPTIONS);
        thread_start(g_thread_current_id - 1, option_game_options_thread);
        entry->select_text_table = HELP_REQUEST_GAME_OPTIONS;
        entry->context = &g_option_entry_table;
        thread_set_parameters(g_thread_current_id - 1, (s32)entry, 0, 0);
        thread_wait_inactive(g_thread_current_id - 1);
        thread_current_exit();
    }
    if (mode == OPTION_SCREEN_AT_LIST) {
        tutorial_pulse_wait_value(SCRIPT_TUTORIAL_WAIT_AT_LIST);
        at_list_run();
    }
    if (mode == last_mode) {
        crystal_pickup_run_menus();
    }
}

/*
 * Options-menu thread started by option_entrypoint (OPTION_SCREEN_GAME_OPTIONS) with
 * entry->context = &g_option_entry_table.
 *
 * Scrolls the two-column option list like ability_list_scrolling_thread, shows the
 * selected option's value text (g_option_value_text_id_bases[i] + g_option_values[i]),
 * starts option_choice_thread on confirm, and each frame packs the option
 * values back into g_game_options, applies the sound mode on the main
 * stack and reloads the input-repeat timings for the finger-cursor speed.
 *
 * The do/while (0) around the thread lookup is a scheduling barrier: its
 * loop notes keep the input-1 spill and the entry load ahead of the
 * row-count loads, as in the target.
 */
void option_game_options_thread(void) {
    image_layout_t image_parameters;
    RECT image_rect;
    RECT clear;
    RECT texture_window;
    RECT value_rect;
    s32 row_offset = 0;
    s32 ring = 0;
    s32 cursor = 0;
    thread_t* thread;
    u8* buffer;
    u32* input0;
    u32* input1;
    s32 accum;
    s32 timer;
    menu_entry_t* entry;
    option_page_t* page;
    option_page_t* base;
    menu_text_layout_t* layout;
    s32 delta;
    s32 i;
    s32 column;
    s32 index;
    s32 step;
    s32 top;
    s32 span;
    s32 arrow_u;
    s32 arrow_y;
    s32 repeat;
    SPRT* arrow;
    SPRT* list_text;
    u8* image;

    g_menu_screen_thread_result = 1;
    input0 = script_get_controller_input_pointer(0);
    input1 = script_get_controller_input_pointer(1);
    do {
        thread = &g_threads[g_thread_current_id];
        entry = (menu_entry_t*)thread->function_parameter_1;
    } while (0);

    page = g_option_pages;
    layout = &g_option_entry_table;
    entry->window.h = layout->row_count * 16 + 16;
    entry->inner_height = layout->row_count * 16 + 16;
    entry->text_image.source.h = layout->row_count * 16 + 16;

    image_parameters.x_screen_offset = 8;
    image_parameters.source.x = 0;
    image_parameters.source.y = 0;
    image_parameters.y_screen_offset = 10;
    image_parameters.source.w = entry->window.w - 32;
    image_parameters.source.h = entry->window.h - 14;

    menu_build_window_sprites(&image_rect, entry, &page->icons);
    buffer = menu_alloc_memory(480);
    g_option_pages[0].icons.base.sprites[3].y0 -= 2;

    /* The window sprite starts two lines above the first row (v0 = ring * 16 + accum - 2), so the
     * two lines above the text ring's first row must stay blank. */
    clear.x = entry->vram_origin.x;
    clear.y = 254;
    clear.w = image_parameters.source.w / 4;
    clear.h = 2;
    ClearImage(&clear, 0, 0, 0);

    gfx_set_draw_mode_for_texture_page(&page->icon_mode, MENU_TEXTURE_PAGE_FRAME);
    gfx_set_draw_mode_for_texture_page(&page->text_mode, MENU_TEXTURE_PAGE_ALLOCATED_IMAGES);
    texture_window.x = 0;
    texture_window.y = 0;
    texture_window.w = 256;
    texture_window.h = 256;
    SetDrawMode(&page->list_mode, 0, 0, GetTPage(0, 0, entry->vram_origin.x & 0xFFC0, entry->vram_origin.y & 0xFF00),
        &texture_window);

    arrow = page->arrows;
    for (i = 0, arrow_u = 216; i < 2; i++) {
        menu_init_sprt(&arrow[i]);
        page->arrows[i].clut = getClut(960, 501);
        arrow[i].w = 8;
        arrow[i].h = 16;
        arrow[i].u0 = arrow_u;
        arrow[i].v0 = 0;
        arrow[i].x0 = entry->window.x + entry->window.w - 15;
        arrow_y = i * (entry->window.h - 32) + 8;
        arrow[i].y0 = entry->window.y + arrow_y;
        arrow_u += 8;
    }

    base = g_option_pages;
    base->arrows[0].y0 += 4;
    menu_init_sprt(&base->thumb);
    base->thumb.u0 = 16;
    base->thumb.v0 = 16;
    base->thumb.w = 8;
    base->thumb.h = 8;
    base->thumb.clut = getClut(960, 501);
    menu_init_sprt(&base->list_text);
    gfx_set_image_primitive_layout(&base->list_text, &entry->vram_origin, &entry->window, &image_parameters);

    menu_init_sprite_array(base->arrow_marks, 2, MENU_CLUT_NORMAL);
    base->arrow_marks[0].w = 6;
    base->arrow_marks[0].h = 12;
    base->arrow_marks[1].w = 4;
    base->arrow_marks[1].h = 4;
    base->arrow_marks[0].u0 = 232;
    base->arrow_marks[1].u0 = 232;
    base->arrow_marks[0].v0 = 0;
    base->arrow_marks[0].x0 = base->arrows[0].x0 - 1;
    base->arrow_marks[0].y0 = base->arrows[0].y0 + 3;
    base->arrow_marks[1].v0 = 12;
    base->arrow_marks[1].x0 = base->arrows[1].x0;
    base->arrow_marks[1].y0 = base->arrows[1].y0 + 14;

    image = g_menu_render_buffer;
    delta = 0;
    i = 0;
    accum = 0;
    timer = 0;
    mem_zero_words(image, entry->inner_width * entry->inner_height / 2);
    menu_draw_text_columns(entry, &row_offset, image);
    ring = 0;
    image_rect.w = g_menu_window_text_pen.stride >> 2;
    LoadImage(&image_rect, (u32*)image);
    thread_wait_frames(1);

    menu_init_scaled_draw_area_packets(&page->list_area);
    menu_init_scaled_draw_area_packets(&page->setting_area);
    menu_init_sprt(&base->setting_panel);
    text_alloc_image_rect(&g_option_title_image_rect, entry->inner_width, 44, &base->setting_panel, 0);
    image = menu_build_window_frame_image(
        entry->inner_width, 44, &g_option_title_image_rect, MENU_WINDOW_FRAME_ALTERNATE_BUILD);
    base->setting_panel.x0 = entry->window.x;
    base->setting_panel.y0 = entry->window.y + entry->window.h + 1;
    g_menu_window_text_pen.stride = entry->inner_width;
    menu_text_set_origin(24, 14);
    text_render_entry_to_image(OPTION_TEXT_ID_CURRENT_SETTING, image, &g_menu_window_text_pen);
    LoadImage(&g_option_title_image_rect, (u32*)image);
    thread_wait_frames(1);
    menu_free_memory(image);

    value_rect.x = base->setting_panel.x0;
    value_rect.y = base->setting_panel.y0;
    value_rect.w = base->setting_panel.w;
    value_rect.h = base->setting_panel.h;
    mem_copy_bytes_nonempty(&g_option_entry_panel_rect, &entry->window, sizeof(g_option_entry_panel_rect));
    thread_start(g_thread_current_id + 1, menu_window_frame_thread);
    g_option_entry_panel_rect.h += 12;
    g_option_entry_panel_rect.y -= 2;
    thread_set_parameters(g_thread_current_id + 1, (s32)&g_option_entry_panel_rect, 0, 0);
    thread_yield();

    menu_init_sprt(&base->setting_value);
    text_alloc_image_rect(&g_option_value_image_rect, 60, 16, &base->setting_value, 0);
    base->setting_value.x0 = entry->window.x + 92;
    base->setting_value.y0 = entry->window.y + entry->window.h + 15;
    mem_zero_words(buffer, 480);
    g_menu_window_text_pen.stride = 60;
    menu_text_set_origin(0, 0);
    /* A fixed first value (text 0x5021, the second cursor movement setting) until the loop draws the
     * highlighted row's. */
    text_render_entry_to_image(0x5021, buffer, &g_menu_window_text_pen);
    LoadImage(&g_option_value_image_rect, (u32*)buffer);

    /* The loop draws from the two pages alternately. */
    mem_copy_bytes_nonempty(&base[1], base, sizeof(option_page_t));
    for (;;) {
        page = &g_option_pages[i & 1];
        if (delta == 0 && menu_can_accept_input()) {
            /* Square with up or down pages through the list instead (menu_text_update_page_scroll). */
            if ((*input0 & PSX_PAD_UP) && (!(*input1 & PSX_PAD_SQUARE) || g_menu_input_mode != MENU_INPUT_PLAYER)) {
                if (cursor != 0) {
                    cursor--;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                } else if (row_offset != 0) {
                    delta = -1;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                } else if (layout->hidden_rows == 0) {
                    cursor = layout->row_count - 1;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                }
            } else if ((*input0 & PSX_PAD_DOWN)
                && (!(*input1 & PSX_PAD_SQUARE) || g_menu_input_mode != MENU_INPUT_PLAYER)) {
                if (cursor != layout->row_count - 1) {
                    cursor++;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                } else if (row_offset != layout->hidden_rows) {
                    delta++;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                } else if (row_offset == 0) {
                    /* row_offset equals hidden_rows here, so the cursor wraps only when no rows are hidden. */
                    cursor = 0;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                }
            } else {
                timer = 0;
            }

            /* Draw the row scrolling into view into the ring slot below the visible rows, or above them. */
            if (delta != 0) {
                if (delta > 0) {
                    image_rect.y = ((ring + layout->row_count) * 16) & 0xFF;
                } else {
                    image_rect.y = ((ring - 1) * 16) & 0xFF;
                }
                image = g_menu_render_buffer;
                image_rect.h = 16;
                mem_zero_words(image, entry->inner_width * 8);
                g_menu_window_text_pen.stride = entry->inner_width;
                for (column = 0; column < 2; column++) {
                    if (layout->text_ids[column] != (s16*)-1) {
                        index = cursor + row_offset + delta;
                        menu_text_set_origin(layout->x[column], 0);
                        g_menu_text_palette_offset = layout->text_colors[column][index];
                        if (layout->mode[column] == MENU_TEXT_COLUMN_TEXT) {
                            text_render_entry_to_image(layout->text_ids[column][index], image, &g_menu_window_text_pen);
                        } else {
                            text_draw_number(layout->text_ids[column][index], 2, image, &g_menu_window_text_pen);
                        }
                    }
                }
                LoadImage(&image_rect, (u32*)image);
            }

            if (*input0 & PSX_PAD_CIRCLE) {
                g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                if (menu_can_accept_input()) {
                    *input0 = 0;
                    index = cursor + row_offset + delta;
                    thread_start(g_thread_current_id - 1, option_choice_thread);
                    thread_set_parameters(g_thread_current_id - 1, index, 0, 0);
                }
            }
            if (*input0 & PSX_PAD_CROSS) {
                menu_handle_cancel_input(entry);
            }
        }

        if (!g_menu_input_lock_mode) {
            index = cursor + row_offset + delta;
            mem_zero_words(buffer, 480);
            g_menu_window_text_pen.stride = 60;
            menu_text_set_origin(0, 0);
            text_render_entry_to_image(
                g_option_value_text_id_bases[index] + g_option_values[index], buffer, &g_menu_window_text_pen);
            LoadImage(&g_option_value_image_rect, (u32*)buffer);
        }

        thread_yield();
        if (menu_poll_thread_close(input0)) {
            break;
        }

        if (delta == 0 && menu_can_accept_input()) {
            menu_text_update_page_scroll(entry, &row_offset, &ring, &cursor);
            ClearImage(&clear, 0, 0, 0);
        }

        menu_select_icon_cluts(&page->icons.base);
        menu_update_icon_cursor_sprites(entry, &page->icons.base, i, cursor);
        page->icons.base.sprites[1].y0 += 2;
        page->icons.base.sprites[2].y0 += 2;
        entry->selected_index = row_offset + cursor;

        if ((g_script_event_speed == 1 && !(script_get_event_initial_repeat_counter() & 1))
            || g_script_event_speed == 2) {
            if (timer < g_menu_scroll_accel_delay) {
                step = g_menu_scroll_slow_step * 2;
            } else {
                step = g_menu_scroll_fast_step * 2;
            }
            accum += delta * step;
        }
        timer += g_script_event_speed;
        list_text = &page->list_text;

        /* A whole 16-pixel row has scrolled: commit it. A direction held past the initial repeat
         * delay is fed back into the input so the scroll keeps going. */
        if (accum < -15 || accum > 15) {
            ring += delta;
            row_offset += delta;
            repeat = script_get_event_initial_repeat_counter();
            delta = 0;
            accum = 0;
            if (repeat >= g_input_repeat_initial_delay / g_script_event_speed) {
                *input0 |= *input1 & (PSX_PAD_UP | PSX_PAD_DOWN);
            }
        }

        page->list_text.v0 = ring * 16 + accum - 2;
        menu_select_sprite_clut(&page->setting_panel);
        menu_select_sprite_clut(&page->setting_value);
        menu_select_sprite_clut(list_text);

        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[3]);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[1]);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[2]);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.draw_mode);

        if (layout->hidden_rows != 0 && menu_can_accept_input()) {
            if (row_offset != 0) {
                gfx_draw_or_append_gpu_primitive(&page->arrows[0]);
                gfx_draw_or_append_gpu_primitive(&page->arrow_marks[0]);
            }
            if (row_offset != layout->hidden_rows) {
                gfx_draw_or_append_gpu_primitive(&page->arrows[1]);
                gfx_draw_or_append_gpu_primitive(&page->arrow_marks[1]);
            }

            span = page->arrows[1].y0;
            top = page->arrows[0].y0 + page->arrows[0].h;
            span -= top;
            page->thumb.x0 = page->arrows[0].x0;
            page->thumb.y0 = top + span * entry->selected_index / (layout->row_count + layout->hidden_rows) - 2;
            gfx_draw_or_append_gpu_primitive(&page->thumb);
        }

        /* The frame thread dims its border while the value picker (the thread before this one) runs. */
        if (!(thread - 1)->is_running) {
            thread_set_parameters(g_thread_current_id + 1, (s32)&entry->window, 0, 0);
        } else {
            thread_set_parameters(g_thread_current_id + 1, (s32)&entry->window, 1, 0);
        }

        menu_build_scaled_draw_area_pair_swapped(&page->list_area, &entry->window, i, g_gfx_active_buffer_index);
        menu_build_scaled_draw_area_pair_swapped(&page->setting_area, &value_rect, i, g_gfx_active_buffer_index);
        gfx_draw_or_append_gpu_primitive(&page->list_area.areas[1]);
        gfx_draw_or_append_gpu_primitive(&page->icon_mode);
        gfx_draw_or_append_gpu_primitive(list_text);
        gfx_draw_or_append_gpu_primitive(&page->list_mode);
        gfx_draw_or_append_gpu_primitive(&page->list_area.areas[0]);
        gfx_draw_or_append_gpu_primitive(&page->setting_area.areas[1]);
        gfx_draw_or_append_gpu_primitive(&page->setting_value);
        gfx_draw_or_append_gpu_primitive(&page->setting_panel);
        gfx_draw_or_append_gpu_primitive(&page->text_mode);
        gfx_draw_or_append_gpu_primitive(&page->setting_area.areas[0]);

        /* Apply the option values every frame. g_thread_call_target is the callback that
         * thread_call_on_main_stack runs below with the sound mode. */
        g_thread_call_target = (void (*)(void))suzuki_sound_set_type;
        g_game_options.fields.cursor_movement = g_option_values[GAME_OPTION_CURSOR_MOVEMENT];
        g_game_options.fields.cursor_repeat_speed = g_option_values[GAME_OPTION_CURSOR_REPEAT_SPEED];
        g_game_options.fields.multi_height_cursor_speed = g_option_values[GAME_OPTION_MULTI_HEIGHT_CURSOR_SPEED];
        g_game_options.fields.finger_cursor_repeat_speed = g_option_values[GAME_OPTION_FINGER_CURSOR_REPEAT_SPEED];
        g_game_options.fields.message_display_speed = g_option_values[GAME_OPTION_MESSAGE_DISPLAY_SPEED];
        g_game_options.fields.navigation_messages = g_option_values[GAME_OPTION_NAVIGATION_MESSAGES];
        g_game_options.fields.ability_names = g_option_values[GAME_OPTION_ABILITY_NAMES];
        g_game_options.fields.effect_messages = g_option_values[GAME_OPTION_EFFECT_MESSAGES];
        g_game_options.fields.display_gained_exp_jp = g_option_values[GAME_OPTION_DISPLAY_GAINED_EXP_JP];
        g_game_options.fields.target_flashing = g_option_values[GAME_OPTION_TARGET_FLASHING];
        g_game_options.fields.show_unequippable_items = g_option_values[GAME_OPTION_SHOW_UNEQUIPPABLE_ITEMS];
        g_game_options.fields.max_equip_at_job_change = g_option_values[GAME_OPTION_MAX_EQUIP_AT_JOB_CHANGE];
        g_game_options.fields.sound_mode = g_option_values[GAME_OPTION_SOUND_MODE];
        thread_call_on_main_stack(g_option_values[GAME_OPTION_SOUND_MODE]);
        i++;

        /* `column` is reused as the input-repeat timing profile index. */
        column = g_game_options.fields.finger_cursor_repeat_speed;
        g_input_repeat_initial_delay = g_option_input_repeat_timings[column].initial_delay;
        g_input_repeat_period = g_option_input_repeat_timings[column].repeat_period;
        g_input_secondary_repeat_period = g_option_input_repeat_timings[column].secondary_repeat_period;
        g_menu_scroll_accel_delay = g_option_input_repeat_timings[column].scroll_accel_delay;
        g_menu_scroll_slow_step = g_option_input_repeat_timings[column].scroll_slow_step;
        g_menu_scroll_fast_step = g_option_input_repeat_timings[column].scroll_fast_step;
    }

    menu_free_memory(buffer);
    gfx_free_texture_rect(&g_option_title_image_rect);
    gfx_free_texture_rect(&g_option_value_image_rect);
    thread_wait_frames(1);
    g_menu_screen_thread_result = 2;
    /* A nonzero third parameter ends the frame thread. */
    thread_set_parameters(g_thread_current_id + 1, 0, 0, 1);
    thread_current_exit();
}
