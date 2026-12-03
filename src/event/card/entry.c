/* CARD scans the selected memory card and runs the save-slot browser,
 * prompts and write operation against one shared save image and menu state. */

#include "fft/game/character_identity.h"
#include "fft/game/item.h"
#include "fft/game/party.h"
#include "fft/game/party_unit.h"
#include "fft/gfx/fade.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/gfx_image.h"
#include "fft/gfx/gfx_primitive.h"
#include "fft/gfx/zodiac.h"
#include "fft/menu/help.h"
#include "fft/menu/menu.h"
#include "fft/menu/menu_cursor.h"
#include "fft/menu/menu_gfx.h"
#include "fft/menu/menu_input.h"
#include "fft/menu/menu_list.h"
#include "fft/menu/menu_script.h"
#include "fft/menu/menu_sort.h"
#include "fft/menu/menu_text.h"
#include "fft/menu/menu_window.h"
#include "fft/menu/option.h"
#include "fft/party/item_list.h"
#include "fft/script/script_variable.h"
#include "fft/sys/bits.h"
#include "fft/sys/memcard.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/sys/thread.h"
#include "fft/text/text.h"
#include "fft/world/brave_story.h"
#include "fft/world/calendar.h"
#include "fft/world/novel.h"
#include "fft/world/proposition.h"
#include "fft/world/save.h"
#include "psx/kernel.h"
#include "psx/libc.h"
#include "psx/libetc.h"
#include "psx/libgpu.h"
#include "psx/pad.h"
#include "psx/types.h"

/* menu state */
/* g_save_menu_state, the state card_entrypoint dispatches on. Only
 * the states whose roles the matching handlers establish are named. */
typedef enum menu_state {
    SAVE_MENU_INITIAL_PROMPT = 0,
    SAVE_MENU_SELECT_CARD = 1,
    SAVE_MENU_SCAN_RESULT = 2,
    SAVE_MENU_SCANNING = 3,
    SAVE_MENU_SELECT_SAVE = 4,
    SAVE_MENU_WRITING = 6,
    SAVE_MENU_LEAVE_ALT = 9, /* never stored; handled like LEAVE */
    SAVE_MENU_LEAVE = 10,    /* the player declined or is done: fade the music and the screen out */
    SAVE_MENU_CLOSING = 0xff /* fading out; no state handler runs */
} menu_state_e;

extern save_image_t* g_save_buffer_pointer;
extern u8 g_save_menu_state; /* menu_state_e */
extern DIRENTRY* g_save_menu_work_buffer;
extern clut_t g_save_menu_clut;
extern s32 g_save_menu_script_callback;

/* prompts */
extern s8 g_save_format_prompt_active;
extern u8 g_save_overwrite_prompt_active;

/* scan and write */
extern s8 g_save_listed_slot_count;
extern s8 g_save_scan_setup_step;
extern u8 g_save_unread_flag; /* cleared with g_save_write_failed when a save starts; never read */

/* slot list */
extern u16 g_save_slot_cursor_animation;
extern point16_t g_save_slot_cursor_position;

/* The save screen's data, in its original order. */
static u8 s_save_slot_cursor_row = 0;
static s16 s_save_list_scroll_offset = 0;
static s16 s_save_list_scroll_y = 24;
static s16 s_save_active_slot = 0;
static s16 s_save_list_first_visible_row = 0;
/* row_actions of the messages: no linked window. */
static s16 s_save_message_row_action = -1;
static s16 s_save_initial_prompt_timer = 0;
/* row_actions of a yes/no prompt's message window: its choice window is entry 1. */
static s16 s_save_prompt_row_action = 1;
/* The prompts' selections: the message windows' (never read) and the choice window's row. */
static s16 s_save_message_selection = -1;
static s16 s_save_prompt_choice = -1;
static s8 s_save_completed = 0;
static RECT s_save_screen_background_tile = { 0, 0, 256, 240 };
static rgb24_t s_save_background_tile_color = { 0, 0, 0 };

/* prompts */
/* The yes/no prompts are a message record followed by a choice record whose text_id is 0xd810; the choice's
 * selected_index is the default answer, and the message window.y places the prompt. A choice record's row_actions of
 * -2 and every record's context of -1 are values the menu threads test, not addresses. */
// clang-format off
static menu_entry_t s_save_initial_prompt[2] = {
    {
        .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
        .window = { 0, 84, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
        .text_id = (s16)0xc01e, .max_row_index = 0, .thread_count = 0,
        .row_actions = &s_save_prompt_row_action, .thread_entry = menu_icon_linked_entry_thread,
        .header_id = MENU_ICON_HEADER_CHECK,
        .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
    {
        .vram_origin = { 384, 48 }, .inner_width = 40, .inner_height = 48,
        .window = { 248, 120, 40, 48 }, .text_image = { { 0, 0, 40, 48 }, 0, 0 },
        .text_id = (s16)0xd810, .max_row_index = 1, .thread_count = 2,
        .row_actions = (s16*)-2, .thread_entry = menu_icon_selection_thread,
        .header_id = MENU_ICON_HEADER_NONE,
        .context = (void*)-1, .value = &s_save_prompt_choice, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
};
static u8 s_save_initial_prompt_running = 0;
static menu_entry_t s_save_slot_select_menu[2] = {
    {
        .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
        .window = { 0, 84, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
        .text_id = (s16)0xd819, .max_row_index = 0, .thread_count = 0,
        .row_actions = &s_save_prompt_row_action, .thread_entry = menu_icon_linked_entry_thread,
        .header_id = MENU_ICON_HEADER_CHECK,
        .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
    {
        .vram_origin = { 430, 0 }, .inner_width = 52, .inner_height = 48,
        .window = { 248, 120, 52, 48 }, .text_image = { { 0, 0, 52, 48 }, 0, 0 },
        .text_id = (s16)0xd816, .max_row_index = 1, .thread_count = 2,
        .row_actions = (s16*)-2, .thread_entry = menu_icon_selection_thread,
        .header_id = MENU_ICON_HEADER_NONE,
        .context = (void*)-1, .value = &s_save_prompt_choice, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
};
static u8 s_save_slot_select_running = 0;
static menu_entry_t s_save_unavailable_message = {
    .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
    .window = { 0, 104, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
    .text_id = (s16)0xc010, .max_row_index = 0, .thread_count = 2,
    .row_actions = &s_save_message_row_action, .thread_entry = menu_icon_linked_entry_thread,
    .header_id = MENU_ICON_HEADER_CHECK,
    .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
};

/* The notice update_scan_result shows before slot selection: the unavailable
 * notice when no save slot can be written, else none. */
static menu_entry_t* s_save_pending_message = 0;
static menu_entry_t s_save_saving_message = {
    .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
    .window = { 0, 128, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
    .text_id = (s16)0xd812, .max_row_index = 0, .thread_count = 0,
    .row_actions = &s_save_message_row_action, .thread_entry = menu_icon_linked_entry_thread,
    .header_id = MENU_ICON_HEADER_CHECK,
    .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
};
static menu_entry_t s_save_checking_message = {
    .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
    .window = { 0, 104, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
    .text_id = (s16)0xd815, .max_row_index = 0, .thread_count = 0,
    .row_actions = &s_save_message_row_action, .thread_entry = menu_icon_linked_entry_thread,
    .header_id = MENU_ICON_HEADER_CHECK,
    .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
};
static menu_entry_t s_save_write_error_message = {
    .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
    .window = { 0, 96, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
    .text_id = (s16)0xc01c, .max_row_index = 0, .thread_count = 0,
    .row_actions = &s_save_message_row_action, .thread_entry = menu_icon_linked_entry_thread,
    .header_id = MENU_ICON_HEADER_CHECK,
    .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
};
static u8 s_save_write_step_state = 0;
static menu_entry_t s_save_format_prompt[2] = {
    {
        .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
        .window = { 0, 84, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
        .text_id = (s16)0xc013, .max_row_index = 0, .thread_count = 0,
        .row_actions = &s_save_prompt_row_action, .thread_entry = menu_icon_linked_entry_thread,
        .header_id = MENU_ICON_HEADER_CHECK,
        .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
    {
        .vram_origin = { 384, 48 }, .inner_width = 40, .inner_height = 48,
        .window = { 248, 120, 40, 48 }, .text_image = { { 0, 0, 40, 48 }, 0, 0 },
        .text_id = (s16)0xd810, .max_row_index = 1, .thread_count = 2,
        .row_actions = (s16*)-2, .thread_entry = menu_icon_selection_thread,
        .header_id = MENU_ICON_HEADER_NONE,
        .context = (void*)-1, .value = &s_save_prompt_choice, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
};
static menu_entry_t s_save_overwrite_confirm_prompt[2] = {
    {
        .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
        .window = { 0, 84, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
        .text_id = (s16)0xc011, .max_row_index = 0, .thread_count = 0,
        .row_actions = &s_save_prompt_row_action, .thread_entry = menu_icon_linked_entry_thread,
        .header_id = MENU_ICON_HEADER_CHECK,
        .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
    {
        .vram_origin = { 430, 0 }, .inner_width = 40, .inner_height = 48,
        .window = { 248, 120, 40, 48 }, .text_image = { { 0, 0, 40, 48 }, 0, 0 },
        .text_id = (s16)0xd810, .max_row_index = 1, .thread_count = 2,
        .row_actions = (s16*)-2, .thread_entry = menu_icon_selection_thread,
        .header_id = MENU_ICON_HEADER_NONE,
        .context = (void*)-1, .value = &s_save_prompt_choice, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
    },
};
static menu_entry_t s_save_formatting_message = {
    .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
    .window = { 0, 104, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
    .text_id = (s16)0xd814, .max_row_index = 0, .thread_count = 0,
    .row_actions = &s_save_message_row_action, .thread_entry = menu_icon_linked_entry_thread,
    .header_id = MENU_ICON_HEADER_CHECK,
    .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
};
static menu_entry_t s_save_access_error_message = {
    .vram_origin = { 384, 0 }, .inner_width = 0, .inner_height = 0,
    .window = { 0, 96, 0, 0 }, .text_image = { { 0, 0, 0, 0 }, 0, 0 },
    .text_id = (s16)0xc00e, .max_row_index = 0, .thread_count = 0,
    .row_actions = &s_save_message_row_action, .thread_entry = menu_icon_linked_entry_thread,
    .header_id = MENU_ICON_HEADER_CHECK,
    .context = (void*)-1, .value = &s_save_message_selection, .selected_index = 0, .select_text_table = HELP_REQUEST_NONE,
};
// clang-format on

s8 g_save_slot_scan_active = 0;
/* WORLD keeps the same unread byte after g_save_slot_scan_active. */
static s8 s_unknown_801c98ed = 0;
s8 g_save_format_delay_counter = 0;
static s8 s_save_error_message_closing = 0;
menu_window_command_t g_save_slot_window_command = { 0, 7, 2, 0x1c, 0, 0xc8, 0x18 };
menu_window_rect_source_t g_save_slot_window = { { 0, 0, 7, 0, 2, 0 }, { 28, 0, 200, 24 } };

static s16 s_save_slot_description_row_ids[] = { 0, 1, -1, 0 };
static menu_draw_number_command_t s_save_slot_number_command = { 0x12, 10, 0, 0, 2, 5, 2, 47, 0, 0 };
static menu_draw_number_command_t s_save_playtime_hours_command = { 0x12, 10, 0, 0, 2, 5, 2, 89, 0, 0 };
static menu_draw_number_command_t s_save_playtime_minutes_command = { 0x12, 10, 0, 0, 2, 5, 2, 104, 0, 0 };
static menu_draw_number_command_t s_save_playtime_seconds_command = { 0x12, 10, 0, 0, 2, 5, 2, 119, 0, 0 };
extern oriented_quad_t g_save_slot_quads[5];

/* fade and queued sound */
extern u8 g_save_list_input_armed;
extern u8 g_save_sound_queued_effect_id; /* sound_sfx_e */

/* CARD's title prefix; WORLD keeps its own private copy. */
extern u8 s_save_title_template[0x16];

/* Save-image prefix and the additional bytes cleared with its working storage. */
enum { SAVE_WORK_BUFFER_BYTES = 0x1e80 };
static u8 s_save_buffer[SAVE_WORK_BUFFER_BYTES];
static s8 s_save_open_result;

/* The context binder divides this flat pool into two equal frame buffers. */
enum { SAVE_TEXTURED_QUADS_PER_BUFFER = 600 };
extern POLY_FT4 g_save_gfx_textured_quads[2 * SAVE_TEXTURED_QUADS_PER_BUFFER];

/* CARD text; init_graphics binds command help into the mutable section table. */
extern u8 g_save_text_command_help[904];
extern const u8 g_save_text_job_name[1412];
extern const u8 g_save_text_location_name[688];

static void build_file_header(s32 slot, s32 level, save_file_header_t* header);
static void build_slot_description(s32 mode, u8* destination);
static s32 init_slot_list(void);
static void render_slot_text(s32 slot);
static void update_slot_list(u16 input);
static void update_card_selection(void);
static void update_initial_prompt(void);
static void set_slot_playtime(s32 slot);
static void update_card_scan(void);
static void update_scan_result(void);
static void update_slot_scroll(s32 selection);
static void update_write(s32 slot);

/* Clear both prompt selections to -1. Nothing on the disc calls it. */
void save_selection_clear(void) {
    s_save_message_selection = -1;
    s_save_prompt_choice = -1;
}

/*
 * Load the save screen's VRAM images and start the fade-in.
 *
 * Binds the overlay's text sections, uploads the menu glyph image to
 * (0x100, 0) and the save menu palettes to (0x100, 0xfa), and derives four
 * more palette rows at y 0xfe from the CLUT rows at (0x3c0, 0x1f0) and
 * (0x3c0, 0x1f4): each row is copied with entry 4 made transparent, and its
 * entries 4..15 are copied again as a 12-color row. Sets the menu state to
 * the initial prompt and suspends thread 15.
 */
static void init_graphics(void) {
    RECT rect;
    palette_t image_data;

    g_text_section_pointers[TEXT_SECTION_OVERLAY_SCREEN] = g_text_data;
    g_text_section_pointers[TEXT_SECTION_FORMATION_MESSAGES] = g_save_text_command_help;

    rect.x = 256;
    rect.y = 0;
    rect.w = 64;
    rect.h = 48;
    gfx_load_image_and_wait(&rect, g_menu_glyph_sheet->pixels);

    rect.x = 256;
    rect.y = 250;
    rect.w = 64;
    rect.h = 4;
    gfx_load_image_and_wait(&rect, g_save_menu_clut);

    rect.x = 960;
    rect.y = 496;
    rect.w = 16;
    rect.h = 1;
    gfx_store_image_and_wait(&rect, image_data);
    *(u16*)&image_data[4] = 0;

    rect.x = 288;
    rect.y = 254;
    rect.w = 16;
    rect.h = 1;
    gfx_load_image_and_wait(&rect, image_data);

    rect.x = 256;
    rect.y = 254;
    rect.w = 12;
    rect.h = 1;
    gfx_load_image_and_wait(&rect, &image_data[4]);

    rect.x = 960;
    rect.y = 500;
    rect.w = 16;
    rect.h = 1;
    gfx_store_image_and_wait(&rect, image_data);
    /* Fieldwise or aggregate clearing adds instructions under this routine's -O0 profile. */
    *(u16*)&image_data[4] = 0;

    rect.x = 304;
    rect.y = 254;
    rect.w = 16;
    rect.h = 1;
    gfx_load_image_and_wait(&rect, image_data);

    rect.x = 272;
    rect.y = 254;
    rect.w = 12;
    rect.h = 1;
    gfx_load_image_and_wait(&rect, &image_data[4]);

    fade_menu_start_in();
    g_save_menu_state = SAVE_MENU_INITIAL_PROMPT;
    thread_suspend(15);
}

/*
 * The save screen: the CARD overlay's entry for companion overlay state 5,
 * called from the event frame loops of BATTLE and WORLD.
 *
 * Builds its graphics context on its own stack frame, starts the save music
 * and the backdrop thread, and runs one frame per iteration until the closing
 * fade completes: the handler of g_save_menu_state (initial prompt, card
 * selection, scan, scan result, slot list, write), the window frames, the
 * event input update and the frame's sound effect. A LEAVE state fades the
 * music, waits for the pending card operation and starts the closing fade.
 * The event input is the held d-pad plus the newly pressed buttons; the face
 * and shoulder buttons are passed on only while a text, child-menu or
 * slot-14 thread runs. The save-file directory buffer also lives on this frame.
 */
void card_entrypoint(s32 unused) {
    TILE tile_storage[20];
    u32 otag_storage[0x80];
    save_gfx_context_t context_storage[2];
    /* The retail frame reserves 16 bytes beyond the two contexts. */
    u8 unused_context_tail[0x10];
    s32 leading_alignment;
    s32 input;
    s32 unused_local;
    s32 buttons;
    u16 menu_input;
    u16 alignment;
    s16 music_slot;
    DIRENTRY save_buffer[15];

    g_gfx_otag_count = 0x40;
    g_gfx_poly_ft4_capacity = SAVE_TEXTURED_QUADS_PER_BUFFER;
    g_gfx_tile_capacity = 10;
    save_gfx_init_contexts(context_storage, otag_storage, 0, 0, 0, g_save_gfx_textured_quads, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, tile_storage, 0, 0, 0, 0, 0, 0, 0, 0);
    init_graphics();
    music_slot = music_load_into_free_slot(MUSIC_SAVE);
    while (music_is_loading() != 0) { }
    music_play_slot(music_slot, 0x7f, 0);
    memcard_clear_events();
    g_save_menu_work_buffer = save_buffer;
    save_init_screen();
    thread_start(THREAD_BORROWED_SLOT_CARD_BACKDROP, zodiac_backdrop_thread);
    thread_set_parameters(THREAD_BORROWED_SLOT_CARD_BACKDROP, 0, 0, 0);
    s_save_initial_prompt_timer = 0;

    while (fade_menu_update_out() != 0) {
        menu_gfx_present_frame(0, 0);
        save_update_input();
        fade_menu_update_in();
        gfx_enqueue_tile(&s_save_screen_background_tile, &s_save_background_tile_color, 0, 0);

        menu_input = g_save_menu_state == SAVE_MENU_SELECT_SAVE && thread_is_running(THREAD_SCREEN_SLOT_MENU_CHILD) == 0
            ? g_menu_input_primary_repeat
            : 0;
        if (g_save_menu_state >= SAVE_MENU_SELECT_SAVE && g_save_menu_state <= SAVE_MENU_WRITING) {
            update_slot_list(menu_input);
        }

        if (g_save_menu_state == SAVE_MENU_INITIAL_PROMPT) {
            update_initial_prompt();
        } else if (g_save_menu_state == SAVE_MENU_SELECT_CARD) {
            update_card_selection();
        } else if (g_save_menu_state == SAVE_MENU_SCANNING) {
            update_card_scan();
        } else if (g_save_menu_state == SAVE_MENU_SCAN_RESULT) {
            update_scan_result();
        } else if (g_save_menu_state == SAVE_MENU_WRITING) {
            update_write(s_save_active_slot);
        } else if (g_save_menu_state == SAVE_MENU_LEAVE || g_save_menu_state == SAVE_MENU_LEAVE_ALT) {
            music_set_target_volume(0, 0xf0);
            while (memcard_poll_info() == MEMCARD_RESULT_PENDING) { }
            fade_menu_start_out();
            g_save_menu_state = SAVE_MENU_CLOSING;
        }

        zodiac_backdrop_set_otag(g_save_gfx_context->otag + 1);
        g_gfx_current_otag_entry = g_save_gfx_context->otag + 0x3c;
        menu_draw_active_window_frames();
        input = PadRead(0) & PSX_PAD_DPAD_MASK;
        buttons = g_menu_input_newly_pressed & 0x0fff;
        input |= buttons;
        if (thread_is_running(THREAD_SCREEN_SLOT_TEXT) == 0 && thread_is_running(THREAD_SCREEN_SLOT_MENU_CHILD) == 0
            && thread_is_running(14) == 0) {
            input &= 0xff00;
        }
        menu_input_update_event_state(g_save_gfx_context->otag + 0x3c, input, g_save_gfx_drawenv_y == 0 ? 0xf0 : 0);

        if (g_sound_pending_sfx_id == SOUND_SFX_CURSOR_MOVE || g_sound_pending_sfx_id == SOUND_SFX_CANCEL) {
            g_save_sound_queued_effect_id = g_sound_pending_sfx_id;
        }
        if (g_sound_pending_sfx_id < 0 || g_sound_suppressed != 0) {
            g_sound_pending_sfx_id = SOUND_SFX_NONE;
        }
        input = g_sound_pending_sfx_id != SOUND_SFX_NONE ? g_sound_pending_sfx_id : g_save_sound_queued_effect_id;
        if (input != SOUND_SFX_NONE) {
            sound_play_sfx(input);
        }
        g_save_sound_queued_effect_id = SOUND_SFX_NONE;
        g_sound_pending_sfx_id = SOUND_SFX_NONE;
    }

    thread_set_parameters(THREAD_BORROWED_SLOT_CARD_BACKDROP, 0, -1, 0);
    music_unload_scenario_slot(music_slot);
}

/* Save-menu state SAVE_MENU_INITIAL_PROMPT: after 40 frames, runs the
 * "save the game?" menu. Choosing row 0 goes on to card selection; anything
 * else leaves the screen. */
static void update_initial_prompt(void) {
    if (s_save_initial_prompt_running == 0) {
        if (s_save_initial_prompt_timer < 40) {
            s_save_initial_prompt_timer++;
        } else {
            s_save_initial_prompt_running = 1;
            s_save_slot_cursor_row = 0;
            s_save_initial_prompt[1].selected_index = 0;
            s_save_prompt_choice = -1;
        }
    } else {
        s_save_initial_prompt_running
            = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, s_save_initial_prompt);
        if (s_save_initial_prompt_running == 0) {
            if (s_save_prompt_choice != 0) {
                g_save_menu_state = SAVE_MENU_LEAVE;
            } else {
                g_save_menu_state = SAVE_MENU_SELECT_CARD;
            }
        }
    }
}

/*
 * Save-menu state SAVE_MENU_SELECT_CARD: runs the "slot 1 / slot 2" menu.
 *
 * Canceling returns to the initial prompt, or leaves the screen once a save
 * has been completed. Choosing a card slot selects it for the card I/O,
 * forgets the last used save slot when the card slot changed, and starts the
 * scan.
 */
static void update_card_selection(void) {
    if (s_save_slot_select_running == 0) {
        s_save_slot_select_running = 1;
        s_save_slot_cursor_row = 0;
        s_save_slot_select_menu[1].selected_index = g_save_selected_slot;
        s_save_prompt_choice = -1;
    }

    s_save_slot_select_running = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, s_save_slot_select_menu);
    if (s_save_slot_select_running == 0) {
        if (s_save_prompt_choice == -1) {
            if (s_save_completed != 0) {
                g_save_menu_state = SAVE_MENU_LEAVE;
            } else {
                g_save_menu_state = SAVE_MENU_INITIAL_PROMPT;
            }
        } else {
            g_text_substitution_values[0] = s_save_prompt_choice + 1;
            if (g_save_selected_slot != s_save_prompt_choice) {
                g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
            }
            g_save_selected_slot = s_save_prompt_choice;
            memcard_set_slot(s_save_prompt_choice);
            g_save_menu_state = SAVE_MENU_SCANNING;
        }
    }
}

/*
 * Save-menu state SAVE_MENU_SCAN_RESULT: acts on what the card scan found.
 *
 * A card error or removal stops the notices and rescans. A pending notice
 * (set by the scan, or the "unavailable" notice when all 15 slots are
 * unavailable) is shown until Circle or Cross, which returns to card
 * selection. With no notice the slot list is reset to its first row and the
 * menu moves on to slot selection.
 */
static void update_scan_result(void) {
    s32 index;
    s32 all_empty;

    if (memcard_poll_info() > MEMCARD_RESULT_COMPLETE) {
        s_save_pending_message = 0;
        g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
        menu_thread_stop_and_wait(14);
        menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
        g_save_menu_state = SAVE_MENU_SCANNING;
    } else if (s_save_pending_message != 0) {
        menu_managed_thread_replace_or_poll(THREAD_SCREEN_SLOT_MENU, s_save_pending_message);
        if ((g_menu_input_primary_repeat & PSX_PAD_CROSS) != 0 || (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) != 0) {
            s_save_pending_message = 0;
            g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            g_save_menu_state = SAVE_MENU_SELECT_CARD;
        }
    } else {
        index = 0;
        all_empty = 1;
        while (index < 15) {
            if (g_save_slot_file_states[index] != SAVE_SLOT_UNAVAILABLE) {
                all_empty = 0;
            }
            index++;
        }

        if (all_empty != 0) {
            s_save_pending_message = &s_save_unavailable_message;
        }
        if (s_save_pending_message == 0) {
            s_save_list_scroll_y = 24;
            s_save_list_scroll_offset = 0;
            s_save_list_first_visible_row = 0;
            s_save_active_slot = 0;
            s_save_slot_cursor_row = 0;
            g_save_listed_slot_count = init_slot_list();
            g_save_menu_state = SAVE_MENU_SELECT_SAVE;
        } else {
            g_save_sound_queued_effect_id = SOUND_SFX_ERROR_MESSAGE;
        }
    }
}

/*
 * Save-menu state SAVE_MENU_WRITING: writes the game to save slot `slot`.
 *
 * The first call builds the save buffer and shows the "saving" notice; the
 * write itself happens two calls later so the notice is on screen. The
 * 0x1e00-byte file is written in one go, then reopened to write the 0x80-byte
 * slot header at offset 0x100. On success the slot is marked occupied, its
 * description, list text and play time are refreshed and it becomes the last
 * used slot. On failure the error notice stays until Circle or Cross, which
 * returns the menu to the card scan.
 */
static void update_write(s32 slot) {
    s32 write_result;
    s32 header_result;
    s32 unused_18;
    s32 descriptor;
    s32 unused_24;
    s32 unused_28;
    s32 unused_2c;
    s32 unused_30;
    s32 unused_34;
    s32 unused_38;
    s32 unused_3c;

    if (s_save_write_step_state == 0) {
        s_save_write_step_state = 1;
        g_save_write_failed = 0;
        g_save_unread_flag = 0;
        save_image_build(slot);
        menu_managed_thread_replace_or_poll(THREAD_SCREEN_SLOT_MENU, &s_save_saving_message);
        g_sound_suppressed = 1;
        return;
    } else {
        if (s_save_write_step_state < 2) {
            s_save_write_step_state++;
            return;
        }
    }

    g_sound_suppressed = 0;
    if (g_save_write_failed != 0) {
        menu_managed_thread_replace_or_poll(THREAD_SCREEN_SLOT_MENU, &s_save_write_error_message);
        if ((g_menu_input_primary_repeat & PSX_PAD_CIRCLE) != 0 || (g_menu_input_primary_repeat & PSX_PAD_CROSS) != 0) {
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            s_save_write_step_state = 0;
            g_save_menu_state = SAVE_MENU_SCANNING;
        }
        return;
    }

    write_result = save_write_file(
        g_save_file_names[slot], g_save_buffer_pointer, sizeof(save_image_t), g_save_slot_file_states[slot]);
    menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
    header_result = 0;
    if (write_result == sizeof(save_image_t)) {
        g_save_buffer_pointer->summary.slot = slot;
        descriptor = memcard_file_open_retry(g_save_file_names[slot], 2);
        if (descriptor >= 0) {
            header_result = memcard_file_seek_retry(descriptor, 0x100, 0);
            if (header_result != -1) {
                header_result = memcard_file_write_retry(descriptor, &g_save_buffer_pointer->summary, 0x80);
            }
            if (memcard_file_close_retry(descriptor) == 0) {
                header_result = 0;
            }
        }
    }

    if (write_result == sizeof(save_image_t) && header_result == 0x80) {
        g_save_menu_state = SAVE_MENU_SELECT_SAVE;
        g_save_slot_file_states[slot] = SAVE_SLOT_OCCUPIED;
        build_slot_description(0, g_save_slot_descriptions[slot]);
        render_slot_text(slot);
        bcopy(&g_save_buffer_pointer->summary, &g_save_slot_metadata[slot], sizeof(save_summary_t));
        set_slot_playtime(slot);
        g_save_sound_queued_effect_id = SOUND_SFX_COMPLETE;
        s_save_write_step_state = 0;
        s_save_completed = 1;
        g_save_last_used_slot = slot;
        return;
    }

    g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
    g_save_write_failed = 1;
    g_save_sound_queued_effect_id = SOUND_SFX_ERROR_MESSAGE;
}

/*
 * CARD.OUT save-image serializer, runtime 0x801c01ac-0x801c09b4.
 *
 * The 0x1e00-byte memory-card image is filled from the SCUS globals, then a
 * per-128-byte-block parity bit is appended through the primary bitstream
 * writer. The summary's name, job and level come from the first Ramza in the
 * roster, or from the last roster slot when there is none.
 */
void save_image_build(s32 slot) {
    s32 i;
    s32 j;
    s32 unused_18;
    s32 day;
    s32 month;
    s32 unused_24;
    s32 unused_28;
    u8* block;
    u8 parity;
    s32 unused_38[0x40];
    s32 unused_138;
    party_unit_t* unit;

    for (i = 0; i < PARTY_ROSTER_SLOT_COUNT; i++) {
        unit = party_unit_get(i);
        if (unit->party_id != PARTY_ID_NONE && unit->sprite_set < CHARACTER_IDENTITY_RAMZA_END) {
            break;
        }
    }

    bcopy(unit->name, g_save_buffer_pointer->summary.name, sizeof(unit->name));
    g_save_buffer_pointer->summary.name[UNIT_NAME_SIZE] = 0xfe;
    g_save_buffer_pointer->summary.job_id = unit->job_id;
    g_save_buffer_pointer->summary.level = unit->level;

    day = script_variable_get(SCRIPT_VAR_DAY);
    month = script_variable_get(SCRIPT_VAR_MONTH);
    g_save_buffer_pointer->summary.date.day = day;
    g_save_buffer_pointer->summary.date.month = month;
    g_save_buffer_pointer->summary.location = script_variable_get(SCRIPT_VAR_LOCATION);
    g_save_buffer_pointer->summary.slot = 0xff;
    g_save_buffer_pointer->elapsed_seconds
        = g_save_play_time_minutes * 60 + g_save_play_time_seconds + g_save_play_time_hours * 3600;
    g_save_buffer_pointer->summary.format_version = 4;

    build_file_header(slot, unit->level, &g_save_buffer_pointer->header);

    for (i = 0; i < PARTY_ROSTER_SLOT_COUNT; i++) {
        bcopy(&g_party_units[i], g_save_buffer_pointer->party_records[i],
            sizeof(g_save_buffer_pointer->party_records[i]));
    }

    bcopy(g_item_quantities, g_save_buffer_pointer->item_quantities, sizeof(g_save_buffer_pointer->item_quantities));
    bcopy(g_item_poached_quantities, g_save_buffer_pointer->poached_item_quantities,
        sizeof(g_save_buffer_pointer->poached_item_quantities));
    bcopy(g_item_location_flags, g_save_buffer_pointer->item_location_flags,
        sizeof(g_save_buffer_pointer->item_location_flags));
    g_save_buffer_pointer->_unread_1c88 = g_save_unread_byte;
    bcopy(g_script_variable_storage, g_save_buffer_pointer->script_variables, sizeof(g_script_variable_storage));
    bcopy(&g_game_options, &g_save_buffer_pointer->options, 4);
    bcopy(g_menu_sort_orders.unit_list, g_save_buffer_pointer->unit_list_sort_order, 0xc);
    bcopy(g_menu_sort_orders.formation, g_save_buffer_pointer->formation_sort_order, 8);
    bcopy(g_menu_sort_orders.weapons_and_shields, g_save_buffer_pointer->weapons_and_shields_sort_order, 7);
    bcopy(g_menu_sort_orders.headgear, g_save_buffer_pointer->headgear_sort_order, 5);
    bcopy(g_menu_sort_orders.body_armor, g_save_buffer_pointer->body_armor_sort_order, 5);
    bcopy(g_menu_sort_orders.accessories, g_save_buffer_pointer->accessories_sort_order, 7);
    bcopy(g_menu_sort_orders.other_items, g_save_buffer_pointer->other_items_sort_order, 5);
    bcopy(g_item_weapon_page_order, g_save_buffer_pointer->weapon_page_order, 0x8a);
    bcopy(g_item_helmet_page_order, g_save_buffer_pointer->helmet_page_order, 0x1d);
    bcopy(g_item_armor_page_order, g_save_buffer_pointer->armor_page_order, 0x25);
    bcopy(g_item_accessory_page_order, g_save_buffer_pointer->accessory_page_order, 0x21);
    bcopy(g_item_page_order, g_save_buffer_pointer->item_page_order, 0x15);
    bcopy(g_brave_story_treasure_acquisition_date_bits, g_save_buffer_pointer->treasure_acquisition_date_bits, 0x35);
    bcopy(g_brave_story_land_discovery_date_bits, g_save_buffer_pointer->land_discovery_date_bits, 0x12);
    bcopy(g_proposition_last_attempt_date_bits, g_save_buffer_pointer->proposition_last_attempt_date_bits, 0x6c);
    bcopy(g_proposition_states, g_save_buffer_pointer->proposition_states,
        sizeof(g_save_buffer_pointer->proposition_states));
    bcopy(g_novel_saved_readings, g_save_buffer_pointer->novel_saved_records,
        sizeof(g_save_buffer_pointer->novel_saved_records));
    bcopy(g_novel_read_section_bits, g_save_buffer_pointer->novel_read_section_bits, sizeof(g_novel_read_section_bits));
    bcopy(g_novel_saved_flags, g_save_buffer_pointer->novel_saved_flags,
        sizeof(g_save_buffer_pointer->novel_saved_flags));
    bcopy(g_brave_story_character_ages, g_save_buffer_pointer->brave_story_character_ages,
        sizeof(g_brave_story_character_ages));
    g_save_buffer_pointer->proposition_count = g_proposition_count;
    bcopy(g_proposition_active, g_save_buffer_pointer->active_propositions,
        sizeof(g_save_buffer_pointer->active_propositions));

    bits_primary_init(g_save_buffer_pointer->parity_bits);
    block = (u8*)g_save_buffer_pointer;
    for (i = 0; (u32)i < SAVE_PARITY_BLOCK_COUNT; i++) {
        parity = 0;
        bits_secondary_init_reader(block);
        for (j = 0; j < SAVE_PARITY_BITS_PER_BLOCK; j++) {
            parity += bits_secondary_read(1);
        }
        block += SAVE_PARITY_BLOCK_BYTES;
        bits_primary_write(parity & 1);
    }
}

/* Reset the save list's scroll and cursor state and fill the 0x1e80-byte
 * save buffer with 0xff. */
void save_init_screen(void) {
    s_save_list_scroll_y = 24;
    s_save_list_scroll_offset = 0;
    s_save_list_first_visible_row = 0;
    s_save_active_slot = 0;
    s_save_slot_cursor_row = 0;
    s_save_initial_prompt_timer = 0;
    g_save_buffer_pointer = (save_image_t*)s_save_buffer;
    memset(g_save_buffer_pointer, 0xff, SAVE_WORK_BUFFER_BYTES);
}

/* Store save slot `slot`'s play time as hours (capped at 99), minutes and
 * seconds from the save buffer's elapsed seconds, or zeros for a slot that
 * is not occupied. */
static void set_slot_playtime(s32 slot) {
    s32 component;
    s32 unused_04;
    s32 unused_08;
    s32 elapsed_seconds;
    s32 unused_14;

    if (g_save_slot_file_states[slot] != SAVE_SLOT_OCCUPIED) {
        g_save_slot_playtimes[slot].hours = 0;
        g_save_slot_playtimes[slot].minutes = 0;
        g_save_slot_playtimes[slot].seconds = 0;
    } else {
        elapsed_seconds = g_save_buffer_pointer->elapsed_seconds;

        component = elapsed_seconds / 3600;
        if (component >= 100) {
            component = 99;
        }
        g_save_slot_playtimes[slot].hours = component;

        elapsed_seconds %= 3600;
        component = elapsed_seconds / 60;
        g_save_slot_playtimes[slot].minutes = component;

        elapsed_seconds %= 60;
        g_save_slot_playtimes[slot].seconds = elapsed_seconds;
    }
}

/*
 * Save-menu state SAVE_MENU_SCANNING: classify the selected card's 15 save slots.
 *
 * When the stored slot metadata is still current (a slot is recorded as last used
 * and the card reports no change) the descriptions are rebuilt from it at once.
 * Otherwise a few setup calls clear VRAM and show the checking message, then the card
 * is opened and its directory read. A new (unformatted) card runs the format prompt;
 * an error shows the card error notice. With the card open, each later call looks up
 * one slot's file: a readable summary makes it occupied; a missing file makes it
 * available while free blocks remain, else unavailable; an unfinished save is deleted.
 * After the last slot the state moves to SAVE_MENU_SCAN_RESULT.
 */
static void update_card_scan(void) {
    s32 result;
    s32 status;
    s32 unused_18;
    s32 unused_1c;
    s32 unused_20;
    s32 unused_24;
    s32 descriptor;
    s32 unused_30;
    s32 unused_34;
    RECT rect;

    if (s_save_error_message_closing != 0) {
        if (thread_is_running(THREAD_SCREEN_SLOT_MENU) == 0) {
            g_save_slot_scan_active = 0;
            g_save_menu_state = SAVE_MENU_SELECT_CARD;
            s_save_error_message_closing = 0;
        }
        return;
    }

    if (g_save_format_delay_counter != 0) {
        g_save_format_delay_counter++;
        if (g_save_format_delay_counter == 3) {
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            g_save_slot_scan_active = 0;
            g_save_format_delay_counter = 0;
            memcard_format_slot();
            g_save_menu_state = SAVE_MENU_SELECT_CARD;
        }
        return;
    }

    if (g_save_slot_scan_active == 0) {
        menu_input_clear_state();
        /* While a slot is recorded as last used, the stored slot metadata is current: if the card
         * reports no change, rebuild the descriptions from it and skip the directory scan. */
        if (g_save_last_used_slot < 0x10) {
            result = memcard_wait_info(5);
            if (result == MEMCARD_RESULT_COMPLETE) {
                g_save_slot_scan_index = 0;
                while (g_save_slot_scan_index < SAVE_SLOT_COUNT) {
                    if (g_save_slot_file_states[g_save_slot_scan_index] >= 0) {
                        bcopy(&g_save_slot_metadata[g_save_slot_scan_index], &g_save_buffer_pointer->summary,
                            sizeof(save_summary_t));
                        build_slot_description(g_save_slot_file_states[g_save_slot_scan_index],
                            g_save_slot_descriptions[g_save_slot_scan_index]);
                        render_slot_text(g_save_slot_scan_index);
                    }
                    g_save_slot_scan_index++;
                }
                g_save_menu_state = SAVE_MENU_SCAN_RESULT;
                return;
            } else {
                g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
            }
        }

        /* Setup spans three calls: clear the VRAM column at x 0x180 (it holds slots 11 to 14's text),
         * start the checking message, then one idle call. */
        if (g_save_scan_setup_step < 3) {
            if (g_save_scan_setup_step == 0) {
                rect.x = 384;
                rect.y = 0;
                rect.w = 64;
                rect.h = 240;
                ClearImage(&rect, 0, 0, 0);
            }
            if (g_save_scan_setup_step == 1) {
                menu_managed_thread_replace_or_poll(THREAD_SCREEN_SLOT_MENU, &s_save_checking_message);
            }
            g_save_scan_setup_step++;
            return;
        }

        s_save_open_result = memcard_open_slot();
        if (s_save_open_result == MEMCARD_RESULT_COMPLETE) {
            g_save_file_count = memcard_enumerate_files(g_save_menu_work_buffer, 1);
            result = 0;
            /* Re-read the directory until two reads agree, at most 15 times, two vsyncs apart. */
            while (result < 15) {
                status = memcard_enumerate_files(g_save_menu_work_buffer, 1);
                if (status == g_save_file_count) {
                    break;
                } else {
                    g_save_file_count = status;
                }
                VSync(2);
                result++;
            }
            g_save_free_block_count = memcard_count_free_blocks(g_save_menu_work_buffer, g_save_file_count);
        } else {
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            g_save_sound_queued_effect_id = SOUND_SFX_ERROR_MESSAGE;
        }

        /* Every slot starts unscanned; the scan below classifies one slot per call. */
        result = 0;
        while (result < 15) {
            g_save_slot_file_states[result] = SAVE_SLOT_UNSCANNED;
            result++;
        }
        s_save_prompt_choice = -1;
        s_save_format_prompt[1].selected_index = 1;
        g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
        g_save_format_prompt_active = 1;
        g_save_slot_scan_index = 0;
        g_save_slot_scan_active = 1;
        g_save_scan_setup_step = 0;
        return;
    }

    if (s_save_open_result == MEMCARD_RESULT_NEW_CARD) {
        result = memcard_poll_info();
        if (result > MEMCARD_RESULT_COMPLETE) {
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU_CHILD);
            g_save_slot_scan_active = 0;
        } else if (g_save_format_prompt_active == 0) {
            if (s_save_prompt_choice == 0) {
                g_save_format_delay_counter = 1;
            } else {
                g_save_menu_state = SAVE_MENU_SELECT_CARD;
            }
            g_save_slot_scan_active = 0;
        } else {
            g_save_format_prompt_active
                = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, s_save_format_prompt);
            if (g_save_format_prompt_active == 0 && s_save_prompt_choice == 0) {
                menu_managed_thread_replace_or_poll(THREAD_SCREEN_SLOT_MENU, &s_save_formatting_message);
            }
        }
        return;
    }

    if (s_save_open_result == MEMCARD_RESULT_ERROR || s_save_open_result == MEMCARD_RESULT_TIMEOUT) {
        result = memcard_poll_info();
        menu_managed_thread_replace_or_poll(THREAD_SCREEN_SLOT_MENU, &s_save_access_error_message);
        if ((g_menu_input_primary_repeat & PSX_PAD_CROSS) != 0 || (g_menu_input_primary_repeat & PSX_PAD_CIRCLE) != 0) {
            menu_managed_thread_stop(THREAD_SCREEN_SLOT_MENU);
            g_save_sound_queued_effect_id = SOUND_SFX_CANCEL;
            s_save_error_message_closing = 1;
        } else if (result == MEMCARD_RESULT_NEW_CARD || result == MEMCARD_RESULT_COMPLETE) {
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            g_save_slot_scan_active = 0;
        }
        return;
    }

    if (s_save_open_result == MEMCARD_RESULT_COMPLETE) {
        menu_input_clear_state();
        if (g_save_slot_scan_index < SAVE_SLOT_COUNT) {
            status = 1;
            result = 0;
            while (result < g_save_file_count) {
                status = strcmp(g_save_file_names[g_save_slot_scan_index], g_save_menu_work_buffer[result].name);
                if (status == 0) {
                    break;
                }
                result++;
            }
            /* -1: the card holds no file for this slot; 0: found. */
            status = status ? -1 : 0;

            if (status != -1) {
                memset(g_save_buffer_pointer, 0xff, SAVE_WORK_BUFFER_BYTES);
                descriptor = memcard_file_open_retry(g_save_file_names[g_save_slot_scan_index], 1);
                if (descriptor == -2) {
                    g_save_slot_scan_active = 0;
                    menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
                    return;
                }
                if (descriptor != -1) {
                    status = memcard_file_seek_retry(descriptor, 0x100, 0);
                    if (status != -1) {
                        status = memcard_file_read_retry(descriptor, &g_save_buffer_pointer->summary, 0x80);
                    }
                    /* The slot number is written last (update_write), so a summary still holding
                     * 0xff marks an unfinished save: delete it and count its block free again. */
                    if (status != -1 && g_save_buffer_pointer->summary.slot >= 0x10
                        && memcard_file_delete_retry(g_save_file_names[g_save_slot_scan_index]) != 0) {
                        g_save_free_block_count++;
                        status = 0;
                    }
                    if (memcard_file_close_retry(descriptor) == 0) {
                        status = -1;
                    }
                    if (status == -1) {
                        g_save_slot_scan_active = 0;
                        menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
                        return;
                    }
                } else if (descriptor == -1) {
                    status = 0;
                }
            }

            /* A full 0x80-byte summary read means the slot holds a save. */
            if (status == 0x80) {
                g_save_slot_file_states[g_save_slot_scan_index] = SAVE_SLOT_OCCUPIED;
            }
            if (status <= 0) {
                if (g_save_free_block_count > 0) {
                    g_save_slot_file_states[g_save_slot_scan_index] = SAVE_SLOT_AVAILABLE;
                    g_save_free_block_count--;
                } else {
                    g_save_slot_file_states[g_save_slot_scan_index] = SAVE_SLOT_UNAVAILABLE;
                }
            }
            if (g_save_slot_file_states[g_save_slot_scan_index] >= 0) {
                build_slot_description(
                    g_save_slot_file_states[g_save_slot_scan_index], g_save_slot_descriptions[g_save_slot_scan_index]);
                bcopy(&g_save_buffer_pointer->summary, &g_save_slot_metadata[g_save_slot_scan_index],
                    sizeof(save_summary_t));
                set_slot_playtime(g_save_slot_scan_index);
                render_slot_text(g_save_slot_scan_index);
            }
            g_save_slot_scan_index++;
        } else {
            /* A last-used slot below 0x10 lets the next scan reuse these results. */
            g_save_last_used_slot = 0;
            menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
            g_save_menu_state = SAVE_MENU_SCAN_RESULT;
            g_save_slot_scan_active = 0;
        }
    }
}

/*
 * Compose the two-line text of a save slot into `destination`.
 *
 * Mode 1 copies text entry 14 (the empty-slot line). Mode 0 builds the line
 * for the save buffer's header: name, job name at x 0x58, entry 13 (the
 * level label) at x 0xac with the two level digits, end of line; then the
 * month name, a space, the two day digits and the location name at x 0x58.
 * Digits are stored as glyphs 0..9 and each line ends with 0xfe.
 * CARD returns void; WORLD's private counterpart keeps an unused s32 result.
 */
static void build_slot_description(s32 mode, u8* destination) {
    s32 index;
    u8 stack_padding[4];
    const u8* source;

    if (mode == 1) {
        source = menu_text_find_entry_by_index(g_text_data, 14, 1);
        while ((*destination++ = *source++) != 0xfe) { }
    } else if (mode == 0) {
        index = 0;
        while (g_save_buffer_pointer->summary.name[index] != 0xfe) {
            *destination++ = g_save_buffer_pointer->summary.name[index];
            index++;
        }

        *destination++ = 0xe7;
        *destination++ = 0x58;
        source = menu_text_find_entry_by_index(g_save_text_job_name, g_save_buffer_pointer->summary.job_id, 1);
        while (*source != 0xfe) {
            *destination++ = *source++;
        }

        *destination++ = 0xe7;
        *destination++ = 0xac;
        source = menu_text_find_entry_by_index(g_text_data, 13, 1);
        while (*source != 0xfe) {
            *destination++ = *source++;
        }

        *destination++ = g_save_buffer_pointer->summary.level / 10;
        *destination++ = g_save_buffer_pointer->summary.level % 10;
        *destination++ = 0xfe;
        source = menu_text_find_entry_by_index(g_text_data, g_save_buffer_pointer->summary.date.month, 1);
        while (*source != 0xfe) {
            *destination++ = *source++;
        }

        *destination++ = 0xfa;
        *destination++ = g_save_buffer_pointer->summary.date.day / 10;
        *destination++ = g_save_buffer_pointer->summary.date.day % 10;
        *destination++ = 0xe7;
        *destination++ = 0x58;
        source = menu_text_find_entry_by_index(g_save_text_location_name, g_save_buffer_pointer->summary.location, 1);
        while ((*destination++ = *source++) != 0xfe) { }
    }
    *destination = 0xfe;
}

/* Render save slot `slot`'s two-line description into its 0x32 x 0x20 strip
 * of VRAM: slots 0..5 at x 0x100, 6..10 at x 0x1c0 and 11..14 at x 0x180,
 * 0x20 rows apart. */
static void render_slot_text(s32 slot) {
    RECT rect;

    if (slot < 6) {
        rect.x = 256;
        rect.y = slot * 32 + 48;
        rect.w = 50;
        rect.h = 32;
    } else if (slot < 11) {
        rect.x = 448;
        rect.y = (slot - 6) * 32 + 64;
        rect.w = 50;
        rect.h = 32;
    } else {
        rect.x = 384;
        rect.y = (slot - 11) * 32 + 96;
        rect.w = 50;
        rect.h = 32;
    }
    text_render_id_rows_to_vram(g_save_slot_descriptions[slot], s_save_slot_description_row_ids, &rect, 0);
}

/* Put the save list cursor on the last used slot and return the number of listed
 * slots (every slot that is not SAVE_SLOT_UNAVAILABLE). The scroll step is then
 * run until it has rested for ten calls in a row, so the list opens already scrolled
 * to the cursor. */
static s32 init_slot_list(void) {
    s32 slot;
    s32 listed_count;

    g_save_menu_script_callback = 0;
    slot = 0;
    listed_count = 0;
    while (slot < 15) {
        if (slot == g_save_last_used_slot) {
            s_save_active_slot = slot;
            s_save_slot_cursor_row = listed_count;
        }
        if (g_save_slot_file_states[slot] != SAVE_SLOT_UNAVAILABLE) {
            listed_count++;
        }
        slot++;
    }

    /* `slot` now counts consecutive calls at rest. */
    slot = 0;
    while (slot < 10) {
        update_slot_scroll(s_save_slot_cursor_row);
        if (s_save_list_scroll_offset == 0) {
            slot++;
        } else {
            slot = 0;
        }
    }
    return listed_count;
}

/*
 * The save-slot list, run in states SAVE_MENU_SELECT_SAVE through
 * SAVE_MENU_WRITING; only the first takes `input`.
 *
 * In the selection state: rescan if the card stops answering, run the overwrite prompt
 * while it is up (YES goes on to the write), and otherwise handle CIRCLE (write to an
 * available slot, or ask before overwriting an occupied one), CROSS (back to card
 * selection) and UP/DOWN. Every call then steps the scroll and draws each listed
 * slot's window, slot number, play time and description strip, the sliding cursor
 * and the scroll arrows.
 */
static void update_slot_list(u16 input) {
    s32 index;
    s32 value;
    s32 remaining;
    s32 row;
    s32 scrolling;
    s16 source_v;
    u16 texture_page;
    u16 cursor_clut;
    RECT rect;

    if (g_save_menu_state == SAVE_MENU_SELECT_SAVE) {
        /* Input is ignored until every button has been released once, so a press carried over
         * from the previous state does not act here. */
        if (g_save_list_input_armed == 0) {
            g_save_overwrite_prompt_active = 0;
            if (input == 0) {
                g_save_list_input_armed = 1;
            } else {
                input = 0;
            }
        }

        /* `row` briefly holds the card status: after an error or a new card, rescan unless the card
         * still answers. */
        row = memcard_poll_info();
        if (row > MEMCARD_RESULT_COMPLETE) {
            if (memcard_wait_info(3) != MEMCARD_RESULT_COMPLETE) {
                menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU);
                menu_thread_stop_and_wait(THREAD_SCREEN_SLOT_MENU_CHILD);
                g_save_overwrite_prompt_active = 0;
                g_save_menu_state = SAVE_MENU_SCANNING;
                g_save_last_used_slot = SAVE_LAST_USED_SLOT_NONE;
            }
        } else if (g_save_overwrite_prompt_active != 0) {
            g_save_overwrite_prompt_active
                = menu_managed_thread_start_or_poll(THREAD_SCREEN_SLOT_MENU, s_save_overwrite_confirm_prompt);
            if (g_save_overwrite_prompt_active == 0 && s_save_prompt_choice == 0) {
                g_save_menu_state = SAVE_MENU_WRITING;
            }
        } else {
            if ((input & PSX_PAD_CIRCLE) && s_save_list_scroll_offset == 0) {
                sound_play_sfx(SOUND_SFX_CONFIRM);
                /* The cursor counts listed slots only; find the slot index it points at. */
                remaining = s_save_slot_cursor_row;
                index = 0;
                for (index = 0; index < SAVE_SLOT_COUNT; index++) {
                    if (g_save_slot_file_states[index] != SAVE_SLOT_UNAVAILABLE) {
                        remaining--;
                    }
                    if (remaining < 0) {
                        break;
                    }
                }
                s_save_active_slot = index;
                if (g_save_slot_file_states[s_save_active_slot] == SAVE_SLOT_OCCUPIED) {
                    /* Overwriting asks first; the prompt window's y depends on the cursor's visible row. */
                    index = s_save_slot_cursor_row - s_save_list_first_visible_row;
                    switch (index) {
                    case 0:
                        index = 0x5a;
                        break;
                    case 1:
                        index = 0x88;
                        break;
                    case 2:
                        index = 0x1e;
                        break;
                    case 3:
                        index = 0x3a;
                        break;
                    }
                    s_save_overwrite_confirm_prompt[0].window.y = index;
                    s_save_overwrite_confirm_prompt[1].selected_index = 1;
                    s_save_prompt_choice = -1;
                    g_save_overwrite_prompt_active = 1;
                } else {
                    g_save_menu_state = SAVE_MENU_WRITING;
                }
            }

            if ((input & PSX_PAD_CROSS) && s_save_list_scroll_offset == 0) {
                g_save_sound_queued_effect_id = SOUND_SFX_CANCEL;
                g_save_menu_state = SAVE_MENU_SELECT_CARD;
            } else if (s_save_list_scroll_offset == 0) {
                index = s_save_slot_cursor_row;
                if (input & PSX_PAD_DOWN) {
                    s_save_slot_cursor_row++;
                    if (s_save_slot_cursor_row >= g_save_listed_slot_count) {
                        s_save_slot_cursor_row = g_save_listed_slot_count - 1;
                    }
                } else if ((input & PSX_PAD_UP) && s_save_slot_cursor_row != 0) {
                    s_save_slot_cursor_row--;
                }
                if (index != s_save_slot_cursor_row) {
                    g_save_sound_queued_effect_id = SOUND_SFX_CURSOR_MOVE;
                }
            }
        }

        /* Leaving the selection state re-arms the release check. */
        if (g_save_menu_state != SAVE_MENU_SELECT_SAVE) {
            input = 0;
            g_save_list_input_armed = 0;
        }
    }

    update_slot_scroll(s_save_slot_cursor_row);
    g_menu_window_rect_source = &g_save_slot_window;
    scrolling = g_save_menu_state != SAVE_MENU_SELECT_SAVE;
    for (index = 0, row = 0; index < SAVE_SLOT_COUNT; index++, row++) {
        /* Unavailable slots are not listed. */
        while (g_save_slot_file_states[index] == SAVE_SLOT_UNAVAILABLE) {
            index++;
            if (index >= SAVE_SLOT_COUNT) {
                break;
            }
        }
        if (index >= SAVE_SLOT_COUNT) {
            break;
        }

        g_save_slot_window.rect.y = s_save_list_scroll_y + s_save_list_scroll_offset + row * 48 + 12;
        if (g_save_slot_window.rect.y < -48 || g_save_slot_window.rect.y >= 241) {
            continue;
        }

        gfx_set_otag_index(10);
        value = row != s_save_slot_cursor_row || scrolling != 0;
        menu_palette_set_mode(value);
        menu_opcode_draw_window_frame((menu_instruction_t*)&g_save_slot_window_command);

        g_save_slot_quads[3].position.y = g_save_slot_quads[4].position.y = g_save_slot_quads[0].position.y
            = g_save_slot_quads[1].position.y = g_save_slot_window.rect.y - 14;
        g_save_slot_quads[3].position.y = g_save_slot_quads[3].position.y + 1;
        g_save_slot_quads[4].position.y = g_save_slot_quads[4].position.y + 1;
        g_save_slot_quads[1].position.y++;
        if (g_save_slot_quads[0].position.y >= 0 && g_save_slot_quads[0].position.y < 241) {
            menu_gfx_enqueue_oriented_textured_quad(
                &g_save_slot_quads[0], menu_gfx_get_draw_color(), TEXTURE_UV_FLIP_NONE, 0, 11);
            menu_gfx_enqueue_oriented_textured_quad(
                &g_save_slot_quads[1], menu_gfx_get_draw_color(), TEXTURE_UV_FLIP_NONE, 0, 11);
            menu_gfx_enqueue_oriented_textured_quad(
                &g_save_slot_quads[3], menu_gfx_get_draw_color(), TEXTURE_UV_FLIP_NONE, 0, 11);
            menu_gfx_enqueue_oriented_textured_quad(
                &g_save_slot_quads[4], menu_gfx_get_draw_color(), TEXTURE_UV_FLIP_NONE, 0, 11);
            gfx_set_otag_index(11);
            s_save_slot_number_command.y = g_save_slot_quads[0].position.y;
            s_save_slot_number_command.value = index + 1;
            menu_opcode_draw_formatted_number(&s_save_slot_number_command);
        }

        g_save_slot_quads[2].position.y = g_save_slot_quads[0].position.y;
        if (g_save_slot_quads[2].position.y >= 0 && g_save_slot_quads[2].position.y < 241) {
            menu_gfx_enqueue_oriented_textured_quad(
                &g_save_slot_quads[2], menu_gfx_get_draw_color(), TEXTURE_UV_FLIP_NONE, 0, 11);
            s_save_playtime_seconds_command.y = s_save_playtime_minutes_command.y = s_save_playtime_hours_command.y
                = g_save_slot_quads[0].position.y;
            s_save_playtime_seconds_command.value = g_save_slot_playtimes[index].seconds;
            s_save_playtime_minutes_command.value = g_save_slot_playtimes[index].minutes;
            s_save_playtime_hours_command.value = g_save_slot_playtimes[index].hours;
            if (s_save_playtime_hours_command.value >= 100) {
                s_save_playtime_hours_command.value = 99;
            }
            menu_opcode_draw_formatted_number(&s_save_playtime_hours_command);
            menu_opcode_draw_formatted_number(&s_save_playtime_minutes_command);
            menu_opcode_draw_formatted_number(&s_save_playtime_seconds_command);
        }

        if (g_save_slot_file_states[index] == SAVE_SLOT_AVAILABLE) {
            rect.x = 116;
            rect.y = g_save_slot_window.rect.y + 4;
            rect.w = 40;
            rect.h = 16;
        } else {
            rect.x = 28;
            rect.y = g_save_slot_window.rect.y - 4;
            rect.w = 200;
            rect.h = 31;
        }

        /* Read the slot's text strip from where render_slot_text put it. */
        if (index < 6) {
            texture_page = g_menu_atlas_texture_page;
            source_v = index * 0x20 + 0x30;
        } else if (index < 11) {
            texture_page = GetTPage(0, 0, 448, 0);
            source_v = (index - 6) * 0x20 + 0x40;
        } else {
            texture_page = GetTPage(0, 0, 384, 0);
            source_v = (index - 11) * 0x20 + 0x60;
        }
        menu_gfx_enqueue_textured_quad(&rect, 0, source_v, 0, 0, texture_page, g_menu_window_clut, 11);
    }

    gfx_set_otag_index(15);
    /* The cursor stays on one of the four visible rows. */
    value = s_save_slot_cursor_row - s_save_list_first_visible_row;
    if (value < 0) {
        value = 0;
    }
    if (value >= 4) {
        value = 3;
    }
    g_save_slot_cursor_position.y = value * 48 + 40;
    menu_draw_sliding_cursor(&g_save_slot_cursor_position, &g_save_slot_cursor_animation, scrolling);

    /* cursor_clut is unused: both arrows below draw with the mode-0 CLUT. */
    if (g_menu_input_lock_mode != 0) {
        cursor_clut = g_menu_cursor_mode1_foreground_clut;
    } else {
        cursor_clut = g_menu_cursor_mode0_foreground_clut;
    }

    /* Scroll arrows: up once the list has scrolled, down while rows remain below the visible four. */
    if (s_save_list_first_visible_row != 0) {
        rect.x = 227;
        rect.y = 32;
        rect.w = 8;
        rect.h = 16;
        menu_gfx_enqueue_textured_quad(
            &rect, 216, 0, 0, 0, g_menu_cursor_texture_page, g_menu_cursor_mode0_foreground_clut, 15);
    }
    if (g_save_listed_slot_count - s_save_list_first_visible_row >= 5) {
        rect.x = 227;
        rect.y = 186;
        rect.w = 8;
        rect.h = 16;
        menu_gfx_enqueue_textured_quad(
            &rect, 224, 0, 0, 0, g_menu_cursor_texture_page, g_menu_cursor_mode0_foreground_clut, 15);
    }
}

/*
 * Keeps row `selection` inside the four visible rows of the save-slot list
 * and steps the list's scroll.
 *
 * At rest, a row above or below the window moves the top row by one and
 * starts a scroll. The animation offset then holds the signed pixels covered
 * so far, growing by 4 a call; after one row height (48) it folds into
 * s_save_list_scroll_y and returns to 0.
 */
static void update_slot_scroll(s32 selection) {
    if (s_save_list_scroll_offset == 0) {
        if (selection < s_save_list_first_visible_row) {
            s_save_list_scroll_offset = 4;
            s_save_list_first_visible_row--;
        }
        if (selection >= s_save_list_first_visible_row + 4) {
            s_save_list_scroll_offset = -4;
            s_save_list_first_visible_row++;
        }
    } else if (s_save_list_scroll_offset < 0) {
        s_save_list_scroll_offset -= 4;
        if (s_save_list_scroll_offset < -47) {
            s_save_list_scroll_offset = 0;
            s_save_list_scroll_y -= 48;
        }
    } else if (s_save_list_scroll_offset > 0) {
        s_save_list_scroll_offset += 4;
        if (s_save_list_scroll_offset >= 48) {
            s_save_list_scroll_offset = 0;
            s_save_list_scroll_y += 48;
        }
    }
}

/* Build the 256-byte PlayStation memory-card header: the title template with
 * the 1-based save slot number and the play time as full-width Shift-JIS
 * digits (0x82 then 0x4f + digit), then the icon selected by the slot. `level`
 * is not read.
 */
static void build_file_header(s32 slot, s32 level, save_file_header_t* header) {
    s32 value;
    s32 digit;
    s32 divisor;
    s32 pos;
    s32 unused;
    save_icon_t* records;
    save_icon_t* record;

    header->magic0 = SAVE_HEADER_MAGIC_S;
    header->magic1 = SAVE_HEADER_MAGIC_C;
    header->icon_flags = SAVE_HEADER_ICON_ONE_FRAME;
    header->block_count = SAVE_HEADER_BLOCK_COUNT_ONE;
    memset(header->reserved, 0, sizeof(header->reserved));
    slot++;
    bcopy(s_save_title_template, header->title, 0x16);

    value = slot / 10;
    header->title[0x10] = 0x82;
    header->title[0x11] = value + 0x4F;
    value = slot % 10;
    header->title[0x12] = 0x82;
    header->title[0x13] = value + 0x4F;

    pos = 0x16;

    value = g_save_play_time_hours;
    if (value >= 100) {
        value = 99;
    }
    divisor = 10;
    while (divisor > 0) {
        digit = value / divisor;
        value = value % divisor;
        header->title[pos++] = 0x82;
        header->title[pos++] = digit + 0x4F;
        divisor = divisor / 10;
    }

    /* Shift-JIS full-width colon. */
    header->title[pos++] = 0x81;
    header->title[pos++] = 0x46;

    value = g_save_play_time_minutes;
    if (value >= 60) {
        value = 59;
    }
    divisor = 10;
    while (divisor > 0) {
        digit = value / divisor;
        value = value % divisor;
        header->title[pos++] = 0x82;
        header->title[pos++] = digit + 0x4F;
        divisor = divisor / 10;
    }

    header->title[pos++] = 0x81;
    header->title[pos++] = 0x46;

    value = g_save_play_time_seconds;
    if (value >= 60) {
        value = 59;
    }
    divisor = 10;
    while (divisor > 0) {
        digit = value / divisor;
        value = value % divisor;
        header->title[pos++] = 0x82;
        header->title[pos++] = digit + 0x4F;
        divisor = divisor / 10;
    }

    header->title[pos++] = 0;
    header->title[pos++] = 0;

    records = g_save_icon_records;
    value = (slot - 1) % 15;
    record = records + value;
    bcopy(record->clut, header->icon_clut, sizeof(header->icon_clut));
    bcopy(record->image, header->icon_image, sizeof(header->icon_image));
}
