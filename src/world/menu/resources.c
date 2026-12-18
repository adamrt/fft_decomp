/* WORLD's resident menu text banks and resource loaders. The banks themselves are game text in the
 * image; this file binds them as text sections. The nine shop backdrops are grouped by shop type,
 * three entries each for the item shop, Fur Shop and Soldier Office. Each Formation tutorial pairs
 * a message file with its command stream. */

#include "fft/menu/menu_screen.h"
#include "fft/party/shop.h"
#include "fft/sys/file.h"
#include "fft/sys/retail.h"
#include "fft/text/text.h"
#include "fft/world/tutorial.h"
#include "psx/types.h"

/* Resident encoded text banks, game data kept as address labels. */
extern u8 g_menu_screen_text_skillset_names_data[1104];
extern u8 g_menu_screen_text_job_names_data[1412];
extern u8 g_menu_screen_text_ability_names_data[4916];
extern u8 g_menu_screen_text_formation_messages_data[904];
extern u8 g_menu_screen_text_dismiss_unit_replies_data[4056];
extern u8 g_menu_screen_text_job_descriptions_data[6720];
extern u8 g_menu_screen_text_name_entry_keyboard_data[276];
extern u8 g_menu_screen_text_shop_dialogue_data[2936];

static u8* s_screen_text_resident_data[9] = { g_menu_screen_text_skillset_names_data, g_menu_screen_text_job_names_data,
    g_menu_screen_text_ability_names_data, g_menu_screen_text_formation_messages_data,
    g_menu_screen_text_dismiss_unit_replies_data, g_menu_screen_text_job_descriptions_data, 0,
    g_menu_screen_text_name_entry_keyboard_data, g_menu_screen_text_shop_dialogue_data };

/* Sector and size pairs; flat 32-bit value access preserves the original addressing. */
static s32 s_tutorial_message_files[TUTORIAL_FORMATION_COUNT * 2]
    = { 72298, 4096, 72301, 6144, 72305, 6144, 72309, 4096, 72312, 6144, 72316, 2048, 72318, 2048 };

static s32 s_tutorial_script_files[TUTORIAL_FORMATION_COUNT * 2]
    = { 72297, 2048, 72300, 2048, 72304, 2048, 72308, 2048, 72311, 2048, 72315, 2048, 72317, 2048 };

/* Load shop background image `index` to the heap; the table holds a sector
 * and a size per image. */
u32* shop_load_background(s32 index) {
    return file_load_into_heap_checked(
        g_shop_background_tim_files[index * 2], g_shop_background_tim_files[index * 2 + 1]);
}

/* Points one of the text section pointers at its resident text data.
 *
 * No path returns a value; build_slot_description uses the
 * bound address the store leaves in $v0. */
u8* menu_screen_text_bind_section(u32 index) {
    switch (index) {
    case MENU_SCREEN_TEXT_DATA_SKILLSET_NAMES:
        g_text_section_pointers[TEXT_SECTION_SKILLSET_NAMES] = g_menu_screen_text_skillset_names_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_skillset_names_data);
        break;
    case MENU_SCREEN_TEXT_DATA_JOB_NAMES:
        g_text_section_pointers[TEXT_SECTION_JOB_NAMES] = g_menu_screen_text_job_names_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_job_names_data);
        break;
    case MENU_SCREEN_TEXT_DATA_ABILITY_NAMES:
        g_text_section_pointers[TEXT_SECTION_ABILITY_NAMES] = g_menu_screen_text_ability_names_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_ability_names_data);
        break;
    case MENU_SCREEN_TEXT_DATA_FORMATION_MESSAGES:
        g_text_section_pointers[TEXT_SECTION_FORMATION_MESSAGES] = g_menu_screen_text_formation_messages_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_formation_messages_data);
        break;
    case MENU_SCREEN_TEXT_DATA_DISMISS_UNIT_REPLIES:
        g_text_section_pointers[MENU_SCREEN_TEXT_SECTION_FORMATION_TEXT] = g_menu_screen_text_dismiss_unit_replies_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_dismiss_unit_replies_data);
        break;
    case MENU_SCREEN_TEXT_DATA_JOB_DESCRIPTIONS:
        g_text_section_pointers[MENU_SCREEN_TEXT_SECTION_FORMATION_TEXT] = g_menu_screen_text_job_descriptions_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_job_descriptions_data);
        break;
    case MENU_SCREEN_TEXT_DATA_NAME_ENTRY_KEYBOARD:
        g_text_section_pointers[TEXT_SECTION_OVERLAY_SCREEN] = g_menu_screen_text_name_entry_keyboard_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_name_entry_keyboard_data);
        break;
    case MENU_SCREEN_TEXT_DATA_SHOP_DIALOGUE:
        g_text_section_pointers[MENU_SCREEN_TEXT_SECTION_SHOP_DIALOGUE] = g_menu_screen_text_shop_dialogue_data;
        RETAIL_UNSET_RETURN(g_menu_screen_text_shop_dialogue_data);
        break;
    }
}

/* Return the resident text resource; index 6 has no data. */
u8* menu_screen_text_get_resident(menu_screen_text_data_e index) {
    return s_screen_text_resident_data[index];
}

/* Load tutorial `index`'s (1-based) message text and command stream to the
 * heap and store their addresses in `record`. */
void tutorial_load_files(s32 index, tutorial_state_t* record) {
    s32 slot = index - 1;

    record->messages
        = file_load_into_heap_checked(s_tutorial_message_files[slot * 2], s_tutorial_message_files[slot * 2 + 1]);
    record->script
        = file_load_into_heap_checked(s_tutorial_script_files[slot * 2], s_tutorial_script_files[slot * 2 + 1]);
}
