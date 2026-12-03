/* Show one battle unit's jobs and abilities until the player closes the
 * screen, withholding menu input while its transition or help text is active. */

#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/menu/help.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_selection.h"
#include "fft/party/ability_list.h"
#include "fft/party/job_list.h"
#include "fft/party/status_screen.h"
#include "fft/sys/sound.h"
#include "fft/text/text.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

/* The 64x4 image of 16-bit colors loaded at (256, 250): each row holds four 16-color palettes. */
/* clang-format off */
static u16 s_status_screen_menu_palette_image[4][64] = {
    {
        0x0000, 0x14c7, 0x256b, 0x3a11, 0x0000, 0x298d, 0x31cf, 0x3e32,
        0x0000, 0x08ae, 0x2150, 0x3a12, 0x0000, 0x4142, 0x39aa, 0x4231,
        0x0000, 0x1cc5, 0x2507, 0x316a, 0x39ac, 0x2d28, 0x2d49, 0x358b,
        0x3dcd, 0x20c9, 0x292a, 0x316b, 0x41ee, 0x1463, 0x3527, 0x396a,
        0x0000, 0x77de, 0x4a73, 0x296b, 0x0864, 0x296c, 0x3e10, 0x3e32,
        0x4695, 0x4274, 0x31cf, 0x3a12, 0x4ab6, 0x0864, 0x94a5, 0x8842,
        0x0000, 0x7bde, 0x6f7b, 0x6739, 0x5ad6, 0x5294, 0x4631, 0x3def,
        0x35ad, 0x2d6b, 0x294a, 0x2108, 0x18a5, 0x1442, 0x1000, 0x1cc0,
    },
    {
        0x0000, 0xf39c, 0xe739, 0xdef7, 0xd6b5, 0xce73, 0xc631, 0xbdef,
        0xb5ad, 0xad6b, 0xa529, 0x9ce7, 0x94a5, 0x8c63, 0x8421, 0x0000,
        0x0000, 0xe126, 0xd947, 0xd168, 0xc9aa, 0xc5ed, 0xbe2f, 0xba72,
        0xb6d5, 0xba71, 0xbe0d, 0xc5aa, 0xcd89, 0xd168, 0xd947, 0xe126,
        0x0000, 0x94b4, 0x94d5, 0x9cf6, 0xa4f7, 0xad19, 0xbd5a, 0xd19b,
        0xe5dd, 0xcd7b, 0xb51a, 0xacf9, 0xa8f7, 0xa0d6, 0x98b5, 0x94b4,
        0x0000, 0x10a5, 0x77bd, 0x2928, 0x39ac, 0x4e2f, 0x62f6, 0x18ee,
        0x10d2, 0x1516, 0x157c, 0x0cec, 0x1174, 0x19f7, 0x227a, 0x3b3c,
    },
    {
        0x0000, 0x1508, 0x77ff, 0x3a10, 0x42b5, 0x4739, 0x5bde, 0x18ee,
        0x10d2, 0x1516, 0x157c, 0x0cec, 0x1174, 0x19f7, 0x227a, 0x3b3c,
        0x0000, 0x10a5, 0x5251, 0x2928, 0x3169, 0x39ab, 0x45ed, 0x10d2,
        0x10d2, 0x1516, 0x157c, 0x10a5, 0x1d07, 0x2d6a, 0x39cd, 0x4a30,
        0x0000, 0x0c84, 0x8000, 0x0000, 0x1191, 0x1619, 0x1eb9, 0x2615,
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x94c8, 0x992c,
        0x0000, 0x0c84, 0x8000, 0x0000, 0x35aa, 0x4a0c, 0x4291, 0x2615,
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x90c9, 0x992c,
    },
    {
        0x0000, 0x9084, 0xa94a, 0xc210, 0xdef7, 0xeb5a, 0xf7bd, 0x3149,
        0x45ee, 0x5eb4, 0x7379, 0x0cec, 0x1174, 0x19f7, 0x227a, 0x3b3c,
        0x0000, 0xbf7f, 0x8f3d, 0x8edb, 0x8a99, 0x8a57, 0x8615, 0x85d3,
        0x8591, 0x814f, 0x810d, 0x80ca, 0x8087, 0x8044, 0x8022, 0x8001,
        0x0000, 0x9084, 0xa94a, 0xc210, 0xdef7, 0xeb5a, 0xf7bd, 0x3149,
        0x45ee, 0x5eb4, 0x7379, 0x0cec, 0x1174, 0x19f7, 0x227a, 0x3b3c,
        0x1d29, 0x296b, 0x214a, 0x1908, 0x14e7, 0x14c6, 0x0c84, 0x14c5,
        0x1907, 0x2149, 0x318b, 0x3dcd, 0x35ac, 0x296a, 0x2128, 0x14e6,
    },
};
/* clang-format on */
static s8 s_status_screen_active_page = 0; /* menu_job_list_step_e; each page's function returns the next one */
extern u8 g_status_screen_initialized;
extern u8 g_status_screen_previous_event_mode;
static status_screen_gfx_context_t s_status_screen_gfx_contexts[2]; /* STATUS_SCREEN_GFX_CONTEXT_COUNT */

/* Upload the menu glyph sheet and palette image, copy two window-frame palettes into VRAM row 254
 * (each also as a 12-color copy from color 4, with color 4 cleared), and clear the menu
 * selections. */
static void init_graphics(void) {
    RECT rect;
    palette_t palette;

    setRECT(&rect, 256, 0, 64, 48);
    gfx_load_image_and_wait(&rect, g_menu_glyph_sheet->pixels);

    setRECT(&rect, 256, 250, 64, 4);
    gfx_load_image_and_wait(&rect, s_status_screen_menu_palette_image);

    setRECT(&rect, 960, 496, 16, 1);
    gfx_store_image_and_wait(&rect, palette);

    palette[4].red = palette[4].green = palette[4].blue = palette[4].semi_transparent = 0;
    setRECT(&rect, 288, 254, 16, 1);
    gfx_load_image_and_wait(&rect, palette);

    setRECT(&rect, 256, 254, 12, 1);
    gfx_load_image_and_wait(&rect, &palette[4]);

    setRECT(&rect, 960, 500, 16, 1);
    gfx_store_image_and_wait(&rect, palette);

    palette[4].red = palette[4].green = palette[4].blue = palette[4].semi_transparent = 0;
    setRECT(&rect, 304, 254, 16, 1);
    gfx_load_image_and_wait(&rect, palette);

    setRECT(&rect, 272, 254, 12, 1);
    gfx_load_image_and_wait(&rect, &palette[4]);

    menu_selection_clear_values();
    g_text_selection_id = 0;
}

/* Per-frame JOBSTTS entry for battle unit `unit`, returning the ordering table to draw, or
 * 0 once the screen closes.
 *
 * The first call sizes the primitive pools (the screen draws only textured quads, draw
 * moves and draw areas), builds both graphics contexts, loads the menu images and copies
 * the unit's job data. Every call then swaps contexts, updates input (SELECT opens the
 * help text, and the text section pointers come back once a message ends) and runs the
 * active page: the job page, closed by CROSS, or the ability page. */
u32* jobstts_entrypoint(s32 unit, void* unused_otag) {
    u32* result;

    if (g_status_screen_initialized == 0) {
        g_gfx_otag_length = 64;
        g_gfx_poly_ft4_capacity = 500;
        g_status_screen_gfx_draw_move_capacity = 20;
        g_status_screen_gfx_draw_area_capacity = 10;
        g_gfx_poly_f3_capacity = 0;
        g_gfx_poly_ft3_capacity = 0;
        g_gfx_poly_f4_capacity = 0;
        g_gfx_poly_g3_capacity = 0;
        g_gfx_poly_gt3_capacity = 0;
        g_gfx_poly_g4_capacity = 0;
        g_gfx_poly_gt4_capacity = 0;
        g_gfx_line_f2_capacity = 0;
        g_gfx_line_f3_capacity = 0;
        g_gfx_line_f4_capacity = 0;
        g_status_screen_gfx_line_g2_capacity = 0;
        g_status_screen_gfx_line_g3_capacity = 0;
        g_gfx_line_g4_capacity = 0;
        g_gfx_tile_capacity = 0;
        g_gfx_tile_1_capacity = 0;
        g_gfx_tile_8_capacity = 0;
        g_gfx_tile_16_capacity = 0;
        g_gfx_sprite_capacity = 0;
        g_gfx_sprite_8_capacity = 0;
        g_gfx_sprite_16_capacity = 0;
        status_screen_gfx_init_contexts(s_status_screen_gfx_contexts, g_gfx_otag_buffer, 0, 0, 0, g_gfx_poly_ft4_buffer,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, g_gfx_draw_move_buffer, g_gfx_draw_area_buffer);
        init_graphics();
        status_screen_init_unit_jobs(unit);
        menu_selection_clear_records();
        g_status_screen_initialized = 1;
    }
    menu_gfx_swap_context(0, -1);
    result = g_menu_gfx_context->otag;
    g_status_screen_previous_event_mode = g_menu_input_lock_mode;
    menu_input_update();
    if (g_menu_input_primary_repeat & PSX_PAD_SELECT) {
        help_start_text(3);
    }
    if (g_status_screen_previous_event_mode != 0 && g_menu_input_lock_mode == 0) {
        text_restore_section_pointers();
    }
    menu_palette_set_mode(g_menu_input_lock_mode);
    if (s_status_screen_active_page == MENU_JOB_LIST_STEP_JOBS) {
        s_status_screen_active_page = job_list_update();
        if (g_menu_input_primary_repeat & PSX_PAD_CROSS) {
            result = 0;
            g_sound_queued_effect_id = SOUND_SFX_CANCEL;
            g_status_screen_initialized = 0;
        }
    } else if (s_status_screen_active_page == MENU_JOB_LIST_STEP_ABILITIES) {
        s_status_screen_active_page = ability_list_update();
    } else {
        result = 0;
        g_sound_queued_effect_id = SOUND_SFX_CANCEL;
        g_status_screen_initialized = 0;
    }
    if (g_sound_queued_effect_id != SOUND_SFX_NONE) {
        sound_play_sfx(g_sound_queued_effect_id);
        g_sound_queued_effect_id = SOUND_SFX_NONE;
    }
    return result;
}
