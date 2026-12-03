#ifndef SHOP_H
#define SHOP_H

/* WORLD's shop screen and its three storefronts: the item shop with its buy, sell and fitting-room modes, the Fur Shop
 * and the Soldier Office, with the item prices and stock they use. */

#include "fft/game/party_unit.h"
#include "fft/menu/menu.h"
#include "psx/types.h"

/* shop screen */
/* The shop screen's step: the index of its handler in
 * g_shop_step_handlers. The ordinary shop starts at MAIN_MENU, the
 * fur shop at FUR_MENU and the soldier office at SOLDIER_MENU. */
typedef enum shop_step {
    SHOP_STEP_EXIT = -1, /* shop_run_screen leaves its loop */
    SHOP_STEP_MAIN_MENU = 0,
    SHOP_STEP_BUY_LIST = 1,
    SHOP_STEP_BUY_CONFIRM = 2,
    SHOP_STEP_BUY_EQUIP = 3, /* who can equip the item under the cursor */
    SHOP_STEP_SELL_LIST = 4,
    SHOP_STEP_SELL_CONFIRM = 5,
    SHOP_STEP_FITTING_ROOM = 6, /* unit grid, then the fitting menu */
    SHOP_STEP_FITTING_ROOM_EQUIP = 7,
    SHOP_STEP_FITTING_ROOM_BEST_FIT = 8,
    SHOP_STEP_FITTING_ROOM_REMOVE = 9,
    SHOP_STEP_FITTING_ROOM_SELL_EQUIPPED = 10,
    SHOP_STEP_FITTING_ROOM_SELL = 11, /* runs the SELL_LIST and SELL_CONFIRM handlers */
    SHOP_STEP_FITTING_ROOM_CHECKOUT = 12,
    SHOP_STEP_EXIT_FADE = 13,
    SHOP_STEP_FUR_MENU = 14,
    SHOP_STEP_FUR_BUY_LIST = 15, /* the shop's poached stock */
    SHOP_STEP_FUR_BUY_CONFIRM = 16,
    SHOP_STEP_FUR_BUY_EQUIP = 17,
    SHOP_STEP_FUR_SELL_LIST = 18, /* the party's inventory */
    SHOP_STEP_FUR_SELL_CONFIRM = 19,
    SHOP_STEP_SOLDIER_MENU = 20,
    SHOP_STEP_SOLDIER_HIRE_PREVIEW = 21,
    SHOP_STEP_SOLDIER_HIRE_CONFIRM = 22, /* declining removes the recruit from the roster */
    SHOP_STEP_SOLDIER_HIRE_NAME_ENTRY = 23,
    SHOP_STEP_SOLDIER_HIRE_FEE_CONFIRM = 24,
    SHOP_STEP_SOLDIER_REOPEN = 25,
    SHOP_STEP_SOLDIER_RENAME_SELECT_UNIT = 26,
    SHOP_STEP_SOLDIER_RENAME_NAME_ENTRY = 27
} shop_step_e;

extern s16 g_shop_menu_step; /* shop_step_e */
extern u8 g_shop_background_visible;
extern u8 g_shop_item_category;
extern menu_entry_t g_shop_quantity_menu_data[2];

/* The quantity menu passes this range to menu_screen_labeled_number_entry_thread. */
extern struct menu_screen_number_range g_shop_quantity_range;

/* Refusals of the buy and purchase quantity prompts (update_buy_quantity, update_purchase_quantity); otherwise they
 * return whether the prompt is still open. */
typedef enum shop_quantity_refusal {
    SHOP_QUANTITY_HOLDING_MAX = -2, /* the party already holds 99 */
    SHOP_QUANTITY_CANNOT_AFFORD = -1
} shop_quantity_refusal_e;

/* The shopkeepers' lines: entries of the shop dialogue text the screen binds to
 * MENU_SCREEN_TEXT_SECTION_SHOP_DIALOGUE. */
typedef enum shop_text_id {
    TEXT_ID_SHOP_WELCOME = 0xf801,
    TEXT_ID_SHOP_ANYTHING_ELSE = 0xf802, /* back at the main menu */
    TEXT_ID_SHOP_GOODBYE = 0xf803,       /* as the shop closes */
    TEXT_ID_SHOP_BUY_PROMPT = 0xf804,
    TEXT_ID_SHOP_BUY_ANYTHING_ELSE = 0xf805,
    TEXT_ID_SHOP_BUY_SHORT_OF_GIL = 0xf806,
    TEXT_ID_SHOP_BUY_HOLDING_MAX = 0xf807, /* the party already holds 99 */
    TEXT_ID_SHOP_BUY_HOW_MANY = 0xf808,
    TEXT_ID_SHOP_BUY_PRICE = 0xf809, /* the total, from the substitution values */
    TEXT_ID_SHOP_DECLINED = 0xf80a,  /* a purchase or sale turned down */
    TEXT_ID_SHOP_SELL_NOTHING = 0xf80b,
    TEXT_ID_SHOP_SELL_PROMPT = 0xf80c,
    TEXT_ID_SHOP_SELL_ANYTHING_ELSE = 0xf80d,
    TEXT_ID_SHOP_SELL_ALL_EQUIPPED = 0xf80e, /* every copy is equipped */
    TEXT_ID_SHOP_SELL_HOW_MANY = 0xf80f,
    TEXT_ID_SHOP_SELL_OFFER = 0xf810,           /* the total, from the substitution values */
    TEXT_ID_SHOP_THANKS = 0xf811,               /* after a purchase or a sale */
    TEXT_ID_SHOP_FITTING_WHO = 0xf818,          /* asks which unit tries the item on */
    TEXT_ID_SHOP_FITTING_PRICE = 0xf819,        /* the bill at checkout */
    TEXT_ID_SHOP_FITTING_SHORT_OF_GIL = 0xf81a, /* the bill is over the funds: offers to put items back */
    TEXT_ID_SHOP_FITTING_NOTHING_MORE = 0xf81c, /* the bill was declined: asks whether the fitting is over */
    TEXT_ID_SHOP_SOLDIER_WELCOME = 0xf820,
    TEXT_ID_SHOP_SOLDIER_ANYTHING_ELSE = 0xf821,
    TEXT_ID_SHOP_SOLDIER_NO_SPACE = 0xf822, /* the roster is full */
    TEXT_ID_SHOP_SOLDIER_SHORT_OF_GIL = 0xf823,
    TEXT_ID_SHOP_SOLDIER_HOW_ABOUT = 0xf824, /* offers the generated recruit */
    TEXT_ID_SHOP_SOLDIER_GOODBYE = 0xf825,
    TEXT_ID_SHOP_SOLDIER_ADD_TO_PARTY = 0xf826,
    TEXT_ID_SHOP_SOLDIER_HIRE_SOMEONE_ELSE = 0xf827,
    TEXT_ID_SHOP_SOLDIER_NAME = 0xf829, /* introduces the recruit's name */
    TEXT_ID_SHOP_SOLDIER_FEE = 0xf82a,
    TEXT_ID_SHOP_SOLDIER_DEAL = 0xf82b, /* the fee is paid */
    TEXT_ID_SHOP_FUR_NOTHING_TO_SELL = 0xf82d,
    TEXT_ID_SHOP_FUR_OUT_OF_STOCK = 0xf82e,
    TEXT_ID_SHOP_FUR_WELCOME = 0xf82f,
    TEXT_ID_SHOP_FUR_ANYTHING_ELSE = 0xf830,
    TEXT_ID_SHOP_FUR_GOODBYE = 0xf831,
    TEXT_ID_SHOP_FUR_BUY_PROMPT = 0xf832,
    TEXT_ID_SHOP_FUR_SHORT_OF_GIL = 0xf833,
    TEXT_ID_SHOP_FUR_HOLDING_MAX = 0xf834, /* spoken by the Soldier Office's master */
    TEXT_ID_SHOP_FUR_HOW_MANY = 0xf835,
    TEXT_ID_SHOP_FUR_PRICE = 0xf836,
    TEXT_ID_SHOP_FUR_THANKS = 0xf837,
    TEXT_ID_SHOP_FUR_DECLINED = 0xf838, /* a purchase or sale turned down */
    TEXT_ID_SHOP_FUR_BUY_ANYTHING_ELSE = 0xf83b,
    TEXT_ID_SHOP_FUR_SELL_PROMPT = 0xf840,
    TEXT_ID_SHOP_FUR_SELL_ANYTHING_ELSE = 0xf841,
    TEXT_ID_SHOP_FUR_SELL_ALL_EQUIPPED = 0xf842,
    TEXT_ID_SHOP_FUR_SELL_HOW_MANY = 0xf843,
    TEXT_ID_SHOP_FUR_SELL_OFFER = 0xf844,
    TEXT_ID_SHOP_FUR_SELL_NOTHING = 0xf845,
    TEXT_ID_SHOP_SOLDIER_NO_MONSTERS = 0xf846,  /* Rename with no monster in the party */
    TEXT_ID_SHOP_SOLDIER_RENAME_WHICH = 0xf847, /* asks which monster to rename */
    TEXT_ID_SHOP_SOLDIER_RENAME_REIS = 0xf848   /* Reis growls: a dragon cannot be renamed */
} shop_text_id_e;

/* Rows of the shops' main menus; any other row, or a cancel, leaves. */
typedef enum shop_menu_row {
    SHOP_MENU_ROW_BUY = 0,
    SHOP_MENU_ROW_SELL = 1,
    SHOP_MENU_ROW_FITTING_ROOM = 2 /* the item shop only */
} shop_menu_row_e;

void shop_run_screen(s32 shop_type);
u32* shop_load_background(s32 index);

/* Sector and size of each shop backdrop TIM, three per shop type. */
extern s32 g_shop_background_tim_files[9 * 2];
void shop_draw_gil(void);
void shop_update_item_tabs(s32 input);

/* buying and selling */
s32 shop_buy_get_owned_count(s32 unused_row);
s32 shop_buy_get_equipped_count(s32 unused_row);
s32 shop_buy_get_price(s32 entry_index);
void shop_buy_update_unit_preview(void);
s32 shop_sell_get_price(s32 unused_row);
void shop_sell_update_list(void);
void shop_sell_update_confirm(void);

/* prices and stock */
/* The half price is clamped to at least one. */
s32 shop_get_item_price(s16 item_id);
s32 shop_get_item_half_price(s16 item_id);
s32 shop_build_stock_list(s16 unit_id, s16 shop_id, s16 category, s16* entries, s32 mode);
void shop_cash_out_excess_items(void);
s32 shop_adjust_gil(s32 delta);

/* fitting room */
extern u8 g_shop_fitting_cost_visible;

extern s16 g_shop_fitting_items[PARTY_ROSTER_SLOT_COUNT][MENU_EQUIPMENT_SLOT_COUNT];

void shop_fitting_build_best_fit(s16 unit_index, s16 shop_id, s16* out);
void shop_fitting_update_menu(void);
void shop_fitting_update_equipment_menu(void);
void shop_fitting_update_remove_menu(void);
void shop_fitting_update_checkout(void);
void shop_fitting_update_best_fit(void);
void shop_fitting_update_equipped_sale(void);
void shop_fitting_update_inventory_sale(void);

/* fur shop */
extern menu_entry_t g_shop_fur_menu_thread_data;

/* Add delta to the count of a poached item held for the Fur Shop, kept within 0..255, and return the new count;
 * a delta of 0 reads it. */
s32 shop_fur_adjust_stock(s16 item_id, s32 delta);

void shop_fur_update_menu(void);
void shop_fur_sell_update_list(void);
void shop_fur_sell_update_confirm(void);
void shop_fur_buy_update_list(void);
void shop_fur_buy_update_confirm(void);
void shop_fur_buy_update_unit_preview(void);

/* soldier office */
/* The cursor doubles as the soldier-office mode (get_hire_fee). */
extern menu_entry_t g_shop_soldier_hire_menu_thread_data;

/* Hiring recruits, naming them and paying the fee, and renaming units. */
void shop_soldier_update_menu(void);
void shop_soldier_hire_update_preview(void);
void shop_soldier_hire_update_confirm(void);
void shop_soldier_hire_update_name(void);
void shop_soldier_hire_update_fee(void);
void shop_soldier_reopen_menu(void);
void shop_soldier_rename_update_unit(void);
void shop_soldier_rename_update_name(void);
void shop_soldier_draw_fee(void);
void shop_soldier_draw_unit_count(void);

void shop_update_unit_selection(void);

#endif
