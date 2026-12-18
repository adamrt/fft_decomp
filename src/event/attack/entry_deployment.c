/* Place the party on each squad’s deployment tiles, run its status and help
 * panels, and return the completed coordinates to the battle loader. */

#include "fft/battle/deploy.h"
#include "fft/game/ability.h"
#include "fft/game/battle_unit.h"
#include "fft/game/item.h"
#include "fft/game/party_unit.h"
#include "fft/game/skillset.h"
#include "fft/gfx/fade.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/gfx/portrait.h"
#include "fft/gfx/zodiac.h"
#include "fft/map/map.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_list.h"
#include "fft/party/unit_panel.h"
#include "fft/script/script.h"
#include "fft/script/script_variable.h"
#include "fft/sys/memory.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/pad.h"
#include "psx/types.h"

extern POLY_FT4 g_zodiac_primitives[2][30];

/* deployment state */
typedef enum placement_orientation {
    DEPLOY_ORIENTATION_NORMAL = 0,
    DEPLOY_ORIENTATION_ROTATE_90 = 1,
    DEPLOY_ORIENTATION_ROTATE_180 = 2,
    DEPLOY_ORIENTATION_ROTATE_270 = 3
} placement_orientation_e;

enum { DEPLOY_ORIENTATION_MASK = 0x0f };

extern deploy_squad_t* g_deploy_current_squad_data;
extern s32 g_deploy_second_pass;
extern u8 g_deploy_valid_tiles[DEPLOY_GRID_SIZE][DEPLOY_GRID_SIZE];
extern unit_deployment_coordinates_t g_deploy_unit_map_coordinates[12];
extern s32 g_deploy_deployed_unit_count;
extern s32 g_deploy_pending_roster_index;
extern s16 g_deploy_notice_result;
extern s16 g_deploy_confirm_prompt_result;
extern s16 g_deploy_confirm_result;

/* Cleared with the deployed-unit count when the deploy screen opens; nothing
 * in ATTACK reads it. */
extern s32 g_deploy_cleared_word;

/* menu and cursors */
/* g_deploy_menu_state: what the deployment cursor is over. It selects
 * the button hint build_button_hint draws. */
typedef enum placement_state {
    DEPLOY_MENU_CLOSED = -1,       /* attack_deployment_entrypoint is done */
    DEPLOY_MENU_EMPTY_TILE = 0,    /* a unit can be placed here */
    DEPLOY_MENU_BLOCKED_TILE = 1,  /* not a deployment tile, or the squad is full */
    DEPLOY_MENU_SELECTED_UNIT = 2, /* the tile of the selected roster unit */
    DEPLOY_MENU_OTHER_UNIT = 3,    /* another placed unit */
    DEPLOY_MENU_SWAP_UNIT = 4,     /* the second cursor over a unit other than the picked one */
    DEPLOY_MENU_HIDDEN = 5         /* between squads and in tiles-only mode: no hint */
} placement_state_e;

typedef enum placement_entry {
    DEPLOY_ENTRY_NOTICE = 2,
    DEPLOY_ENTRY_CONFIRM_PROMPT = 3,
    DEPLOY_ENTRY_CONFIRM_CHOICE = 4,
    DEPLOY_ENTRY_COUNT = 5
} placement_entry_e;

extern image_layout_t g_deploy_button_hint_cells[4];
static s32 s_deploy_arrow_position_mode;
static s32 s_deploy_menu_state; /* placement_state_e */
static s32 s_deploy_active_cursor;
static s32 s_deploy_grid_slide_x;
static s32 s_deploy_grid_slide_y;
extern POLY_FT4* g_deploy_cursor_0_poly;
extern s32 g_deploy_cursor_0_submitted;
extern POLY_FT4* g_deploy_cursor_1_poly;
extern s32 g_deploy_cursor_1_submitted;
extern palette_t g_deploy_cursor_clut;
extern RECT g_deploy_cursor_clut_rect;
extern palette_t g_deploy_cursor_palette_cycle[2];
extern const palette_t g_deploy_cursor_palette_source[2];
extern u32 g_deploy_cursor_texture_data[8]; /* row 0 of the 16x3 upload; rows 1-2 are g_deploy_cursor_palette_source */
extern RECT g_deploy_cursor_texture_rect;

/* screen graphics */
/* Textured deployment banner followed by its two triangle packets. */
typedef struct arrow_gfx {
    POLY_FT4 poly;  /* 0x00 */
    POLY_F3 tri[2]; /* 0x28 */
} arrow_gfx_t;
typedef char arrow_gfx_size_must_be_80[sizeof(arrow_gfx_t) == 80 ? 1 : -1];

/* One half of the double-buffered deployment-screen primitive block
 * (g_deploy_render_buffers). The 5-by-5 valid-tile sprites occupy its
 * head; the two cursors each own a marker quad ([n][0], bobbing above the
 * tile) and a tile-highlight diamond ([n][1]), positioned from
 * g_deploy_cursor_row/column[n]. */
typedef struct placement_buffer {
    SPRT tiles[DEPLOY_GRID_SIZE][DEPLOY_GRID_SIZE]; /* 0x000 */
    POLY_FT4 unit_quads[10];                        /* 0x1f4 */
    POLY_FT4 status[30];                            /* 0x384 */
    arrow_gfx_t screen_arrow;                       /* 0x834 */
    POLY_FT4 button_hints[4];                       /* 0x884 */
    POLY_FT4 cursor[2][2];                          /* 0x924 */
    DR_MODE draw_mode_9c4;                          /* 0x9c4 */
    DR_MODE draw_mode_9d0;                          /* 0x9d0 */
    DR_MODE draw_mode_9dc;                          /* 0x9dc */
    DR_MODE draw_mode_9e8;                          /* 0x9e8 */
    DR_MODE draw_mode_9f4;                          /* 0x9f4 */
    DR_MODE menu_draw_mode;                         /* 0xa00 */
    DR_OFFSET world_offset;                         /* 0xa0c */
    point16_t world_position;                       /* 0xa18; draw-offset input */
    DR_OFFSET screen_offset;                        /* 0xa1c */
    point16_t screen_position;                      /* 0xa28; draw-offset input */
} placement_buffer_t;
typedef char placement_buffer_size_must_be_2604[(sizeof(placement_buffer_t) == 2604) ? 1 : -1];

extern placement_buffer_t g_deploy_render_buffers[2];
extern u32 g_deploy_arrow_clut_data[8]; /* the 16x1 CLUT of g_deploy_arrow_clut_rect */
extern RECT g_deploy_arrow_clut_rect;
extern rgba5551_t g_deploy_tile_clut_buffer[48];
extern const palette_t g_deploy_tile_clut_data[3];
extern RECT g_deploy_tile_clut_rect;
extern RECT g_deploy_sprite_copy_source_rect;
extern point16_t g_deploy_sprite_copy_destination;
extern image_layout_t g_deploy_text_graphic_params[9];
extern POLY_FT4 g_deploy_text_polys[2][9];
extern s32 g_deploy_text_reveal_heights[9];
extern s32 g_deploy_text_reveal_steps[9];
extern RECT g_deploy_text_screen_origin;
extern zodiac_draw_context_t g_deploy_zodiac_draw_context;
extern point16_t g_deploy_texture_origin;
extern palette_t g_deploy_unit_marker_clut_buffer;
extern RECT g_deploy_unit_marker_clut_source_rect;
extern RECT g_deploy_unit_marker_clut_rect;
extern RECT g_deploy_semitrans_tile_clut_rect;

/* threads and panels */
/* Slots of the deployment screen's own threads; the screen itself runs in
 * THREAD_BORROWED_SLOT_DEPLOYMENT and its panels in the
 * thread_screen_slot_e slots (unit status 8, character status 9,
 * numeric panel 12). */
typedef enum placement_thread_slot {
    DEPLOY_THREAD_SLOT_HELP_CURSOR = 3,      /* deploy_help_cursor_thread */
    DEPLOY_THREAD_SLOT_ROSTER_STEP = 4,      /* roster_next_thread and _previous_roster_unit */
    DEPLOY_THREAD_SLOT_NOTICE = 13,          /* the notice shown for an invalid deployment input */
    DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS = 14, /* labels_draw_thread, then the map title */
    DEPLOY_THREAD_SLOT_DEPLOY_RENDER = 15    /* render_thread */
} placement_thread_slot_e;

/* The same slots while the confirm prompt or the unit detail view is up. */
typedef enum prompt_thread_slot {
    DEPLOY_PROMPT_THREAD_SLOT_CONFIRM_MENU_CHILD = 3, /* the child of the confirm menu */
    DEPLOY_PROMPT_THREAD_SLOT_CONFIRM_MENU = 4,       /* the menu that sets g_deploy_confirm_result */
    DEPLOY_PROMPT_THREAD_SLOT_DETAIL_MARKER = 13      /* a wait-forever thread while the unit detail panels are open */
} prompt_thread_slot_e;

/* Row actions and windows share the deployment screen's native data block. */
static s16 s_deploy_menu_row_actions[4] = { -1, DEPLOY_ENTRY_CONFIRM_CHOICE, -2, -2 };
static menu_entry_t s_deploy_menu_entries[DEPLOY_ENTRY_COUNT] = {
    /* Two retained text windows precede the deployment dialogs. */
    { { 384, 32 }, 64, 32, { 137, 88, 64, 32 }, { { 0, 0, 64, 32 }, 0, 0 }, 0x505c, 0, 0, { 0 }, 0, 0, 0, { 0 }, 0, 0,
        0, 0 },
    { { 384, 0 }, 64, 32, { 137, 116, 64, 32 }, { { 0, 0, 64, 32 }, 0, 0 }, 0x505d, 0, 0, { 0 }, 0, 0, 0, { 0 }, 0, 0,
        0, 0 },
    /* Notice, confirmation prompt and confirmation choices. */
    { { 384, 64 }, 0, 0, { 0, 88, 0, 0 }, { { 0, 0, 0, 0 }, 0, 0 }, (s16)0x8002, 0, 1, { 0 },
        &s_deploy_menu_row_actions[0], menu_icon_linked_entry_thread, MENU_ICON_HEADER_CHECK, { 0 }, 0,
        &g_deploy_notice_result, 0, 0 },
    { { 384, 0 }, 0, 0, { 0, 88, 0, 0 }, { { 0, 0, 0, 0 }, 0, 0 }, 0x509c, 0, 1, { 0 }, &s_deploy_menu_row_actions[1],
        menu_icon_linked_entry_thread, MENU_ICON_HEADER_CHECK, { 0 }, 0, &g_deploy_confirm_prompt_result, 0, 0 },
    { { 384, 64 }, 40, 48, { 0, 88, 40, 48 }, { { 0, 0, 40, 48 }, 0, 0 }, 0x5012, 1, 2, { 0 },
        &s_deploy_menu_row_actions[2], menu_icon_selection_thread, MENU_ICON_HEADER_NONE, { 0 }, 0,
        &g_deploy_confirm_result, 0, 0 }
};

static unit_panel_thread_t s_deploy_status_display_thread_params = { 0 };
static unit_panel_thread_t s_deploy_numbers_thread_params = { 0 };
static unit_panel_thread_t s_deploy_character_status_frame_config = { 0 };
static s32 s_deploy_cursor_column[2] = { 2, 2 };
static s32 s_deploy_cursor_row[2] = { 2, 2 };

/* Deployment messages, which ATTACK binds at text id 0x9000, that the notice entry (menu entry 2)
 * shows. */
enum {
    DEPLOY_NOTICE_NO_UNIT_PLACED = 0x900b,
    DEPLOY_NOTICE_SQUAD_FULL = 0x900c,
    DEPLOY_NOTICE_RAMZA_REQUIRED = 0x900d
};

static void build_unit_quads(s32 column, s32 row, s32 index, POLY_FT4* poly);
static void update_roster_input(void);
static void init_cursors(void);
static void build_valid_tiles(SPRT* sprites);
static void render_thread(void);
static void roster_next_thread(void);
static void roster_previous_thread(void);
static void select_first_deployable(void);
static void update_cursors(s32 frame, placement_buffer_t* buffer);
static void labels_draw_thread(void);
static void init_unit_quads(void);

/* Return 1 when the roster unit stands on one of the current squad's 5x5 deployment tiles.
 * ATTACK also links this body as deploy_is_roster_unit_deployed before the shared thread wait helper. */
s32 deploy_has_roster_unit_on_tiles(s32 roster_id) {
    s32 row;
    s32 column;

    for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
        for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
            if (g_deploy_roster_id_by_tile[row][column] == roster_id) {
                return 1;
            }
        }
    }
    return 0;
}

/* Take roster unit `roster_id` off the 5x5 deployment grid by clearing the first tile
 * that holds it. */
static void clear_roster_unit_tile(s32 roster_id) {
    s32 row;
    s32 column;

    for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
        for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
            if (g_deploy_roster_id_by_tile[row][column] == roster_id) {
                g_deploy_roster_id_by_tile[row][column] = DEPLOY_ROSTER_ID_NONE;
                return;
            }
        }
    }
}

/* Move roster unit `roster_id` to deployment tile (column, row), swapping it
 * with whatever that tile held. Does nothing when the unit is not on the
 * grid. */
static void swap_roster_unit_tile(s32 column, s32 row, s32 roster_id) {
    s32 scan_row;
    s32 scan_column;
    s32 old_value;
    for (scan_row = 0; scan_row < DEPLOY_GRID_SIZE; scan_row++) {
        for (scan_column = 0; scan_column < DEPLOY_GRID_SIZE; scan_column++) {
            old_value = g_deploy_roster_id_by_tile[scan_row][scan_column];
            if (old_value == roster_id) {
                g_deploy_roster_id_by_tile[scan_row][scan_column] = g_deploy_roster_id_by_tile[row][column];
                g_deploy_roster_id_by_tile[row][column] = old_value;
                return;
            }
        }
    }
}

/* Empty the deployment tables: the 5x5 grid of roster ids by tile and the
 * four squads' roster id lists. */
static void clear_placement_tables(void) {
    s32 row;
    s32 column;

    for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
        for (column = DEPLOY_GRID_SIZE - 1; column >= 0; column--) {
            g_deploy_roster_id_by_tile[row][column] = DEPLOY_ROSTER_ID_NONE;
        }
    }
    for (row = 0; row < DEPLOY_SQUAD_COUNT; row++) {
        for (column = DEPLOY_GRID_TILE_COUNT - 1; column >= 0; column--) {
            g_deploy_roster_ids_by_squad[row][column] = DEPLOY_ROSTER_ID_NONE;
        }
    }
}

/* ATTACK deployment controller: runs the formation screen for every squad of
 * the scenario, then writes the deployed units' map coordinates and starts
 * the map title.
 *
 * The per-squad unit count walks rows with explicit pointers rather than nested loops: loop.c would
 * otherwise hoist its 0xff compare and grid base inside the squad loop first,
 * and those already-moved registers double the squad loop's cost estimate so
 * the constant 2 below is no longer hoisted as in the target.
 *
 * The first-row `end` store is dead (the row loop recomputes it) but is
 * required: it gives `tiles` a second use, so loop.c does not substitute the
 * grid address back into its only use. `tiles` then stays a movable that
 * joins the squad loop's other grid-address loads, which yields the target's
 * hoisted register order and its `move a0,s7` row-pointer start. */
void attack_deployment_entrypoint(void) {
    s32 transition;
    s32 first_pass = 1;
    s32 i;
    s32 row;
    s32 column;
    s32 cursor;
    s32 tile;
    s32 count;
    s32 orientation;
    u8* row_entries;
    u8* entry;
    u8* end;
    u8 flags;
    u32* input;
    unit_deployment_coordinates_t* slots;
    u8* tiles;
    u8 cursor_unit;

    g_menu_thread_menu_data = s_deploy_menu_entries;
    MoveImage(
        &g_deploy_sprite_copy_source_rect, g_deploy_sprite_copy_destination.x, g_deploy_sprite_copy_destination.y);
    LoadImage(&g_deploy_arrow_clut_rect, g_deploy_arrow_clut_data);
    thread_yield();

    g_deploy_current_squad_id = script_variable_get(SCRIPT_VAR_DEPLOYMENT_PRIMARY_SQUAD_ID);
    g_deploy_current_squad_data = &g_deploy_squad_data[g_deploy_current_squad_id];
    script_set_event_speed(1);
    g_fade_event_level = 0xff;
    thread_yield();

    /* The grid and the status panel start 0x9c pixels off screen; the first squad slides them in. */
    s_deploy_grid_slide_y = 156;
    g_deploy_deployed_unit_count = 0;
    g_deploy_cleared_word = 0;
    g_deploy_selected_roster_index = 0;
    s_deploy_menu_state = DEPLOY_MENU_EMPTY_TILE;
    s_deploy_active_cursor = 0;
    s_deploy_status_display_thread_params.position.y = -156;
    /* Prompt icon states (see unit_panel_build_button_prompts): 0xff hidden,
     * 0 lit, 1 dimmed; 7 shows a press then lights, 0x11 a press then dims, 0xc0 fades in. */
    for (i = 0; i < 5; i++) {
        g_unit_panel_button_prompt_animation[i] = 0xff;
    }

    mem_copy_bytes_nonempty(g_deploy_cursor_palette_cycle, g_deploy_cursor_palette_source, 0x40);
    clear_placement_tables();
    build_valid_tiles(g_deploy_render_buffers[0].tiles[0]);

    /* When Ramza (roster id 0) must deploy, place him on the first valid tile. */
    if (script_variable_get(SCRIPT_VAR_RAMZA_MANDATORY_IN_SQUAD) != 0) {
        for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
            for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
                if (g_deploy_valid_tiles[row][column] != 0) {
                    g_deploy_roster_id_by_tile[row][column] = 0;
                    goto ramza_placed; /* leave both loops */
                }
            }
        }
    }

ramza_placed:
    thread_start(DEPLOY_THREAD_SLOT_DEPLOY_RENDER, render_thread);
    thread_set_parameters(DEPLOY_THREAD_SLOT_DEPLOY_RENDER, 0, 0, 0);
    select_first_deployable();
    thread_start(THREAD_SCREEN_SLOT_UNIT_STATUS, unit_panel_banner_thread);
    thread_set_parameters(THREAD_SCREEN_SLOT_UNIT_STATUS, (s32)&s_deploy_status_display_thread_params, 0, 0);

    /* transition: 0 for the first squad, 1 after CROSS went back a squad, 2 after START moved on. */
    transition = 0;
    for (g_deploy_current_squad = 0; g_deploy_current_squad < script_variable_get(SCRIPT_VAR_DEPLOYMENT_SQUAD_COUNT);
        g_deploy_current_squad++) {
        g_deploy_current_squad_id
            = script_variable_get(g_deploy_current_squad + SCRIPT_VAR_DEPLOYMENT_PRIMARY_SQUAD_ID);
        g_deploy_current_squad_data = &g_deploy_squad_data[g_deploy_current_squad_id];
        if (script_variable_get(SCRIPT_VAR_WORLD_DEBUG_BATTLE_STYLE) != 0) {
            g_deploy_current_squad_data->unit_limit = 4;
        }

        g_deploy_deployed_unit_count = 0;
        s_deploy_menu_state = DEPLOY_MENU_HIDDEN;
        s_deploy_active_cursor = 0;
        /* Count the units already on this squad's grid. */
        row = 0;
        tiles = g_deploy_roster_id_by_tile[0];
        end = tiles + DEPLOY_GRID_SIZE;
        row_entries = tiles;
        /* Label loops on purpose: with the loop notes of a for or do-while,
           the four cursor stores below share one `li 2`, where the target
           loads 2 into two registers. */
    count_row:
        entry = row_entries;
        end = row_entries + DEPLOY_GRID_SIZE;
    count_entry:
        if (*entry++ != DEPLOY_ROSTER_ID_NONE) {
            g_deploy_deployed_unit_count++;
        }
        if ((s32)entry < (s32)end) {
            goto count_entry;
        }
        row++;
        row_entries += DEPLOY_GRID_SIZE;
        if (row < DEPLOY_GRID_SIZE) {
            goto count_row;
        }

        thread_wait_inactive(DEPLOY_THREAD_SLOT_ROSTER_STEP);
        g_deploy_pending_roster_index = -1;
        /* Both cursors start on the first placed unit, else at the grid center. */
        s_deploy_cursor_column[0] = 2;
        s_deploy_cursor_row[0] = 2;
        s_deploy_cursor_column[1] = 2;
        s_deploy_cursor_row[1] = 2;
        for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
            for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
                if (g_deploy_roster_id_by_tile[row][column] != DEPLOY_ROSTER_ID_NONE) {
                    s_deploy_cursor_column[0] = column;
                    s_deploy_cursor_row[0] = row;
                    s_deploy_cursor_column[1] = column;
                    s_deploy_cursor_row[1] = row;
                    g_deploy_pending_roster_index = g_deploy_roster_id_by_tile[row][column];
                    goto cursor_placed; /* leave both loops */
                }
            }
        }

    cursor_placed:
        /* Only a squad change steps the roster: to the first placed unit, or on from a
         * selected unit this squad cannot field. */
        if (transition == 0) {
            g_deploy_pending_roster_index = -1;
        }
        deploy_find_deployable_units();
        if (transition != 0
            && (g_deploy_roster_unit_deployable[g_deploy_selected_roster_index] != 1
                || g_deploy_pending_roster_index != -1)
            && g_deploy_pending_roster_index != g_deploy_selected_roster_index) {
            thread_start(DEPLOY_THREAD_SLOT_ROSTER_STEP, roster_next_thread);
        }

        /* Slide the new squad's grid in from the side opposite the old one's exit. */
        if (transition == 1) {
            thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 1);
            s_deploy_grid_slide_x = 256;
            for (i = 0; i < 5; i++) {
                if (g_unit_panel_button_prompt_animation[i] < 2) {
                    g_unit_panel_button_prompt_animation[i] = 1;
                }
            }
            for (i = 0; i < 0x100; i += 8) {
                s_deploy_grid_slide_x -= 8;
                thread_yield();
            }
        } else if (transition == 2) {
            thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 1);
            s_deploy_grid_slide_x = -256;
            for (i = 0; i < 5; i++) {
                if (g_unit_panel_button_prompt_animation[i] < 2) {
                    g_unit_panel_button_prompt_animation[i] = 1;
                }
            }
            for (i = 0; i < 0x100; i += 8) {
                s_deploy_grid_slide_x += 8;
                thread_yield();
            }
        }

        /* The first squad fades the screen in and slides the panel and grid into place. */
        if (first_pass != 0) {
            g_fade_event_level = 0xff;
            while (1) {
                if (s_deploy_status_display_thread_params.position.y != 0) {
                    s_deploy_status_display_thread_params.position.y += 4;
                }
                if (g_fade_event_level != 0) {
                    g_fade_event_level -= 0x10;
                    if (g_fade_event_level < 0) {
                        g_fade_event_level = 0;
                    }
                }
                /* Start the icon fade-in as the panel slide nears its end. */
                if (s_deploy_status_display_thread_params.position.y == -8) {
                    for (i = 0; i < 5; i++) {
                        g_unit_panel_button_prompt_animation[i] = 0xc0;
                    }
                }
                if (s_deploy_grid_slide_y != 0) {
                    s_deploy_grid_slide_y -= 4;
                }
                if (g_fade_event_level == 0 && s_deploy_status_display_thread_params.position.y == 0
                    && s_deploy_grid_slide_y == 0) {
                    break;
                }
                thread_yield();
            }
            first_pass = 0;
        } else {
            g_unit_panel_button_prompt_animation[0] = 0;
            g_unit_panel_button_prompt_animation[1] = 0;
            g_unit_panel_button_prompt_animation[3] = 0;
        }

        thread_start(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, labels_draw_thread);
        thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 0);

        /* Placement loop, one pass per frame, until START or CROSS leaves the squad. */
        while (1) {
            thread_yield();
            s_deploy_status_display_thread_params.style
                = deploy_is_roster_unit_deployed(g_deploy_selected_roster_index);
            input = script_get_controller_input_pointer(0);
            if (*input & PSX_PAD_SELECT) {
                thread_start(DEPLOY_THREAD_SLOT_HELP_CURSOR, deploy_help_cursor_thread);
                thread_set_parameters(DEPLOY_THREAD_SLOT_HELP_CURSOR, 1, 0, 0);
                thread_wait_inactive(DEPLOY_THREAD_SLOT_HELP_CURSOR);
            }

            /* Update the idle icons (state below 2) for the cursor tile and the unit count. */
            if (g_unit_panel_button_prompt_animation[2] < 2) {
                cursor_unit = g_deploy_roster_id_by_tile[s_deploy_cursor_row[s_deploy_active_cursor]]
                                                        [s_deploy_cursor_column[s_deploy_active_cursor]];
                if (cursor_unit != DEPLOY_ROSTER_ID_NONE) {
                    g_unit_panel_button_prompt_animation[2] = 0;
                } else {
                    g_unit_panel_button_prompt_animation[2] = 1;
                }
            }
            if (!thread_is_running(DEPLOY_PROMPT_THREAD_SLOT_DETAIL_MARKER)
                && g_unit_panel_button_prompt_animation[3] < 2) {
                g_unit_panel_button_prompt_animation[3] = 0;
            }
            if (g_unit_panel_button_prompt_animation[4] < 2) {
                if (g_deploy_deployed_unit_count == 0) {
                    g_unit_panel_button_prompt_animation[4] = 1;
                } else {
                    g_unit_panel_button_prompt_animation[4] = 0;
                }
            }

            /* The grid is isometric: a higher column draws up and to the left, a higher row
             * up and to the right. */
            cursor = s_deploy_active_cursor != 0;
            if (*input & PSX_PAD_LEFT) {
                if (s_deploy_cursor_column[cursor] < DEPLOY_GRID_SIZE - 1) {
                    s_deploy_cursor_column[cursor]++;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                }
            }
            if (*input & PSX_PAD_RIGHT) {
                if (s_deploy_cursor_column[cursor] > 0) {
                    s_deploy_cursor_column[cursor]--;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                }
            }
            if (*input & PSX_PAD_UP) {
                if (s_deploy_cursor_row[cursor] < DEPLOY_GRID_SIZE - 1) {
                    s_deploy_cursor_row[cursor]++;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                }
            }
            if (*input & PSX_PAD_DOWN) {
                if (s_deploy_cursor_row[cursor] > 0) {
                    s_deploy_cursor_row[cursor]--;
                    g_sound_pending_sfx_id = SOUND_SFX_CURSOR_MOVE;
                }
            }

            /* Choose the tile menu for the cursor tile; cursor 1 carries the unit picked up
             * with cursor 0. */
            column = s_deploy_cursor_column[cursor];
            row = s_deploy_cursor_row[cursor];
            if (s_deploy_active_cursor == 0) {
                tile = g_deploy_roster_id_by_tile[row][column];
                if (tile == DEPLOY_ROSTER_ID_NONE) {
                    if (g_deploy_valid_tiles[row][column] != 0
                        && g_deploy_deployed_unit_count < g_deploy_current_squad_data->unit_limit) {
                        s_deploy_menu_state = DEPLOY_MENU_EMPTY_TILE;
                    } else {
                        s_deploy_menu_state = DEPLOY_MENU_BLOCKED_TILE;
                    }
                } else if (g_deploy_selected_roster_index == tile) {
                    s_deploy_menu_state = DEPLOY_MENU_SELECTED_UNIT;
                } else {
                    s_deploy_menu_state = DEPLOY_MENU_OTHER_UNIT;
                }
            } else if (s_deploy_active_cursor == 1) {
                tile = g_deploy_roster_id_by_tile[row][column];
                if (tile == DEPLOY_ROSTER_ID_NONE) {
                    if (g_deploy_valid_tiles[row][column] != 0) {
                        s_deploy_menu_state = DEPLOY_MENU_EMPTY_TILE;
                    } else {
                        s_deploy_menu_state = DEPLOY_MENU_BLOCKED_TILE;
                    }
                } else if (g_deploy_roster_id_by_tile[s_deploy_cursor_row[0]][s_deploy_cursor_column[0]] == tile) {
                    if (g_deploy_selected_roster_index
                        == g_deploy_roster_id_by_tile[s_deploy_cursor_row[0]][s_deploy_cursor_column[0]]) {
                        s_deploy_menu_state = DEPLOY_MENU_SELECTED_UNIT;
                    } else {
                        s_deploy_menu_state = DEPLOY_MENU_OTHER_UNIT;
                    }
                } else {
                    s_deploy_menu_state = DEPLOY_MENU_SWAP_UNIT;
                }
            }

            if (*input & PSX_PAD_START) {
                if (g_deploy_deployed_unit_count == 0) {
                    g_sound_pending_sfx_id = SOUND_SFX_INVALID;
                    /* Notices reuse menu entry 2, retexted with each deployment message. */
                    s_deploy_menu_entries[DEPLOY_ENTRY_NOTICE].text_id = DEPLOY_NOTICE_NO_UNIT_PLACED;
                    thread_start(DEPLOY_THREAD_SLOT_NOTICE, menu_icon_linked_entry_thread);
                    thread_set_parameters(
                        DEPLOY_THREAD_SLOT_NOTICE, (s32)&s_deploy_menu_entries[DEPLOY_ENTRY_NOTICE], 0, 0);
                    thread_wait_inactive(DEPLOY_THREAD_SLOT_NOTICE);
                } else {
                    g_sound_pending_sfx_id = SOUND_SFX_COMPLETE;
                    g_unit_panel_button_prompt_animation[4] = 7;
                    /* With another squad to fill and units left over, slide on to it; otherwise
                     * confirm the whole deployment. */
                    if (script_variable_get(SCRIPT_VAR_DEPLOYMENT_SQUAD_COUNT) - 1 != g_deploy_current_squad
                        && g_deploy_fieldable_unit_count > g_deploy_deployed_unit_count) {
                        s_deploy_menu_state = DEPLOY_MENU_HIDDEN;
                        for (i = 0; i < 5; i++) {
                            if (g_unit_panel_button_prompt_animation[i] < 2) {
                                g_unit_panel_button_prompt_animation[i] = 1;
                            }
                        }
                        thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 1);
                        for (i = 0; i < 0x100; i += 8) {
                            s_deploy_grid_slide_x += 8;
                            thread_yield();
                        }
                    } else {
                        s32* deployed = &s_deploy_status_display_thread_params.style;

                        /* Show the selected unit as deployed while the confirm menu is open; `cursor`
                         * holds the saved flag meanwhile. */
                        cursor = *deployed;
                        *deployed = 1;
                        thread_start(DEPLOY_PROMPT_THREAD_SLOT_CONFIRM_MENU, menu_icon_linked_entry_thread);
                        thread_set_parameters(DEPLOY_PROMPT_THREAD_SLOT_CONFIRM_MENU,
                            (s32)&g_menu_thread_menu_data[DEPLOY_ENTRY_CONFIRM_PROMPT], 0, 0);
                        thread_wait_inactive(DEPLOY_PROMPT_THREAD_SLOT_CONFIRM_MENU);
                        thread_wait_inactive(DEPLOY_PROMPT_THREAD_SLOT_CONFIRM_MENU_CHILD);
                        *deployed = cursor;
                        if (g_deploy_confirm_result != 0) {
                            continue;
                        }
                        mem_copy_bytes_nonempty(g_deploy_roster_ids_by_squad[g_deploy_current_squad],
                            g_deploy_roster_id_by_tile, DEPLOY_GRID_TILE_COUNT);
                        break;
                    }
                    mem_copy_bytes_nonempty(g_deploy_roster_ids_by_squad[g_deploy_current_squad],
                        g_deploy_roster_id_by_tile, DEPLOY_GRID_TILE_COUNT);
                    /* Bring in the next squad's saved layout (four squads at most). */
                    if (g_deploy_current_squad < 3) {
                        mem_copy_bytes_nonempty(g_deploy_roster_id_by_tile,
                            g_deploy_roster_ids_by_squad[g_deploy_current_squad + 1], DEPLOY_GRID_TILE_COUNT);
                    }
                    s_deploy_active_cursor = 0;
                    transition = 2;
                    break;
                }
            }

            if ((*input & PSX_PAD_CROSS) && s_deploy_active_cursor == 0 && g_deploy_current_squad != 0) {
                g_sound_pending_sfx_id = SOUND_SFX_CANCEL;
                s_deploy_menu_state = DEPLOY_MENU_HIDDEN;
                for (i = 0; i < 5; i++) {
                    if (g_unit_panel_button_prompt_animation[i] < 2) {
                        g_unit_panel_button_prompt_animation[i] = 1;
                    }
                }
                thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 1);
                for (i = 0; i < 0x100; i += 8) {
                    s_deploy_grid_slide_x -= 8;
                    thread_yield();
                }
                mem_copy_bytes_nonempty(g_deploy_roster_ids_by_squad[g_deploy_current_squad],
                    g_deploy_roster_id_by_tile, DEPLOY_GRID_TILE_COUNT);
                g_deploy_current_squad--;
                mem_copy_bytes_nonempty(g_deploy_roster_id_by_tile,
                    g_deploy_roster_ids_by_squad[g_deploy_current_squad], DEPLOY_GRID_TILE_COUNT);
                transition = 1;
                s_deploy_active_cursor = 0;
                /* Once more, so the squad loop's increment lands on the previous squad. */
                g_deploy_current_squad--;
                break;
            }

            /* CIRCLE with cursor 0 places the selected roster unit on an empty tile or picks
             * up the unit on an occupied one; with cursor 1 it drops the carried unit. */
            if ((*input & PSX_PAD_CIRCLE) && s_deploy_active_cursor == 0) {
                column = s_deploy_cursor_column[cursor];
                row = s_deploy_cursor_row[cursor];
                if (g_deploy_valid_tiles[row][column] != 0) {
                    if (g_deploy_roster_id_by_tile[row][column] == DEPLOY_ROSTER_ID_NONE) {
                        /* A new unit needs room under the squad limit; a placed one just moves here. */
                        if (!deploy_has_roster_unit_on_tiles(g_deploy_selected_roster_index)) {
                            if (g_deploy_deployed_unit_count < g_deploy_current_squad_data->unit_limit) {
                                g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                                g_deploy_roster_id_by_tile[row][column] = g_deploy_selected_roster_index;
                                g_deploy_deployed_unit_count++;
                            } else {
                                g_sound_pending_sfx_id = SOUND_SFX_INVALID;
                                s_deploy_menu_entries[DEPLOY_ENTRY_NOTICE].text_id = DEPLOY_NOTICE_SQUAD_FULL;
                                thread_start(DEPLOY_THREAD_SLOT_NOTICE, menu_icon_linked_entry_thread);
                                thread_set_parameters(
                                    DEPLOY_THREAD_SLOT_NOTICE, (s32)&s_deploy_menu_entries[DEPLOY_ENTRY_NOTICE], 0, 0);
                                thread_wait_inactive(DEPLOY_THREAD_SLOT_NOTICE);
                            }
                        } else {
                            g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                            swap_roster_unit_tile(column, row, g_deploy_selected_roster_index);
                        }
                    } else {
                        g_sound_pending_sfx_id = SOUND_SFX_SELECT;
                        s_deploy_active_cursor = 1;
                        s_deploy_cursor_column[1] = s_deploy_cursor_column[0];
                        s_deploy_cursor_row[1] = s_deploy_cursor_row[0];
                    }
                } else {
                    g_sound_pending_sfx_id = SOUND_SFX_INVALID;
                }
            } else if (s_deploy_active_cursor == 1) {
                column = s_deploy_cursor_column[cursor];
                row = s_deploy_cursor_row[cursor];
                if (*input & PSX_PAD_CIRCLE) {
                    if (g_deploy_valid_tiles[row][column] != 0) {
                        /* Dropped where it was picked up: remove the unit, or put the selected roster
                         * unit in its place; a mandatory Ramza cannot leave the grid. */
                        if (s_deploy_cursor_column[0] == s_deploy_cursor_column[1]
                            && s_deploy_cursor_row[0] == s_deploy_cursor_row[1]) {
                            if (g_deploy_roster_id_by_tile[row][column] == 0
                                && script_variable_get(SCRIPT_VAR_RAMZA_MANDATORY_IN_SQUAD) == 1) {
                                g_sound_pending_sfx_id = SOUND_SFX_INVALID;
                                s_deploy_menu_entries[DEPLOY_ENTRY_NOTICE].text_id = DEPLOY_NOTICE_RAMZA_REQUIRED;
                                thread_start(DEPLOY_THREAD_SLOT_NOTICE, menu_icon_linked_entry_thread);
                                thread_set_parameters(
                                    DEPLOY_THREAD_SLOT_NOTICE, (s32)&s_deploy_menu_entries[DEPLOY_ENTRY_NOTICE], 0, 0);
                                thread_wait_inactive(DEPLOY_THREAD_SLOT_NOTICE);
                                s_deploy_active_cursor = 0;
                                s_deploy_cursor_column[0] = s_deploy_cursor_column[1];
                                s_deploy_cursor_row[0] = s_deploy_cursor_row[1];
                            } else if (g_deploy_roster_id_by_tile[row][column] != g_deploy_selected_roster_index) {
                                if (deploy_has_roster_unit_on_tiles(g_deploy_selected_roster_index)) {
                                    s_deploy_active_cursor = 0;
                                    g_sound_pending_sfx_id = SOUND_SFX_CAMERA_ZOOM_OUT;
                                    clear_roster_unit_tile(g_deploy_selected_roster_index);
                                    s_deploy_cursor_column[0] = s_deploy_cursor_column[1];
                                    s_deploy_cursor_row[0] = s_deploy_cursor_row[1];
                                    g_deploy_deployed_unit_count--;
                                    g_deploy_roster_id_by_tile[row][column] = g_deploy_selected_roster_index;
                                } else {
                                    g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                                    s_deploy_active_cursor = 0;
                                    s_deploy_cursor_column[0] = s_deploy_cursor_column[1];
                                    s_deploy_cursor_row[0] = s_deploy_cursor_row[1];
                                    g_deploy_roster_id_by_tile[row][column] = g_deploy_selected_roster_index;
                                }
                            } else {
                                g_sound_pending_sfx_id = SOUND_SFX_CAMERA_ZOOM_OUT;
                                s_deploy_active_cursor = 0;
                                s_deploy_cursor_column[0] = s_deploy_cursor_column[1];
                                s_deploy_cursor_row[0] = s_deploy_cursor_row[1];
                                g_deploy_deployed_unit_count--;
                                g_deploy_roster_id_by_tile[row][column] = DEPLOY_ROSTER_ID_NONE;
                            }
                        } else {
                            swap_roster_unit_tile(column, row,
                                g_deploy_roster_id_by_tile[s_deploy_cursor_row[0]][s_deploy_cursor_column[0]]);
                            g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                            s_deploy_active_cursor = 0;
                            s_deploy_cursor_column[0] = s_deploy_cursor_column[1];
                            s_deploy_cursor_row[0] = s_deploy_cursor_row[1];
                        }
                    } else {
                        g_sound_pending_sfx_id = SOUND_SFX_INVALID;
                    }
                } else if (*input & PSX_PAD_CROSS) {
                    s_deploy_active_cursor = 0;
                    g_sound_pending_sfx_id = SOUND_SFX_CANCEL;
                }
            }

            update_roster_input();

            if (*input & PSX_PAD_SQUARE) {
                g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                script_set_event_speed(2);
                if (g_unit_panel_button_prompt_animation[2] < 2) {
                    g_unit_panel_button_prompt_animation[2] = 1;
                }
                if (g_unit_panel_button_prompt_animation[3] < 2) {
                    g_unit_panel_button_prompt_animation[3] = 0x11;
                }
                if (g_unit_panel_button_prompt_animation[4] < 2) {
                    g_unit_panel_button_prompt_animation[4] = 1;
                }
                thread_start(THREAD_SCREEN_SLOT_NUMERIC_PANEL, unit_panel_numbers_thread);
                thread_set_parameters(THREAD_SCREEN_SLOT_NUMERIC_PANEL, (s32)&s_deploy_numbers_thread_params, 0, 0);
                thread_start(THREAD_SCREEN_SLOT_CHARACTER_STATUS, unit_panel_equipment_ability_thread);
                thread_set_parameters(
                    THREAD_SCREEN_SLOT_CHARACTER_STATUS, (s32)&s_deploy_character_status_frame_config, 0, 0);
                thread_start(DEPLOY_PROMPT_THREAD_SLOT_DETAIL_MARKER, thread_wait_forever);
                do {
                    thread_yield();
                    if (*input & PSX_PAD_SELECT) {
                        thread_start(DEPLOY_THREAD_SLOT_HELP_CURSOR, deploy_help_cursor_thread);
                        thread_set_parameters(DEPLOY_THREAD_SLOT_HELP_CURSOR, 0, 0, 0);
                        thread_wait_inactive(DEPLOY_THREAD_SLOT_HELP_CURSOR);
                    }
                    update_roster_input();
                } while (!(*input & PSX_PAD_CROSS));
                g_sound_pending_sfx_id = SOUND_SFX_CANCEL;
                thread_set_parameters(THREAD_SCREEN_SLOT_NUMERIC_PANEL, 0, 0, 1);
                thread_set_parameters(THREAD_SCREEN_SLOT_CHARACTER_STATUS, 0, 0, 1);
                thread_wait_inactive(THREAD_SCREEN_SLOT_NUMERIC_PANEL);
                thread_wait_inactive(THREAD_SCREEN_SLOT_CHARACTER_STATUS);
                script_set_event_speed(1);
            }

            /* TRIANGLE makes the unit under the cursor the selected roster unit. */
            if (*input & PSX_PAD_TRIANGLE) {
                cursor_unit = g_deploy_roster_id_by_tile[s_deploy_cursor_row[s_deploy_active_cursor]]
                                                        [s_deploy_cursor_column[s_deploy_active_cursor]];
                if (cursor_unit != DEPLOY_ROSTER_ID_NONE) {
                    g_unit_panel_button_prompt_animation[2] = 7;
                    g_sound_pending_sfx_id = SOUND_SFX_CONFIRM;
                    if (!thread_is_running(DEPLOY_THREAD_SLOT_ROSTER_STEP)) {
                        g_deploy_pending_roster_index
                            = g_deploy_roster_id_by_tile[s_deploy_cursor_row[s_deploy_active_cursor]]
                                                        [s_deploy_cursor_column[s_deploy_active_cursor]];
                        if (g_deploy_selected_roster_index != g_deploy_pending_roster_index) {
                            thread_start(DEPLOY_THREAD_SLOT_ROSTER_STEP, roster_next_thread);
                            thread_wait_inactive(DEPLOY_THREAD_SLOT_ROSTER_STEP);
                        } else {
                            g_deploy_pending_roster_index = -1;
                        }
                    }
                }
            }

            thread_suspend(DEPLOY_PROMPT_THREAD_SLOT_DETAIL_MARKER);
        }
        /* This squad holds every fieldable unit, so no later squad can be filled. */
        if (g_deploy_deployed_unit_count >= g_deploy_fieldable_unit_count) {
            break;
        }
    }

    /* Close the menu and slide the grid, status panel and slot columns off screen. */
    thread_wait_frames(32);
    s_deploy_menu_state = DEPLOY_MENU_CLOSED;
    thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 1);
    thread_yield();
    for (i = 0; i < 0x100; i += 2) {
        s_deploy_status_display_thread_params.position.y = -i;
        s_deploy_grid_slide_y = i;
        g_deploy_slot_offsets[0] = -i;
        g_deploy_slot_offsets[1] = -i;
        g_deploy_slot_offsets[2] = i;
        g_deploy_slot_offsets[3] = i;
        g_deploy_slot_offsets[4] = i;
        thread_yield();
        if (!(i & 3)) {
            g_deploy_zodiac_draw_context.brightness--;
        }
    }

    thread_wait_frames(60);
    g_deploy_unit_map_coordinates[0].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[1].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[2].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[3].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[4].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[5].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[6].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[7].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[8].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[9].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[10].party_id = DEPLOY_ROSTER_ID_NONE;
    g_deploy_unit_map_coordinates[11].party_id = DEPLOY_ROSTER_ID_NONE;

    /* Convert each squad's grid into map coordinates. Debug battles restart the
     * count per squad and write the second squad from slot 6. */
    slots = g_deploy_unit_map_coordinates;
    count = 0;
    for (i = 0; i < script_variable_get(SCRIPT_VAR_DEPLOYMENT_SQUAD_COUNT); i++) {
        if (script_variable_get(SCRIPT_VAR_WORLD_DEBUG_BATTLE_STYLE) != 0) {
            count = 0;
            if (i == 1) {
                slots = &g_deploy_unit_map_coordinates[6];
            }
        }
        /* Dead store, kept from the original code. */
        g_deploy_current_squad_id = i;
        g_deploy_current_squad_id = script_variable_get(i + SCRIPT_VAR_DEPLOYMENT_PRIMARY_SQUAD_ID);
        g_deploy_current_squad_data = &g_deploy_squad_data[g_deploy_current_squad_id];
        flags = g_deploy_current_squad_data->orientation_flags;
        /* Grid rotation: the low nibble (stored 1-based) plus the high nibble, modulo 4. */
        orientation = flags & DEPLOY_ORIENTATION_MASK;
        orientation--;
        orientation += flags >> 4;
        if (orientation < 0) {
            orientation += 4;
        }
        orientation &= 3;

        /* Rotate each grid offset into map space and face the units to match. */
        if (orientation == 0) {
            for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
                for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
                    if (g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column] != DEPLOY_ROSTER_ID_NONE) {
                        slots[count].party_id = g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column];
                        slots[count].x = g_deploy_current_squad_data->center_x - column + 2;
                        slots[count].y = g_deploy_current_squad_data->center_y + row - 2;
                        slots[count].flags.upper_level = g_deploy_current_squad_data->upper_level;
                        slots[count].flags.facing = 0;
                        slots[count].flags.off_field = 0;
                        count++;
                    }
                }
            }
        } else if (orientation == 1) {
            for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
                for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
                    if (g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column] != DEPLOY_ROSTER_ID_NONE) {
                        slots[count].party_id = g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column];
                        slots[count].x = g_deploy_current_squad_data->center_x - row + 2;
                        slots[count].y = g_deploy_current_squad_data->center_y - column + 2;
                        slots[count].flags.upper_level = g_deploy_current_squad_data->upper_level;
                        slots[count].flags.facing = 3;
                        slots[count].flags.off_field = 0;
                        count++;
                    }
                }
            }
        } else if (orientation == 2) {
            for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
                for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
                    if (g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column] != DEPLOY_ROSTER_ID_NONE) {
                        slots[count].party_id = g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column];
                        slots[count].x = g_deploy_current_squad_data->center_x + column - 2;
                        slots[count].y = g_deploy_current_squad_data->center_y - row + 2;
                        slots[count].flags.upper_level = g_deploy_current_squad_data->upper_level;
                        slots[count].flags.facing = 2;
                        slots[count].flags.off_field = 0;
                        count++;
                    }
                }
            }
        } else if (orientation == 3) {
            for (row = 0; row < DEPLOY_GRID_SIZE; row++) {
                for (column = 0; column < DEPLOY_GRID_SIZE; column++) {
                    if (g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column] != DEPLOY_ROSTER_ID_NONE) {
                        slots[count].party_id = g_deploy_roster_ids_by_squad[i][row * DEPLOY_GRID_SIZE + column];
                        slots[count].x = g_deploy_current_squad_data->center_x + row - 2;
                        slots[count].y = g_deploy_current_squad_data->center_y + column - 2;
                        slots[count].flags.upper_level = g_deploy_current_squad_data->upper_level;
                        slots[count].flags.facing = 1;
                        slots[count].flags.off_field = 0;
                        count++;
                    }
                }
            }
        }
    }

    deploy_mark_finished();
    script_variable_set(SCRIPT_VAR_DEPLOYED_UNIT_COUNT, count);
    thread_start(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, attack_map_title_entrypoint);
    thread_set_parameters(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS, 0, 0, 0);
    thread_wait_inactive(DEPLOY_THREAD_SLOT_SCREEN_GRAPHICS);

    /* Fade the music to volume 0 (low half) over fade time 0x1e (high half). */
    g_sound_music_volume_transition_request = 0x1e0000;
    thread_wait_frames(32);
    g_fade_event_level = 0;
    do {
        thread_yield();
        g_fade_event_level += 4;
    } while (g_fade_event_level < 0x100);

    /* A third parameter of 1 asks each display thread to finish. */
    thread_set_parameters(DEPLOY_THREAD_SLOT_DEPLOY_RENDER, 0, 0, 1);
    thread_set_parameters(THREAD_SCREEN_SLOT_UNIT_STATUS, 0, 0, 1);
    thread_set_parameters(THREAD_SCREEN_SLOT_COMPARISON_STATUS, 0, 0, 1);
    thread_wait_frames(3);
    g_fade_event_level = 0;
    script_set_event_speed(1);
    music_unload_all();
    thread_current_exit();
}

/* Return the completed deployment coordinates: the first six on the
 * first call, the slots from index 6 on every later call. */
unit_deployment_coordinates_t* deploy_get_coordinate_slots(void) {
    unit_deployment_coordinates_t* coordinate_slots;

    if (g_deploy_second_pass != 0) {
        coordinate_slots = &g_deploy_unit_map_coordinates[6];
    } else {
        g_deploy_second_pass = 1;
        coordinate_slots = g_deploy_unit_map_coordinates;
    }

    return coordinate_slots;
}

/* Return 0. Nothing calls it. */
s32 deploy_return_zero_1(void) {
    return 0;
}

/* L1 and R1 on the deployment screen: start the previous- or next-unit
 * thread in the roster step slot, unless one is still running. */
static void update_roster_input(void) {
    u32* flags = script_get_controller_input_pointer(0);

    if ((*flags & PSX_PAD_L1) && (!thread_is_running(DEPLOY_THREAD_SLOT_ROSTER_STEP))) {
        g_unit_panel_button_prompt_animation[0] = 7;
        g_sound_pending_sfx_id = SOUND_SFX_PAGE_SWITCH;
        thread_start(DEPLOY_THREAD_SLOT_ROSTER_STEP, roster_previous_thread);
    }
    if ((*flags & PSX_PAD_R1) && (!thread_is_running(DEPLOY_THREAD_SLOT_ROSTER_STEP))) {
        g_unit_panel_button_prompt_animation[1] = 7;
        g_sound_pending_sfx_id = SOUND_SFX_PAGE_SWITCH;
        thread_start(DEPLOY_THREAD_SLOT_ROSTER_STEP, roster_next_thread);
    }
}

/* Move the roster cursor forward (wrapping at 20) to the first unit the
 * current squad may still deploy and load it into the status panels. The
 * search has no exit when no slot is deployable, so the screen would hang. */
static void select_first_deployable(void) {
    deploy_find_deployable_units();
    while (1) {
        if (g_deploy_selected_roster_index >= PARTY_ROSTER_SLOT_COUNT) {
            g_deploy_selected_roster_index = 0;
        }
        if (g_deploy_roster_unit_deployable[g_deploy_selected_roster_index] != 0) {
            break;
        }
        g_deploy_selected_roster_index++;
    }
    s_deploy_status_display_thread_params.position.x = 0;
    unit_panel_load_party_unit(1, g_deploy_selected_roster_index);
}

/* ATTACK's own copy of the party unit loader. Load a party roster unit into the ATTACK status/editor display.
 *
 * Party counterpart of unit_panel_load_selected: the unit is
 * rebuilt from the roster into a scratch battle_unit_t, shown at full HP/MP
 * and CT, and without the monster-skill or name-text refresh.
 *
 * team_kind (0 player-controlled, 1 another team, 2 the player's team without player
 * control) is stored through `gauges`: written as g_unit_panel_selected_unit_status.team_kind, GCC keeps the
 * field's address in a register across the three stores (4 bytes longer than the
 * target). */
void unit_panel_load_party_unit(s32 unused, s32 party_index) {
    battle_unit_t* unit;
    menu_status_panel_slot_state_t* editor;
    u16* abilities;
    const item_data_t* item;
    s32 i;
    s32 item_id;
    u8 item_flags;
    u8 field_value;
    u16 maximum_hp;
    u16 maximum_mp;
    unit_panel_summary_t* gauges;

    battle_unit_init_from_party_slot(&g_unit_panel_editor_battle_unit, party_index, 0);
    editor = &g_unit_panel_selected_unit_fields.state;
    unit = &g_unit_panel_editor_battle_unit;
    gauges = &g_unit_panel_selected_unit_status;

    g_unit_panel_selected_unit.name_id = party_index;
    g_unit_panel_selected_unit.battle_unit_id = party_index;
    gauges->team_kind = 0;
    g_unit_panel_selected_unit.job_id = unit->job_id;
    g_unit_panel_selected_unit.brave = unit->brave;
    g_unit_panel_selected_unit.faith = unit->faith;
    g_unit_panel_selected_unit.zodiac = unit->birthday.zodiac;
    if (unit->initial_team_flags & UNIT_TEAM_MASK) {
        gauges->team_kind = 1;
    }
    if (!(unit->initial_team_flags & UNIT_TEAM_OR_PLAYER_CONTROL_MASK)) {
        gauges->team_kind = 2;
    }

    g_unit_panel_selected_unit_status.list_index = 0;
    g_unit_panel_selected_unit_status.unit_count = 0;
    /* Offset keeps party slots apart from other unit indices; the status thread
     * starts a portrait transition whenever this index changes. */
    g_unit_panel_selected_unit_status.unit_index = party_index + 0x200;
    g_unit_panel_selected_unit_status.level = unit->level;
    g_unit_panel_selected_unit_status.experience = unit->experience;

    maximum_hp = unit->max_hp;
    g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max = maximum_hp;
    if (maximum_hp == 0) {
        g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max = maximum_hp + 1;
    }
    g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].value
        = g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_HP].max;
    maximum_mp = unit->max_mp;
    g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max = maximum_mp;
    if (maximum_mp == 0) {
        g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max = maximum_mp + 1;
    }
    g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].value
        = g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_MP].max;
    g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].max = UNIT_TURN_CT_THRESHOLD;
    g_unit_panel_selected_unit_status.gauges[MENU_UNIT_STATUS_GAUGE_CT].value = UNIT_TURN_CT_THRESHOLD;

    editor->move = unit->move;
    editor->speed = unit->attributes[UNIT_ATTRIBUTE_SPEED];
    editor->jump = unit->jump;
    editor->right_weapon_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_WEAPON_EVADE];
    editor->left_weapon_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_WEAPON_EVADE];
    editor->right_weapon_power = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_WEAPON_POWER];
    editor->left_weapon_power = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_WEAPON_POWER];

    editor->physical_attack = unit->attributes[UNIT_ATTRIBUTE_PHYSICAL_ATTACK];
    editor->physical_class_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_CLASS_PHYSICAL_EVADE];
    /* Each shield evade shows the larger of the two hands' values. */
    editor->physical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_PHYSICAL_EVADE];
    if (unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_PHYSICAL_EVADE]
        <= unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_PHYSICAL_EVADE])
        editor->physical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_PHYSICAL_EVADE];
    editor->physical_accessory_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_ACCESSORY_PHYSICAL_EVADE];

    editor->magical_attack = unit->attributes[UNIT_ATTRIBUTE_MAGIC_ATTACK];
    /* Units carry no class magic evade stat. */
    editor->magical_class_evade = 0;
    editor->magical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_MAGIC_EVADE];
    if (unit->equipment_stats[UNIT_EQUIPMENT_STAT_RIGHT_SHIELD_MAGIC_EVADE]
        <= unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_MAGIC_EVADE])
        editor->magical_shield_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_LEFT_SHIELD_MAGIC_EVADE];
    editor->magical_accessory_evade = unit->equipment_stats[UNIT_EQUIPMENT_STAT_ACCESSORY_MAGIC_EVADE];

    for (i = 4; i >= 0; i--)
        editor->equipment[i] = 0;

    /* Monsters show no equipment; each hand shows its weapon, else its shield. */
    if (!(unit->unit_flags & UNIT_FLAG_MONSTER)) {
        editor->equipment[0] = unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON] != ITEM_ID_NONE
            ? unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_WEAPON]
            : unit->equipment[UNIT_EQUIPMENT_SLOT_RIGHT_HAND_SHIELD];
        editor->equipment[1] = unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON] != ITEM_ID_NONE
            ? unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_WEAPON]
            : unit->equipment[UNIT_EQUIPMENT_SLOT_LEFT_HAND_SHIELD];
        editor->equipment[2] = unit->equipment[UNIT_EQUIPMENT_SLOT_HEAD];
        editor->equipment[3] = unit->equipment[UNIT_EQUIPMENT_SLOT_BODY];
        editor->equipment[4] = unit->equipment[UNIT_EQUIPMENT_SLOT_ACCESSORY];
    }

    for (i = 0; i < 5; i++) {
        if (editor->equipment[i] == 0 || editor->equipment[i] == 0xff)
            editor->equipment[i] = -1;
    }

    editor->generic_monster = 0;
    if (unit->primary_skillset >= SKILLSET_ID_MONSTER_FIRST && unit->primary_skillset < SKILLSET_ID_END)
        editor->generic_monster = 1;

    if (editor->generic_monster != 0) {
        abilities = skillset_build_ability_list(unit->primary_skillset, SKILLSET_ABILITY_FILTER_ACTION);
        for (i = 0; i < 5; i++) {
            editor->ability_ids[i] = *abilities++;
        }
        /* No monster skill check runs here (unlike unit_panel_load_selected),
         * so the fourth monster ability is always cleared. */
        editor->ability_ids[3] = 0;
    } else {
        field_value = unit->primary_skillset;
        editor->ability_ids[0] = field_value;
        /* A missing skillset blanks its name with a terminator; the secondary name
         * takes it at byte 1, as in every copy of this loader. */
        if (field_value == 0)
            g_unit_panel_billboard_skillset_name[0] = 0xfe;
        field_value = unit->secondary_skillset;
        editor->ability_ids[1] = field_value;
        if (field_value == 0)
            g_unit_panel_billboard_secondary_skillset_name[1] = 0xfe;
        editor->ability_ids[2] = unit->abilities.reaction;
        editor->ability_ids[3] = unit->abilities.support;
        editor->ability_ids[4] = unit->abilities.movement;
    }

    /* Two Hands applies only when exactly one hand holds an item. */
    item_id = 0;
    editor->two_hands = 0;
    if (editor->equipment[0] != -1) {
        if (editor->equipment[1] == -1)
            item_id = editor->equipment[0];
    } else if (editor->equipment[1] != -1) {
        item_id = editor->equipment[1];
    }

    if (item_id != 0) {
        item = item_get_data(item_id);
        if (item->type_flags & ITEM_TYPE_FLAG_WEAPON) {
            item_flags = g_item_weapon_data[item_id].flags;
            if ((item_flags & WEAPON_FLAG_FORCED_TWO_HANDS)
                || ((unit->ability_flags.support[2] & UNIT_SUPPORT_SET_3_TWO_HANDS)
                    && (item_flags & WEAPON_FLAG_TWO_HANDS_COMPATIBLE)))
                editor->two_hands = 1;
        }
    }
}

/* Thread body: step the deployment roster cursor to the next deployable
 * unit, wrapping over the 20 slots (or jump to the pending index when one is
 * set), load that unit into the panels and request their redraw with slide
 * direction 1. */
static void roster_next_thread(void) {
    s32 pending;

    deploy_find_deployable_units();
    pending = g_deploy_pending_roster_index;
    if (pending != -1) {
        g_deploy_selected_roster_index = pending;
        g_deploy_pending_roster_index = -1;
    } else {
        do {
            g_deploy_selected_roster_index++;
            if (g_deploy_selected_roster_index >= PARTY_ROSTER_SLOT_COUNT) {
                g_deploy_selected_roster_index = 0;
            }
        } while (g_deploy_roster_unit_deployable[g_deploy_selected_roster_index] == 0);
    }
    unit_panel_load_party_unit(1, g_deploy_selected_roster_index);
    s_deploy_status_display_thread_params.redraw_request = 1;
    s_deploy_status_display_thread_params.position.x = 0;
    s_deploy_numbers_thread_params.redraw_request = 1;
    s_deploy_character_status_frame_config.redraw_request = 1;
    s_deploy_status_display_thread_params.style = deploy_is_roster_unit_deployed(g_deploy_selected_roster_index);
    thread_yield();
    thread_current_exit();
}

/* Empty and unreferenced. */
void deploy_noop_2(void) {
}

/* Thread body: step the deployment roster cursor to the previous deployable
 * unit, wrapping over the 20 slots (or jump to the pending index when one is
 * set), load that unit into the panels and request their redraw with slide
 * direction 2. */
static void roster_previous_thread(void) {
    s32 pending;

    deploy_find_deployable_units();
    pending = g_deploy_pending_roster_index;
    if (pending != -1) {
        g_deploy_selected_roster_index = pending;
        g_deploy_pending_roster_index = -1;
    } else {
        do {
            g_deploy_selected_roster_index--;
            if (g_deploy_selected_roster_index < 0) {
                g_deploy_selected_roster_index = PARTY_ROSTER_SLOT_COUNT - 1;
            }
        } while (g_deploy_roster_unit_deployable[g_deploy_selected_roster_index] == 0);
    }
    unit_panel_load_party_unit(1, g_deploy_selected_roster_index);
    s_deploy_status_display_thread_params.redraw_request = 2;
    s_deploy_status_display_thread_params.position.x = 0;
    s_deploy_numbers_thread_params.redraw_request = 1;
    s_deploy_character_status_frame_config.redraw_request = 1;
    s_deploy_status_display_thread_params.style = deploy_is_roster_unit_deployed(g_deploy_selected_roster_index);
    thread_yield();
    thread_current_exit();
}

/* Build the textured deployment banner and its two arrowhead triangles.
 * The banner fields are written in libgpu setRGB0/setXY4/setUV4 order. */
static void build_banner_arrow(void) {
    SetPolyFT4(&g_deploy_render_buffers[0].screen_arrow.poly);
    SetSemiTrans(&g_deploy_render_buffers[0].screen_arrow.poly, 1);
    SetShadeTex(&g_deploy_render_buffers[0].screen_arrow.poly, 0);
    setRGB0(&g_deploy_render_buffers[0].screen_arrow.poly, 0x80, 0x80, 0x80);
    setXY4(&g_deploy_render_buffers[0].screen_arrow.poly, 175, 182, 239, 182, 175, 222, 239, 222);
    setUV4(&g_deploy_render_buffers[0].screen_arrow.poly, 88, 184, 152, 184, 88, 224, 152, 224);
    g_deploy_render_buffers[0].screen_arrow.poly.tpage = GetTPage(0, 1, 256, 0);
    g_deploy_render_buffers[0].screen_arrow.poly.clut = GetClut(g_deploy_arrow_clut_rect.x, g_deploy_arrow_clut_rect.y);

    SetPolyF3(&g_deploy_render_buffers[0].screen_arrow.tri[0]);
    SetSemiTrans(&g_deploy_render_buffers[0].screen_arrow.tri[0], 0);
    SetShadeTex(&g_deploy_render_buffers[0].screen_arrow.tri[0], 1);
    setRGB0(&g_deploy_render_buffers[0].screen_arrow.tri[0], 0xFF, 0xFF, 0xFF);
    if (g_deploy_tiles_only_mode != 0) {
        g_deploy_render_buffers[0].screen_arrow.tri[0].x0 = 153;
        g_deploy_render_buffers[0].screen_arrow.tri[0].x1 = 192;
        g_deploy_render_buffers[0].screen_arrow.tri[0].x2 = 162;
        g_deploy_render_buffers[0].screen_arrow.tri[0].y0 = 158;
        g_deploy_render_buffers[0].screen_arrow.tri[0].y1 = 177;
        g_deploy_render_buffers[0].screen_arrow.tri[0].y2 = 176;
    } else {
        g_deploy_render_buffers[0].screen_arrow.tri[0].x0 = 185;
        g_deploy_render_buffers[0].screen_arrow.tri[0].x1 = 224;
        g_deploy_render_buffers[0].screen_arrow.tri[0].x2 = 194;
        g_deploy_render_buffers[0].screen_arrow.tri[0].y0 = 190;
        g_deploy_render_buffers[0].screen_arrow.tri[0].y1 = 209;
        g_deploy_render_buffers[0].screen_arrow.tri[0].y2 = 208;
    }

    SetPolyF3(&g_deploy_render_buffers[0].screen_arrow.tri[1]);
    SetSemiTrans(&g_deploy_render_buffers[0].screen_arrow.tri[1], 0);
    SetShadeTex(&g_deploy_render_buffers[0].screen_arrow.tri[1], 1);
}

/* Build and submit the button hint for the cursor tile's menu state `mode`: hint 0 on an
 * empty tile (dimmed on a blocked one), hint 1 on the selected unit, hints 0 and 1 on
 * another unit and hints 2 and 3 for a swap, the pair dimming in turn every 32 frames. */
static void build_button_hint(s32 frame, u32 mode, placement_buffer_t* render_buffer) {
    s32 i;
    s32 palette;
    POLY_FT4* hint;

    gfx_set_draw_mode_for_texture_page(&render_buffer->menu_draw_mode, MENU_TEXTURE_PAGE_FRAME);

    for (i = 0; i < 4; i++) {
        hint = &render_buffer->button_hints[i];
        menu_init_default_poly_ft4(hint);
        SetSemiTrans(hint, 0);
        SetShadeTex(hint, 1);
        /* The draw area's x/y serve as the screen base point. */
        gfx_set_image_primitive_layout(
            hint, &g_deploy_texture_origin, &g_menu_draw_area_template, &g_deploy_button_hint_cells[i]);
    }

    if (mode != DEPLOY_MENU_BLOCKED_TILE) {
        palette = getClut(960, 501);
        for (i = 3; i >= 0; i--) {
            render_buffer->button_hints[i].clut = palette;
        }
    } else {
        palette = getClut(960, 503);
        for (i = 3; i >= 0; i--) {
            render_buffer->button_hints[i].clut = palette;
        }
    }

    gfx_draw_or_append_gpu_primitive(&render_buffer->menu_draw_mode);
    if (mode < 2) {
        gfx_draw_or_append_gpu_primitive(&render_buffer->button_hints[0]);
    } else if (mode == DEPLOY_MENU_SELECTED_UNIT) {
        gfx_draw_or_append_gpu_primitive(&render_buffer->button_hints[1]);
    } else if (mode == DEPLOY_MENU_OTHER_UNIT) {
        gfx_draw_or_append_gpu_primitive(&render_buffer->button_hints[1]);
        gfx_draw_or_append_gpu_primitive(&render_buffer->button_hints[0]);
        if ((frame & 0x3F) < 0x20) {
            render_buffer->button_hints[0].clut = getClut(960, 503);
        } else {
            render_buffer->button_hints[1].clut = getClut(960, 503);
        }
    } else if (mode == DEPLOY_MENU_SWAP_UNIT) {
        gfx_draw_or_append_gpu_primitive(&render_buffer->button_hints[3]);
        gfx_draw_or_append_gpu_primitive(&render_buffer->button_hints[2]);
        if ((frame & 0x3F) < 0x20) {
            render_buffer->button_hints[2].clut = getClut(960, 503);
        } else {
            render_buffer->button_hints[3].clut = getClut(960, 503);
        }
    }
}

/* Mark whether the deployment grid cell at (column, row) accepts a unit. Nothing calls it. */
void deploy_set_valid_tile(s32 column, s32 row, u8 is_valid) {
    g_deploy_valid_tiles[row][column] = is_valid;
}

/* Return whether the deployment grid cell at (column, row) accepts a unit. Nothing calls it. */
u8 deploy_get_valid_tile(s32 column, s32 row) {
    return g_deploy_valid_tiles[row][column];
}

/* Move the first deployment cursor to (column, row). Nothing calls it. */
void deploy_set_cursor_tile(s32 column, s32 row) {
    s_deploy_cursor_column[0] = column;
    s_deploy_cursor_row[0] = row;
}

/* Choose which of the three places the tiles-only view draws its arrow (0, 1 or 2). Nothing calls
 * it; deploy_start_tiles_view resets the mode to 0. */
void deploy_set_arrow_position(s32 mode) {
    s_deploy_arrow_position_mode = mode;
}

/* Enter the deployment screen's tiles-only view: hide the menu, reset the
 * cursor and grid slide, prepare the valid-tile primitives and start the
 * deployment render thread. */
void deploy_start_tiles_view(void) {
    g_deploy_tiles_only_mode = 1;
    s_deploy_menu_state = DEPLOY_MENU_HIDDEN;
    s_deploy_active_cursor = 0;
    s_deploy_grid_slide_x = 0;
    s_deploy_grid_slide_y = 0;
    s_deploy_arrow_position_mode = 0;
    build_valid_tiles(g_deploy_render_buffers[0].tiles[0]);
    thread_start(DEPLOY_THREAD_SLOT_DEPLOY_RENDER, render_thread);
    thread_set_parameters(DEPLOY_THREAD_SLOT_DEPLOY_RENDER, 0, 0, 0);
}

/* Deployment-screen render thread: builds the double-buffered primitive block,
 * then each frame draws the arrow, unit sprites, cursors and tile grid until the
 * thread's third parameter is set.
 *
 * Both arms of the arrow test end with the same tile call and screen-offset
 * computation; cross-jumping merges them, which keeps the polarity offset
 * chain at the top of the joined block as in the target. The offset has its
 * own variable rather than reusing `x`. */
static void render_thread(void) {
    s32 frame;
    s32 i;
    s32 x;
    s32 y;
    s32 count;
    SPRT* tile;
    s32 offset_y;

    init_cursors();
    build_banner_arrow();
    init_unit_quads();
    menu_init_sprite_array(g_deploy_render_buffers[0].tiles[0], 0x19, 0x7ebc);

    LoadImage(&g_deploy_tile_clut_rect, (u32*)g_deploy_tile_clut_data);
    StoreImage(&g_deploy_tile_clut_rect, (u32*)g_deploy_tile_clut_buffer);
    StoreImage(&g_deploy_unit_marker_clut_source_rect, (u32*)g_deploy_unit_marker_clut_buffer);
    /* Let the readbacks finish, then upload semi-transparent copies of both CLUTs:
     * every color but entry 0 gets the STP bit, and entry 0 becomes transparent black. */
    thread_wait_frames(1);
    for (i = 1; i < 48; i++) {
        g_deploy_tile_clut_buffer[i].semi_transparent = 1;
    }
    g_deploy_tile_clut_buffer[0].red = g_deploy_tile_clut_buffer[0].green = g_deploy_tile_clut_buffer[0].blue
        = g_deploy_tile_clut_buffer[0].semi_transparent = 0;
    LoadImage(&g_deploy_semitrans_tile_clut_rect, (u32*)g_deploy_tile_clut_buffer);
    for (i = 1; i < 16; i++) {
        g_deploy_unit_marker_clut_buffer[i].semi_transparent = 1;
    }
    g_deploy_unit_marker_clut_buffer[0].red = g_deploy_unit_marker_clut_buffer[0].green
        = g_deploy_unit_marker_clut_buffer[0].blue = g_deploy_unit_marker_clut_buffer[0].semi_transparent = 0;
    LoadImage(&g_deploy_unit_marker_clut_rect, (u32*)g_deploy_unit_marker_clut_buffer);

    SetDrawMode(&g_deploy_render_buffers[0].draw_mode_9c4, 0, 0, GetTPage(0, 1, 256, 0), &g_menu_draw_area_template);
    SetDrawMode(&g_deploy_render_buffers[0].draw_mode_9d0, 0, 0, GetTPage(0, 1, 256, 0), &g_menu_draw_area_template);
    SetDrawMode(&g_deploy_render_buffers[0].draw_mode_9dc, 0, 0, GetTPage(0, 1, 256, 0), &g_menu_draw_area_template);
    SetDrawMode(&g_deploy_render_buffers[0].draw_mode_9e8, 0, 0, GetTPage(0, 1, 256, 0), &g_menu_draw_area_template);
    SetDrawMode(&g_deploy_render_buffers[0].draw_mode_9f4, 0, 0, GetTPage(0, 1, 960, 256), &g_menu_draw_area_template);
    build_valid_tiles(g_deploy_render_buffers[0].tiles[0]);
    mem_copy_bytes_nonempty(&g_deploy_render_buffers[1], &g_deploy_render_buffers[0], sizeof(placement_buffer_t));

    frame = 0;
    while (1) {
        thread_yield();
        if (g_deploy_tiles_only_mode == 0 && s_deploy_menu_state != DEPLOY_MENU_HIDDEN) {
            build_button_hint(frame, s_deploy_menu_state, &g_deploy_render_buffers[frame & 1]);
        }
        gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].draw_mode_9c4);

        if (g_deploy_tiles_only_mode != 0) {
            if (s_deploy_arrow_position_mode == 0) {
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x0 = 185;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x1 = 224;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x2 = 194;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y0 = 126;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y1 = 145;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y2 = 144;
            } else if (s_deploy_arrow_position_mode == 1) {
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x0 = 320;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x1 = 281;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x2 = 311;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y0 = 126;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y1 = 145;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y2 = 144;
            } else if (s_deploy_arrow_position_mode == 2) {
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x0 = 320;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x1 = 281;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x2 = 311;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y0 = 94;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y1 = 75;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y2 = 76;
            } else {
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x0 = 185;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x1 = 224;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].x2 = 194;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y0 = 92;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y1 = 73;
                g_deploy_render_buffers[frame & 1].screen_arrow.tri[0].y2 = 74;
            }
            build_valid_tiles(g_deploy_render_buffers[frame & 1].tiles[0]);
            offset_y = g_gfx_screen_polarity == 0 ? 0xf0 : 0;
        } else {
            build_valid_tiles(g_deploy_render_buffers[frame & 1].tiles[0]);
            offset_y = g_gfx_screen_polarity == 0 ? 0xf0 : 0;
        }

        g_deploy_render_buffers[frame & 1].world_position.x = s_deploy_grid_slide_x - 0x80;
        g_deploy_render_buffers[frame & 1].world_position.y = s_deploy_grid_slide_y + offset_y;
        SetDrawOffset(
            &g_deploy_render_buffers[frame & 1].world_offset, (u16*)&g_deploy_render_buffers[frame & 1].world_position);
        g_deploy_render_buffers[frame & 1].screen_position.x = -128;
        g_deploy_render_buffers[frame & 1].screen_position.y = offset_y;
        SetDrawOffset(&g_deploy_render_buffers[frame & 1].screen_offset,
            (u16*)&g_deploy_render_buffers[frame & 1].screen_position);

        if (thread_current_get_parameter_3() != 0) {
            break;
        }

        /* Each primitive is prepended to the current ordering-table entry, so the GPU draws
         * them in reverse: offset and draw-mode packets follow the primitives they govern. */
        if (g_deploy_tiles_only_mode == 0) {
            unit_panel_build_button_prompts(g_deploy_render_buffers[frame & 1].status);
        }
        gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].screen_offset);
        update_cursors(frame, &g_deploy_render_buffers[frame & 1]);
        if (g_deploy_tiles_only_mode == 0) {
            gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].screen_arrow.poly);
        }

        count = 0;
        tile = g_deploy_render_buffers[frame & 1].tiles[0];
        g_deploy_cursor_1_submitted = 0;
        g_deploy_cursor_0_submitted = 0;
        if (s_deploy_active_cursor == 1) {
            g_deploy_cursor_1_poly = &g_deploy_render_buffers[frame & 1].cursor[1][0];
            g_deploy_cursor_1_submitted = 1;
            gfx_draw_or_append_gpu_primitive(g_deploy_cursor_1_poly);
        }
        g_deploy_cursor_0_poly = &g_deploy_render_buffers[frame & 1].cursor[0][0];
        g_deploy_cursor_0_submitted = 1;
        gfx_draw_or_append_gpu_primitive(g_deploy_cursor_0_poly);

        /* Each placed unit takes two quads: its sprite and the marker under it. */
        for (y = 0; y < DEPLOY_GRID_SIZE; y++) {
            for (x = 0; x < DEPLOY_GRID_SIZE; x++) {
                if (g_deploy_tiles_only_mode == 0 && g_deploy_roster_id_by_tile[y][x] != DEPLOY_ROSTER_ID_NONE) {
                    build_unit_quads(
                        x, y, g_deploy_roster_id_by_tile[y][x], &g_deploy_render_buffers[frame & 1].unit_quads[count]);
                    gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].unit_quads[count]);
                    count++;
                    gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].unit_quads[count]);
                    count++;
                }
            }
        }

        gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].draw_mode_9f4);
        for (y = 0; y < DEPLOY_GRID_SIZE; y++) {
            for (x = 0; x < DEPLOY_GRID_SIZE; x++) {
                if (s_deploy_cursor_column[1] == x && s_deploy_cursor_row[1] == y && s_deploy_active_cursor == 1) {
                    gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].draw_mode_9d0);
                    gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].cursor[1][1]);
                }
                if (s_deploy_cursor_column[0] == x && s_deploy_cursor_row[0] == y) {
                    gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].draw_mode_9dc);
                    gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].cursor[0][1]);
                }
                if (g_deploy_tiles_only_mode == 0) {
                    if (g_deploy_valid_tiles[y][x] != 0) {
                        tile->u0 = 40;
                        if (g_deploy_roster_id_by_tile[y][x] == DEPLOY_ROSTER_ID_NONE) {
                            tile->clut = GetClut(g_deploy_tile_clut_rect.x + 0x10, g_deploy_tile_clut_rect.y);
                        } else {
                            tile->clut = GetClut(g_deploy_tile_clut_rect.x, g_deploy_tile_clut_rect.y);
                        }
                    } else {
                        tile->u0 = 0;
                        tile->clut = GetClut(g_deploy_tile_clut_rect.x + 0x20, g_deploy_tile_clut_rect.y);
                    }
                } else if (g_deploy_valid_tiles[y][x] != 0) {
                    tile->u0 = 40;
                    tile->clut = GetClut(g_deploy_tile_clut_rect.x + 0x30, g_deploy_tile_clut_rect.y);
                    setRGB0(tile, 0xe0, 0x60, 0x60);
                } else {
                    tile->u0 = 0;
                    tile->clut = GetClut(g_deploy_tile_clut_rect.x + 0x50, g_deploy_tile_clut_rect.y);
                    setRGB0(tile, 0x80, 0x80, 0xc0);
                }
                SetSemiTrans(tile, 1);
                SetShadeTex(tile, 0);
                gfx_draw_or_append_gpu_primitive(tile);
                tile++;
            }
        }

        gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].draw_mode_9e8);
        gfx_draw_or_append_gpu_primitive(&g_deploy_render_buffers[frame & 1].world_offset);
        g_deploy_zodiac_draw_context.ot = g_gfx_current_otag_entry;
        /* The zodiac sign shrinks by 1/16 per frame until it reaches full size. */
        if (g_deploy_zodiac_draw_context.scale_x > ONE) {
            g_deploy_zodiac_draw_context.scale_x -= 0x100;
            g_deploy_zodiac_draw_context.scale_y -= 0x100;
        }
        if (g_deploy_tiles_only_mode == 0) {
            zodiac_build_resident_primitives(&g_deploy_zodiac_draw_context, g_zodiac_primitives[frame & 1]);
        }
        frame++;
    }
    thread_current_exit();
}

/* Expands the squad's 5-by-5 deployment bitmap into g_deploy_valid_tiles
 * for its orientation (skipped while g_deploy_tiles_only_mode is set), then lays out one
 * valid/invalid tile sprite per cell.
 *
 * The y0 assignment is written out in both arms: the target's shared
 * subtract/add tail comes from cross-jumping those identical arm tails. */
static void build_valid_tiles(SPRT* sprites) {
    s32 x;
    s32 y;
    s32 bit = 1;
    s32 orientation;
    s32 index;
    s32 lift;

    if (g_deploy_tiles_only_mode == 0) {
        orientation = g_deploy_current_squad_data->orientation_flags & DEPLOY_ORIENTATION_MASK;
        if (orientation == DEPLOY_ORIENTATION_NORMAL) {
            for (y = 0; y < DEPLOY_GRID_SIZE; y++) {
                for (x = 0; x < DEPLOY_GRID_SIZE; x++) {
                    if (bit & g_deploy_current_squad_data->valid_tile_bitmap) {
                        g_deploy_valid_tiles[y][x] = 1;
                    } else {
                        g_deploy_valid_tiles[y][x] = 0;
                    }
                    bit <<= 1;
                }
            }
        } else if (orientation == DEPLOY_ORIENTATION_ROTATE_90) {
            for (x = DEPLOY_GRID_SIZE - 1; x >= 0; x--) {
                for (y = 0; y < DEPLOY_GRID_SIZE; y++) {
                    if (bit & g_deploy_current_squad_data->valid_tile_bitmap) {
                        g_deploy_valid_tiles[y][x] = 1;
                    } else {
                        g_deploy_valid_tiles[y][x] = 0;
                    }
                    bit <<= 1;
                }
            }
        } else if (orientation == DEPLOY_ORIENTATION_ROTATE_180) {
            for (y = DEPLOY_GRID_SIZE - 1; y >= 0; y--) {
                for (x = DEPLOY_GRID_SIZE - 1; x >= 0; x--) {
                    if (bit & g_deploy_current_squad_data->valid_tile_bitmap) {
                        g_deploy_valid_tiles[y][x] = 1;
                    } else {
                        g_deploy_valid_tiles[y][x] = 0;
                    }
                    bit <<= 1;
                }
            }
        } else if (orientation == DEPLOY_ORIENTATION_ROTATE_270) {
            for (x = 0; x < DEPLOY_GRID_SIZE; x++) {
                for (y = DEPLOY_GRID_SIZE - 1; y >= 0; y--) {
                    if (bit & g_deploy_current_squad_data->valid_tile_bitmap) {
                        g_deploy_valid_tiles[y][x] = 1;
                    } else {
                        g_deploy_valid_tiles[y][x] = 0;
                    }
                    bit <<= 1;
                }
            }
        }
    }

    index = 0;
    for (y = 0; y < DEPLOY_GRID_SIZE; y++) {
        for (x = 0; x < DEPLOY_GRID_SIZE; x++) {
            if (g_deploy_valid_tiles[y][x] != 0) {
                lift = -4;
                sprites[index].u0 = 40;
                sprites[index].v0 = 192;
            } else {
                lift = 0;
                sprites[index].u0 = 0;
                sprites[index].v0 = 192;
            }
            sprites[index].x0 = y * 20 + 256 - x * 20;
            if (g_deploy_tiles_only_mode != 0) {
                sprites[index].y0 = 136 - x * 10 - y * 10 + lift;
            } else {
                sprites[index].y0 = 196 - x * 10 - y * 10 + lift;
            }
            sprites[index].w = 40;
            sprites[index].h = 28;
            sprites[index].x0 -= 20;
            index++;
        }
    }
}

/* Upload the cursor texture and build both deployment cursors' marker and
 * tile-highlight quads; update_cursors positions them each frame. */
static void init_cursors(void) {
    s32 i;
    s32 j;

    LoadImage(&g_deploy_cursor_texture_rect, g_deploy_cursor_texture_data);
    for (i = 0; i < 2; i++) {
        for (j = 0; j < 2; j++) {
            menu_init_default_poly_ft4(&g_deploy_render_buffers[0].cursor[i][j]);
        }
    }
    for (i = 0; i < 2; i++) {
        POLY_FT4* marker = &g_deploy_render_buffers[0].cursor[i][0];
        POLY_FT4* highlight = &g_deploy_render_buffers[0].cursor[i][1];

        setUV4(marker, 64, 128, 80, 128, 64, 152, 80, 152);
        setUV4(highlight, 0, 160, 14, 160, 0, 174, 14, 174);
        SetSemiTrans(marker, 1);
        SetSemiTrans(highlight, 1);
        g_deploy_render_buffers[0].cursor[i][0].tpage = GetTPage(0, 2, 960, 256);
        g_deploy_render_buffers[0].cursor[i][1].tpage = GetTPage(0, 1, 960, 256);
        g_deploy_render_buffers[0].cursor[i][0].clut = GetClut(0x140, 0xf0);
        g_deploy_render_buffers[0].cursor[i][1].clut = GetClut(0x140, 0xf2);
    }
}

/* Animates the deployment cursor palette and positions both cursor sprites.
 *
 * Each cursor n owns a bobbing marker quad and a tile-highlight diamond in
 * buffer->cursor[n]; the cursor tile comes from the two-entry row/column
 * arrays at g_deploy_cursor_row/column. The ternary with the full
 * expression in each arm and the separate height variable reproduce the
 * target's cross-jumped arm tails and its unfolded lift + 10 addition. */
static void update_cursors(s32 frame, placement_buffer_t* buffer) {
    thread_t* thread = &g_threads[g_thread_current_id];
    s32 bob = menu_get_cursor_bob_offset(0);
    s32 i;
    u8(*tiles)[DEPLOY_GRID_SIZE];

    thread->task_words[MENU_CURSOR_THREAD_WORD_BOB_TIMER] += g_script_event_speed;
    mem_copy_bytes_nonempty(&g_deploy_cursor_clut[1], &g_deploy_cursor_palette_cycle[0][1 + (frame / 4) % 14], 0x1e);
    g_deploy_cursor_clut[0].red = g_deploy_cursor_clut[0].green = g_deploy_cursor_clut[0].blue
        = g_deploy_cursor_clut[0].semi_transparent = 0;
    LoadImage(&g_deploy_cursor_clut_rect, (u32*)g_deploy_cursor_clut);

    for (i = 0, tiles = g_deploy_valid_tiles; i < 2; i++) {
        s32 row = s_deploy_cursor_row[i];
        s32 column = s_deploy_cursor_column[i];
        s32 x;
        s32 y;
        s32 top;
        s32 lift;
        s32 height;
        s32 offset = bob - 0x40;

        height = 10;
        lift = -4;
        if (tiles[row][column] == 0) {
            lift = 4;
        }
        x = row * 20 + 0x100 - column * 20 + i;
        y = (g_deploy_tiles_only_mode != 0 ? 0x88 - row * 10 - column * 10 + (lift + height)
                                           : 0xc4 - row * 10 - column * 10 + (lift + height))
            - i * 3;
        top = y + offset;

        setXY4(&buffer->cursor[i][0], x - 8, top, x + 8, top, x - 8, top + 24, x + 8, top + 24);
        setXY4(&buffer->cursor[i][1], x, y - 10, x + 20, y, x - 20, y, x, y + 10);
    }
}

/* Initialize the five unit-sprite/marker pairs: an opaque quad on the texture
 * page at (0x140, 0) and a semi-transparent one on the page at
 * (0x3c0, 0x100). */
static void init_unit_quads(void) {
    s32 i;

    for (i = 0; i < 10; i += 2) {
        menu_init_default_poly_ft4(&g_deploy_render_buffers[0].unit_quads[i]);
        menu_init_default_poly_ft4(&g_deploy_render_buffers[0].unit_quads[i + 1]);
        g_deploy_render_buffers[0].unit_quads[i].tpage = GetTPage(0, 0, 320, 0);
        g_deploy_render_buffers[0].unit_quads[i + 1].tpage = GetTPage(0, 2, 960, 256);
        SetSemiTrans(&g_deploy_render_buffers[0].unit_quads[i + 1], 1);
    }
}

/* Build the two POLY_FT4 quads for one deployed unit sprite.
 *
 * The first quad is a 48x48 cell of the formation sprite sheet (five cells per
 * row, CLUT selected by index % 4 and index / 4) placed over the isometric tile
 * at (column, row), using the same screen projection as
 * update_cursors; a nonzero
 * g_formation_sprite_tall_cell[index] draws it four pixels lower. The
 * second quad squeezes the 20x20 texel cell at (0x90, 0x40) into a 20x10
 * marker under it. Each quad is written in libgpu setXYWH/setUVWH field order,
 * which the target's store order and constant offsets follow. */
static void build_unit_quads(s32 column, s32 row, s32 index, POLY_FT4* poly) {
    s32 u = (index % 5) * 0x30;
    s32 v = (index / 5) * 0x30;
    s32 x;
    s32 y;
    s32 marker_y;
    s32 x0;
    s32 y0;

    setUV4(poly, u, v, u + 48, v, u, v + 48, u + 48, v + 48);
    x = row * 20 + 0x100 - column * 20;
    y = 0xc4 - row * 10 - column * 10;
    marker_y = y + 2;
    poly->clut = GetClut((index % 4) * 0x10 + 0x140, index / 4 + 0xe0);
    if (g_formation_sprite_tall_cell[index] != 0) {
        x0 = x - 0x17;
        y0 = y - 0x21;
        setXY4(poly, x0, y0, x0 + 48, y0, x0, y0 + 48, x0 + 48, y0 + 48);
    } else {
        x0 = x - 0x17;
        y0 = y - 0x25;
        setXY4(poly, x0, y0, x0 + 48, y0, x0, y0 + 48, x0 + 48, y0 + 48);
    }
    poly++;
    setXY4(poly, x - 10, marker_y - 1, x + 10, marker_y - 1, x - 10, marker_y + 9, x + 10, marker_y + 9);
    setUV4(poly, 144, 64, 164, 64, 144, 84, 164, 84);
    poly->clut = GetClut(0x140, 0xf8);
}

/* Thread body that draws the deployment screen's nine text graphics, double buffered:
 * three groups of three, with the squad caption (first or later squad), the squad's
 * unit limit and the units it may still take (each digit picked by its source.x,
 * 8 pixels per digit from 0xc8). Each graphic grows upward one line a frame to its
 * 12-line height; the units-left group (6-8) shrinks away once the squad is full. A
 * nonzero third thread parameter shrinks every graphic, and the thread exits once the
 * first graphic of each group is gone.
 *
 * The v/y adjustments and the tpage/clut stores address the current
 * primitive through a byte offset recomputed at the top of each iteration:
 * GCC then strength-reduces that offset last, after the g_deploy_text_graphic_params[i]
 * parameter pointer, which is the target's induction-register order. The
 * equivalent g_deploy_text_polys[parity][i] (or a flat index) form reduces a second
 * copy of the offset after the join below and changes the loop increments. */
static void labels_draw_thread(void) {
    s32 i;
    s32 parity = 0;
    s32 squad;
    s32* value;
    s32 off;

    for (i = 0; i < 9; i++) {
        g_deploy_text_reveal_steps[i] = 1;
        g_deploy_text_reveal_heights[i] = 0;
    }
    while (1) {
        squad = g_deploy_current_squad;
        parity ^= 1;
        if (g_deploy_current_squad >= script_variable_get(SCRIPT_VAR_DEPLOYMENT_SQUAD_COUNT)) {
            squad--;
        }
        if (squad == 0) {
            g_deploy_text_graphic_params[1].source.x = 192;
            g_deploy_text_graphic_params[1].source.y = 24;
        } else {
            g_deploy_text_graphic_params[1].source.x = 232;
            g_deploy_text_graphic_params[1].source.y = 12;
        }
        g_deploy_text_graphic_params[4].source.x = g_deploy_current_squad_data->unit_limit * 8 + 200;
        g_deploy_text_graphic_params[7].source.x
            = (g_deploy_current_squad_data->unit_limit - g_deploy_deployed_unit_count) * 8 + 0xc8;
        for (i = 0; i < 9; i++) {
            off = parity * sizeof(g_deploy_text_polys[0]) + i * sizeof(POLY_FT4);
            if ((g_deploy_current_squad_data->unit_limit - g_deploy_deployed_unit_count - 1 < 0 && i >= 6)
                || thread_current_get_parameter_3() != 0) {
                if (g_deploy_current_squad_data->unit_limit - g_deploy_deployed_unit_count - 1 < 0) {
                    g_deploy_text_graphic_params[7].source.x = 208;
                }
                g_deploy_text_reveal_steps[6] = -1;
                g_deploy_text_reveal_steps[7] = -1;
                g_deploy_text_reveal_steps[8] = -1;
            } else {
                g_deploy_text_reveal_steps[6] = 1;
                g_deploy_text_reveal_steps[7] = 1;
                g_deploy_text_reveal_steps[8] = 1;
            }
            menu_init_default_poly_ft4(&g_deploy_text_polys[parity][i]);
            /* Each store adds the byte offset to the table base; a typed row pointer changes the addressing. */
            ((POLY_FT4*)((u8*)g_deploy_text_polys + off))->tpage = GetTPage(0, 0, 256, 0);
            ((POLY_FT4*)((u8*)g_deploy_text_polys + off))->clut = getClut(960, 501);
            gfx_set_image_primitive_layout(&g_deploy_text_polys[parity][i], &g_deploy_texture_origin,
                &g_deploy_text_screen_origin, &g_deploy_text_graphic_params[i]);
            if (g_deploy_text_reveal_steps[i] != 0) {
                if (g_deploy_text_reveal_steps[i] > 0) {
                    value = &g_deploy_text_reveal_heights[i];
                    if (*value != 12) {
                        *value += g_deploy_text_reveal_steps[i];
                    }
                } else {
                    value = &g_deploy_text_reveal_heights[i];
                    if (*value != 0) {
                        *value += g_deploy_text_reveal_steps[i];
                    }
                }
                ((POLY_FT4*)((u8*)g_deploy_text_polys + off))->v0 -= *value - 12;
                ((POLY_FT4*)((u8*)g_deploy_text_polys + off))->v1 -= *value - 12;
                ((POLY_FT4*)((u8*)g_deploy_text_polys + off))->y0 -= *value - 12;
                ((POLY_FT4*)((u8*)g_deploy_text_polys + off))->y1 -= *value - 12;
            }
            gfx_draw_or_append_gpu_primitive(&g_deploy_text_polys[parity][i]);
        }
        thread_yield();
        if (thread_current_get_parameter_3() == 0) {
            continue;
        }
        for (i = 8; i >= 0; i--) {
            g_deploy_text_reveal_steps[i] = -1;
        }
        if (g_deploy_text_reveal_heights[0] == 0 && g_deploy_text_reveal_heights[3] == 0
            && g_deploy_text_reveal_heights[6] == 0) {
            break;
        }
    }
    thread_current_exit();
}

/* Call deploy_prepare_sprites. */
void deploy_load_sprites(void) {
    deploy_prepare_sprites();
}

/* Call portrait_party_prepare_textures. */
void portrait_party_load(void) {
    portrait_party_prepare_textures();
}
