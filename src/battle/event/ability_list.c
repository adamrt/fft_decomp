/* The scrolling three-column ability list thread, with nested lists, blinking CLUTs and AT list previews. */

#include "fft/party/ability_list.h"
#include "fft/battle/at_list.h"
#include "fft/battle/command.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/script/script.h"
#include "fft/sys/input.h"
#include "fft/sys/memory.h"
#include "fft/sys/retail.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

/* The CLUT the outermost scrolling ability list saves, derives four more from and blinks while it
 * runs. */
extern RECT g_menu_ability_list_clut_rect;

/*
 * Scrolling three-column ability list thread, BATTLE's body (WORLD's is src/world/menu/ability_list.c).
 *
 * Beyond the WORLD version, it nests through g_menu_scrolling_list_depth: nested lists keep
 * their packet pages at the companion overlay buffer + 0x1000 (level 2 also places the
 * text buffer at + 0x2000), and the outermost list saves the CLUT at
 * g_menu_ability_list_clut_rect as the first of five CLUTs in a buffer, derives the other four from it
 * and blinks CLUTs 3/4 while it runs. Right or Left on a row whose text is not
 * TEXT_ID_ABILITY_NAME_BASE (no ability) starts at_list_ability_preview_thread in the previous
 * thread slot (with g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_AT_LIST]) and blinks CLUTs 1/2 until
 * it finishes.
 *
 * Layout notes: the blink loop's exit block sits inside the loop as
 * `if (...) { ...; break; }` so loop.c moves it in front of the else-if test,
 * as in the target; `base` is copied in each branch so cross-jumping leaves
 * one spill store at the join; and the blink counter is cleared after the
 * thread setup so the scheduler keeps the entry address load ahead of the
 * thread-id load.
 */
void ability_list_scrolling_thread(void) {
    image_layout_t window;
    RECT image_rect;
    RECT texture_window;
    SPRT icons0[2];
    SPRT icons1[2];
    SPRT icons2[2];
    RECT clear;
    s32 row_offset;
    SPRT* frame;
    s16 toggle;
    s32 ring;
    s32 cursor;
    menu_list_page_t* base;
    menu_scroll_text_layout_t* layout;
    s32 scroll_accum;
    s32 scroll_delta;
    s32 hold_time;
    s32 redraw_pending;
    s32 row_buffer_live;
    menu_entry_t* entry;
    menu_list_page_t* page;
    u8* buffer;
    s32 i;
    s32 column;
    s32 index;
    s16 value;
    s32 step;
    s32 top;
    s32 arrow_u;
    s32 arrow_y;
    s32 repeat;
    s32 span;
    u16(*saved_clut)[16];

    saved_clut = g_menu_scratch_buffer.clut_save;
    row_buffer_live = 0;
    hold_time = 0;

    if (g_menu_scrolling_list_depth) {
        /* Nested list: page pair in the companion overlay buffer, 0x1000 bytes in. */
        page = (menu_list_page_t*)(g_heap_companion_overlay_load_address + 0x1000);
        base = page;
    } else {
        /* Outermost list: the event work block's page pair. */
        page = g_event_work->list_pages;
        base = page;
    }

    toggle = 0;
    g_menu_scrolling_list_depth++;

    entry = (menu_entry_t*)thread_current_get_parameter_1();
    layout = entry->context;
    entry->window.h = layout->columns.row_count * 16 + 28;
    entry->inner_height = layout->columns.row_count * 16 + 28;
    entry->text_image.source.h = layout->columns.row_count * 16 + 28;

    window.source.x = 264 - entry->inner_width;
    window.source.y = 254;
    window.x_screen_offset = 8;
    window.y_screen_offset = 12;
    window.source.w = entry->inner_width - 8;
    window.source.h = entry->window.h - 26;
    clear.x = window.source.x / 4 + entry->vram_origin.x;
    clear.y = (entry->vram_origin.y & 0xFF00) + 254;
    clear.w = window.source.w / 4;
    clear.h = 2;
    ClearImage(&clear, 0, 0, 0);

    texture_window.x = 0;
    texture_window.y = 128;
    texture_window.w = 256;
    texture_window.h = 128;

    for (i = 0; i < 2; i++) {
        base[i].icons.icons[0] = &icons0[i];
        base[i].icons.icons[1] = &icons1[i];
        base[i].icons.icons[2] = &icons2[i];
        menu_build_window_sprites(&image_rect, entry, &base[i].icons);
    }

    SetDrawMode(&page->icon_mode, 0, 0, GetTPage(0, 2, 960, 256), &g_gfx_texture_window);
    SetDrawMode(&page->text_mode, 1, 0, GetTPage(0, 1, entry->vram_origin.x & 0xFFC0, entry->vram_origin.y & 0xFF00),
        &texture_window);

    for (i = 0, arrow_u = 0xD8; i < 2; i++) {
        menu_init_sprt(&page->arrows[i]);
        page->arrows[i].clut = getClut(960, 501);
        page->arrows[i].w = 8;
        page->arrows[i].h = 16;
        page->arrows[i].u0 = arrow_u;
        page->arrows[i].v0 = 0;
        page->arrows[i].x0 = entry->window.x + entry->window.w - 15;
        arrow_y = i * (entry->window.h - 50) + 16;
        page->arrows[i].y0 = entry->window.y + arrow_y;
        arrow_u += 8;
    }

    menu_init_sprt(&page->thumb);
    page->thumb.u0 = 16;
    page->thumb.v0 = 16;
    page->thumb.w = 8;
    page->thumb.h = 8;
    page->thumb.clut = getClut(960, 501);

    menu_init_sprt(&page->frame);
    gfx_set_image_primitive_layout(&page->frame, &entry->vram_origin, &entry->window, &window);

    menu_init_sprite_array(page->arrow_marks, 2, MENU_CLUT_NORMAL);
    page->arrow_marks[0].w = 6;
    page->arrow_marks[0].h = 12;
    page->arrow_marks[1].w = 4;
    page->arrow_marks[1].h = 4;
    page->arrow_marks[0].u0 = 232;
    page->arrow_marks[1].u0 = 232;
    page->arrow_marks[0].v0 = 0;
    page->arrow_marks[0].x0 = page->arrows[0].x0 - 1;
    page->arrow_marks[0].y0 = page->arrows[0].y0 + 3;
    page->arrow_marks[1].v0 = 12;
    page->arrow_marks[1].x0 = page->arrows[1].x0;
    page->arrow_marks[1].y0 = page->arrows[1].y0 + 14;

    menu_build_window_frame_image(
        entry->inner_width, entry->inner_height, &image_rect, MENU_WINDOW_FRAME_ALTERNATE_UPLOAD);

    if (g_menu_scrolling_list_depth == 2) {
        buffer = g_heap_companion_overlay_load_address + 0x2000;
    } else {
        StoreImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut);
        buffer = menu_alloc_memory(entry->inner_width * entry->inner_height / 2);
    }

    mem_zero_words(buffer, window.source.w * window.source.h / 2);
    /* Clamp the saved scroll position; a cursor beyond the visible rows restarts at the top. */
    row_offset = layout->row_offset;
    if (layout->columns.hidden_rows < row_offset) {
        row_offset = layout->columns.hidden_rows;
    }
    cursor = entry->selected_index - row_offset;
    if (cursor >= layout->columns.row_count) {
        row_offset = 0;
        cursor = 0;
    }

    ability_list_draw_text(entry, &row_offset, buffer);
    redraw_pending = 1;
    ring = 0;

    image_rect.x = window.source.x / 4 + entry->vram_origin.x;
    image_rect.y = 128;
    image_rect.w = window.source.w / 4;
    image_rect.h = window.source.h;
    LoadImage(&image_rect, (u32*)buffer);

    /* Duplicate page 0 for the other packet buffer, then point each page at its own
     * icon sprites. */
    mem_copy_bytes_nonempty(&base[1], base, sizeof(menu_list_page_t));
    for (i = 0; i < 2; i++) {
        base[i].icons.icons[0] = &icons0[i];
        base[i].icons.icons[1] = &icons1[i];
        base[i].icons.icons[2] = &icons2[i];
    }

    i = 0;
    scroll_accum = 0;
    scroll_delta = 0;

    for (;;) {
        page = &base[i & 1];
        frame = &page->frame;
        /* Retail bug: this passes the pointer's address, so the bit lands in stack padding
         * and the frame sprite stays opaque (see QUIRKS.md). */
        RETAIL_WRITES_STACK_PADDING(SetSemiTrans(&frame, 1));

        if (scroll_delta == 0 && menu_can_accept_input() && i != 0) {
            /* With two text columns Left and Right switch the cursor between them; column 2's
             * text pointer carries the choice to the help overlay. Otherwise they open the
             * AT list preview of the selected ability. */
            if (layout->columns.mode[0] == MENU_TEXT_COLUMN_TEXT && layout->columns.mode[1] == MENU_TEXT_COLUMN_TEXT) {
                if (g_script_event_input & (PSX_PAD_RIGHT | PSX_PAD_LEFT)) {
                    toggle ^= 1;
                }
                layout->columns.text_ids[2] = &toggle;
            } else if ((g_script_event_input & (PSX_PAD_RIGHT | PSX_PAD_LEFT)) && g_menu_scrolling_list_depth == 1
                && layout->columns.mode[1] != MENU_TEXT_COLUMN_HIDDEN && i != 0
                && layout->columns.text_ids[0][entry->selected_index] != TEXT_ID_ABILITY_NAME_BASE) {
                thread_yield();
                sound_queue_cursor();
                thread_start(g_thread_current_id - 1, at_list_ability_preview_thread);
                thread_set_parameters(
                    g_thread_current_id - 1, (s32)&g_menu_thread_menu_data[COMMAND_MENU_ABILITY_PREVIEW_AT_LIST], 0, 0);
                /* Blink CLUTs 1 and 2 (24 and 6 frames of every 30) until the preview thread ends,
                 * then restore CLUT 3. `column` serves as the frame counter. */
                column = 0;
                for (;;) {
                    if (!thread_is_running_asm(g_thread_current_id - 1)) {
                        LoadImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut[3]);
                        break;
                    }
                    if (column % 30 < 24) {
                        LoadImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut[1]);
                    } else {
                        LoadImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut[2]);
                    }
                    column++;
                    thread_yield();
                }
            }

            if ((g_script_event_input & PSX_PAD_UP)
                && (!(g_script_event_current_input & PSX_PAD_SQUARE) || g_menu_input_mode != MENU_INPUT_PLAYER)) {
                /* With Square held, Up and Down page through the list instead (the redraw call
                 * after the yield). The cursor wraps only when the whole list fits. */
                if (cursor != 0) {
                    cursor--;
                    sound_queue_cursor();
                } else if (row_offset != 0) {
                    scroll_delta = -1;
                    sound_queue_cursor();
                } else if (layout->columns.hidden_rows == 0) {
                    cursor = layout->columns.row_count - 1;
                    sound_queue_cursor();
                }
            } else if ((g_script_event_input & PSX_PAD_DOWN)
                && (!(g_script_event_current_input & PSX_PAD_SQUARE) || g_menu_input_mode != MENU_INPUT_PLAYER)) {
                if (cursor != layout->columns.row_count - 1) {
                    cursor++;
                    sound_queue_cursor();
                } else if (row_offset != layout->columns.hidden_rows) {
                    scroll_delta++;
                    sound_queue_cursor();
                } else if (row_offset == 0) {
                    cursor = 0;
                    sound_queue_cursor();
                }
            } else {
                hold_time = 0;
            }

            /* Starting a one-row scroll: draw the incoming row into its slot of the 128-pixel
             * text ring, just below the visible rows or just above them. */
            if (scroll_delta != 0) {
                if (scroll_delta > 0) {
                    image_rect.y = (((ring + layout->columns.row_count) * 16) & 0x7F) + entry->vram_origin.y;
                } else {
                    image_rect.y = (((ring - 1) * 16) & 0x7F) + entry->vram_origin.y;
                }
                image_rect.h = 16;
                image_rect.y += 128;
                row_buffer_live = 1;
                buffer = menu_alloc_memory(window.source.w * 8);
                mem_zero_words(buffer, window.source.w * 8);
                g_menu_window_text_pen.stride = window.source.w;

                for (column = 0; column < 3; column++) {
                    index = cursor + row_offset + scroll_delta;
                    menu_text_set_origin(layout->columns.x[column], 0);
                    if (layout->columns.mode[column] != MENU_TEXT_COLUMN_HIDDEN) {
                        g_menu_text_palette_offset = layout->columns.text_colors[column][index];
                    }
                    g_menu_window_text_pen.color = 0;
                    if (g_menu_text_palette_offset == MENU_TEXT_PALETTE_DIMMED) {
                        g_menu_window_text_pen.color = MENU_TEXT_DIMMED_PEN_COLOR;
                    }
                    if (layout->columns.mode[column] == MENU_TEXT_COLUMN_TEXT) {
                        text_render_entry_to_image(
                            layout->columns.text_ids[column][index], buffer, &g_menu_window_text_pen);
                        g_menu_text_palette_offset = layout->columns.text_colors[column][index];
                        if (g_thread_contexts[g_thread_current_id].function_parameter_4
                            && (g_event_work->ability_list.flags[index] & MENU_ABILITY_FLAG_REFLECTABLE)) {
                            menu_text_set_origin(layout->columns.x[column] + 0x50, 0);
                            text_render_entry_to_image(
                                TEXT_ID_ABILITY_REFLECTABLE_MARKER, buffer, &g_menu_window_text_pen);
                        }
                    } else if (layout->columns.mode[column] == MENU_TEXT_COLUMN_NUMBER) {
                        text_draw_number(layout->columns.text_ids[column][index], 2, buffer, &g_menu_window_text_pen);
                    } else if (layout->columns.mode[column] == MENU_TEXT_COLUMN_NUMBER_GLYPHS) {
                        if ((column == 2 || (column == 1 && layout->columns.mode[2] == MENU_TEXT_COLUMN_HIDDEN))
                            && layout->columns.text_ids[column][index] >= 0
                            && layout->columns.text_ids[column][index] < 2
                            && (g_event_work->ability_list.skill_ct[index] == 0xFF
                                || g_event_work->ability_list.skill_ct[index] == 0)) {
                            g_menu_window_text_pen.rect.y += 2;
                            text_draw_charge_time_now(buffer, &g_menu_window_text_pen);
                        } else {
                            value = layout->columns.text_ids[column][index];
                            if (value & 0x7FF) {
                                if ((value & 0x7FF) >= 100) {
                                    g_menu_text_palette_offset = 0;
                                    g_menu_window_text_pen.rect.x += 3;
                                    text_render_entry_to_image(TEXT_ID_INFINITY, buffer, &g_menu_window_text_pen);
                                } else {
                                    text_draw_large_number_glyphs(value, 2, buffer, &g_menu_window_text_pen);
                                }
                            }
                        }
                    }
                }

                g_menu_text_palette_offset = 0;
                g_menu_window_text_pen.color = 0;
                LoadImage(&image_rect, (u32*)buffer);

                clear.h = 2;
                clear.x = image_rect.x;
                clear.y = ((image_rect.y - 2) & 0xFF) + (image_rect.y & 0xFF00);
                clear.w = image_rect.w;
                ClearImage(&clear, 0, 0, 0);
            }
        }

        thread_yield();

        if (i == 0) {
            /* Derive the blink CLUTs from the saved CLUT 0: CLUT 1 repeats colors 0..3 in 4..7,
             * CLUT 2 blacks out 4..7, CLUT 3 is a plain copy and CLUT 4 repeats 0..7 in 8..15. */
            for (column = 0; column < 16; column++) {
                saved_clut[1][column] = saved_clut[0][column];
                saved_clut[2][column] = saved_clut[0][column];
                saved_clut[3][column] = saved_clut[0][column];
                saved_clut[4][column] = saved_clut[0][column];
                if (column >= 4 && column < 8) {
                    saved_clut[2][column] = 0x8000;
                    saved_clut[1][column] = saved_clut[0][column - 4];
                } else if (column >= 8) {
                    saved_clut[4][column] = saved_clut[4][column - 8];
                }
            }
        }

        /* The outermost list blinks CLUTs 3 and 4 (24 and 6 frames of every 30). */
        if (g_menu_scrolling_list_depth == 1) {
            if (i % 30 < 24) {
                LoadImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut[3]);
            } else {
                LoadImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut[4]);
            }
        }

        if (redraw_pending) {
            menu_free_memory(buffer);
            redraw_pending = 0;
        }

        if (scroll_delta == 0 && menu_can_accept_input()) {
            buffer = ability_list_update_page_scroll(entry, &row_offset, &ring, &cursor, &window.source);
            redraw_pending = (s32)buffer;
            ClearImage(&clear, 0, 0, 0);
        }

        entry->selected_index = cursor + row_offset;
        layout->row_offset = row_offset;

        if (menu_poll_thread_close(&g_script_event_input)) {
            break;
        }

        menu_select_icon_cluts(&page->icons.base);
        menu_select_icon_sprite_clut(page->icons.icons[0]);
        menu_select_icon_sprite_clut(page->icons.icons[1]);
        menu_select_icon_sprite_clut(page->icons.icons[2]);
        if (thread_is_previous_running() || g_menu_input_lock_mode == 1) {
            frame->clut = getClut(976, 509);
        } else {
            frame->clut = getClut(960, 511);
        }
        menu_update_icon_cursor_sprites(entry, &page->icons.base, i, cursor);

        if (layout->columns.hidden_rows != 0 && !thread_is_previous_running()) {
            if (row_offset != 0) {
                gfx_draw_or_append_gpu_primitive(&page->arrows[0]);
                gfx_draw_or_append_gpu_primitive(&page->arrow_marks[0]);
            }
            if (row_offset != layout->columns.hidden_rows) {
                gfx_draw_or_append_gpu_primitive(&page->arrows[1]);
                gfx_draw_or_append_gpu_primitive(&page->arrow_marks[1]);
            }
            /* The thumb travels between the two arrows in proportion to the selected index. */
            span = page->arrows[1].y0;
            top = page->arrows[0].y0 + page->arrows[0].h;
            span -= top;
            page->thumb.x0 = page->arrows[0].x0;
            page->thumb.y0
                = top + span * entry->selected_index / (layout->columns.row_count + layout->columns.hidden_rows) - 2;
            gfx_draw_or_append_gpu_primitive(&page->thumb);
        }

        if (g_menu_scrolling_list_depth < 2 && scroll_delta == 0) {
            menu_handle_confirm_input(entry, cursor);
        }
        menu_handle_cancel_input(entry);

        /* Advance the scroll: at speed 1 only on even repeat counts, with the fast step
         * once the hold passes the acceleration delay. */
        if ((g_script_event_speed == 1 && !(script_get_event_initial_repeat_counter() & 1))
            || g_script_event_speed == 2) {
            if (hold_time < g_menu_scroll_accel_delay) {
                step = g_menu_scroll_slow_step;
            } else {
                step = g_menu_scroll_fast_step;
            }
            scroll_accum += scroll_delta * (step << 1);
        }
        hold_time += g_script_event_speed;

        /* A row scroll ends after 16 pixels; a held Up or Down repeats once the initial
         * repeat delay has passed. */
        if (scroll_accum <= -16 || scroll_accum >= 16) {
            ring += scroll_delta;
            row_offset += scroll_delta;
            repeat = script_get_event_initial_repeat_counter();
            scroll_accum = 0;
            scroll_delta = 0;
            if (repeat >= g_input_repeat_initial_delay / g_script_event_speed) {
                g_script_event_input |= g_script_event_current_input & (PSX_PAD_UP | PSX_PAD_DOWN);
            }
            menu_free_memory(buffer);
            row_buffer_live = 0;
        }

        /* The frame samples the text ring from two pixels above the top row, offset by the
         * scroll. */
        frame->v0 = (ring * 16 + scroll_accum - 2) & 0x7F;
        /* The window zooms open over its first 12 frames. */
        if (i * g_script_event_speed < 12) {
            gfx_set_image_primitive_layout(&page->frame, &entry->vram_origin, &entry->window, &window);
            menu_zoom_sprite(entry, frame, i * g_script_event_speed);
        }

        /* The cursor sprites move to column 1 while the toggle selects it. */
        if (layout->columns.mode[1] == MENU_TEXT_COLUMN_TEXT && toggle == 1) {
            /* The bytes require entry->context reloaded for each sprite. */
            menu_text_layout_t* columns = entry->context;

            page->icons.base.sprites[1].x0 += columns->x[1];
            columns = entry->context;
            page->icons.base.sprites[2].x0 += columns->x[1];
        }

        page->icons.base.sprites[1].y0 += 4;
        page->icons.base.sprites[2].y0 += 4;

        if (entry->header_id >= MENU_ICON_HEADER_ABILITY_TURN_REFLECT) {
            gfx_draw_or_append_gpu_primitive(page->icons.icons[0]);
            gfx_draw_or_append_gpu_primitive(page->icons.icons[1]);
            if (g_thread_contexts[g_thread_current_id].function_parameter_4) {
                gfx_draw_or_append_gpu_primitive(page->icons.icons[2]);
            }
        }
        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[3]);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[1]);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[2]);
        gfx_draw_or_append_gpu_primitive(&page->icon_mode);
        gfx_draw_or_append_gpu_primitive(frame);
        gfx_draw_or_append_gpu_primitive(&page->text_mode);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.draw_mode);
        gfx_draw_or_append_gpu_primitive(&page->icons.base.sprites[0]);
        gfx_draw_or_append_gpu_primitive(&page->icons);

        i++;
    }

    if (g_menu_scrolling_list_depth != 2) {
        LoadImage(&g_menu_ability_list_clut_rect, (u32*)saved_clut);
    }
    if (row_buffer_live) {
        menu_free_memory(buffer);
    }

    thread_yield();
    g_menu_scrolling_list_depth--;
    /* Callers run the list as a function; a nonzero parameter 2 returns to them
     * instead of exiting the thread. */
    if (!thread_current_get_parameter_2()) {

        thread_current_exit();
    }
}
