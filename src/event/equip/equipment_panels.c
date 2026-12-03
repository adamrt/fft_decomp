/* Equipment and ability panel threads. */

#include "fft/game/item.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_text.h"
#include "fft/party/equipment.h"
#include "fft/party/item_list.h"
#include "fft/party/status_screen.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/sys/memory.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "psx/libgpu.h"
#include "psx/types.h"

/* RECT[1] (right panel) of g_unit_panel_equipment_origins. Kept as its own symbol: spelling it as an element lets
 * GCC derive the table base from this address and changes unit_panel_ability_thread. */
extern RECT g_equipment_right_panel_frame_rect;
static unit_panel_buffer_t s_unit_panel_frames_b[2];

/* Equipment panel thread (task THREAD_TASK_STATUS_PANEL): lists the five equipped item
 * names and draws their icons in a double-buffered unit_panel_buffer_t frame.
 *
 * The sprite sheet layout (0-3) comes from the two mode flags; the text image
 * is rebuilt on the first frame or on request. The frame offset goes through
 * the `area` local: the target reads it back through that register inside the
 * line loop but folds the tile y read to the absolute address. */
void unit_panel_equipment_thread(void) {
    u8* text;
    s32 u;
    unit_panel_buffer_t* base;
    menu_status_panel_slot_state_t* state;
    RECT* upload;
    RECT* area;
    unit_panel_thread_t* thread;
    unit_panel_buffer_t* screen;
    s32 frame;
    s32 mode;
    s32 color_bits;
    s16 id;
    s32 i;
    s32 item_id;

    thread_current_set_task(THREAD_TASK_STATUS_PANEL);
    thread = (unit_panel_thread_t*)g_threads[g_thread_current_id].function_parameter_1;
    g_menu_input_controller = script_get_controller_input_pointer(0);
    if (g_thread_current_id == EQUIPMENT_THREAD_SLOT_EQUIPMENT_LIST) {
        text = g_unit_panel_text_image_a;
        screen = g_unit_panel_equipment_frames;
        state = &g_unit_panel_selected_unit_fields.state;
        base = g_unit_panel_equipment_frames;
        upload = &g_unit_panel_text_upload_rect_a;
        u = 0;
    } else {
        text = g_unit_panel_text_image_b;
        screen = s_unit_panel_frames_b;
        state = &g_item_preview_stat_detail.state;
        upload = &g_unit_panel_text_upload_rect_b;
        base = s_unit_panel_frames_b;
        u = 0x50;
    }

    area = g_unit_panel_equipment_origins;
    unit_panel_init_numeric_frame(area, &screen->numeric_frame);
    unit_panel_init_primitives(&screen->frame);
    menu_init_scaled_draw_area_packets(&screen->portrait);
    screen->frame.tiles[0].x0 += area->x;
    screen->frame.tiles[0].y0 += area->y;
    for (i = 0; i < 4; i++) {
        screen->frame.lines[i].x0 += area->x;
        screen->frame.lines[i].y0 += area->y;
        screen->frame.lines[i].x1 += area->x;
        screen->frame.lines[i].y1 += area->y;
    }

    menu_init_sprite_array(&screen->frame.sprites[0], 12, getClut(960, 501));
    menu_init_sprite_array(&screen->frame.sprites[12], 7, MENU_CLUT_NORMAL);
    screen->frame.sprites[0].clut = getClut(960, 498);
    screen->frame.sprites[1].clut = getClut(960, 498);
    mem_copy_bytes_nonempty(&screen[1], screen, sizeof(unit_panel_buffer_t));

    frame = 0;
    for (;;) {
        screen = &base[frame & 1];

        mode = state->two_hands != 0 ? 2 : 0;
        if (state->generic_monster != 0) {
            mode++;
        }
        for (i = 0; i < 19; i++) {
            if (mode == 0) {
                gfx_set_image_primitive_layout(&screen->frame.sprites[i], &g_unit_panel_texture_origin,
                    g_unit_panel_equipment_origins, g_unit_panel_label_layouts_mode0 + i);
            }
            if (mode == 1) {
                gfx_set_image_primitive_layout(&screen->frame.sprites[i], &g_unit_panel_texture_origin,
                    g_unit_panel_equipment_origins, g_unit_panel_label_layouts_mode1 + i);
            }
            if (mode == 2) {
                gfx_set_image_primitive_layout(&screen->frame.sprites[i], &g_unit_panel_texture_origin,
                    g_unit_panel_equipment_origins, g_unit_panel_label_layouts_mode2 + i);
            }
            if (mode == 3) {
                gfx_set_image_primitive_layout(&screen->frame.sprites[i], &g_unit_panel_texture_origin,
                    g_unit_panel_equipment_origins, g_unit_panel_label_layouts_mode3 + i);
            }
        }

        if (frame == 0 || thread->redraw_request == 1) {
            mem_zero_words(text, 0xc80);
            g_menu_window_text_pen.stride = 80;
            menu_text_set_origin(0, 0);
            for (i = 0; i < 5; i++) {
                if ((state->equipment[i] & ITEM_ID_MASK) != ITEM_ID_NONE) {
                    /* The entry's top two bits pick the name's text palette. */
                    color_bits = state->equipment[i] & 0xc000;
                    g_menu_text_palette_offset = color_bits >> 12;
                    item_id = state->equipment[i] & ITEM_ID_MASK;
                    text_render_entry_to_image(item_id | TEXT_ID_ITEM_NAME_BASE, text, &g_menu_window_text_pen);
                }
                g_menu_window_text_pen.rect.y += 16;
            }
            LoadImage(upload, (u32*)text);
            thread->redraw_request = 0;
        }

        screen->frame.sprites[12].u0 = u;
        screen->frame.sprites[13].u0 = u;
        menu_init_sprite_array(&screen->frame.sprites[19], 5, getClut(960, 499));
        for (i = 0; i < 5; i++) {
            gfx_set_image_primitive_layout(&screen->frame.sprites[19 + i], &g_unit_panel_item_icon_texture_origin,
                g_unit_panel_equipment_origins, g_unit_panel_item_icon_layouts + i);
            /* Read unsigned: the target extends the id only where it is passed on. */
            id = state->equipment[i];
            if ((id & ITEM_ID_MASK) != ITEM_ID_NONE) {
                item_set_icon_sprite(&screen->frame.sprites[19 + i], id);
            } else {
                /* Offset from sprites[i]: indexing sprites[19 + i] changes the addressing. */
                (&screen->frame.sprites[i])[19].x0 = 0;
            }
        }

        /* Repeats the two stores above; nothing in between touches sprites 12 and 13. */
        screen->frame.sprites[12].u0 = u;
        screen->frame.sprites[13].u0 = u;

        screen->draw_offsets[0].position.x = thread->position.x - 128;
        g_gfx_draw_offset_y = g_gfx_screen_polarity * 0xf0 != 0xf0 ? 0xf0 : 0;
        screen->draw_offsets[0].position.y = thread->position.y + g_gfx_draw_offset_y;
        SetDrawOffset(&screen->draw_offsets[0].packet, (u16*)&screen->draw_offsets[0].position);
        screen->draw_offsets[1].position.x = -128;
        screen->draw_offsets[1].position.y = g_gfx_draw_offset_y;
        SetDrawOffset(&screen->draw_offsets[1].packet, (u16*)&screen->draw_offsets[1].position);
        menu_build_scaled_draw_area_packets(&screen->portrait, &g_unit_panel_equipment_frame_rects[1], frame,
            g_gfx_screen_polarity * 0xf0, &thread->position);
        unit_panel_set_colors(&screen->frame, thread);
        unit_panel_set_numeric_frame_colors(&screen->numeric_frame, thread);

        gfx_draw_or_append_gpu_primitive(&screen->portrait.areas[1]);
        gfx_draw_or_append_gpu_primitive(&screen->draw_offsets[1]);
        gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[0]);
        for (i = 2; i < 7; i++) {
            gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[i]);
        }
        for (i = 14; i < 19; i++) {
            gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&screen->frame.frame_draw_mode);
        gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[12]);
        gfx_draw_or_append_gpu_primitive(&screen->frame.text_draw_mode);
        for (i = 0; i < 5; i++) {
            gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[19 + i]);
        }
        gfx_draw_or_append_gpu_primitive(&screen->frame.image_draw_mode);
        gfx_draw_or_append_gpu_primitive(&screen->frame.tiles[0]);
        for (i = 0; i < 4; i++) {
            gfx_draw_or_append_gpu_primitive(&screen->frame.lines[i]);
        }
        unit_panel_submit_numeric_frame(&screen->numeric_frame);
        gfx_draw_or_append_gpu_primitive(&screen->draw_offsets[0]);
        gfx_draw_or_append_gpu_primitive(&screen->portrait);

        thread_yield();
        if (thread_current_get_parameter_3() != 0) {
            break;
        }
        frame++;
    }
    thread_yield();
    thread_current_exit();
}

/* Two-column ability panel thread (task THREAD_TASK_STATUS_PANEL).
 * In EQUIPMENT_THREAD_SLOT_EQUIPMENT_LIST it draws the selected unit's abilities into the first
 * frame pair; in any other slot it draws g_item_preview_stat_detail into the second. The rows
 * name the two skillsets, then the reaction, support and movement abilities; a generic monster's
 * five rows name its abilities. Uses the same double-buffered unit_panel_buffer_t
 * frame as unit_panel_equipment_thread. */
void unit_panel_ability_thread(void) {
    unit_panel_thread_t offset;
    s32 u;
    unit_panel_buffer_t* base;
    RECT* upload;
    unit_panel_thread_t* thread;
    u8* text;
    unit_panel_buffer_t* screen;
    menu_status_panel_slot_state_t* state;
    s32 frame;
    s32 i;
    s32 id;

    thread_current_set_task(THREAD_TASK_STATUS_PANEL);
    thread = (unit_panel_thread_t*)g_threads[g_thread_current_id].function_parameter_1;
    g_menu_input_controller = script_get_controller_input_pointer(0);
    if (g_thread_current_id == EQUIPMENT_THREAD_SLOT_EQUIPMENT_LIST) {
        text = g_unit_panel_text_image_a;
        screen = g_unit_panel_equipment_frames;
        state = &g_unit_panel_selected_unit_fields.state;
        base = g_unit_panel_equipment_frames;
        upload = &g_unit_panel_text_upload_rect_a;
        u = 0;
    } else {
        text = g_unit_panel_text_image_b;
        screen = s_unit_panel_frames_b;
        state = &g_item_preview_stat_detail.state;
        upload = &g_unit_panel_text_upload_rect_b;
        base = s_unit_panel_frames_b;
        u = 0x50;
    }

    unit_panel_init_numeric_frame(&g_equipment_right_panel_frame_rect, &screen->numeric_frame);
    unit_panel_init_primitives(&screen->frame);
    menu_init_scaled_draw_area_packets(&screen->portrait);
    /* The tile/line fixups must read g_unit_panel_equipment_origins as an array
     * element: a cast of a u8[] view folds the loop's y reads to absolute
     * addresses instead of the target's pointer-relative loads. */
    screen->frame.tiles[1].x0 += g_unit_panel_equipment_origins[0].x;
    screen->frame.tiles[1].y0 += g_unit_panel_equipment_origins[0].y;
    for (i = 4; i < 8; i++) {
        screen->frame.lines[i].x0 += g_unit_panel_equipment_origins[0].x;
        screen->frame.lines[i].y0 += g_unit_panel_equipment_origins[0].y;
        screen->frame.lines[i].x1 += g_unit_panel_equipment_origins[0].x;
        screen->frame.lines[i].y1 += g_unit_panel_equipment_origins[0].y;
    }

    menu_init_sprite_array(&screen->frame.sprites[0], 12, getClut(960, 501));
    menu_init_sprite_array(&screen->frame.sprites[12], 7, MENU_CLUT_NORMAL);
    screen->frame.sprites[0].clut = getClut(960, 498);
    screen->frame.sprites[1].clut = getClut(960, 498);
    mem_copy_bytes_nonempty(&screen[1], screen, sizeof(unit_panel_buffer_t));

    frame = 0;
    for (;;) {
        screen = &base[frame & 1];

        if (state->generic_monster == 0) {
            for (i = 0; i < 19; i++) {
                gfx_set_image_primitive_layout(&screen->frame.sprites[i], &g_unit_panel_texture_origin,
                    g_unit_panel_equipment_origins, g_unit_panel_label_layouts_mode0 + i);
            }
        } else {
            for (i = 0; i < 19; i++) {
                gfx_set_image_primitive_layout(&screen->frame.sprites[i], &g_unit_panel_texture_origin,
                    g_unit_panel_equipment_origins, g_unit_panel_label_layouts_mode1 + i);
            }
        }

        /* A generic monster's empty ability rows move their labels 0x200 pixels left, off screen. */
        if (state->generic_monster != 0) {
            for (i = 0; i < 5; i++) {
                u16 ability = state->ability_ids[i];
                if (ability == MENU_STATUS_PANEL_LABEL_NONE || ability == 0) {
                    screen->frame.sprites[7 + i].x0 -= 512;
                }
            }
        }

        /* The explicit reset lengthens i's live range, which keeps it in $s2. */
        i = 0;
        if (frame == 0 || thread->redraw_request == 1) {
            mem_zero_words(text, 0xc80);
            g_menu_window_text_pen.stride = 80;
            menu_text_set_origin(0, 0);
            for (i = 0; i < 2; i++) {
                id = state->ability_ids[i] + TEXT_ID_SKILLSET_NAME_SOURCE_BASE;
                if (state->generic_monster != 0) {
                    id = state->ability_ids[i] + TEXT_ID_ABILITY_NAME_BASE;
                }
                if ((u16)state->ability_ids[i] == MENU_STATUS_PANEL_LABEL_NONE) {
                    g_menu_window_text_pen.rect.y += 16;
                } else {
                    text_render_entry_to_image(id, text, &g_menu_window_text_pen);
                    g_menu_window_text_pen.rect.y += 16;
                }
            }
            for (; i < 5; i++) {
                if ((u16)state->ability_ids[i] != MENU_STATUS_PANEL_LABEL_NONE) {
                    text_render_entry_to_image(
                        state->ability_ids[i] + TEXT_ID_ABILITY_NAME_BASE, text, &g_menu_window_text_pen);
                }
                g_menu_window_text_pen.rect.y += 16;
            }
            LoadImage(upload, (u32*)text);
            thread->redraw_request = 0;
        }

        screen->frame.sprites[12].u0 = u;
        screen->frame.sprites[13].u0 = u;

        screen->draw_offsets[0].position.x = thread->position.x - 243;
        g_gfx_draw_offset_y = g_gfx_screen_polarity * 0xf0 != 0xf0 ? 0xf0 : 0;
        screen->draw_offsets[0].position.y = thread->position.y + g_gfx_draw_offset_y;
        SetDrawOffset(&screen->draw_offsets[0].packet, (u16*)&screen->draw_offsets[0].position);
        screen->draw_offsets[1].position.x = -128;
        screen->draw_offsets[1].position.y = g_gfx_draw_offset_y;
        SetDrawOffset(&screen->draw_offsets[1].packet, (u16*)&screen->draw_offsets[1].position);
        offset.position.x = thread->position.x - 115;
        offset.position.y = thread->position.y;
        menu_build_scaled_draw_area_packets(&screen->portrait, &g_unit_panel_equipment_frame_rects[2], frame,
            g_gfx_screen_polarity * 0xf0, &offset.position);
        unit_panel_set_colors(&screen->frame, thread);
        unit_panel_set_numeric_frame_colors(&screen->numeric_frame, thread);

        gfx_draw_or_append_gpu_primitive(&screen->portrait.areas[1]);
        gfx_draw_or_append_gpu_primitive(&screen->draw_offsets[1]);
        gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[1]);
        for (i = 7; i < 12; i++) {
            gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&screen->frame.frame_draw_mode);
        gfx_draw_or_append_gpu_primitive(&screen->frame.sprites[13]);
        gfx_draw_or_append_gpu_primitive(&screen->frame.text_draw_mode);
        gfx_draw_or_append_gpu_primitive(&screen->frame.tiles[1]);
        for (i = 4; i < 8; i++) {
            gfx_draw_or_append_gpu_primitive(&screen->frame.lines[i]);
        }
        unit_panel_submit_numeric_frame(&screen->numeric_frame);
        gfx_draw_or_append_gpu_primitive(&screen->draw_offsets[0]);
        gfx_draw_or_append_gpu_primitive(&screen->portrait);

        thread_yield();
        if (thread_current_get_parameter_3() != 0) {
            break;
        }
        frame++;
    }
    thread_yield();
    thread_current_exit();
}
