/* Shop transactions adjust party funds and cash out inventory above the retail holding limit. */

#include "fft/game/item.h"
#include "fft/party/shop.h"
#include "fft/script/script_variable.h"
#include "psx/types.h"

/* Add `delta` to the war funds, clamped to 0..99,999,999, and return the new
 * amount. */
s32 shop_adjust_gil(s32 delta) {
    s32 gil = script_variable_get(SCRIPT_VAR_WAR_FUNDS) + delta;

    if (gil < 0) {
        gil = 0;
    }
    if (gil > EVENT_WAR_FUNDS_MAX) {
        gil = EVENT_WAR_FUNDS_MAX;
    }
    script_variable_set(SCRIPT_VAR_WAR_FUNDS, gil);
    return gil;
}

/* Convert inventory copies above the owned-item limit into gil at half price.
 *
 * Equipped copies count toward 99; only inventory quantities are reduced. Retail stops one
 * item short, so excess Phoenix Downs (the last item) are kept, and it includes item 0, whose
 * equipped count is the party's empty equipment slots. */
void shop_cash_out_excess_items(void) {
    s32 item_id = 0;
    s32 excess;
    s32 price;
    u8* quantity = g_item_quantities;

    for (; item_id < ITEM_ID_END - 1; item_id++) {
        excess = item_get_total_count(item_id);
        if (excess > ITEM_QUANTITY_MAX) {
            price = shop_get_item_half_price(item_id);
            excess -= ITEM_QUANTITY_MAX;
            shop_adjust_gil(price * excess);
            *quantity -= excess;
        }
        quantity++;
    }
}
