/* The item list a normal shop or the Fur Shop offers, hiding or marking what the selected unit cannot equip. */

#include "fft/game/item.h"
#include "fft/menu/menu_screen.h"
#include "fft/menu/option.h"
#include "fft/party/equipment.h"
#include "fft/party/item_list.h"
#include "fft/party/shop.h"
#include "fft/script/script_variable.h"
#include "psx/types.h"

/* Two-byte shop availability mask, stored most significant byte first: bit
 * 0x8000 >> location id is set when that town's shop sells the item. */
typedef struct shop_item_availability {
    u8 high;
    u8 low;
} shop_item_availability_t;

/* One big-endian town mask per item ID, including the Random/None slots. */
static shop_item_availability_t s_shop_item_availability[ITEM_ID_COUNT] = {
    { 0x00, 0x00 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0xFE, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0xFE, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x7C, 0x4B },
    { 0x7C, 0x4B },
    { 0x7C, 0x4B },
    { 0x00, 0x01 },
    { 0x00, 0x11 },
    { 0x00, 0x11 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x7C, 0x11 },
    { 0x7C, 0x11 },
    { 0x7C, 0x11 },
    { 0x7C, 0x11 },
    { 0x7C, 0x11 },
    { 0x7C, 0x11 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x01 },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x4B },
    { 0x00, 0x4B },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xFF },
    { 0x03, 0xFF },
    { 0x03, 0xFF },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0xFC, 0x4B },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0xFC, 0x01 },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x03, 0xEF },
    { 0x00, 0x01 },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0x00, 0x01 },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0x00, 0x01 },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0x00, 0x01 },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0x00, 0x01 },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0xFF, 0xFF },
    { 0x00, 0x00 },
    { 0x00, 0x00 },
};

/* Build the -1 terminated item list offered by a normal shop or the Fur Shop, sorted, and
 * return its count.
 *
 * A normal shop lists the items whose availability mask has its town's bit and whose
 * required progression does not exceed SCRIPT_VAR_SHOP_ITEM_AVAILABILITY; shop ids from
 * MENU_SCREEN_CONTEXT_FUR_SHOP up list the poached items in stock. Items the selected unit
 * cannot equip are hidden or marked ITEM_ENTRY_UNEQUIPPABLE, according to mode and the Show
 * Unequippable Items option.
 *
 * Residue the bytes need: the tied asm keeps primary_category's zero-extension inside the
 * first loop, where cse would otherwise share one masked copy across both loops (no other
 * spelling of the category compare avoids the shared copy); the $16 pin on `entry` fixes the
 * target's s0/s1/s2 rotation (pinning item_id, the induction variable, kills strength
 * reduction); and `entry = item_id | ...` keeps the target's distinct source and destination
 * registers.
 */
s32 shop_build_stock_list(s16 unit_id, s16 shop_id, s16 category, s16* entries, s32 mode) {
    s32 count;
    s32 item_id;
    register s32 entry __asm__("$16");
    s32 can_equip;
    u16 item_category;
    u16 primary_category;
    u16 secondary_category;

    if (mode == ITEM_LIST_MODE_MARK_UNEQUIPPABLE && g_game_options.fields.show_unequippable_items != GAME_OPTION_ON) {
        mode = ITEM_LIST_MODE_EQUIPPABLE;
    }

    count = 0;
    if (category < 2) { /* either hand */
        primary_category = ITEM_MENU_CATEGORY_WEAPON;
        secondary_category = ITEM_MENU_CATEGORY_SHIELD;
    } else if (category == ITEM_LIST_FILTER_HEADGEAR) {
        primary_category = ITEM_MENU_CATEGORY_HEADGEAR;
        secondary_category = ITEM_MENU_CATEGORY_HEADGEAR;
    } else if (category == ITEM_LIST_FILTER_BODY_ARMOR) {
        primary_category = ITEM_MENU_CATEGORY_BODY_ARMOR;
        secondary_category = ITEM_MENU_CATEGORY_BODY_ARMOR;
    } else if (category == ITEM_LIST_FILTER_ACCESSORY) {
        primary_category = ITEM_MENU_CATEGORY_ACCESSORY;
        secondary_category = ITEM_MENU_CATEGORY_ACCESSORY;
    } else if (category == ITEM_LIST_FILTER_WEAPON) {
        primary_category = ITEM_MENU_CATEGORY_WEAPON;
        secondary_category = ITEM_MENU_CATEGORY_WEAPON;
    } else {
        secondary_category = ITEM_MENU_CATEGORY_OTHER;
        if (category == ITEM_LIST_FILTER_SHIELD) {
            primary_category = ITEM_MENU_CATEGORY_SHIELD;
            secondary_category = ITEM_MENU_CATEGORY_SHIELD;
        } else {
            primary_category = ITEM_MENU_CATEGORY_OTHER;
        }
    }

    if (shop_id < MENU_SCREEN_CONTEXT_FUR_SHOP) {
        s32 progression;
        s32 shop_mask;

        progression = script_variable_get(SCRIPT_VAR_SHOP_ITEM_AVAILABILITY);
        /* The bytes start item_id before the mask; a for-loop initializer reorders them. */
        item_id = 0;
        shop_mask = 0x8000 >> shop_id;
        for (; item_id < ITEM_ID_END; item_id++) {
            __asm__("" : "=r"(primary_category) : "0"(primary_category));
            item_category = item_list_get_category(item_id);
            entry = item_id;
            if (primary_category != item_category && secondary_category != item_category) {
                continue;
            }
            if (!((s_shop_item_availability[item_id].low | (s_shop_item_availability[item_id].high << 8))
                    & shop_mask)) {
                continue;
            }
            if (progression < g_item_primary_data[item_id].shop_availability) {
                continue;
            }
            if (mode != ITEM_LIST_MODE_ALL) {
                can_equip = equipment_check_item_compatibility(unit_id, item_id);
                if (mode == ITEM_LIST_MODE_EQUIPPABLE && can_equip == -1) {
                    continue;
                }
                if (mode == ITEM_LIST_MODE_MARK_UNEQUIPPABLE && can_equip == -1) {
                    entry = item_id | ITEM_ENTRY_UNEQUIPPABLE;
                }
            }
            entries[count] = entry;
            count++;
        }
    } else {
        for (item_id = 0; item_id < ITEM_ID_END; item_id++) {
            item_category = item_list_get_category(item_id);
            entry = item_id;
            if (primary_category != item_category && secondary_category != item_category) {
                continue;
            }
            if (shop_fur_adjust_stock(item_id, 0) == 0) {
                continue;
            }
            if (mode != ITEM_LIST_MODE_ALL) {
                can_equip = equipment_check_item_compatibility(unit_id, item_id);
                if (mode == ITEM_LIST_MODE_EQUIPPABLE && can_equip == -1) {
                    continue;
                }
                if (mode == ITEM_LIST_MODE_MARK_UNEQUIPPABLE && can_equip == -1) {
                    entry = item_id | ITEM_ENTRY_UNEQUIPPABLE;
                }
            }
            entries[count] = entry;
            count++;
        }
    }

    entries[count] = -1;
    item_list_sort(ITEM_SORT_ORDER_STOCK, entries);
    return count;
}
