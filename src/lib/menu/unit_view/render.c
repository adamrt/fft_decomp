/* Tile information, live unit panels and the full Status display. Their sprite
 * pages, numeric frames and sliding previews stay with the rendering threads
 * that build and refresh them. */

#include "fft/battle/action.h"
#include "fft/battle/command.h"
#include "fft/battle/result.h"
#include "fft/battle/unit_view.h"
#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/game/skillset.h"
#include "fft/game/status.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/gfx/portrait.h"
#include "fft/map/map.h"
#include "fft/map/map_palette.h"
#include "fft/map/map_unit.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/party/status_screen.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/sys/memory.h"
#include "fft/sys/retail.h"
#include "fft/sys/sound.h"
#include "fft/sys/system.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/pad.h"
#include "psx/types.h"

/* The four vertex colors build_height_pieces applies (s_unit_view_quad_colors); the leading 32-bit value is
 * untyped. Provisional. */
typedef struct menu_quad_colors {
    u32 _unused_00;
    CVECTOR vertex[4]; /* 0x04; one color per POLY_GT4 corner */
} menu_quad_colors_t;
typedef char menu_quad_colors_size_must_be_20[sizeof(menu_quad_colors_t) == 20 ? 1 : -1];

/* One of the two 0x144-byte packet pages of the display (g_unit_view_height_display_pages): five Gouraud textured
 * quads, two sprites and the two draw-mode packets that select their texture windows. Provisional. */
typedef struct menu_quad_page {
    POLY_GT4 quads[5]; /* 0x000 */
    SPRT sprites[2];   /* 0x104 */
    DR_MODE modes[2];  /* 0x12c */
} menu_quad_page_t;
typedef char menu_quad_page_size_must_be_324[sizeof(menu_quad_page_t) == 324 ? 1 : -1];

extern menu_quad_page_t g_unit_view_height_display_pages[2];

static s32 build_height_pieces(s32 group, POLY_GT4* poly);

extern const u8 g_status_display_image_ids[STATUS_COUNT];

/* Target preview copies only generic_monster and the reaction ability here. */
extern unit_panel_record_t g_unit_panel_comparison_unit_fields;

/* One 0x100-byte slot holding a panel's numeric frame. */
typedef struct menu_numeric_frame_slot {
    unit_panel_numeric_frame_t primitives; /* 0x00 */
    u8 _padding_ec[0x14];                  /* preserves the 0x100-byte allocation stride */
} menu_numeric_frame_slot_t;
typedef char menu_numeric_frame_slot_size_must_be_256[(sizeof(menu_numeric_frame_slot_t) == 256) ? 1 : -1];

/* A stats panel's two draw offsets (stats_panel_thread). */
typedef struct menu_unit_status_offsets {
    menu_status_panel_draw_offset_t a; /* 0x00 */
    menu_status_panel_draw_offset_t b; /* 0x10 */
} menu_unit_status_offsets_t;

/* The mode argument of stats_panel_thread, the one thread body of the four unit stats panels: which panel
 * the thread draws; each value has one caller. The panel slides in, redraws each frame and slides out on the stop
 * request. */
typedef enum unit_stats_panel {
    UNIT_STATS_PANEL_HOVERED_UNIT = 0,  /* unit_view_hovered_stats_thread */
    UNIT_STATS_PANEL_ATTACK_CASTER = 1, /* unit_view_attack_caster_stats_thread */
    UNIT_STATS_PANEL_ATTACK_TARGET = 2, /* unit_view_attack_target_stats_thread; shows the reaction ability name */
    UNIT_STATS_PANEL_RIGHT_UNIT = 3     /* unit_view_right_stats_thread */
} unit_stats_panel_e;

/* Double-buffered 0x2ec-byte page of a unit stats panel (s_unit_view_stats_panel_pages; each mode's first page
 * comes from s_unit_view_stats_first_page_by_mode). Status-screen primitives reuse
 * portions of this storage while the attack-preview and right-unit views are inactive. */
typedef struct unit_view_stats_page {
    POLY_G4 bars[3];                          /* 0x000: HP/MP/CT gauges */
    DR_MODE draw_mode_1;                      /* 0x06c */
    DR_MODE draw_mode_0;                      /* 0x078 */
    unit_panel_numeric_frame_t numeric_frame; /* 0x084 */
    POLY_FT4 quads[5];                        /* 0x170 */
    SPRT sprites[7];                          /* 0x238 */
    POLY_FT4 portrait;                        /* 0x2c4 */
} unit_view_stats_page_t;
typedef char unit_view_stats_page_size_must_be_748[sizeof(unit_view_stats_page_t) == 748 ? 1 : -1];

/* Double-buffered 0xf0-byte frame of the unit summary panel. Provisional. */
typedef struct unit_view_summary_frame {
    SPRT sprites[7];                           /* 0x00: [0] name/job, [1]-[3] numbers, [6] zodiac */
    DR_MODE draw_mode_0;                       /* 0x8c */
    DR_MODE draw_mode_1;                       /* 0x98 */
    unit_panel_numeric_frame_t* numeric_frame; /* 0xa4 */
    DR_OFFSET draw_offset_a;                   /* 0xa8 */
    DR_OFFSET draw_offset_b;                   /* 0xb4 */
    point16_t offset_a;                        /* 0xc0 */
    point16_t offset_b;                        /* 0xc4 */
    POLY_FT4 portrait;                         /* 0xc8 */
} unit_view_summary_frame_t;

static struct action_data* s_unit_view_preview_target_action;
static unit_view_stats_page_t s_unit_view_stats_panel_pages[8];

/* unit summary */
extern menu_unit_number_images_t g_unit_view_summary_digit_images;
extern menu_numeric_frame_slot_t g_unit_view_summary_numeric_frames[];

static s32 build_action_preview(POLY_FT4* unused_primitive, const point16_t* unused_base_load,
    const RECT* unused_base_screen, image_layout_t* unused_parameters);

extern point16_t g_gfx_item_icon_image_location;
extern s16 g_gfx_item_icon_clut_base_x;
extern s16 g_gfx_item_icon_clut_base_y;

/* Double-buffered 0x2d0-byte frame of the Status screen panel (g_status_screen_frames). The first 0x2a4
 * bytes hold the common unit_panel_frame_t (draw modes, sprites, tiles and lines),
 * and the trailing draw-area pair follows menu_panel_frame_t. */
typedef struct status_screen_frame {
    unit_panel_frame_t frame;                  /* 0x000 */
    unit_panel_numeric_frame_t* numeric_frame; /* 0x2a4 */
    scaled_draw_area_pair_t draw_areas;        /* 0x2a8 */
} status_screen_frame_t;
typedef char status_screen_frame_size_must_be_720[sizeof(status_screen_frame_t) == 720 ? 1 : -1];

/* The Status screen's numeric side panel draws its fifteen numbers into three images once, then the frame and
 * eighteen sprites every frame. This is its double-buffered 0x1ac-byte record
 * (g_status_screen_numbers_panel_records). */
typedef struct status_screen_numbers_record {
    DR_MODE mode0; /* 0x000 */
    DR_MODE mode1; /* 0x00c */
    /* 0x018; menu_init_scaled_draw_area_packets */
    scaled_draw_area_pair_t draw_areas;
    SPRT sprites[18];                          /* 0x040 */
    unit_panel_numeric_frame_t* numeric_frame; /* 0x1a8 */
} status_screen_numbers_record_t;
typedef char status_screen_numbers_record_size_must_be_428[sizeof(status_screen_numbers_record_t) == 428 ? 1 : -1];

/* Status uses two alternate views of the stats-page storage: its numeric
 * records begin at page 2, and its frame records begin at page 5. */
extern status_screen_frame_t g_status_screen_frames[2];
extern unit_panel_numeric_frame_t g_status_screen_numeric_frame;
extern status_screen_numbers_record_t g_status_screen_numbers_panel_records[2];
extern menu_numeric_frame_slot_t g_status_screen_numbers_frames[];

/* Seven-byte panel-line layouts: color followed by endpoint offsets. */
typedef enum menu_status_screen_line_layout_offset {
    MENU_STATUS_SCREEN_LINE_R = 0,
    MENU_STATUS_SCREEN_LINE_G = 1,
    MENU_STATUS_SCREEN_LINE_B = 2,
    MENU_STATUS_SCREEN_LINE_X0 = 3,
    MENU_STATUS_SCREEN_LINE_Y0 = 4,
    MENU_STATUS_SCREEN_LINE_X1 = 5,
    MENU_STATUS_SCREEN_LINE_Y1 = 6,
    MENU_STATUS_SCREEN_LINE_SIZE = 7
} menu_status_screen_line_layout_offset_e;

// clang-format off
/* Steps 1 to 11 are read; symmetric, 0 at both ends. */
static s16 s_unit_view_stats_bounce_offsets[13] = {
    0, -72, -108, -126, -135, -139, -144, -139, -135, -126, -108, -72, 0,
};
static u16 s_unit_view_stats_bounce_step = 0;
/* Nonzero while effects hide the tile's depth number. */
u16 g_unit_view_depth_display_suppressed = 0;
static u16 s_unit_view_hovered_stats_frame_count = 0;
/* The selected-tile panel describing the tile under the cursor. */
static RECT s_unit_view_tile_info_image_location = { 140, 24, 39, 22 };
static image_layout_t s_unit_view_tile_info_image_params[2] = {
    { { -1, -1, 24, 16 }, 207, 29 },
    { { 0, 218, 20, 10 }, 202, 33 },
};
/* Height readout pieces: source rectangles and offsets from the display origin. */
static image_layout_t s_unit_view_quad_pieces[204] = {
    { { 204, 88, 13, 23 }, 0, 0 }, { { 168, 88, 16, 32 }, -17, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 168, 88, 16, 32 }, -32, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 10, 32 }, -13, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 10, 32 }, -27, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 10, 88, 20, 32 }, -19, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 10, 88, 20, 32 }, -34, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 30, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 30, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 48, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 48, 88, 17, 32 }, -32, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 67, 88, 17, 32 }, -18, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 67, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 87, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 87, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 107, 88, 17, 32 }, -19, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 107, 88, 17, 32 }, -31, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 128, 88, 17, 32 }, -18, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 128, 88, 17, 32 }, -32, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 146, 88, 17, 32 }, -19, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 146, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -28, -1 }, { { 168, 88, 16, 32 }, -17, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -43, -1 }, { { 168, 88, 16, 32 }, -32, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -27, -1 }, { { 0, 88, 10, 32 }, -13, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -41, -1 }, { { 0, 88, 10, 32 }, -27, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -28, -1 },
    { { 10, 88, 20, 32 }, -19, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -43, -1 },
    { { 10, 88, 20, 32 }, -34, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -28, -1 }, { { 30, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -43, -1 }, { { 30, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -29, -1 }, { { 48, 88, 17, 32 }, -18, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -43, -1 }, { { 48, 88, 17, 32 }, -32, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -28, -1 },
    { { 67, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -43, -1 },
    { { 67, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -28, -1 }, { { 87, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -43, -1 }, { { 87, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -29, -1 }, { { 107, 88, 17, 32 }, -19, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -41, -1 }, { { 107, 88, 17, 32 }, -31, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -29, -1 },
    { { 128, 88, 17, 32 }, -18, -2 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 0, 88, 11, 32 }, -43, -1 },
    { { 128, 88, 17, 32 }, -32, -2 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -28, -1 }, { { 146, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 0, 88, 11, 32 }, -43, -1 }, { { 146, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -33, -1 }, { { 168, 88, 16, 32 }, -17, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -48, -1 }, { { 168, 88, 16, 32 }, -32, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -29, -1 },
    { { 0, 88, 10, 32 }, -13, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -43, -1 },
    { { 0, 88, 10, 32 }, -27, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 12, 88, 16, 31 }, -33, -1 }, { { 10, 88, 20, 32 }, -19, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 12, 88, 16, 31 }, -48, -1 }, { { 10, 88, 20, 32 }, -34, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -32, -1 }, { { 30, 88, 17, 32 }, -18, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -47, -1 }, { { 30, 88, 17, 32 }, -33, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -33, -1 },
    { { 48, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -47, -1 },
    { { 48, 88, 17, 32 }, -32, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 12, 88, 16, 31 }, -33, -1 }, { { 67, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 12, 88, 16, 31 }, -48, -1 }, { { 67, 88, 17, 32 }, -33, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -33, -1 }, { { 87, 88, 17, 32 }, -18, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -48, -1 }, { { 87, 88, 17, 32 }, -33, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -33, -1 },
    { { 107, 88, 17, 32 }, -18, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -46, -1 },
    { { 107, 88, 17, 32 }, -31, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 12, 88, 16, 31 }, -32, -1 }, { { 128, 88, 17, 32 }, -17, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 12, 88, 16, 31 }, -47, -1 }, { { 128, 88, 17, 32 }, -32, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -33, -1 }, { { 146, 88, 17, 32 }, -18, -1 },
    { { 204, 88, 13, 23 }, 0, 0 }, { { 12, 88, 16, 31 }, -48, -1 }, { { 146, 88, 17, 32 }, -33, -1 },
    { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 32, 88, 15, 32 }, -31, -1 },
    { { 168, 88, 16, 32 }, -17, -1 }, { { 204, 88, 13, 23 }, 0, 0 }, { { 32, 88, 15, 32 }, -46, -1 },
    { { 168, 88, 16, 32 }, -32, -1 }, { { 188, 88, 16, 24 }, -16, 0 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 32, 88, 15, 32 }, -28, -1 }, { { 0, 88, 10, 32 }, -13, -1 }, { { 204, 88, 13, 23 }, 0, 0 },
    { { 32, 88, 15, 32 }, -42, -1 }, { { 0, 88, 10, 32 }, -27, -1 }, { { 188, 88, 16, 24 }, -16, 0 },
};
static u8 s_unit_view_quad_group_starts[65] = {
    0, 2, 5, 7, 10, 12, 15, 17, 20, 22, 25, 27, 30, 32, 35, 37,
    40, 42, 45, 47, 50, 53, 57, 60, 64, 67, 71, 74, 78, 81, 85, 88,
    92, 95, 99, 102, 106, 109, 113, 116, 120, 123, 127, 130, 134, 137, 141, 144,
    148, 151, 155, 158, 162, 165, 169, 172, 176, 179, 183, 186, 190, 193, 197, 200,
    204,
};
static menu_quad_colors_t s_unit_view_quad_colors = { 0, { { 48, 88, 148, 0 }, { 148, 128, 88, 0 }, { 120, 148, 68, 0 }, { 48, 148, 88, 0 } } };
/* The height display origin; its width and height are unread. */
static RECT s_unit_view_quad_origin = { 356, 24, 39, 22 };
/* unit stats panels: the sprite page the stats panels draw their labels with (menu_sprite_page_t) */
static RECT s_menu_sprite_page_texture_windows[5] = {
    { 240, 0, 16, 16 },
    { 224, 176, 16, 8 },
    { 224, 200, 16, 8 },
    { 0, 0, 256, 256 },
    { 0, 0, 256, 256 },
};
static image_layout_t s_menu_sprite_page_image_params[5] = {
    { { 0, 0, 88, 16 }, -89, 41 },
    { { 0, 4, 88, 4 }, -89, 37 },
    { { 0, 0, 88, 2 }, -89, 57 },
    { { 220, 180, 4, 22 }, -93, 37 },
    { { 240, 180, 12, 22 }, -1, 37 },
};
/* Default placement for all five reaction-name sprite pieces. */
static image_layout_t s_menu_sprite_page_image_param_bases[5] = {
    { { 0, 0, 88, 16 }, -89, 41 },
    { { 0, 4, 88, 4 }, -89, 37 },
    { { 0, 0, 88, 2 }, -89, 57 },
    { { 220, 180, 4, 22 }, -93, 37 },
    { { 240, 180, 12, 22 }, -1, 37 },
};
/* Each stats panel's quads, by unit_stats_panel_e. */
static image_layout_t s_unit_view_hovered_quad_image_params[4] = {
    { { -1, -1, 40, 40 }, 78, 18 },
    { { -1, -1, 96, 16 }, 26, 0 },
    { { 48, 16, 14, 8 }, 63, 4 },
    { { 146, 32, 20, 10 }, 90, 4 },
};
/* Live caster-panel image parameters followed by their defaults. */
static image_layout_t s_menu_attack_caster_quad_image_params[2][5] = {
    {
        { { -1, -1, 40, 40 }, 78, 18 },
        { { -1, -1, 96, 16 }, 26, 0 },
        { { 168, 32, 16, 10 }, 63, 4 },
        { { 184, 32, 16, 10 }, 100, 4 },
        { { 24, 200, 12, 18 }, 114, 16 },
    },
    {
        { { -1, -1, 40, 40 }, 78, 18 },
        { { -1, -1, 96, 16 }, 26, 0 },
        { { 168, 32, 16, 10 }, 63, 4 },
        { { 184, 32, 16, 10 }, 100, 5 },
        { { 24, 200, 12, 18 }, 114, 16 },
    },
};
/* Attack-target labels and their reset values are separate three-piece layouts. */
static image_layout_t s_unit_view_target_quad_image_params[3] = {
    { { -1, -1, 40, 40 }, -32, 3 },
    { { -1, -1, 96, 16 }, -80, 42 },
    { { 147, 0, 12, 14 }, -91, 42 },
};
static image_layout_t s_unit_view_target_quad_default_image_params[3] = {
    { { -1, -1, 40, 40 }, -32, 3 },
    { { -1, -1, 96, 16 }, -80, 43 },
    { { 147, 0, 12, 14 }, -91, 42 },
};
static image_layout_t s_unit_view_right_quad_image_params[4] = {
    { { -1, -1, 40, 40 }, -32, 4 },
    { { -1, -1, 96, 16 }, -80, 38 },
    { { 48, 16, 14, 8 }, -43, 42 },
    { { 146, 32, 20, 10 }, -16, 42 },
};
static u16 s_unit_view_stats_quad_clut_pairs[4][2] = {
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
};
/* Sprite pieces of the left panels (hovered unit, attack caster) and the right panels (attack target, right unit). */
static image_layout_t s_unit_view_left_panel_sprite_image_params[7] = {
    { { 216, 202, 38, 6 }, 43, 23 },
    { { 216, 202, 38, 6 }, 43, 34 },
    { { 216, 202, 38, 6 }, 43, 45 },
    { { 168, 32, 16, 9 }, 31, 19 },
    { { 184, 32, 16, 9 }, 31, 30 },
    { { 200, 32, 16, 8 }, 31, 41 },
    { { 204, 144, 24, 10 }, -1, -3 },
};
static image_layout_t s_unit_view_right_panel_sprite_image_params[7] = {
    { { 216, 202, 38, 6 }, -67, 7 },
    { { 216, 202, 38, 6 }, -67, 18 },
    { { 216, 202, 38, 6 }, -67, 29 },
    { { 168, 32, 16, 9 }, -79, 3 },
    { { 184, 32, 16, 9 }, -79, 14 },
    { { 200, 32, 16, 8 }, -79, 25 },
    { { 204, 144, -87, 10 }, -1, -3 },
};
static u16 s_unit_view_stats_sprite_clut_pairs[7][2] = {
    { getClut(960, 507), getClut(960, 507) },
    { getClut(960, 508), getClut(960, 508) },
    { getClut(960, 509), getClut(960, 509) },
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
};
/* By team_kind. */
static image_layout_t s_unit_view_stats_icon_image_params[4] = {
    { { 0, 0, 2, 2 }, 512, 0 },
    { { 228, 144, 28, 10 }, -2, -4 },
    { { 204, 144, 24, 10 }, -1, -3 },
    { { 232, 64, 24, 8 }, 0, -4 },
};
RECT g_unit_view_hovered_stats_rect = { 140, 170, 35, 51 };
RECT g_unit_view_attack_caster_stats_rect = { 133, 170, 35, 51 };
RECT g_unit_view_attack_target_stats_rect = { 339, 170, 35, 51 };
RECT g_unit_view_right_stats_rect = { 337, 170, 35, 51 };
static menu_number_entry_t s_unit_view_hovered_stats_setup[10] = {
    { 0, 0, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].value, 3, 0 },
    { 14, 4, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 11, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].value, 3, 0 },
    { 14, 15, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 22, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].value, 3, 0 },
    { 14, 26, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 0, &g_unit_panel_selected_unit_status.list_index, 2, 1 },
    { 14, 0, &g_unit_panel_selected_unit_status.unit_count, LARGE_NUMBER_SLASH_PREFIX | 2, 1 },
    { 50, 4, &g_unit_panel_selected_unit_status.level, 2, 0 },
    { 82, 4, &g_unit_panel_selected_unit_status.experience, 2, 0 },
};
static menu_number_entry_t s_unit_view_right_stats_setup[10] = {
    { 0, 0, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].value, 3, 0 },
    { 14, 4, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 11, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].value, 3, 0 },
    { 14, 15, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 22, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].value, 3, 0 },
    { 14, 26, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 0, &g_unit_panel_comparison_unit_status.list_index, 2, 1 },
    { 14, 0, &g_unit_panel_comparison_unit_status.unit_count, LARGE_NUMBER_SLASH_PREFIX | 2, 1 },
    { 50, 4, &g_unit_panel_comparison_unit_status.level, 2, 0 },
    { 82, 4, &g_unit_panel_comparison_unit_status.experience, 2, 0 },
};
static menu_number_entry_t s_unit_view_attack_caster_stats_setup[8] = {
    { 0, 0, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].value, 3, 0 },
    { 14, 4, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 11, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].value, 3, 0 },
    { 14, 15, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 22, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].value, 3, 0 },
    { 14, 26, &g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 15, 0, &g_unit_panel_selected_unit_status.projected_display_value, MENU_DECIMAL_SIGN_MINUS | 3, 1 },
    { 46, 4, (s16*)&g_unit_panel_selected_unit_status.projected_hit_percent, SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_ALIGN_TWO_DIGITS | 3, 0 },
};
static menu_number_entry_t s_unit_view_attack_target_stats_setup[8] = {
    { 0, 0, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].value, 3, 0 },
    { 14, 4, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 11, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].value, 3, 0 },
    { 14, 15, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 0, 22, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].value, 3, 0 },
    { 14, 26, &g_unit_panel_comparison_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].max, SMALL_NUMBER_SLASH_PREFIX | 3, 0 },
    { 15, 0, &g_unit_panel_comparison_unit_status.projected_display_value, MENU_DECIMAL_SIGN_MINUS | 3, 1 },
    { 46, 4, (s16*)&g_unit_panel_comparison_unit_status.projected_hit_percent, SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_ALIGN_TWO_DIGITS | 3, 0 },
};
/* Four corners for each of the three bars. */
static CVECTOR s_unit_view_stats_gauge_colors[12] = {
    { 72, 104, 120, 0 }, { 168, 184, 112, 0 }, { 72, 104, 120, 0 }, { 168, 184, 112, 0 },
    { 128, 64, 56, 0 }, { 224, 160, 80, 0 }, { 128, 64, 56, 0 }, { 224, 160, 80, 0 },
    { 80, 104, 64, 0 }, { 176, 176, 64, 0 }, { 80, 104, 64, 0 }, { 176, 176, 64, 0 },
};
/* By unit_stats_panel_e. */
static image_layout_t* s_unit_view_stats_quad_image_params_by_mode[4] = {
    s_unit_view_hovered_quad_image_params,
    s_menu_attack_caster_quad_image_params[0],
    s_unit_view_target_quad_image_params,
    s_unit_view_right_quad_image_params,
};
static image_layout_t* s_unit_view_stats_sprite_image_params_by_mode[4] = {
    s_unit_view_left_panel_sprite_image_params,
    s_unit_view_left_panel_sprite_image_params,
    s_unit_view_right_panel_sprite_image_params,
    s_unit_view_right_panel_sprite_image_params,
};
static u8 s_unit_view_stats_first_page_by_mode[4] = { 0, 2, 4, 6 };
static RECT s_unit_view_summary_panel_rect = { 262, 170, 112, 52 };
static image_layout_t s_unit_view_summary_sprite_image_params[7] = {
    { { -1, -1, 88, 32 }, 24, 5 },
    { { -1, -1, 16, 10 }, 53, 39 },
    { { -1, -1, 16, 10 }, 92, 39 },
    { { -1, -1, 16, 10 }, 13, 5 },
    { { 24, 8, 24, 8 }, 28, 39 },
    { { 24, 16, 24, 8 }, 70, 39 },
    { { -1, -1, 24, 24 }, 3, 29 },
};
static image_layout_t s_unit_view_summary_portrait_image_params = { { 243, 73, 12, 12 }, 2, 3 };
static RECT s_status_screen_numbers_frame_rect = { 140, 82, 234, 42 };
static RECT s_status_screen_numbers_panel_texture_window = { 132, 74, 250, 58 };
static RECT s_status_screen_numbers_text_rect_a = { 438, 0, 5, 36 };
static RECT s_status_screen_numbers_text_rect_b = { 384, 144, 16, 24 };
static RECT s_status_screen_numbers_text_rect_c = { 418, 80, 25, 24 };
// clang-format on

/* Numeric-side-panel image pieces and the live values drawn into its three text images. */
static image_layout_t s_status_screen_numbers_image_params[18] = {
    { { 0, 0, 24, 8 }, 10, 6 },
    { { 0, 8, 24, 8 }, 10, 18 },
    { { 176, 144, 26, 10 }, 5, 29 },
    { { 0, 24, 48, 8 }, 60, 6 },
    { { 120, 24, 8, 8 }, 56, 18 },
    { { 128, 24, 8, 8 }, 56, 30 },
    { { 48, 24, 14, 8 }, 135, 6 },
    { { 100, 24, 16, 8 }, 161, 6 },
    { { 100, 24, 16, 8 }, 186, 6 },
    { { 100, 24, 16, 8 }, 212, 6 },
    { { 64, 0, 12, 24 }, 118, 15 },
    { { 64, 24, 12, 8 }, 152, 6 },
    { { 76, 24, 12, 8 }, 178, 6 },
    { { 88, 24, 12, 8 }, 203, 6 },
    { { 216, 0, 20, 36 }, 32, 5 },
    { { 0, 144, 64, 24 }, 64, 17 },
    { { 136, 80, 94, 24 }, 130, 17 },
    { { 80, 0, 12, 24 }, 118, 15 },
};

static menu_number_entry_t s_status_screen_numbers_entries[15] = {
    { 0, 0, &g_unit_panel_selected_unit_fields.state.move, SMALL_NUMBER_DOTS_PREFIX | 1, 0 },
    { 0, 12, &g_unit_panel_selected_unit_fields.state.jump, SMALL_NUMBER_DOTS_PREFIX | 1, 0 },
    { 0, 24, &g_unit_panel_selected_unit_fields.state.speed, SMALL_NUMBER_DOTS_PREFIX | 2, 0 },
    { 0, 0, &g_unit_panel_selected_unit_fields.state.right_weapon_power, SMALL_NUMBER_DOTS_PREFIX | 3, 0 },
    { 0, 12, &g_unit_panel_selected_unit_fields.state.left_weapon_power, SMALL_NUMBER_DOTS_PREFIX | 3, 0 },
    { 26, 0, &g_unit_panel_selected_unit_fields.state.right_weapon_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 26, 12, &g_unit_panel_selected_unit_fields.state.left_weapon_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 6, 0, &g_unit_panel_selected_unit_fields.state.physical_attack, 2, 0 },
    { 6, 12, &g_unit_panel_selected_unit_fields.state.magical_attack, 2, 0 },
    { 20, 0, &g_unit_panel_selected_unit_fields.state.physical_class_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 20, 12, &g_unit_panel_selected_unit_fields.state.magical_class_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 45, 0, &g_unit_panel_selected_unit_fields.state.physical_shield_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 45, 12, &g_unit_panel_selected_unit_fields.state.magical_shield_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 71, 0, &g_unit_panel_selected_unit_fields.state.physical_accessory_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
    { 71, 12, &g_unit_panel_selected_unit_fields.state.magical_accessory_evade,
        SMALL_NUMBER_SLASH_PREFIX_LEFT | SMALL_NUMBER_PERCENT_SUFFIX | SMALL_NUMBER_WIDEN_FOR_100 | 2, 0 },
};

/* Status-screen geometry. The sprite layouts differ in their ability-column
 * labels: two skillsets plus Reaction/Support/Movement, or monster abilities.
 * Both layouts replace their hand rows when a weapon occupies both hands. */
static RECT s_status_screen_panel_rect = { 140, 128, 234, 92 };

static RECT s_status_screen_draw_area_rect = { 132, 120, 250, 108 };

static RECT s_status_screen_equipment_text_rect = { 384, 168, 20, 80 };

static RECT s_status_screen_ability_text_rect = { 418, 0, 20, 80 };

static image_layout_t s_status_screen_skillset_sprite_layouts[19] = { { { 28, 32, 18, 10 }, 17, -3 },
    { { 0, 32, 26, 10 }, 119, -3 }, { { 0, 140, 8, 12 }, 6, 11 }, { { 8, 140, 8, 12 }, 6, 27 },
    { { 16, 140, 8, 12 }, 5, 43 }, { { 36, 140, 12, 10 }, 4, 59 }, { { 24, 140, 12, 10 }, 3, 75 },
    { { 136, 0, 12, 16 }, 126, 8 }, { { 136, 0, 12, 16 }, 126, 24 }, { { 148, 0, 12, 16 }, 126, 40 },
    { { 136, 16, 16, 16 }, 124, 56 }, { { 152, 16, 16, 16 }, 124, 72 }, { { 0, 168, 80, 80 }, 38, 9 },
    { { 136, 0, 80, 80 }, 146, 9 }, { { 0, 128, 8, 12 }, 6, 11 }, { { 8, 128, 8, 12 }, 6, 27 },
    { { 16, 128, 12, 12 }, 5, 43 }, { { 36, 128, 12, 12 }, 4, 59 }, { { 26, 128, 12, 12 }, 5, 75 } };

static image_layout_t s_status_screen_monster_sprite_layouts[19] = { { { 28, 32, 18, 10 }, 17, -3 },
    { { 0, 32, 26, 10 }, 119, -3 }, { { 0, 140, 8, 12 }, 6, 11 }, { { 8, 140, 8, 12 }, 6, 27 },
    { { 16, 140, 8, 12 }, 5, 43 }, { { 36, 140, 12, 10 }, 4, 59 }, { { 24, 140, 12, 10 }, 3, 75 },
    { { 232, 16, 16, 16 }, 124, 8 }, { { 232, 16, 16, 16 }, 124, 24 }, { { 232, 16, 16, 16 }, 124, 40 },
    { { 232, 16, 16, 16 }, 124, 56 }, { { 232, 16, 16, 16 }, -388, 72 }, { { 0, 168, 80, 80 }, 38, 9 },
    { { 136, 0, 80, 80 }, 146, 9 }, { { 0, 128, 8, 12 }, 6, 11 }, { { 8, 128, 8, 12 }, 6, 27 },
    { { 16, 128, 12, 12 }, 5, 43 }, { { 36, 128, 12, 12 }, 4, 59 }, { { 26, 128, 12, 12 }, 5, 75 } };

static image_layout_t s_status_screen_separate_hand_layouts[4] = { { { 0, 140, 8, 12 }, 6, 11 },
    { { 8, 140, 8, 12 }, 6, 27 }, { { 0, 128, 8, 12 }, 6, 11 }, { { 8, 128, 8, 12 }, 6, 27 } };

static image_layout_t s_status_screen_two_hands_layouts[4] = { { { 48, 144, 16, 16 }, 4, 15 },
    { { 8, 140, 8, 12 }, 518, 27 }, { { 48, 144, 16, 16 }, 4, 15 }, { { 8, 128, 8, 12 }, 518, 27 } };

static image_layout_t s_status_screen_item_icon_layouts[5]
    = { { { 0, 0, 16, 16 }, 18, 8 }, { { 16, 0, 16, 16 }, 18, 24 }, { { 32, 16, 16, 16 }, 18, 40 },
          { { 48, 16, 16, 16 }, 18, 56 }, { { 64, 16, 16, 16 }, 18, 72 } };

static u8 s_status_screen_line_layout[8 * MENU_STATUS_SCREEN_LINE_SIZE] = { 16, 16, 16, 16, 1, 16, 90, 32, 32, 32, 17,
    1, 17, 90, 32, 32, 32, 34, 1, 34, 90, 16, 16, 16, 35, 1, 35, 90, 16, 16, 16, 122, 1, 122, 90, 32, 32, 32, 123, 1,
    123, 90, 32, 32, 32, 140, 1, 140, 90, 16, 16, 16, 141, 1, 141, 90 };

static u16 s_status_screen_sprite_clut_pairs[19][2] = {
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 498), getClut(960, 497) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { getClut(960, 501), getClut(960, 503) },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
    { MENU_CLUT_NORMAL, MENU_CLUT_DIMMED },
};

/* Allocate text image VRAM for the sprite or textured quad and give it the normal menu CLUT, GetClut(960, 496),
 * plus clut_offset sixteens of the 16-bit CLUT value (4 is one VRAM line down). Callers pass 0 or 2; 2 carries out
 * of the x field: 16-bit CLUT value 0x7c5c is GetClut(448, 497). */
void text_alloc_image_rect(RECT* rect, s32 width, s32 height, void* packet, s32 clut_offset) {
    texture_primitive_t* primitive = packet;

    rect->w = width;
    rect->h = height;
    gfx_alloc_texture_rect(rect, primitive, (u32*)-1);
    primitive->sprt.clut = (clut_offset << 4) + MENU_CLUT_NORMAL;
}

/* Empty in BATTLE and WORLD; in BATTLE it sits between
 * text_alloc_image_rect and unit_view_tile_info_thread.
 * Nothing on the disc calls it or points at it; the name is a neutral
 * placeholder until a reference turns up. */
void menu_noop_1(void) {
}

/* Draw the selected tile height and depth while its panel thread is active. */
void unit_view_tile_info_thread(void) {
    RECT rect;
    u8 buffer[0x100];
    s32 i;
    s32 j;
    s32 frame;
    menu_quad_page_t* page;
    POLY_GT4* quad;

    g_unit_panel_hide_numeric_values = 0;
    page = &g_unit_view_height_display_pages[0];
    gfx_set_draw_mode_for_texture_page(&page->modes[0], MENU_TEXTURE_PAGE_ALLOCATED_IMAGES);
    gfx_set_draw_mode_for_texture_page(&page->modes[1], MENU_TEXTURE_PAGE_FRAME);
    for (i = 0; i < 5; i++) {
        quad = &page->quads[i];
        SetPolyGT4(quad);
        SetShadeTex(quad, 0);
        SetSemiTrans(quad, 1);
        quad->tpage = GetTPage(0, 0, 896, 288);
        quad->clut = getClut(960, 499);
    }
    menu_init_sprite_array(page->sprites, 2, getClut(960, 498));
    page->sprites[1].clut = getClut(960, 501);
    for (i = 0; i < 2; i++) {
        gfx_set_image_primitive_layout(&page->sprites[i], &g_menu_texture_origin, &s_unit_view_tile_info_image_location,
            &s_unit_view_tile_info_image_params[i]);
    }
    text_alloc_image_rect(&rect, 24, 16, &page->sprites[0], 0);
    mem_copy_bytes_nonempty(
        &g_unit_view_height_display_pages[1], &g_unit_view_height_display_pages[0], sizeof(menu_quad_page_t));

    for (frame = 0;; frame++) {
        page = &g_unit_view_height_display_pages[frame & 1];
        /* The target loads the display height signed (lh). */
        i = build_height_pieces(g_map_selected_tile_data.display_height, page->quads) - 1;
        thread_yield();
        if (thread_find_task(THREAD_TASK_DARK_SCREEN) != 0) {
            continue;
        }
        if (thread_find_task(THREAD_TASK_DARK_SCREEN_HOLD) != 0) {
            continue;
        }
        g_unit_panel_hide_numeric_values = 0;
        if (thread_current_get_parameter_3() != 0) {
            break;
        }
        for (j = i; j >= 0; j--) {
            gfx_draw_or_append_gpu_primitive(&page->quads[j]);
        }
        if (g_map_selected_tile_data.depth != 0) {
            mem_zero_words(buffer, 0x100);
            g_menu_window_text_pen.stride = 24;
            menu_text_set_origin(16, 0);
            text_draw_large_number_glyphs(g_map_selected_tile_data.depth, 1, buffer, &g_menu_window_text_pen);
            if (g_unit_view_depth_display_suppressed == 0) {
                LoadImage(&rect, buffer);
                page->sprites[0].clut = getClut(960, 498);
                gfx_draw_or_append_gpu_primitive(&page->sprites[0]);
                gfx_draw_or_append_gpu_primitive(&page->modes[0]);
                gfx_draw_or_append_gpu_primitive(&page->sprites[1]);
                gfx_draw_or_append_gpu_primitive(&page->modes[1]);
            }
        }
    }
    thread_yield();
    gfx_free_texture_rect(&rect);
    thread_current_exit();
}

/* Lay out the textured pieces of piece group `group` (the tile height readout for one
 * display_height value) as gradient quads at s_unit_view_quad_origin. Returns the number of quads
 * written. */
static s32 build_height_pieces(s32 group, POLY_GT4* poly) {
    image_layout_t* piece;
    s32 count;
    s32 i;
    menu_quad_colors_t* colors = &s_unit_view_quad_colors;

    piece = &s_unit_view_quad_pieces[s_unit_view_quad_group_starts[group]];
    count = s_unit_view_quad_group_starts[group + 1] - s_unit_view_quad_group_starts[group];
    for (i = 0; i < count; i++) {
        setXY4(poly, s_unit_view_quad_origin.x + piece->x_screen_offset,
            s_unit_view_quad_origin.y + piece->y_screen_offset,
            s_unit_view_quad_origin.x + piece->x_screen_offset + piece->source.w,
            s_unit_view_quad_origin.y + piece->y_screen_offset, s_unit_view_quad_origin.x + piece->x_screen_offset,
            s_unit_view_quad_origin.y + piece->y_screen_offset + (piece->source.h - 1),
            s_unit_view_quad_origin.x + piece->x_screen_offset + piece->source.w,
            s_unit_view_quad_origin.y + piece->y_screen_offset + (piece->source.h - 1));
        setUV4(poly, piece->source.x, piece->source.y - 120, piece->source.x + piece->source.w, piece->source.y - 120,
            piece->source.x, piece->source.y - 120 + (piece->source.h - 1), piece->source.x + piece->source.w,
            piece->source.y - 120 + (piece->source.h - 1));
        setRGB0(poly, colors->vertex[0].r, colors->vertex[0].g, colors->vertex[0].b);
        setRGB1(poly, colors->vertex[1].r, colors->vertex[1].g, colors->vertex[1].b);
        setRGB2(poly, colors->vertex[2].r, colors->vertex[2].g, colors->vertex[2].b);
        setRGB3(poly, colors->vertex[3].r, colors->vertex[3].g, colors->vertex[3].b);
        poly++;
        piece++;
    }
    return count;
}

/*
 * Build one of the two double-buffered menu sprite pages: five draw-mode
 * packets (texture window per sprite) followed by five sprites placed from
 * the parameter table, then submit them all in reverse order.
 */
static void draw_sprite_page(s32 page_index, RECT* base_screen) {
    s32 i;
    menu_sprite_page_t* page = &g_menu_scratch_buffer.sprite_pages[page_index & 1];
    SPRT* sprite;

    for (i = 0; i < 5; i++) {
        sprite = &page->sprites[i];
        menu_init_sprt(sprite);
        SetDrawMode(&page->modes[i], 1, 0, GetTPage(0, 2, 960, 256), &s_menu_sprite_page_texture_windows[i]);
        gfx_set_image_primitive_layout(
            sprite, &g_menu_texture_origin, base_screen, &s_menu_sprite_page_image_params[i]);
    }
    for (i = 4; i >= 0; i--) {
        gfx_draw_or_append_gpu_primitive(&page->sprites[i]);
        gfx_draw_or_append_gpu_primitive(&page->modes[i]);
    }
}

/* Empty in BATTLE and WORLD; in BATTLE it sits between draw_sprite_page
 * and build_action_preview. Nothing on the disc calls it or
 * points at it; the name is a neutral placeholder until a reference turns up. */
void menu_noop_2(void) {
}

/*
 * Loads the action-preview result image (HP/MP/gil/EXP/level/status/stat
 * change) and sets up the value panel for the current preview action.
 *
 * Returns the display image id, or the highest-order status image when a
 * status change accompanies a damage/stat change. The two early exits that
 * hide the panel return 2: the target jumps past the epilogue's `move v0,s1`
 * with the panel state's 2 still in $v0. An explicit `return 2;` adds a second
 * constant load, so they use a bare `return;`. The caller discards the result.
 * WORLD has no action previews: its copy is empty and leaves $v0 unset.
 */
static s32 build_action_preview(
    POLY_FT4* prim, const point16_t* base_load, const RECT* base_screen, image_layout_t* params) {
#ifdef FFT_BATTLE
    menu_number_entry_t* panel;
    s16* label_x;
    const action_display_image_rect_t* rect;
    s32 value;
    s32 image;
    s32 extra;
    s32 show_empty;
    s32 width;
    s32 x;
    u32 exp;
    u16* digits_x;
    s16* extra_label_x;
    action_data_t* action;
    u8 target_id;

    /* The caster panel's last two numbers show the projected value and hit percentage.
     * Number formats are a digit count plus an optional sign flag; kind 2 hides an entry. */
    extra = 0;
    show_empty = 0;
    panel = &s_unit_view_attack_caster_stats_setup[6];
    panel[0].x = 15;
    panel[0].kind = 1;
    panel[0].format = MENU_DECIMAL_SIGN_MINUS | 3;
    panel[0].y = 0;
    digits_x = &panel[1].x;
    *digits_x = 0x32;
    label_x = &s_menu_attack_caster_quad_image_params[0][2].x_screen_offset;
    image = 0;
    panel[1].kind = 0;
    *label_x = s_menu_attack_caster_quad_image_params[1][2].x_screen_offset;
    extra_label_x = &s_menu_attack_caster_quad_image_params[0][3].x_screen_offset;
    *extra_label_x = s_menu_attack_caster_quad_image_params[1][3].x_screen_offset;
    /* A skipped preview leaves the action null, and its accuracy is read
     * (from kernel RAM) before the null test. */
    action = s_unit_view_preview_target_action;
    g_unit_panel_selected_unit_status.projected_hit_percent = RETAIL_READS_NULL(action)->attack_accuracy;
    target_id = g_unit_panel_comparison_unit_data.battle_unit_id;
    if (target_id == 0xff || action == 0) {
        panel[0].kind = 2;
        panel[1].kind = 2;
        return;
    }
    if (action->attack_type == 0) {
        panel[0].kind = 2;
    }

    if (action->attack_type & ACTION_TYPE_HP_DAMAGE) {
        value = action->hp_damage;
        image = ACTION_DISPLAY_IMAGE_HP;
    } else if (action->attack_type & ACTION_TYPE_HP_HEALING) {
        value = action->hp_healing;
        image = ACTION_DISPLAY_IMAGE_HP;
        panel[0].format = MENU_DECIMAL_SIGN_PLUS | 3;
    } else if (action->attack_type & ACTION_TYPE_MP_DAMAGE) {
        value = action->mp_damage;
        image = ACTION_DISPLAY_IMAGE_MP;
    } else if (action->attack_type & ACTION_TYPE_MP_HEALING) {
        image = ACTION_DISPLAY_IMAGE_MP;
        value = action->mp_healing;
        panel[0].format = MENU_DECIMAL_SIGN_PLUS | 3;
    } else if (action->gil_change != 0 && (action->attack_type & ACTION_TYPE_PSEUDO_STATUS)) {
        value = action->gil_change;
        image = ACTION_DISPLAY_IMAGE_GIL;
        /* Kind 0 below draws in the small glyphs, which read the sign flags as
         * SMALL_NUMBER_ALIGN_TWO_DIGITS and SMALL_NUMBER_DASH: a gain shows two digits. */
        if (value >= 0) {
            panel[0].format = MENU_DECIMAL_SIGN_PLUS | 4;
        } else {
            value = -value;
            panel[0].format = MENU_DECIMAL_SIGN_MINUS | 4;
        }
        panel[0].kind = 0;
        *label_x -= 4;
        panel[0].x -= 10;
        panel[0].y += 4;
        *digits_x += 2;
    } else if ((exp = s_unit_view_preview_target_action->exp_change) != 0
        && (s_unit_view_preview_target_action->attack_type & ACTION_TYPE_PSEUDO_STATUS)) {
        image = ACTION_DISPLAY_IMAGE_EXP;
        value = exp;
        /* Retail reverses the signs of gil's preview: an EXP loss (Steal Exp.'s target) shows the
         * plus sign and a gain the minus sign. */
        if (exp & ACTION_EXP_CHANGE_LOSS) {
            value &= ACTION_EXP_CHANGE_VALUE_MASK;
            panel[0].format = MENU_DECIMAL_SIGN_PLUS | 3;
        } else {
            panel[0].format = MENU_DECIMAL_SIGN_MINUS | 3;
        }
        panel[0].x -= 8;
        *label_x -= 8;
    } else if ((s_unit_view_preview_target_action->special_effect
                   & (ACTION_SPECIAL_EFFECT_LEVEL_UP | ACTION_SPECIAL_EFFECT_LEVEL_DOWN))
        && (s_unit_view_preview_target_action->attack_type & ACTION_TYPE_PSEUDO_STATUS)) {
        image = ACTION_DISPLAY_IMAGE_LEVEL;
        value = 1;
        if (s_unit_view_preview_target_action->special_effect & ACTION_SPECIAL_EFFECT_LEVEL_UP) {
            panel[0].format = MENU_DECIMAL_SIGN_PLUS | 1;
        } else {
            panel[0].format = MENU_DECIMAL_SIGN_MINUS | 1;
        }
        panel[0].x += 12;
    } else if ((s_unit_view_preview_target_action->attack_type & ACTION_TYPE_PSEUDO_STATUS)
        && s_unit_view_preview_target_action->ct_change == ACTION_CT_CHANGE_QUICK) {
        /* The three shifted-label tails are duplicated in the original and
         * merged by cross-jumping; a shared goto tail allocates differently. */
        image = ACTION_DISPLAY_IMAGE_QUICK;
        value = 0;
        panel[0].kind = 2;
        *label_x = *label_x - g_result_image_rects[ACTION_DISPLAY_IMAGE_QUICK].width + 8;
    } else if ((s_unit_view_preview_target_action->attack_type & ACTION_TYPE_PSEUDO_STATUS)
        && (s_unit_view_preview_target_action->special_effect & ACTION_SPECIAL_EFFECT_STEAL_ITEM)) {
        image = ACTION_DISPLAY_IMAGE_STOLEN;
        value = 0;
        panel[0].kind = 2;
        *label_x = *label_x - g_result_image_rects[ACTION_DISPLAY_IMAGE_STOLEN].width + 8;
    } else if ((s_unit_view_preview_target_action->attack_type & ACTION_TYPE_PSEUDO_STATUS)
        && (s_unit_view_preview_target_action->special_effect & ACTION_SPECIAL_EFFECT_BREAK_EQUIPMENT)) {
        image = ACTION_DISPLAY_IMAGE_BROKEN;
        value = 0;
        panel[0].kind = 2;
        *label_x = *label_x - g_result_image_rects[ACTION_DISPLAY_IMAGE_BROKEN].width + 8;
    } else if (s_unit_view_preview_target_action->attack_type & ACTION_TYPE_STATUS_CHANGE) {
        g_thread_call_target = (void (*)(void))status_find_action_priority;
        image = thread_call_on_main_stack(s_unit_view_preview_target_action);
        if (image > 0) {
            if (image & STATUS_ACTION_RESULT_REMOVAL) {
                extra = 0x1f;
            } else if ((image & (STATUS_ACTION_RESULT_REMOVAL | STATUS_ACTION_RESULT_SCRIPT_FILTER_EXCLUDED))
                == (STATUS_ACTION_RESULT_REMOVAL | STATUS_ACTION_RESULT_SCRIPT_FILTER_EXCLUDED)) {
                /* Unreachable: the preceding removal test also catches these flags. */
                extra = 0x1e;
            }
            image &= STATUS_ACTION_RESULT_INDEX_MASK;
            image = g_status_display_image_ids[image - 1];
            /* Duplicated store: it keeps the state write in its own block
             * ahead of the label arithmetic, as in the target. */
            if (image == 0) {
                show_empty = 1;
                panel[0].kind = 2;
            } else {
                panel[0].kind = 2;
            }
            width = g_result_image_rects[image].width;
            /* This label-placement path widens the stored offset unsigned. */
            x = (u16)*label_x - width;
            value = 0;
            *label_x = x + 8;
            if (extra != 0) {
                *extra_label_x = x - 0x12;
            }
        } else {
            panel[0].kind = 2;
        }
    } else if (s_unit_view_preview_target_action->attack_type & ACTION_TYPE_PSEUDO_STATUS) {
        image = ACTION_DISPLAY_IMAGE_NONE;
        if (s_unit_view_preview_target_action->sp_change != 0) {
            image = ACTION_DISPLAY_IMAGE_SPEED;
            value = s_unit_view_preview_target_action->sp_change;
            *label_x -= 0x26;
        } else if (s_unit_view_preview_target_action->ct_change != 0) {
            image = ACTION_DISPLAY_IMAGE_CT;
            value = s_unit_view_preview_target_action->ct_change;
            *label_x -= 0x1e;
        } else if (s_unit_view_preview_target_action->pa_change != 0) {
            image = ACTION_DISPLAY_IMAGE_PHYSICAL_ATTACK;
            value = s_unit_view_preview_target_action->pa_change;
            *label_x -= 0x14;
        } else if (s_unit_view_preview_target_action->ma_change != 0) {
            image = ACTION_DISPLAY_IMAGE_MAGICAL_ATTACK;
            value = s_unit_view_preview_target_action->ma_change;
            *label_x -= 0x14;
        } else if (s_unit_view_preview_target_action->brave_change != 0) {
            image = ACTION_DISPLAY_IMAGE_BRAVE;
            value = s_unit_view_preview_target_action->brave_change;
            *label_x -= 0x24;
        } else if (s_unit_view_preview_target_action->faith_change != 0) {
            image = ACTION_DISPLAY_IMAGE_FAITH_STAT;
            value = s_unit_view_preview_target_action->faith_change;
            *label_x -= 0x24;
        }
        if (image >= ACTION_DISPLAY_IMAGE_CT && image <= ACTION_DISPLAY_IMAGE_MAGICAL_ATTACK) {
            panel[0].x += 16;
            if (value & ACTION_STAT_CHANGE_INCREASE) {
                panel[0].format = MENU_DECIMAL_SIGN_PLUS | 2;
                if (image == ACTION_DISPLAY_IMAGE_CT && value == 0xff) {
                    value = 100;
                    panel[0].format = 3;
                    *label_x = *label_x; /* reloads and rewrites x, as the target does */
                    panel[0].x -= 8;
                }
            } else {
                panel[0].format = MENU_DECIMAL_SIGN_MINUS | 2;
                if (image == ACTION_DISPLAY_IMAGE_CT && value == 0x7f) {
                    value = 0;
                    panel[0].format = 2;
                    *label_x += 8;
                }
            }
            value &= ACTION_STAT_CHANGE_VALUE_MASK;
        } else {
            panel[0].kind = 2;
            return;
        }
    }

    g_unit_panel_selected_unit_status.projected_display_value = value;
    if (image != ACTION_DISPLAY_IMAGE_NONE && (image != 0 || show_empty != 0)) {
        rect = &g_result_image_rects[image];
        params->source.x = rect->u;
        params->source.y = rect->v;
        params->source.w = rect->width;
        params->source.h = rect->height;
        gfx_set_image_primitive_layout(prim, base_load, base_screen, params);
    }
    prim->clut = getClut(960, 501);
    if (image >= ACTION_DISPLAY_IMAGE_HP && image <= ACTION_DISPLAY_IMAGE_EXP) {
        prim->clut = getClut(960, 498);
    }
    if (image == ACTION_DISPLAY_IMAGE_PHYSICAL_ATTACK || image == ACTION_DISPLAY_IMAGE_MAGICAL_ATTACK) {
        prim->clut = getClut(960, 501);
    }

    if (extra != 0) {
        prim++;
        params++;
        prim->clut = getClut(960, 501);
        rect = &g_result_image_rects[extra];
        params->source.x = rect->u;
        params->source.y = rect->v;
        params->source.w = rect->width;
        params->source.h = rect->height;
        gfx_set_image_primitive_layout(prim, base_load, base_screen, params);
        return image;
    }

    if ((s_unit_view_preview_target_action->attack_type & ACTION_TYPE_STATUS_CHANGE)
        && s_unit_view_preview_target_action->attack_type != ACTION_TYPE_STATUS_CHANGE) {
        prim++;
        params++;
        g_thread_call_target = (void (*)(void))status_find_action_priority;
        image = thread_call_on_main_stack(s_unit_view_preview_target_action);
        if (image > 0) {
            if (image & STATUS_ACTION_RESULT_REMOVAL) {
                setRGB0(prim, 0x30, 0x8c, 0xdc);
            } else {
                setRGB0(prim, 0xbe, 0x28, 0xa);
            }
            image &= STATUS_ACTION_RESULT_INDEX_MASK;
            image = g_status_display_image_ids[image - 1];
            if (image != ACTION_DISPLAY_IMAGE_NONE && image != ACTION_DISPLAY_IMAGE_INVITE) {
                rect = &g_result_image_rects[image];
                params->source.x = rect->u;
                params->source.y = rect->v;
                params->source.w = rect->width;
                params->source.h = rect->height;
                gfx_set_image_primitive_layout(prim, base_load, base_screen, params);
                value = prim->x1 - prim->x0;
                if (value >= 0x18) {
                    prim->x0 += 24 - value;
                    prim->x1 += 24 - value;
                    prim->x2 += 24 - value;
                    prim->x3 += 24 - value;
                    prim->y0 -= 9;
                    prim->y1 -= 9;
                    prim->y2 -= 9;
                    prim->y3 -= 9;
                }
                prim->clut = getClut(960, 501);
            }
        }
    }
    return image;
#endif
}

/* Thread body of a unit stats panel: `mode` selects the hovered unit, the right-hand unit, or the
 * caster or target of an attack preview. The panel slides in, redraws each frame and slides out on
 * the stop request; CT shows at most 100, an egg's numbers are hidden and the target panel also
 * names its reaction ability. */
static void stats_panel_thread(
    RECT* frame_rect, s32 mode, struct menu_number_entry* entries, unit_panel_summary_t* status) {
    RECT rects[4];
    menu_unit_status_offsets_t offsets[2];
    u16 extent_w;
    u16 extent_h;
    u8* buffer;
    u8* text;
    s32 text_loaded;
    s32 running;
    s32 unit_id;
    s32 slide;
    s32 speed;
    s32 text_id;
    battle_unit_t* unit;
    unit_view_stats_page_t* page;
    image_layout_t* params;
    menu_unit_status_offsets_t* offs;
    POLY_G4* poly;
    menu_unit_status_gauge_t* gauge;
    CVECTOR* color;
    glyph_blit_t* origin;
    s32* stride;
    s32 frame;
    s32 i;
    s32 hide_values;
    s32 base_y;
    s32 row_y;
    u16 width;

    unit_id = status->unit_index;
    speed = 0x16;
    unit = battle_unit_get(unit_id);
    slide = 0x84;
    g_unit_panel_hide_numeric_values = unit->unit_flags & UNIT_FLAG_EGG;
    if (thread_current_get_task() == THREAD_TASK_HOVERED_UNIT_STATS) {
        s_unit_view_hovered_stats_frame_count++;
    }
    if (mode == UNIT_STATS_PANEL_ATTACK_TARGET) {
        text_id = unit->abilities.reaction;
        if (text_id >= ABILITY_ID_COUNT) {
            text_id = 0;
        }
        if (text_id != 0) {
            text = text_find_entry(text_id + TEXT_ID_ABILITY_NAME_BASE);
            g_thread_call_target = (void (*)(void))text_measure_pixels;
            thread_call_on_main_stack(&extent_w, &extent_h, text);
            if (extent_w & 3) {
                extent_w = (extent_w & 0xFFFC) + 4;
            }
            extent_w = 0x4C - extent_w;
            if (extent_w > 0x100) {
                extent_w = 0;
            }
            s_unit_view_target_quad_image_params[1].x_screen_offset
                = s_unit_view_target_quad_default_image_params[1].x_screen_offset + extent_w;
            s_unit_view_target_quad_image_params[2].x_screen_offset
                = s_unit_view_target_quad_default_image_params[2].x_screen_offset + extent_w;
            for (frame = 0; frame < 3; frame++) {
                s_menu_sprite_page_image_params[frame].x_screen_offset
                    = s_menu_sprite_page_image_param_bases[frame].x_screen_offset + extent_w;
                s_menu_sprite_page_image_params[frame].source.w
                    = s_menu_sprite_page_image_param_bases[frame].source.w - extent_w;
            }
            s_menu_sprite_page_image_params[3].x_screen_offset
                = s_menu_sprite_page_image_param_bases[3].x_screen_offset + extent_w;
        }
    }
    page = &s_unit_view_stats_panel_pages[s_unit_view_stats_first_page_by_mode[mode]];
    unit_panel_init_numeric_frame(frame_rect, &page->numeric_frame);
    gfx_set_draw_mode_for_texture_page(&page->draw_mode_1, MENU_TEXTURE_PAGE_ALLOCATED_IMAGES);
    gfx_set_draw_mode_for_texture_page(&page->draw_mode_0, MENU_TEXTURE_PAGE_FRAME);
    menu_init_sprite_array(page->sprites, 7, getClut(960, 498));
    for (frame = 0; frame < 5; frame++) {
        menu_init_default_poly_ft4(&page->quads[frame]);
    }
    menu_init_default_poly_ft4(&page->portrait);
    text_alloc_image_rect(&rects[0], 40, 40, &page->quads[0], 2);
    text_alloc_image_rect(&rects[1], 96, 16, &page->quads[1], 2);
    params = s_unit_view_stats_quad_image_params_by_mode[mode];
    if (mode == UNIT_STATS_PANEL_ATTACK_CASTER) {
        gfx_set_image_primitive_layout(&page->quads[4], &g_menu_texture_origin, frame_rect, &params[4]);
        for (frame = 0; frame < 2; frame++, params++) {
            gfx_set_image_primitive_layout(&page->quads[frame], &g_menu_texture_origin, frame_rect, params);
            page->quads[frame].clut = getClut(960, 498);
        }
        build_action_preview(&page->quads[frame], &g_menu_texture_origin, frame_rect, params);
    } else if (mode == UNIT_STATS_PANEL_ATTACK_TARGET) {
        for (frame = 0; frame < 2; frame++, params++) {
            gfx_set_image_primitive_layout(&page->quads[frame], &g_menu_texture_origin, frame_rect, params);
        }
        if (text_id != 0) {
            gfx_set_image_primitive_layout(&page->quads[frame], &g_menu_texture_origin, frame_rect, params);
        }
    } else {
        for (frame = 0; frame < 4; frame++, params++) {
            gfx_set_image_primitive_layout(&page->quads[frame], &g_menu_texture_origin, frame_rect, params);
        }
    }
    mem_copy_bytes_nonempty(&page[1], page, sizeof(unit_view_stats_page_t));
    text_loaded = 0;
    /* `slide` is the panel's x shift from its resting place: it starts 0x84 out and eases
     * in, `speed` dropping by 2 per step; a stop request slides it back out. */
    for (frame = 0;; frame++) {
        if (status->gauges[MENU_UNIT_STATUS_GAUGE_CT].value > UNIT_TURN_CT_THRESHOLD) {
            status->gauges[MENU_UNIT_STATUS_GAUGE_CT].value = UNIT_TURN_CT_THRESHOLD;
        }
        if (text_loaded != 0) {
            menu_free_memory(buffer);
            text_loaded = 0;
        }
        for (i = 0; i < g_script_event_speed; i++) {
            if (thread_current_get_parameter_3() != 0) {
                if (mode == UNIT_STATS_PANEL_HOVERED_UNIT
                    && g_thread_contexts[THREAD_SLOT_RIGHT_UNIT_STATS].task_id == THREAD_TASK_ATTACK_CASTER_STATS) {
                    /* Both exits leave the step loop and the frame loop. */
                    goto exit;
                }
                slide += 0x1E;
                if (slide > 0x80) {
                    goto exit;
                }
            } else {
                if (slide != 0) {
                    slide -= speed;
                    if (slide < 0) {
                        slide = 0;
                    }
                }
                if (speed >= 3) {
                    speed -= 2;
                }
            }
        }
        running = thread_find_task(THREAD_TASK_STATUS_SCREEN);
        if (running != 0 && thread_is_running_asm(running - 1) == 0) {
            running = 0;
        }
        page = &s_unit_view_stats_panel_pages[s_unit_view_stats_first_page_by_mode[mode] + (frame & 1)];
#ifdef FFT_BATTLE
        portrait_build_unit_poly(&page->portrait, unit_id);
#else
        /* WORLD retains this unused battle-panel path, passing the unit index as a portrait code. */
        portrait_build_wldface_poly(&page->portrait, unit_id);
#endif
        if (running != 0) {
            setRGB0(&page->portrait, 0x40, 0x50, 0x70);
        } else {
            setRGB0(&page->portrait, 0x80, 0x80, 0x80);
        }
        status->team_kind = 0;
        if (unit->initial_team_flags & UNIT_TEAM_MASK) {
            status->team_kind = 1;
        }
        if (!(unit->initial_team_flags & UNIT_TEAM_OR_PLAYER_CONTROL_MASK)) {
            status->team_kind = 2;
        }
        if (unit->auto_battle_setting != AI_AUTOBATTLE_MANUAL) {
            status->team_kind = 3;
        }
        params = s_unit_view_stats_sprite_image_params_by_mode[mode];
        if (s_unit_view_stats_bounce_step == 0) {
            setXY4(&page->portrait, frame_rect->x + 2, frame_rect->y + 2, frame_rect->x + 33, frame_rect->y + 2,
                frame_rect->x + 2, frame_rect->y + 50, frame_rect->x + 33, frame_rect->y + 50);
            mem_copy_bytes_nonempty(
                &params[6], &s_unit_view_stats_icon_image_params[status->team_kind], sizeof(*params));
            for (i = 0; i < 7; i++, params++) {
                gfx_set_image_primitive_layout(&page->sprites[i], &g_menu_texture_origin, frame_rect, params);
            }
        }
        if (mode != UNIT_STATS_PANEL_ATTACK_CASTER) {
            for (i = 0; i < 4; i++) {
                page->quads[i].clut = s_unit_view_stats_quad_clut_pairs[i][running & 1];
            }
        }
        poly = page->bars;
        if (mode == UNIT_STATS_PANEL_ATTACK_TARGET) {
            page->quads[1].clut = MENU_CLUT_NORMAL;
            page->quads[2].clut = getClut(960, 501);
        }
        color = s_unit_view_stats_gauge_colors;
        gauge = status->gauges;
        for (i = 0; i < 3; i++) {
            SetPolyG4(poly);
            extent_h = 0xC2;
            extent_w = frame_rect->x + 0x2F;
            if (mode == UNIT_STATS_PANEL_ATTACK_TARGET || mode == UNIT_STATS_PANEL_RIGHT_UNIT) {
                extent_w -= 0x6E;
                extent_h -= 0x10;
            }
            width = (gauge->value << 5) / gauge->max;
            if (width == 0) {
                extent_w = 0;
            }
            hide_values = g_unit_panel_hide_numeric_values;
            if (hide_values != 0) {
                width = 0x20;
            }
            row_y = extent_h + i * 0xB;
            setXY4(poly, extent_w, row_y, extent_w + width, row_y, extent_w, row_y + 3, extent_w + width, row_y + 3);
            width = (gauge->bonus << 5) / gauge->max;
            if (width == 0) {
                extent_w = 0;
            }
            poly->x2 -= 3;
            poly->x3 -= 3;
            if (hide_values != 0) {
                setRGB0(poly, 0x40, 0x40, 0x40);
                setRGB1(poly, 0x80, 0x80, 0x80);
                setRGB2(poly, 0x40, 0x40, 0x40);
                setRGB3(poly, 0xA0, 0xC4, 0xC4);
            } else if (running != 0) {
                setRGB0(poly, color->r >> 1, color->g >> 1, color->b);
                color++;
                setRGB1(poly, color->r >> 1, color->g >> 1, color->b);
                color++;
                setRGB2(poly, color->r >> 1, color->g >> 1, color->b);
                color++;
                setRGB3(poly, color->r >> 1, color->g >> 1, color->b);
                color++;
            } else {
                setRGB0(poly, color->r, color->g, color->b);
                color++;
                setRGB1(poly, color->r, color->g, color->b);
                color++;
                setRGB2(poly, color->r, color->g, color->b);
                color++;
                setRGB3(poly, color->r, color->g, color->b);
                color++;
            }
            poly++;
            gauge++;
        }
        if (frame == 0) {
            buffer = menu_alloc_buffer(0x700);
            mem_zero_words(buffer, 0x700);
            stride = &g_menu_window_text_pen.stride;
            origin = &g_menu_window_text_pen;
            *stride = 0x28;
            text_draw_number_entries(buffer, entries, origin, 6);
            LoadImage(&rects[0], (u32*)buffer);
            i = g_unit_panel_hide_numeric_values;
            *stride = 0x60;
            g_unit_panel_hide_numeric_values = 0;
            if (mode == UNIT_STATS_PANEL_HOVERED_UNIT || mode == UNIT_STATS_PANEL_RIGHT_UNIT) {
                text_draw_number_entries(buffer + 0x400, entries + 6, origin, 2);
                g_unit_panel_hide_numeric_values = i;
                text_draw_number_entries(buffer + 0x400, entries + 8, origin, 2);
            } else if (mode == UNIT_STATS_PANEL_ATTACK_CASTER) {
                text_draw_number_entries(buffer + 0x400, entries + 6, origin, 2);
                g_unit_panel_hide_numeric_values = i;
            } else if (text_id != 0) {
                menu_text_set_origin(2, 0);
                text_render_string_to_image(buffer + 0x400, origin, text);
            }
            LoadImage(&rects[1], (u32*)(buffer + 0x400));
            text_loaded = 1;
        }
        offs = &offsets[frame & 1];
        base_y = (g_gfx_screen_polarity & 1) == 0 ? 0xF0 : 0;
        if (mode == UNIT_STATS_PANEL_ATTACK_TARGET || mode == UNIT_STATS_PANEL_RIGHT_UNIT) {
            offs->a.position.x = slide - 128;
        } else {
            offs->a.position.x = -128 - slide;
        }
        if (s_unit_view_stats_bounce_step != 0) {
            offs->a.position.y = base_y + s_unit_view_stats_bounce_offsets[s_unit_view_stats_bounce_step];
        } else {
            offs->a.position.y = base_y;
        }
        SetDrawOffset(&offs->a.packet, (u16*)&offs->a.position);
        offs->b.position.x = -128;
        offs->b.position.y = base_y;
        SetDrawOffset(&offs->b.packet, (u16*)&offs->b.position);
        gfx_draw_or_append_gpu_primitive(&offs->b);
        gfx_draw_or_append_gpu_primitive(&page->quads[0]);
        gfx_draw_or_append_gpu_primitive(&page->quads[1]);
        gfx_draw_or_append_gpu_primitive(&page->draw_mode_1);
        poly--;
        for (i = 0; i < 3; i++) {
            gfx_draw_or_append_gpu_primitive(poly);
            poly--;
        }
        gfx_draw_or_append_gpu_primitive(&page->quads[2]);
        if (mode == UNIT_STATS_PANEL_ATTACK_CASTER) {
            page->quads[4].clut = getClut(960, 501);
            gfx_draw_or_append_gpu_primitive(&page->quads[4]);
        }
        if (mode != UNIT_STATS_PANEL_ATTACK_TARGET) {
            gfx_draw_or_append_gpu_primitive(&page->quads[3]);
        } else if (text_id != 0) {
            draw_sprite_page(frame, frame_rect);
        }
        for (i = 0; i < 7; i++) {
            page->sprites[i].clut = s_unit_view_stats_sprite_clut_pairs[i][running & 1];
            gfx_draw_or_append_gpu_primitive(&page->sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&page->draw_mode_0);
        gfx_draw_or_append_gpu_primitive(&page->portrait);
        if (running != 0) {
            unit_panel_set_numeric_frame_dimmed_colors(&page->numeric_frame);
        } else {
            unit_panel_set_numeric_frame_normal_colors(&page->numeric_frame);
        }
        unit_panel_submit_numeric_frame(&page->numeric_frame);
        gfx_draw_or_append_gpu_primitive(&offs->a);
        thread_yield();
        g_unit_panel_hide_numeric_values = unit->unit_flags & UNIT_FLAG_EGG;
        if (thread_current_get_task() == THREAD_TASK_HOVERED_UNIT_STATS) {
            s_unit_view_hovered_stats_frame_count++;
        }
    }
exit:
    thread_yield();
    if (thread_current_get_task() == THREAD_TASK_HOVERED_UNIT_STATS) {
        s_unit_view_hovered_stats_frame_count = 0;
    }
    gfx_free_texture_rect(&rects[0]);
    gfx_free_texture_rect(&rects[1]);
    thread_current_exit();
}

/* Reload the unit and redraw its status panel; a negative list index draws dashes. */
void unit_view_hovered_stats_thread(void) {
    unit_panel_load_selected();
    s_unit_view_hovered_stats_setup[6].format = 2;
    if (g_unit_panel_selected_unit_status.list_index < 0) {
        s_unit_view_hovered_stats_setup[6].format = LARGE_NUMBER_PLACEHOLDER_DASHES;
    }
    stats_panel_thread(&g_unit_view_hovered_stats_rect, UNIT_STATS_PANEL_HOVERED_UNIT, s_unit_view_hovered_stats_setup,
        &g_unit_panel_selected_unit_status);
}

/* Reload the unit and redraw its status panel; a negative list index draws dashes. */
void unit_view_right_stats_thread(void) {
    unit_panel_load_selected();
    s_unit_view_right_stats_setup[6].format = 2;
    if (g_unit_panel_comparison_unit_status.list_index < 0) {
        s_unit_view_right_stats_setup[6].format = LARGE_NUMBER_PLACEHOLDER_DASHES;
    }
    stats_panel_thread(&g_unit_view_right_stats_rect, UNIT_STATS_PANEL_RIGHT_UNIT, s_unit_view_right_stats_setup,
        &g_unit_panel_comparison_unit_status);
}

/* Preview the pending action, then display its caster panel. */
void unit_view_attack_caster_stats_thread(void) {
    battle_unit_t* attacker = unit_panel_get_selected_battle_unit();
    battle_unit_t* target = battle_unit_get(g_unit_panel_comparison_unit_data.battle_unit_id);
    action_command_t* action;
    const ability_data_t* ability_data;
    ability_secondary_pointer_t secondary;
    s16* selected;

    /* One address register serves both reads, as in the target. */
    selected = &g_unit_panel_selected_unit.battle_unit_id;
    action = map_unit_get_action_command_by_battle_unit_id(*selected);
    action->actor_id = *selected;
    if (action->ability_id < ABILITY_ID_ITEM_FIRST) {
        ability_get_records(action->ability_id & ABILITY_ID_MASK, &ability_data, &secondary);
    }
    /* Item IDs leave secondary unset before this range-flags read. */
    if (((secondary.range->flags_3 & ABILITY_SECONDARY_FLAG_3_PERSEVERE) && action->ability_id < ABILITY_ID_ITEM_FIRST)
        || action->skillset_id == SKILLSET_ID_EQUIP_CHANGE) {
        s_unit_view_preview_target_action = 0;
    } else {
        g_thread_call_target = (void (*)(void))action_calculate_projected_effect;
        thread_call_on_main_stack(attacker, target, action);
        s_unit_view_preview_target_action = &target->action;
    }
    thread_yield();
    thread_yield();
    unit_panel_load_selected();
    stats_panel_thread(&g_unit_view_attack_caster_stats_rect, UNIT_STATS_PANEL_ATTACK_CASTER,
        s_unit_view_attack_caster_stats_setup, &g_unit_panel_selected_unit_status);
}

/* Load the preview target, restore the active unit, then display its panel. */
void unit_view_attack_target_stats_thread(void) {
    s32 saved;

    if (g_thread_contexts[THREAD_SLOT_RIGHT_UNIT_STATS].task_id != THREAD_TASK_ATTACK_CASTER_STATS) {
        thread_wait_inactive(THREAD_SLOT_RIGHT_UNIT_STATS);
    }
    thread_yield();
    thread_yield();
    saved = g_unit_panel_selected_unit.battle_unit_id;
    /* The target loads the preview unit id unsigned (lhu). */
    g_unit_panel_selected_unit.battle_unit_id = g_unit_panel_comparison_unit_data.battle_unit_id;
    unit_panel_load_selected();
    g_unit_panel_selected_unit.battle_unit_id = saved;
    g_unit_panel_comparison_unit_fields.state.generic_monster = g_unit_panel_selected_unit_fields.state.generic_monster;
    g_unit_panel_comparison_unit_fields.state.ability_ids[2] = g_unit_panel_selected_unit_fields.state.ability_ids[2];
    unit_panel_load_selected();
    stats_panel_thread(&g_unit_view_attack_target_stats_rect, UNIT_STATS_PANEL_ATTACK_TARGET,
        s_unit_view_attack_target_stats_setup, &g_unit_panel_comparison_unit_status);
}

/* Draw the unit summary and slide it out when the third thread parameter is set. */
void unit_view_summary_thread(void) {
    RECT rects[4];
    unit_view_summary_frame_t frames[2];
    unit_view_summary_frame_t* frame_record;
    battle_unit_t* unit;
    u8* buffer;
    menu_unit_number_images_t* digits;
    glyph_blit_t* origin;
    s32* stride;
    SPRT* sprite;
    s32 speed;
    s32 slide;
    s32 frame;
    s32 i;
    s32 value;
    s16 zodiac;

    /* `slide` is the panel's x shift from its resting place: it starts 0x84 out and eases
     * in, `speed` dropping by 2 per step; a stop request slides it back out. */
    speed = 0x16;
    slide = 0x84;
    digits = &g_unit_view_summary_digit_images;
    unit_panel_load_selected();
    unit = unit_panel_get_selected_battle_unit();
    g_unit_panel_hide_numeric_values = unit->unit_flags & UNIT_FLAG_EGG;

    sprite = frames[0].sprites;
    gfx_set_draw_mode_for_texture_page(&frames[0].draw_mode_0, MENU_TEXTURE_PAGE_FRAME);
    gfx_set_draw_mode_for_texture_page(&frames[0].draw_mode_1, MENU_TEXTURE_PAGE_ALLOCATED_IMAGES);
    menu_init_sprite_array(sprite, 7, MENU_CLUT_NORMAL);
    menu_init_default_poly_ft4(&frames[0].portrait);
    text_alloc_image_rect(&rects[0], 88, 32, &frames[0].sprites[0], 0);
    text_alloc_image_rect(&rects[1], 16, 10, &frames[0].sprites[1], 0);
    text_alloc_image_rect(&rects[2], 16, 10, &frames[0].sprites[2], 0);
    text_alloc_image_rect(&rects[3], 16, 10, &frames[0].sprites[3], 0);
    for (frame = 0; frame < 7; frame++) {
        gfx_set_image_primitive_layout(&frames[0].sprites[frame], &g_menu_texture_origin,
            &s_unit_view_summary_panel_rect, &s_unit_view_summary_sprite_image_params[frame]);
    }
    gfx_set_image_primitive_layout(&frames[0].portrait, &g_menu_texture_origin, &s_unit_view_summary_panel_rect,
        &s_unit_view_summary_portrait_image_params);
    if (unit->initial_team_flags & UNIT_TEAM_MASK) {
        frames[0].portrait.clut = 0x7FFD;
    } else {
        frames[0].portrait.clut = 0x7FBD;
    }
    frames[0].portrait.tpage = GetTPage(0, 1, 960, 256);
    SetSemiTrans(&frames[0].portrait, 1);

    buffer = menu_alloc_buffer(0x580);
    mem_zero_words(buffer, 0x580);
    stride = &g_menu_window_text_pen.stride;
    origin = &g_menu_window_text_pen;
    *stride = 0x58;
    menu_text_set_origin(0, 0);
    text_render_string_to_image(buffer, origin, g_unit_panel_billboard_unit_name);
    menu_text_set_origin(0, 16);
    text_render_string_to_image(buffer, origin, g_unit_panel_billboard_job_name);
    LoadImage(&rects[0], (u32*)buffer);

    mem_zero_words(digits, sizeof(*digits));
    *stride = 0x10;
    menu_text_set_origin(0, 0);
    text_draw_small_number_glyphs(
        g_unit_panel_selected_unit.brave, SMALL_NUMBER_WIDEN_FOR_100 | 2, digits->brave, origin);
    LoadImage(&rects[1], (u32*)digits->brave);
    menu_text_set_origin(0, 0);
    text_draw_small_number_glyphs(
        g_unit_panel_selected_unit.faith, SMALL_NUMBER_WIDEN_FOR_100 | 2, digits->faith, origin);
    LoadImage(&rects[2], (u32*)digits->faith);
    menu_text_set_origin(0, 0);
    if (g_debug_display_enabled != 0) {
        text_draw_small_number_glyphs(
            g_unit_panel_selected_unit.battle_unit_id, SMALL_NUMBER_LEADING_ZEROS | 2, digits->roster_slot, origin);
    } else if (g_unit_panel_selected_unit.battle_unit_id >= 0x10) {
        value = unit->formation_index;
        if (value == 0xFF) {
            value = 0;
        }
        text_draw_small_number_glyphs(value + 1, SMALL_NUMBER_LEADING_ZEROS | 2, digits->roster_slot, origin);
    }
    LoadImage(&rects[3], (u32*)digits->roster_slot);

    frames[0].sprites[6].clut = MENU_CLUT_NORMAL;
    frames[0].sprites[6].w = 24;
    frames[0].sprites[6].h = 20;
    /* Zodiac icons are 24 x 20 cells, seven to a row from v = 0x2A. */
    zodiac = g_unit_panel_selected_unit.zodiac;
    frames[0].sprites[6].u0 = zodiac % 7 * 24;
    frames[0].sprites[6].v0 = zodiac / 7 * 20 + 42;

    mem_copy_bytes_nonempty(&frames[1], &frames[0], sizeof(unit_view_summary_frame_t));
    frames[0].numeric_frame = &g_unit_view_summary_numeric_frames[0].primitives;
    frames[1].numeric_frame = &g_unit_view_summary_numeric_frames[1].primitives;
    unit_panel_init_numeric_frame(&s_unit_view_summary_panel_rect, frames[0].numeric_frame);
    unit_panel_init_numeric_frame(&s_unit_view_summary_panel_rect, frames[1].numeric_frame);

    for (frame = 0;; frame++) {
        thread_yield();
        g_unit_panel_hide_numeric_values = unit_panel_get_selected_battle_unit()->unit_flags & UNIT_FLAG_EGG;
        frame_record = &frames[frame & 1];
        if (frame == 0) {
            /* The name and job upload has had a frame to finish. */
            menu_free_memory(buffer);
        }

        /* y of the frame buffer drawn this frame. */
        value = (g_gfx_screen_polarity & 1) == 0 ? 0xF0 : 0;
        /* One slide step per event-speed step, so fast-forward speeds the slide. */
        for (i = 0; i < g_script_event_speed; i++) {
            if (thread_current_get_parameter_3() != 0) {
                slide += 0x1E;
                if (slide > 0x80) {
                    /* Leaves both the step loop and the frame loop. */
                    goto exit;
                }
            } else {
                if (slide != 0) {
                    slide -= speed;
                    if (slide < 0) {
                        slide = 0;
                    }
                }
                if (speed >= 3) {
                    speed -= 2;
                }
            }
        }

        /* Bounce after the Status screen moves the panel: steps 1-6 at the top (y 0x1A), then
         * 7-0xB at the bottom (y 0xAA) and back to 0, which the screen waits for. */
        if (s_unit_view_summary_panel_rect.y == 0x1A) {
            if (s_unit_view_stats_bounce_step == 0) {
                s_unit_view_stats_bounce_step = 1;
            } else if (s_unit_view_stats_bounce_step < 6) {
                s_unit_view_stats_bounce_step = s_unit_view_stats_bounce_step + 1;
            }
        }
        if (s_unit_view_summary_panel_rect.y == 0xAA) {
            if (s_unit_view_stats_bounce_step == 6) {
                s_unit_view_stats_bounce_step = 7;
            } else if (s_unit_view_stats_bounce_step >= 7 && s_unit_view_stats_bounce_step < 0xB) {
                s_unit_view_stats_bounce_step = s_unit_view_stats_bounce_step + 1;
            } else if (s_unit_view_stats_bounce_step == 0xB) {
                s_unit_view_stats_bounce_step = 0;
            }
        }
        if (s_unit_view_stats_bounce_step != 0) {
            frame_record->offset_a.y = value + s_unit_view_stats_bounce_offsets[s_unit_view_stats_bounce_step];
        } else {
            frame_record->offset_a.y = value;
        }

        frame_record->offset_a.x = slide - 128;
        SetDrawOffset(&frame_record->draw_offset_a, (u16*)&frame_record->offset_a);
        frame_record->offset_b.x = -128;
        frame_record->offset_b.y = value;
        SetDrawOffset(&frame_record->draw_offset_b, (u16*)&frame_record->offset_b);
        gfx_draw_or_append_gpu_primitive(&frame_record->draw_offset_b);

        /* `value` becomes the dim flag: set while the Status screen's status list runs in the
         * slot before the screen. */

        value = thread_find_task(THREAD_TASK_STATUS_SCREEN);
        if (value != 0 && thread_is_running_asm(value - 1) == 0) {
            value = 0;
        }
        if (value != 0) {
            setRGB0(&frame_record->portrait, 0x40, 0x40, 0x60);
        } else {
            setRGB0(&frame_record->portrait, 0x80, 0x80, 0x80);
        }
        SetSemiTrans(&frame_record->portrait, 1);
        gfx_draw_or_append_gpu_primitive(&frame_record->portrait);
        for (i = 3; i >= 0; i--) {
            if (value != 0) {
                frame_record->sprites[i].clut = MENU_CLUT_DIMMED;
            } else {
                frame_record->sprites[i].clut = MENU_CLUT_NORMAL;
            }
            gfx_draw_or_append_gpu_primitive(&frame_record->sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&frame_record->draw_mode_1);
        for (i = 4; i < 7; i++) {
            if (value != 0) {
                frame_record->sprites[i].clut = MENU_CLUT_DIMMED;
            } else {
                frame_record->sprites[i].clut = MENU_CLUT_NORMAL;
            }
            gfx_draw_or_append_gpu_primitive(&frame_record->sprites[i]);
        }

        gfx_draw_or_append_gpu_primitive(&frame_record->draw_mode_0);
        if (value != 0) {
            unit_panel_set_numeric_frame_dimmed_colors(frame_record->numeric_frame);
        } else {
            unit_panel_set_numeric_frame_normal_colors(frame_record->numeric_frame);
        }
        unit_panel_submit_numeric_frame(frame_record->numeric_frame);
        gfx_draw_or_append_gpu_primitive(&frame_record->draw_offset_a);
    }
exit:
    thread_yield();
    gfx_free_texture_rect(&rects[0]);
    gfx_free_texture_rect(&rects[1]);
    gfx_free_texture_rect(&rects[2]);
    gfx_free_texture_rect(&rects[3]);
    thread_current_exit();
}

/* Fill the texture coordinates, CLUT and size of a 16x16 item icon sprite. Icons sit 15 to a
 * row from v = 0x20 of the item icon page, and the item's palette picks one of 8 CLUTs per
 * CLUT row from the item icon CLUT base. */
void item_set_icon_sprite(SPRT* sprite, s32 item_id) {
    const item_data_t* item = item_get_data(item_id);
    s32 sprite_id;
    s32 palette;
    s32 column;

    sprite_id = item->sprite_id;
    palette = item->palette;
    column = sprite_id % 15;
    sprite->u0 = column << 4;
    sprite->v0 = ((sprite_id / 15) << 4) + 0x20;
    sprite->clut
        = GetClut(g_gfx_item_icon_clut_base_x + ((palette % 8) << 4), g_gfx_item_icon_clut_base_y + palette / 8);
    sprite->w = 16;
    sprite->h = 16;
}

#ifdef FFT_BATTLE
/*
 * Set the texture page, CLUT and UVs of a unit's portrait quad.
 *
 * The unit whose ID equals g_portrait_special_unit_id uses the fixed 0x380/0x100 page; others
 * select a 32-line band of the spritesheet VRAM slot's page and the CLUT of
 * MAP_CLUT_ROW_UNITS_SECOND indexed by the low nibble of the map unit record ID.
 */
void portrait_build_unit_poly(POLY_FT4* poly, s32 battle_unit_id) {
    s32 vram_slot;
    s32 map_unit_id;
    u8 v;

    if (battle_unit_get(battle_unit_id)->unit_id == g_portrait_special_unit_id) {
        setUV4(poly, 224, 207, 255, 207, 224, 255, 255, 255);
        poly->tpage = GetTPage(0, 0, 896, 256);
        poly->clut = GetClut(64, 510);
    } else {
        vram_slot = map_unit_get_sprite_sheet_slot_by_battle_unit_id(battle_unit_id);
        map_unit_id = map_unit_get_id_by_battle_unit_id(battle_unit_id);
        v = vram_slot << 5;
        if (vram_slot >= 8) {
            poly->tpage = GetTPage(0, 0, 896, 288);
            v = 0;
        } else {
            poly->tpage = GetTPage(0, 0, 832, 256);
        }
        setUV4(poly, 128, v, 128, v + 32, 80, v, 80, v + 32);
        poly->v1--;
        poly->v3--;
        poly->clut = GetClut((map_unit_id & 0xf) * 16, MAP_CLUT_ROWS_Y + MAP_CLUT_ROW_UNITS_SECOND);
    }
}
#endif

#ifdef FFT_WORLD
/*
 * Set the texture window, texture page and CLUT of a 32x48 portrait quad.
 *
 * The low byte of `code` is the portrait index: 40 portraits per texture
 * page, laid out 8 across and 5 down, with four 16-color CLUTs per CLUT row.
 * Indices 0x3F-0x52 instead use a 6-row CLUT block at y 0x1FA whose column
 * group comes from bits 10-11 of `code`.
 *
 * `code` is reused for the cell number that selects the CLUT.
 */
void portrait_build_wldface_poly(POLY_FT4* poly, s32 code) {
    s32 index = code & 0xFF;
    s32 palette = (code & 0xC00) >> 10;
    s32 page = index / 40;
    s32 cell = index % 40;
    s32 u;
    s32 v;
    s32 clut_x;
    s32 clut_y;
    s32 page_x;

    code = cell;
    u = (cell % 8) << 5;
    v = (cell / 8) * 48;
    clut_x = (code % 4) << 4;
    clut_y = code / 4;
    page_x = page << 6;
    setUV4(poly, u, v, u + 31, v, u, v + 48, u + 31, v + 48);
    poly->tpage = GetTPage(0, 0, page_x + 1664, 256);
    if (index >= 0x3F && index <= 0x52) {
        s32 x;

        index -= 0x3F;
        x = (palette << 4) + 1664;
        clut_y = index % 6;
        clut_x = ((index / 6) << 6) + x;
        poly->clut = GetClut(clut_x, clut_y + 506);
    } else {
        s32 x;

        x = clut_x + 1664;
        poly->clut = GetClut(page_x + x, clut_y + 496);
    }
}
#endif

/* The Status screen's numeric side panel: draw its 15 numbers into three VRAM images
 * once, then draw the double-buffered frame and 18 sprites every frame, dimmed while a
 * grandchild menu runs, until thread parameter 3 is set. */
void status_screen_numbers_thread(void) {
    status_screen_numbers_record_t* records;
    status_screen_numbers_record_t* record = g_status_screen_numbers_panel_records;
    menu_unit_stat_number_images_t* number_images;
    s32 i;
    s32 frame;

    records = record;
    thread_current_set_task(THREAD_TASK_NUMERIC_DISPLAY_PANEL);
    gfx_set_draw_mode_for_texture_page(&record->mode0, MENU_TEXTURE_PAGE_FRAME);
    gfx_set_draw_mode_for_texture_page(&record->mode1, MENU_TEXTURE_PAGE_TEXT_IMAGES);
    menu_init_scaled_draw_area_packets(&record->draw_areas);
    number_images = menu_alloc_memory(sizeof(*number_images));
    mem_zero_words(number_images, sizeof(*number_images));
    g_menu_window_text_pen.stride = 20;
    menu_text_set_origin(0, 0);
    text_draw_number_entries(number_images->mobility, s_status_screen_numbers_entries, &g_menu_window_text_pen, 3);
    g_menu_window_text_pen.stride = 64;
    menu_text_set_origin(0, 0);
    text_draw_number_entries(number_images->weapons, &s_status_screen_numbers_entries[3], &g_menu_window_text_pen, 4);
    g_menu_window_text_pen.stride = 100;
    menu_text_set_origin(0, 0);
    text_draw_number_entries(number_images->combat, &s_status_screen_numbers_entries[7], &g_menu_window_text_pen, 8);
    LoadImage(&s_status_screen_numbers_text_rect_a, (u32*)number_images->mobility);
    LoadImage(&s_status_screen_numbers_text_rect_b, (u32*)number_images->weapons);
    LoadImage(&s_status_screen_numbers_text_rect_c, (u32*)number_images->combat);
    thread_wait_frames(1);
    menu_free_memory(number_images);
    for (i = 0; i < 18; i++) {
        menu_init_sprt(&record->sprites[i]);
        gfx_set_image_primitive_layout(&record->sprites[i], &g_menu_texture_origin, &s_status_screen_numbers_frame_rect,
            &s_status_screen_numbers_image_params[i]);
    }
    mem_copy_bytes_nonempty(&record[1], record, sizeof(*record));
    record[0].numeric_frame = &g_status_screen_numbers_frames[0].primitives;
    record[1].numeric_frame = &g_status_screen_numbers_frames[1].primitives;
    unit_panel_init_numeric_frame(&s_status_screen_numbers_frame_rect, record[0].numeric_frame);
    unit_panel_init_numeric_frame(&s_status_screen_numbers_frame_rect, record[1].numeric_frame);
    for (frame = 0;; frame++) {
        thread_yield();
        record = &records[frame & 1];
        menu_build_scaled_draw_area_pair_swapped(
            &record->draw_areas, &s_status_screen_numbers_panel_texture_window, frame, g_gfx_screen_polarity);
        if (thread_current_get_parameter_3() != 0) {
            break;
        }
        if (thread_is_running_asm(THREAD_SLOT_MENU_GRANDCHILD) != 0) {
            for (i = 17; i >= 0; i--) {
                record->sprites[i].clut = MENU_CLUT_DIMMED;
            }
            record->sprites[10].clut = getClut(960, 506);
            unit_panel_set_numeric_frame_dimmed_colors(record->numeric_frame);
        } else {
            for (i = 17; i >= 0; i--) {
                record->sprites[i].clut = MENU_CLUT_NORMAL;
            }
            record->sprites[10].clut = getClut(960, 501);
            record->sprites[14].clut = getClut(960, 511);
            record->sprites[15].clut = getClut(960, 511);
            record->sprites[16].clut = getClut(960, 511);
            unit_panel_set_numeric_frame_normal_colors(record->numeric_frame);
        }
        gfx_draw_or_append_gpu_primitive(&record->draw_areas.areas[1]);
        for (i = 0; i < 14; i++) {
            gfx_draw_or_append_gpu_primitive(&record->sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&record->sprites[17]);
        gfx_draw_or_append_gpu_primitive(&record->mode0);
        for (; i < 17; i++) {
            gfx_draw_or_append_gpu_primitive(&record->sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&record->mode1);
        unit_panel_submit_numeric_frame(record->numeric_frame);
        gfx_draw_or_append_gpu_primitive(&record->draw_areas.areas[0]);
    }
    thread_yield();
    thread_current_exit();
}

/* The unit status screen's equipment and ability panel (task STATUS_SCREEN). It moves the
 * stats and summary panels to the top, draws the five equipment names with their item icons
 * and the five ability names into VRAM once, starts the numeric side panel, then redraws every
 * frame until Cross or a stop request. Circle opens the unit's status list. On exit the panels
 * return to the bottom with their bounce, the tile info panel restarts and the idle action menu
 * is rebuilt. */
void status_screen_thread(void) {
    /* The frame reserves 0x100 bytes for the first copy's line-box
     * primitives, the stride of the numeric-frame slots (WORLD 0x80195ed0). */
    menu_numeric_frame_slot_t numeric_frame;
    status_screen_frame_t* records;
    status_screen_frame_t* frame_record;
    LINE_F2* line;
    u8* buffer;
    /* One variable for the label text id and, in the frame loop, whether the
     * status thread runs: the target keeps both in one callee-saved register. */
    s32 value;
    s32 frame;
    s32 i;

    status_screen_open_mounted_unit();
    thread_current_set_task(THREAD_TASK_STATUS_SCREEN);
    status_screen_enter_selection();
    g_menu_overlay_state = 1;
    g_menu_panel_fade_mode = MENU_PANEL_FADE_OUT;
    thread_set_parameters(THREAD_SLOT_TILE_INFO_PANEL, 0, 0, 1);
    thread_set_parameters(THREAD_SLOT_MENU, 0, 0, 1);
    command_record_unit_selection();
    menu_mark_modal_open();
    /* The hovered-unit stats thread counts its frames; wait until it has drawn two. */
    do {
        thread_yield();
    } while (s_unit_view_hovered_stats_frame_count < 2);
    menu_mark_modal_closed();

    frame_record = g_status_screen_frames;
    records = frame_record;
    menu_init_scaled_draw_area_packets(&frame_record->draw_areas);
    /* Move the hovered-unit and summary panels to the top while the editor shows. */
    g_unit_view_hovered_stats_rect.y = 26;
    s_unit_view_summary_panel_rect.y = 26;
    gfx_set_draw_mode_for_texture_page(&frame_record->frame.frame_draw_mode, MENU_TEXTURE_PAGE_FRAME);
    gfx_set_draw_mode_for_texture_page(&frame_record->frame.text_draw_mode, MENU_TEXTURE_PAGE_TEXT_IMAGES);
    gfx_set_draw_mode_for_texture_page(&frame_record->frame.image_draw_mode, MENU_TEXTURE_PAGE_ITEM_ICONS);

    SetTile(&frame_record->frame.tiles[0]);
    SetSemiTrans(&frame_record->frame.tiles[0], 1);
    setRGB0(&frame_record->frame.tiles[0], 0x30, 0x30, 0x30);
    frame_record->frame.tiles[0].w = 16;
    frame_record->frame.tiles[0].h = 90;
    frame_record->frame.tiles[0].x0 = s_status_screen_panel_rect.x;
    frame_record->frame.tiles[0].y0 = s_status_screen_panel_rect.y + 1;
    mem_copy_bytes_nonempty(&frame_record->frame.tiles[1], &frame_record->frame.tiles[0], sizeof(TILE));
    frame_record->frame.tiles[0].x0 += 18;
    frame_record->frame.tiles[1].x0 += 124;

    line = frame_record->frame.lines;
    for (i = 0; i < 8 * MENU_STATUS_SCREEN_LINE_SIZE; i += MENU_STATUS_SCREEN_LINE_SIZE) {
        SetLineF2(line);
        SetSemiTrans(line, 1);
        setRGB0(line, s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_R],
            s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_G],
            s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_B]);
        setXY2(line, s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_X0] + s_status_screen_panel_rect.x,
            s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_Y0] + s_status_screen_panel_rect.y,
            s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_X1] + s_status_screen_panel_rect.x,
            s_status_screen_line_layout[i + MENU_STATUS_SCREEN_LINE_Y1] + s_status_screen_panel_rect.y);
        line++;
    }

    menu_init_sprite_array(&frame_record->frame.sprites[0], 0xC, getClut(960, 501));
    menu_init_sprite_array(&frame_record->frame.sprites[12], 7, MENU_CLUT_NORMAL);

    /* Each arm copies all four rows itself; the compiler cross-jumps the
     * common tails, leaving only the first call's table loads in the arms. */
    if (g_unit_panel_selected_unit_fields.state.two_hands != 0) {
        mem_copy_bytes_nonempty(
            &s_status_screen_skillset_sprite_layouts[2], s_status_screen_two_hands_layouts, 2 * sizeof(image_layout_t));
        mem_copy_bytes_nonempty(&s_status_screen_skillset_sprite_layouts[14], &s_status_screen_two_hands_layouts[2],
            2 * sizeof(image_layout_t));
        mem_copy_bytes_nonempty(
            &s_status_screen_monster_sprite_layouts[2], s_status_screen_two_hands_layouts, 2 * sizeof(image_layout_t));
        mem_copy_bytes_nonempty(&s_status_screen_monster_sprite_layouts[14], &s_status_screen_two_hands_layouts[2],
            2 * sizeof(image_layout_t));
    } else {
        mem_copy_bytes_nonempty(&s_status_screen_skillset_sprite_layouts[2], s_status_screen_separate_hand_layouts,
            2 * sizeof(image_layout_t));
        mem_copy_bytes_nonempty(&s_status_screen_skillset_sprite_layouts[14], &s_status_screen_separate_hand_layouts[2],
            2 * sizeof(image_layout_t));
        mem_copy_bytes_nonempty(&s_status_screen_monster_sprite_layouts[2], s_status_screen_separate_hand_layouts,
            2 * sizeof(image_layout_t));
        mem_copy_bytes_nonempty(&s_status_screen_monster_sprite_layouts[14], &s_status_screen_separate_hand_layouts[2],
            2 * sizeof(image_layout_t));
    }

    /* These sprite and rectangle records share the fields read by the image loader. */
    if (g_unit_panel_selected_unit_fields.state.generic_monster == 0) {
        for (i = 0; i < 19; i++) {
            gfx_set_image_primitive_layout(&frame_record->frame.sprites[i], &g_menu_texture_origin,
                &s_status_screen_panel_rect, &s_status_screen_skillset_sprite_layouts[i]);
        }
    } else {
        for (i = 0; i < 19; i++) {
            gfx_set_image_primitive_layout(&frame_record->frame.sprites[i], &g_menu_texture_origin,
                &s_status_screen_panel_rect, &s_status_screen_monster_sprite_layouts[i]);
        }
    }

    menu_init_sprite_array(&frame_record->frame.sprites[19], 5, getClut(960, 499));
    for (i = 0; i < 5; i++) {
        gfx_set_image_primitive_layout(&frame_record->frame.sprites[19 + i], &g_gfx_item_icon_image_location,
            &s_status_screen_panel_rect, &s_status_screen_item_icon_layouts[i]);
        item_set_icon_sprite(
            &frame_record->frame.sprites[19 + i], g_unit_panel_selected_unit_fields.state.equipment[i]);
    }

    buffer = menu_alloc_buffer(0xC80);
    mem_zero_words(buffer, 0xC80);
    g_menu_window_text_pen.stride = 80;
    menu_text_set_origin(0, 0);
    for (i = 0; i < 5; i++) {
        value = g_unit_panel_selected_unit_fields.state.equipment[i] + TEXT_ID_ITEM_NAME_BASE;
        if ((u16)g_unit_panel_selected_unit_fields.state.equipment[i] == 0xFFFF) {
            g_menu_window_text_pen.rect.y += 16;
        } else {
            text_render_entry_to_image(value, buffer, &g_menu_window_text_pen);
            g_menu_window_text_pen.rect.y += 16;
        }
    }
    LoadImage(&s_status_screen_equipment_text_rect, (u32*)buffer);
    /* Give the upload a frame before the buffer is cleared for the ability names. */
    thread_yield();

    mem_zero_words(buffer, 0xC80);
    g_menu_window_text_pen.stride = 80;
    menu_text_set_origin(0, 0);
    for (i = 0; i < 2; i++) {
        value = g_unit_panel_selected_unit_fields.state.ability_ids[i] + TEXT_ID_SKILLSET_NAME_SOURCE_BASE;
        if (g_unit_panel_selected_unit_fields.state.generic_monster != 0) {
            value = g_unit_panel_selected_unit_fields.state.ability_ids[i] + TEXT_ID_ABILITY_NAME_BASE;
        }
        if ((u16)g_unit_panel_selected_unit_fields.state.ability_ids[i] == MENU_STATUS_PANEL_LABEL_NONE) {
            g_menu_window_text_pen.rect.y += 16;
        } else {
            text_render_entry_to_image(value, buffer, &g_menu_window_text_pen);
            g_menu_window_text_pen.rect.y += 16;
        }
    }
    for (i = 2; i < 5; i++) {
        value = g_unit_panel_selected_unit_fields.state.ability_ids[i] + TEXT_ID_ABILITY_NAME_BASE;
        if ((u16)g_unit_panel_selected_unit_fields.state.ability_ids[i] == MENU_STATUS_PANEL_LABEL_NONE) {
            g_menu_window_text_pen.rect.y += 16;
        } else {
            text_render_entry_to_image(value, buffer, &g_menu_window_text_pen);
            g_menu_window_text_pen.rect.y += 16;
        }
    }

    /* A monster's empty ability rows move their sprites off screen. */
    if (g_unit_panel_selected_unit_fields.state.generic_monster != 0) {
        for (i = 0; i < 5; i++) {
            if ((u16)g_unit_panel_selected_unit_fields.state.ability_ids[i] == MENU_STATUS_PANEL_LABEL_NONE) {
                frame_record->frame.sprites[7 + i].x0 -= 512;
            }
        }
    }

    LoadImage(&s_status_screen_ability_text_rect, (u32*)buffer);
    thread_yield();
    menu_free_memory(buffer);

    mem_copy_bytes_nonempty(&records[1], frame_record, sizeof(status_screen_frame_t));
    records[0].numeric_frame = &numeric_frame.primitives;
    records[1].numeric_frame = &g_status_screen_numeric_frame;
    unit_panel_init_numeric_frame(&s_status_screen_panel_rect, records[0].numeric_frame);
    unit_panel_init_numeric_frame(&s_status_screen_panel_rect, records[1].numeric_frame);

    thread_start(THREAD_SLOT_TILE_INFO_PANEL, status_screen_numbers_thread);
    thread_set_parameters(THREAD_SLOT_TILE_INFO_PANEL, 0, 0, 0);
    thread_yield();

    frame = 0;
    for (;;) {
        thread_yield();
        frame_record = &records[frame & 1];
        menu_build_scaled_draw_area_pair_swapped(
            &frame_record->draw_areas, &s_status_screen_draw_area_rect, frame, g_gfx_screen_polarity);
        if (g_menu_input_lock_mode == 0 && g_help_open == 0 && thread_current_get_parameter_3() != 0) {
            break;
        }

        /* Dim while the status list started below runs in the slot before this thread. */
        value = thread_is_running_asm(g_thread_current_id - 1);
        for (i = 0; i < 19; i++) {
            frame_record->frame.sprites[i].clut = s_status_screen_sprite_clut_pairs[i][value];
        }
        for (i = 0; i < 5; i++) {
            if (value != 0) {
                SetShadeTex(&frame_record->frame.sprites[19 + i], 0);
                /* Spelled from sprites[i]: the target's store pointer walks
                 * frame_record + i * 0x14 with the item-icon bias in the
                 * displacement; sprites[19 + i] adds the base per store. */
                (&frame_record->frame.sprites[i])[19].r0 = 0x40;
                (&frame_record->frame.sprites[i])[19].g0 = 0x40;
                (&frame_record->frame.sprites[i])[19].b0 = 0x80;
            } else {
                SetShadeTex(&frame_record->frame.sprites[19 + i], 1);
            }
        }
        if (value == 0) {
            unit_panel_set_numeric_frame_normal_colors(frame_record->numeric_frame);
        } else {
            unit_panel_set_numeric_frame_dimmed_colors(frame_record->numeric_frame);
        }

        if (menu_can_accept_input() != 0) {
            if (g_script_event_input & PSX_PAD_CROSS) {
                thread_set_parameters(THREAD_SLOT_TILE_INFO_PANEL, 0, 0, 1);
                break;
            }
            if ((g_script_event_input & PSX_PAD_CIRCLE) && thread_is_running_asm(THREAD_SLOT_MENU_BUILDING) == 0
                && (battle_unit_has_any_current_status(g_unit_panel_selected_unit.battle_unit_id) != 0
                    || (g_unit_panel_selected_unit_fields.state.generic_monster == 0
                        && g_unit_panel_selected_unit_status.team_kind != 1))) {
                thread_start(g_thread_current_id - 1, status_screen_status_list_thread);
                thread_set_parameters(
                    g_thread_current_id - 1, (s32)&g_menu_thread_menu_data[COMMAND_MENU_STATUS_LIST], 0, 0);
            }
        }

        gfx_draw_or_append_gpu_primitive(&frame_record->draw_areas.areas[1]);
        for (i = 0; i < 12; i++) {
            gfx_draw_or_append_gpu_primitive(&frame_record->frame.sprites[i]);
        }
        for (i = 14; i < 19; i++) {
            gfx_draw_or_append_gpu_primitive(&frame_record->frame.sprites[i]);
        }
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.frame_draw_mode);
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.sprites[12]);
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.sprites[13]);
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.text_draw_mode);
        for (i = 0; i < 5; i++) {
            if ((u16)g_unit_panel_selected_unit_fields.state.equipment[i] != 0xFFFF) {
                gfx_draw_or_append_gpu_primitive(&frame_record->frame.sprites[19 + i]);
            }
        }
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.image_draw_mode);
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.tiles[0]);
        gfx_draw_or_append_gpu_primitive(&frame_record->frame.tiles[1]);
        for (i = 0; i < 8; i++) {
            gfx_draw_or_append_gpu_primitive(&frame_record->frame.lines[i]);
        }
        frame++;
        unit_panel_submit_numeric_frame(frame_record->numeric_frame);
        gfx_draw_or_append_gpu_primitive(&frame_record->draw_areas.areas[0]);
    }

    /* Return the panels to the bottom; step 6 starts the summary panel's bounce there,
     * and it resets the step to 0 when the bounce ends. */
    g_unit_view_hovered_stats_rect.y = 170;
    s_unit_view_summary_panel_rect.y = 170;
    g_menu_panel_fade_mode = MENU_PANEL_FADE_IN;
    s_unit_view_stats_bounce_step = 6;
    sound_queue_cancel();
    do {
        thread_yield();
    } while (s_unit_view_stats_bounce_step != 0);

    thread_start(THREAD_SLOT_TILE_INFO_PANEL, unit_view_tile_info_thread);
    thread_set_parameters(THREAD_SLOT_TILE_INFO_PANEL, 0, 0, 0);
    g_thread_contexts[THREAD_SLOT_TILE_INFO_PANEL].task_id = THREAD_TASK_TILE_INFO_PANEL;
    g_menu_overlay_state = 0;
    status_screen_leave_selection();
    command_open_menu(g_command_current_id);
    thread_current_exit();
}

/* Empty in BATTLE and WORLD; in BATTLE it sits between
 * status_screen_thread and menu_can_accept_input. Nothing on the
 * disc calls it or points at it; the name is a neutral placeholder until a
 * reference turns up. */
void menu_noop_3(void) {
}
