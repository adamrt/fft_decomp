/* Map dots, location menus, routes and path animation, travel, scrolling, random encounters and the player marker. */

#include "fft/gfx/display_object.h"
#include "fft/gfx/gfx.h"
#include "fft/script/script_variable.h"
#include "fft/sys/file.h"
#include "fft/sys/music.h"
#include "fft/sys/sound.h"
#include "fft/text/text.h"
#include "fft/world/calendar.h"
#include "fft/world/location.h"
#include "fft/world/menu_stack.h"
#include "fft/world/menu_stack_records.h"
#include "fft/world/world_map.h"
#include "psx/libc.h"
#include "psx/libetc.h"
#include "psx/libgpu.h"
#include "psx/libgs.h"
#include "psx/libgte.h"
#include "psx/types.h"

/* Packed eight-byte source row used by world_map_init_dots.
 * The low 16 bits of the first 32-bit value hold x; its high bytes select the animation. */
typedef struct world_map_dot_source {
    s32 position_and_kind;
    s32 y;
} world_map_dot_source_t;
typedef char world_map_dot_source_size_must_be_8[sizeof(world_map_dot_source_t) == 8 ? 1 : -1];

/* A travel point: packed x/y, a 32-bit heading, and segment distance. */
typedef struct world_map_route_point {
    u32 position;
    u32 heading;
    s32 distance;
} world_map_route_point_t;

/* Four-byte route header; count travel points follow it in the loaded data. */
typedef struct world_map_route_header {
    u8 count;
    u8 start_location;
    u8 end_location;
    u8 cost;
} world_map_route_header_t;
typedef char world_map_route_header_size_must_be_4[sizeof(world_map_route_header_t) == 4 ? 1 : -1];

/* A route record: its header, then count travel points. */
typedef struct world_map_route {
    world_map_route_header_t header;
    world_map_route_point_t points[0];
} world_map_route_t;

/* One random-encounter tier: the story-progress threshold that selects it,
 * the chance an encounter happens (a roll of 0..99 at or below it), and the
 * high-bit-first mask of which of the entry's eight ENTDs may be drawn. */
typedef struct random_battle_tier {
    u8 progress_threshold; /* 0x00 */
    u8 encounter_chance;   /* 0x01 */
    u8 encounter_mask;     /* 0x02 */
} random_battle_tier_t;

/* One road into a world-map location. Three per location, 19 locations
 * (ids 24..42), reached through the pointer cell g_random_battle_roads. */
typedef struct random_battle_road {
    u8 route;                      /* 0x00 */
    u8 deployment_squad_id;        /* 0x01: deployment zone id = this + 0x200 */
    random_battle_tier_t tiers[4]; /* 0x02 */
    u8 entd_ids[8];                /* 0x0e */
    u8 battle_map_id;              /* 0x16 */
    u8 script_variable_id;         /* 0x17 */
} random_battle_road_t;
typedef char random_battle_road_size_must_be_24[sizeof(random_battle_road_t) == 24 ? 1 : -1];

extern s32 g_travel_search_depth;
extern s32 g_travel_search_cost;
extern travel_path_t g_travel_search_path;
extern random_battle_road_t (*g_random_battle_roads)[3];
static s32 s_random_battle_map_id;
extern s32 g_world_map_dot_count;
extern u8 g_world_map_dot_pulse_direction;
extern u8 g_world_map_dot_pulse_phase;

/* Route records and outlines, indexed by the same route ID, defined after the pointers to their tables. */
static world_map_route_header_t* s_world_map_route_table[WORLD_MAP_ROUTE_COUNT];
static u16* s_world_map_route_polyline_table[WORLD_MAP_ROUTE_COUNT];
static world_map_route_t s_world_map_route_00, s_world_map_route_01, s_world_map_route_02, s_world_map_route_03,
    s_world_map_route_04, s_world_map_route_05, s_world_map_route_06, s_world_map_route_07, s_world_map_route_08,
    s_world_map_route_09, s_world_map_route_10, s_world_map_route_11, s_world_map_route_12, s_world_map_route_13,
    s_world_map_route_14, s_world_map_route_15, s_world_map_route_16, s_world_map_route_17, s_world_map_route_18,
    s_world_map_route_19, s_world_map_route_20, s_world_map_route_21, s_world_map_route_22, s_world_map_route_23,
    s_world_map_route_24, s_world_map_route_25, s_world_map_route_26, s_world_map_route_27, s_world_map_route_28,
    s_world_map_route_29, s_world_map_route_30, s_world_map_route_31, s_world_map_route_32, s_world_map_route_33,
    s_world_map_route_34, s_world_map_route_35, s_world_map_route_36, s_world_map_route_37, s_world_map_route_38,
    s_world_map_route_39, s_world_map_route_40, s_world_map_route_41, s_world_map_route_42, s_world_map_route_43,
    s_world_map_route_44, s_world_map_route_45, s_world_map_route_46, s_world_map_route_47;
static u16 s_world_map_route_polyline_data[];

static world_map_dot_source_t s_world_map_dot_source_data[LOCATION_COUNT];
static location_record_t s_location_record_data[LOCATION_COUNT];
static world_map_dot_source_t* s_world_map_dot_sources = s_world_map_dot_source_data;
location_record_t* g_location_records = s_location_record_data;

/* Packed map positions and dot categories, in location_id_e order. */
static world_map_dot_source_t s_world_map_dot_source_data[LOCATION_COUNT] = {
    { 0x0000fffa, 0x0000ffba },
    { 0x0000ffac, 0x0000ff95 },
    { 0x0000ff44, 0x0000ffc3 },
    { 0x00000004, 0x0000005a },
    { 0x0000005c, 0x00000024 },
    { 0x00000072, 0x0000ffb5 },
    { 0x0101ff7c, 0x0000fff4 },
    { 0x0101ffda, 0x0000ff83 },
    { 0x0101fff4, 0x0000ffd8 },
    { 0x0101ffcd, 0x0000fffd },
    { 0x0101fff7, 0x0000002f },
    { 0x0101ff9a, 0x00000061 },
    { 0x01010034, 0x00000081 },
    { 0x01010031, 0x0000ffc8 },
    { 0x01010098, 0x0000ffce },
    { 0x0202ff6d, 0x0000ffbc },
    { 0x0200ff80, 0x00000025 },
    { 0x0202ff59, 0x0000000e },
    { 0x0202ffe3, 0x0000000e },
    { 0x0202fffd, 0x00000077 },
    { 0x02020081, 0x00000047 },
    { 0x02010021, 0x0000000a },
    { 0x02020082, 0x0000006a },
    { 0x02020059, 0x0000ff88 },
    { 0x0202ff52, 0x0000ffe9 },
    { 0x0202ff88, 0x0000ffa4 },
    { 0x0202ffaa, 0x0000ffe7 },
    { 0x0202ffba, 0x0000ffb9 },
    { 0x0202ffd2, 0x0000ffdc },
    { 0x0202ff90, 0x0000ffcc },
    { 0x0202ffd3, 0x0000004d },
    { 0x0202ffb8, 0x0000ff7b },
    { 0x0202ffee, 0x0000fff5 },
    { 0x0202fff0, 0x0000ff9d },
    { 0x0202002e, 0x0000ffed },
    { 0x02020006, 0x00000005 },
    { 0x02020045, 0x0000000f },
    { 0x02020010, 0x0000003d },
    { 0x02020018, 0x0000ffad },
    { 0x02020024, 0x00000061 },
    { 0x0202005e, 0x0000ffcf },
    { 0x02020071, 0x00000007 },
    { 0x0202008e, 0x0000ffee },
};

static location_record_t s_location_record_data[LOCATION_COUNT] = {
    { { 0, 0 }, 1, LOCATION_MENU_TOWN },
    { { 0, 0 }, 2, LOCATION_MENU_TOWN },
    { { 0, 0 }, 3, LOCATION_MENU_TOWN },
    { { 0, 0 }, 4, LOCATION_MENU_TOWN },
    { { 0, 0 }, 5, LOCATION_MENU_TOWN },
    { { 0, 0 }, 6, LOCATION_MENU_TOWN },
    { { 0, 0 }, 7, LOCATION_MENU_TOWN },
    { { 0, 0 }, 8, LOCATION_MENU_TOWN },
    { { 0, 0 }, 9, LOCATION_MENU_TOWN },
    { { 0, 0 }, 10, LOCATION_MENU_TOWN },
    { { 0, 0 }, 11, LOCATION_MENU_TOWN },
    { { 0, 0 }, 12, LOCATION_MENU_TOWN },
    { { 0, 0 }, 13, LOCATION_MENU_TOWN },
    { { 0, 0 }, 14, LOCATION_MENU_TOWN },
    { { 0, 0 }, 15, LOCATION_MENU_TOWN },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 16, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 91, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 17, LOCATION_MENU_OTHER },
    { { 0, 0 }, 90, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
    { { 0, 0 }, 0, LOCATION_MENU_OTHER },
};

static world_map_route_header_t** s_world_map_routes = s_world_map_route_table;
static u16** s_world_map_route_polylines = s_world_map_route_polyline_table;

/* Route records by route ID; s_world_map_routes points here. */
static world_map_route_header_t* s_world_map_route_table[WORLD_MAP_ROUTE_COUNT] = {
    &s_world_map_route_00.header,
    &s_world_map_route_01.header,
    &s_world_map_route_02.header,
    &s_world_map_route_03.header,
    &s_world_map_route_04.header,
    &s_world_map_route_05.header,
    &s_world_map_route_06.header,
    &s_world_map_route_07.header,
    &s_world_map_route_08.header,
    &s_world_map_route_09.header,
    &s_world_map_route_10.header,
    &s_world_map_route_11.header,
    &s_world_map_route_12.header,
    &s_world_map_route_13.header,
    &s_world_map_route_14.header,
    &s_world_map_route_15.header,
    &s_world_map_route_16.header,
    &s_world_map_route_17.header,
    &s_world_map_route_18.header,
    &s_world_map_route_19.header,
    &s_world_map_route_20.header,
    &s_world_map_route_21.header,
    &s_world_map_route_22.header,
    &s_world_map_route_23.header,
    &s_world_map_route_24.header,
    &s_world_map_route_25.header,
    &s_world_map_route_26.header,
    &s_world_map_route_27.header,
    &s_world_map_route_28.header,
    &s_world_map_route_29.header,
    &s_world_map_route_30.header,
    &s_world_map_route_31.header,
    &s_world_map_route_32.header,
    &s_world_map_route_33.header,
    &s_world_map_route_34.header,
    &s_world_map_route_35.header,
    &s_world_map_route_36.header,
    &s_world_map_route_37.header,
    &s_world_map_route_38.header,
    &s_world_map_route_39.header,
    &s_world_map_route_40.header,
    &s_world_map_route_41.header,
    &s_world_map_route_42.header,
    &s_world_map_route_43.header,
    &s_world_map_route_44.header,
    &s_world_map_route_45.header,
    &s_world_map_route_46.header,
    &s_world_map_route_47.header,
};

/* count, start_location, end_location, cost; then each travel point as packed y:x position, heading in the
 * high half, and distance. */
static world_map_route_t s_world_map_route_00 = { { 6, LOCATION_IGROS, LOCATION_FORT_ZEAKDEN, 44 },
    {
        { 0xffc3ff44, 0x097f0000, 3 },
        { 0xffbdff48, 0x0b410000, 5 },
        { 0xffbaff52, 0x0bc40000, 5 },
        { 0xffb9ff5d, 0xfcd10000, 4 },
        { 0xffbcff66, 0xfc000000, 3 },
        { 0xffbcff6d, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_01 = { { 8, LOCATION_IGROS, LOCATION_MANDALIA_PLAINS, 46 },
    {
        { 0xffc3ff44, 0x00510000, 4 },
        { 0xffcbff43, 0x01070000, 3 },
        { 0xffd2ff40, 0x005c0000, 3 },
        { 0xffd9ff3f, 0xfe6b0000, 4 },
        { 0xffe0ff44, 0xfc9f0000, 3 },
        { 0xffe2ff4c, 0xfd2e0000, 2 },
        { 0xffe4ff50, 0xff070000, 2 },
        { 0xffe9ff52, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_02 = { { 6, LOCATION_MANDALIA_PLAINS, LOCATION_THIEVES_FORT, 38 },
    {
        { 0xffe9ff52, 0x00000000, 4 },
        { 0xfff1ff52, 0xffbf0000, 5 },
        { 0xfffcff53, 0xff4a0000, 3 },
        { 0x0002ff55, 0xfed10000, 3 },
        { 0x0008ff58, 0xff940000, 3 },
        { 0x000eff59, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_03 = { { 6, LOCATION_MANDALIA_PLAINS, LOCATION_GARILAND, 42 },
    {
        { 0xffe9ff52, 0xfc360000, 5 },
        { 0xffeaff5e, 0xfd520000, 4 },
        { 0xffeeff65, 0xfd7f0000, 3 },
        { 0xfff2ff6b, 0xfc9f0000, 4 },
        { 0xfff5ff73, 0x0bb70000, 4 },
        { 0xfff4ff7c, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_04 = { { 6, LOCATION_GARILAND, LOCATION_LENALIA_PLATEAU, 46 },
    {
        { 0xfff4ff7c, 0x088e0000, 5 },
        { 0xffeaff7e, 0x09ff0000, 4 },
        { 0xffe3ff85, 0x0a6b0000, 4 },
        { 0xffdeff8c, 0x096c0000, 5 },
        { 0xffd6ff91, 0x07bf0000, 4 },
        { 0xffccff90, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_05 = { { 6, LOCATION_LENALIA_PLATEAU, LOCATION_FOVOHAM_PLAINS, 42 },
    {
        { 0xffccff90, 0x094a0000, 4 },
        { 0xffc3ff95, 0x07ff0000, 4 },
        { 0xffb9ff95, 0x07160000, 4 },
        { 0xffb1ff92, 0x05c40000, 3 },
        { 0xffacff8c, 0x06d10000, 4 },
        { 0xffa4ff88, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_06 = { { 6, LOCATION_FOVOHAM_PLAINS, LOCATION_FORT_ZEAKDEN, 35 },
    {
        { 0xffa4ff88, 0x03a30000, 3 },
        { 0xffa5ff81, 0x02000000, 3 },
        { 0xffaaff7c, 0x01070000, 3 },
        { 0xffb1ff79, 0x01b70000, 3 },
        { 0xffb6ff75, 0x025c0000, 4 },
        { 0xffbcff6d, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_07 = { { 5, LOCATION_FOVOHAM_PLAINS, LOCATION_RIOVANES, 39 },
    {
        { 0xffa4ff88, 0x097f0000, 3 },
        { 0xff9eff8c, 0x0a800000, 3 },
        { 0xff9aff92, 0x0b6c0000, 6 },
        { 0xff97ff9f, 0x0b9c0000, 6 },
        { 0xff95ffac, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_08 = { { 7, LOCATION_RIOVANES, LOCATION_BERVENIA_VOLCANO, 41 },
    {
        { 0xff95ffac, 0x00000000, 4 },
        { 0xff9dffac, 0xfed10000, 3 },
        { 0xffa3ffaf, 0xfd6c0000, 4 },
        { 0xffa8ffb7, 0xfe000000, 3 },
        { 0xffadffbc, 0xff940000, 2 },
        { 0xffb3ffbd, 0x012e0000, 3 },
        { 0xffb9ffba, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_09 = { { 8, LOCATION_BERVENIA_VOLCANO, LOCATION_ZEKLAUS_DESERT, 41 },
    {
        { 0xffb9ffba, 0xffa30000, 3 },
        { 0xffc0ffbb, 0xff070000, 2 },
        { 0xffc5ffbd, 0xfdb70000, 2 },
        { 0xffc9ffc2, 0xfe9f0000, 3 },
        { 0xffceffc5, 0xff4a0000, 3 },
        { 0xffd5ffc7, 0xfe000000, 3 },
        { 0xffdaffcc, 0xfcd10000, 3 },
        { 0xffdcffd2, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_10 = { { 6, LOCATION_ZEKLAUS_DESERT, LOCATION_DORTER, 32 },
    {
        { 0xffdcffd2, 0x00510000, 3 },
        { 0xffe4ffd1, 0x01c40000, 3 },
        { 0xffeaffcc, 0x00d10000, 3 },
        { 0xfff0ffca, 0xff940000, 3 },
        { 0xfff7ffcb, 0xff2e0000, 3 },
        { 0xfffdffcd, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_11 = { { 7, LOCATION_DORTER, LOCATION_SWEEGY_WOODS, 43 },
    {
        { 0xfffdffcd, 0x04000000, 3 },
        { 0xfffdffc6, 0x04d10000, 3 },
        { 0xfffbffc0, 0x063b0000, 3 },
        { 0xfff5ffbb, 0x06d10000, 4 },
        { 0xffecffb7, 0x05b70000, 3 },
        { 0xffe8ffb2, 0x04510000, 4 },
        { 0xffe7ffaa, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_12 = { { 6, LOCATION_SWEEGY_WOODS, LOCATION_GARILAND, 46 },
    {
        { 0xffe7ffaa, 0x03ae0000, 3 },
        { 0xffe8ffa2, 0x03600000, 4 },
        { 0xffeaff9a, 0x02320000, 4 },
        { 0xfff0ff93, 0x03520000, 5 },
        { 0xfff4ff88, 0x04000000, 6 },
        { 0xfff4ff7c, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_13 = { { 5, LOCATION_RIOVANES, LOCATION_YUGUO_WOODS, 29 },
    {
        { 0xff95ffac, 0x07ff0000, 4 },
        { 0xff8dffac, 0x08510000, 3 },
        { 0xff85ffad, 0x097f0000, 3 },
        { 0xff7fffb1, 0x0aad0000, 3 },
        { 0xff7bffb8, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_14 = { { 6, LOCATION_YUGUO_WOODS, LOCATION_YARDOW, 35 },
    {
        { 0xff7bffb8, 0xfc000000, 4 },
        { 0xff7bffc0, 0xfc6b0000, 3 },
        { 0xff7cffc6, 0xfd520000, 4 },
        { 0xff80ffcd, 0xfd2e0000, 3 },
        { 0xff83ffd3, 0xfc000000, 3 },
        { 0xff83ffda, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_15 = { { 8, LOCATION_YARDOW, LOCATION_GROG_HILL, 50 },
    {
        { 0xff83ffda, 0xffa30000, 3 },
        { 0xff8affdb, 0x01600000, 3 },
        { 0xff8fffd8, 0x009f0000, 3 },
        { 0xff97ffd6, 0xff7f0000, 2 },
        { 0xff9cffd7, 0xfd100000, 4 },
        { 0xffa0ffe0, 0xfc000000, 4 },
        { 0xffa0ffe9, 0x0af80000, 3 },
        { 0xff9dfff0, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_16 = { { 6, LOCATION_GROG_HILL, LOCATION_LESALIA, 29 },
    {
        { 0xff9dfff0, 0x00000000, 3 },
        { 0xffa5fff0, 0xff7f0000, 2 },
        { 0xffaafff2, 0xfda30000, 2 },
        { 0xffadfff6, 0xfed10000, 3 },
        { 0xffb3fff9, 0xffa30000, 3 },
        { 0xffbafffa, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_17 = { { 4, LOCATION_LESALIA, LOCATION_GOLAND, 29 },
    {
        { 0xffbafffa, 0x003b0000, 5 },
        { 0xffc5fff9, 0x00d10000, 4 },
        { 0xffcefff6, 0x00800000, 4 },
        { 0xffd8fff4, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_18 = { { 5, LOCATION_GOLAND, LOCATION_ZEKLAUS_DESERT, 33 },
    {
        { 0xffd8fff4, 0x03ae0000, 4 },
        { 0xffd9ffeb, 0x03ae0000, 4 },
        { 0xffdaffe3, 0x034a0000, 3 },
        { 0xffdcffdc, 0x04000000, 5 },
        { 0xffdcffd2, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_19 = { { 6, LOCATION_DORTER, LOCATION_ORBONNE_MONASTERY, 31 },
    {
        { 0xfffdffcd, 0xffa30000, 3 },
        { 0x0003ffce, 0xff2e0000, 3 },
        { 0x0009ffd0, 0xfd2e0000, 3 },
        { 0x000cffd6, 0xfc6b0000, 2 },
        { 0x000dffdc, 0xfc5c0000, 3 },
        { 0x000effe3, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_20 = { { 6, LOCATION_DORTER, LOCATION_ARAGUAY_WOODS, 32 },
    {
        { 0xfffdffcd, 0xfc000000, 3 },
        { 0xfffdffd5, 0x0b4a0000, 3 },
        { 0xfffbffdc, 0x0a480000, 3 },
        { 0xfff7ffe1, 0x0b2e0000, 2 },
        { 0xfff5ffe7, 0xfc000000, 3 },
        { 0xfff5ffee, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_21 = { { 5, LOCATION_ARAGUAY_WOODS, LOCATION_ZIREKILE_FALLS, 32 },
    {
        { 0xfff5ffee, 0xfc480000, 4 },
        { 0xfff6fff8, 0xfd2e0000, 4 },
        { 0xfffa0000, 0xfe000000, 3 },
        { 0xffff0004, 0xff4a0000, 3 },
        { 0x00050006, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_22 = { { 6, LOCATION_ZIREKILE_FALLS, LOCATION_BETHLA_GARRISON, 25 },
    {
        { 0x00050006, 0x0ba30000, 3 },
        { 0x0004000d, 0xfcb50000, 3 },
        { 0x00060014, 0xfd600000, 2 },
        { 0x00090019, 0xfcd10000, 1 },
        { 0x000a001c, 0xfc000000, 2 },
        { 0x000a0021, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_23 = { { 6, LOCATION_BETHLA_GARRISON, LOCATION_BED_DESERT, 43 },
    {
        { 0x000a0021, 0x0bbf0000, 5 },
        { 0x0009002b, 0x0a930000, 4 },
        { 0x00040033, 0x088e0000, 4 },
        { 0xfffc0035, 0x07a30000, 3 },
        { 0xfff50034, 0x06320000, 4 },
        { 0xffed002e, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_24 = { { 7, LOCATION_BED_DESERT, LOCATION_BERVENIA, 39 },
    {
        { 0xffed002e, 0x06ad0000, 4 },
        { 0xffe6002a, 0x07160000, 4 },
        { 0xffde0027, 0x08510000, 3 },
        { 0xffd60028, 0x09a30000, 2 },
        { 0xffd2002b, 0x09ff0000, 3 },
        { 0xffcd0030, 0x08800000, 2 },
        { 0xffc80031, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_25 = { { 6, LOCATION_BERVENIA, LOCATION_DOGUOLA_PASS, 37 },
    {
        { 0xffc80031, 0x07a30000, 3 },
        { 0xffc10030, 0x06d10000, 3 },
        { 0xffbb002d, 0x05c40000, 3 },
        { 0xffb60027, 0x04e90000, 4 },
        { 0xffb3001f, 0x05cd0000, 4 },
        { 0xffad0018, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_26 = { { 7, LOCATION_DOGUOLA_PASS, LOCATION_GROG_HILL, 46 },
    {
        { 0xffad0018, 0x052e0000, 3 },
        { 0xffaa0012, 0x063b0000, 3 },
        { 0xffa4000d, 0x05ff0000, 4 },
        { 0xff9d0006, 0x04b50000, 3 },
        { 0xff9b0000, 0x04000000, 4 },
        { 0xff9bfff8, 0x034a0000, 4 },
        { 0xff9dfff0, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_27 = { { 6, LOCATION_BERVENIA, LOCATION_FINATH_RIVER, 46 },
    {
        { 0xffc80031, 0xfce30000, 5 },
        { 0xffcc003c, 0xfd6c0000, 4 },
        { 0xffd10044, 0xfcd10000, 4 },
        { 0xffd4004d, 0x0bb70000, 4 },
        { 0xffd30056, 0x0ad10000, 4 },
        { 0xffcf005e, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_28 = { { 7, LOCATION_FINATH_RIVER, LOCATION_ZELTENNIA, 35 },
    {
        { 0xffcf005e, 0x0ad10000, 3 },
        { 0xffcc0064, 0x092e0000, 3 },
        { 0xffc60067, 0x07940000, 3 },
        { 0xffc00066, 0x086b0000, 3 },
        { 0xffba0067, 0x0a5c0000, 2 },
        { 0xffb7006b, 0x0b4a0000, 3 },
        { 0xffb50072, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_29 = { { 7, LOCATION_ZELTENNIA, LOCATION_NELVESKA_TEMPLE, 52 },
    {
        { 0xffb50072, 0x074a0000, 3 },
        { 0xffae0070, 0x06ef0000, 4 },
        { 0xffa5006c, 0x071c0000, 6 },
        { 0xff9a0068, 0x06d10000, 5 },
        { 0xff900063, 0x066b0000, 4 },
        { 0xff89005e, 0x04800000, 2 },
        { 0xff880059, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_30 = { { 7, LOCATION_ZELTENNIA, LOCATION_ZARGHIDAS, 45 },
    {
        { 0xffb50072, 0xfc5c0000, 3 },
        { 0xffb60079, 0xfce90000, 4 },
        { 0xffb90081, 0xfe320000, 4 },
        { 0xffc00087, 0xfed10000, 4 },
        { 0xffc8008b, 0xfe480000, 3 },
        { 0xffcd008f, 0xfc480000, 4 },
        { 0xffce0098, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_31 = { { 6, LOCATION_ZARGHIDAS, LOCATION_GERMINAS_PEAK, 32 },
    {
        { 0xffce0098, 0x005c0000, 3 },
        { 0xffd50097, 0x00d10000, 2 },
        { 0xffdb0095, 0x01b70000, 3 },
        { 0xffe00091, 0x01070000, 3 },
        { 0xffe7008e, 0x00000000, 3 },
        { 0xffee008e, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_32 = { { 6, LOCATION_GERMINAS_PEAK, LOCATION_POESKAS_LAKE, 42 },
    {
        { 0xffee008e, 0x00510000, 4 },
        { 0xfff7008d, 0x00b50000, 3 },
        { 0xfffe008b, 0x02000000, 3 },
        { 0x00030085, 0x03160000, 4 },
        { 0x0006007d, 0x03c90000, 5 },
        { 0x00070071, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_33 = { { 7, LOCATION_POESKAS_LAKE, LOCATION_LIMBERRY, 36 },
    {
        { 0x00070071, 0x034a0000, 3 },
        { 0x0009006a, 0x02000000, 3 },
        { 0x000e0065, 0x00f80000, 2 },
        { 0x00130063, 0xffa30000, 3 },
        { 0x001a0064, 0x00d10000, 2 },
        { 0x00200062, 0x02800000, 3 },
        { 0x0024005c, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_34 = { { 6, LOCATION_LIMBERRY, LOCATION_DOLBODAR_SWAMP, 30 },
    {
        { 0x0024005c, 0x04b50000, 3 },
        { 0x00220055, 0x05ff0000, 3 },
        { 0x001d0050, 0x07940000, 2 },
        { 0x0017004f, 0x06480000, 3 },
        { 0x0012004b, 0x052e0000, 3 },
        { 0x000f0045, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_35 = { { 7, LOCATION_DOLBODAR_SWAMP, LOCATION_BETHLA_GARRISON, 39 },
    {
        { 0x000f0045, 0x03ae0000, 3 },
        { 0x0010003d, 0x03ae0000, 4 },
        { 0x00110035, 0x02d10000, 3 },
        { 0x0014002f, 0x04480000, 4 },
        { 0x00130026, 0x05ff0000, 2 },
        { 0x00100023, 0x072e0000, 3 },
        { 0x000a0021, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_36 = { { 6, LOCATION_ZIREKILE_FALLS, LOCATION_ZALAND, 43 },
    {
        { 0x00050006, 0x009f0000, 3 },
        { 0x000d0004, 0x017f0000, 3 },
        { 0x00130000, 0x01d40000, 5 },
        { 0x001bfffa, 0x00e90000, 4 },
        { 0x0023fff7, 0x00000000, 5 },
        { 0x002ffff7, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_37 = { { 6, LOCATION_ZALAND, LOCATION_BARIAUS_HILL, 31 },
    {
        { 0x002ffff7, 0xfed10000, 3 },
        { 0x0035fffa, 0xfd2e0000, 3 },
        { 0x00380000, 0xfc000000, 3 },
        { 0x00380006, 0xfc6b0000, 2 },
        { 0x0039000c, 0xfcd10000, 3 },
        { 0x003b0012, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_38 = { { 6, LOCATION_BARIAUS_HILL, LOCATION_LIONEL, 33 },
    {
        { 0x003b0012, 0xffa30000, 3 },
        { 0x00420013, 0x006b0000, 2 },
        { 0x00480012, 0x02000000, 3 },
        { 0x004d000d, 0x02000000, 4 },
        { 0x00530007, 0x01070000, 3 },
        { 0x005a0004, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_39 = { { 5, LOCATION_LIONEL, LOCATION_BARIAUS_VALLEY, 31 },
    {
        { 0x005a0004, 0xfc000000, 4 },
        { 0x005a000d, 0xfc510000, 4 },
        { 0x005b0015, 0xfc9f0000, 3 },
        { 0x005d001d, 0xfd520000, 4 },
        { 0x00610024, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_40 = { { 6, LOCATION_BARIAUS_VALLEY, LOCATION_WARJILIS, 36 },
    {
        { 0x00610024, 0xfd070000, 3 },
        { 0x0064002b, 0xfe000000, 2 },
        { 0x0067002e, 0xfe5c0000, 2 },
        { 0x006b0031, 0xff600000, 3 },
        { 0x00730033, 0xffd10000, 7 },
        { 0x00810034, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_41 = { { 6, LOCATION_WARJILIS, LOCATION_DEEP_DUNGEON, 79 },
    {
        { 0x00810034, 0xfc000000, 7 },
        { 0x00810043, 0x0b8e0000, 8 },
        { 0x007e0054, 0x0ad10000, 9 },
        { 0x00760064, 0x0b010000, 9 },
        { 0x006f0075, 0x0b100000, 6 },
        { 0x006a0082, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_42 = { { 6, LOCATION_GOLGORAND_EXECUTION_SITE, LOCATION_BARIAUS_VALLEY, 49 },
    {
        { 0x0077fffd, 0x0bdd0000, 9 },
        { 0x0076000f, 0x0b2e0000, 4 },
        { 0x00730018, 0x0a480000, 3 },
        { 0x006f001d, 0x09ff0000, 3 },
        { 0x006a0022, 0x088e0000, 4 },
        { 0x00610024, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_43 = { { 6, LOCATION_ZIGOLIS_SWAMP, LOCATION_LIONEL, 50 },
    {
        { 0x004dffd3, 0xfc000000, 5 },
        { 0x004dffde, 0xfd100000, 5 },
        { 0x0051ffe7, 0xfd4a0000, 5 },
        { 0x0056fff0, 0xfcd10000, 4 },
        { 0x0059fffa, 0xfc3b0000, 5 },
        { 0x005a0004, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_44 = { { 7, LOCATION_ZIGOLIS_SWAMP, LOCATION_GOUG, 57 },
    {
        { 0x004dffd3, 0x04000000, 6 },
        { 0x004dffc7, 0x03070000, 4 },
        { 0x0051ffbd, 0x02ad0000, 4 },
        { 0x0055ffb6, 0x029f0000, 5 },
        { 0x005bffac, 0x032e0000, 4 },
        { 0x005effa3, 0x032e0000, 4 },
        { 0x0061ff9a, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_45 = { { 7, LOCATION_GOUG, LOCATION_MUROND_HOLY_PLACE, 67 },
    {
        { 0x0061ff9a, 0x04d10000, 4 },
        { 0x005eff91, 0x05940000, 4 },
        { 0x0059ff8a, 0x06ba0000, 6 },
        { 0x004eff84, 0x07a30000, 7 },
        { 0x0040ff82, 0x07ff0000, 7 },
        { 0x0030ff82, 0x078a0000, 5 },
        { 0x0025ff80, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_46 = { { 5, LOCATION_MUROND_HOLY_PLACE, LOCATION_GARILAND, 49 },
    {
        { 0x0025ff80, 0x07ff0000, 7 },
        { 0x0017ff80, 0x07940000, 6 },
        { 0x000bff7e, 0x07600000, 6 },
        { 0x0000ff7b, 0x08360000, 5 },
        { 0xfff4ff7c, 0x00000000, 1 },
    } };
static world_map_route_t s_world_map_route_47 = { { 11, LOCATION_GOUG, LOCATION_WARJILIS, 177 },
    {
        { 0x0061ff9a, 0xff2e0000, 4 },
        { 0x006aff9d, 0xfe2b0000, 5 },
        { 0x0072ffa4, 0xfd8e0000, 12 },
        { 0x0080ffb8, 0xfd3a0000, 11 },
        { 0x008bffcd, 0xfce90000, 12 },
        { 0x0094ffe5, 0xfc710000, 9 },
        { 0x0097fff7, 0x0bd70000, 15 },
        { 0x00950016, 0x0b450000, 8 },
        { 0x00900027, 0x0a510000, 5 },
        { 0x00890030, 0x092e0000, 4 },
        { 0x00810034, 0x00000000, 1 },
    } };

/* Each route's outline in s_world_map_route_polyline_data; s_world_map_route_polylines points here. */
static u16* s_world_map_route_polyline_table[WORLD_MAP_ROUTE_COUNT] = {
    &s_world_map_route_polyline_data[0],
    &s_world_map_route_polyline_data[25],
    &s_world_map_route_polyline_data[58],
    &s_world_map_route_polyline_data[83],
    &s_world_map_route_polyline_data[108],
    &s_world_map_route_polyline_data[133],
    &s_world_map_route_polyline_data[158],
    &s_world_map_route_polyline_data[183],
    &s_world_map_route_polyline_data[204],
    &s_world_map_route_polyline_data[233],
    &s_world_map_route_polyline_data[266],
    &s_world_map_route_polyline_data[291],
    &s_world_map_route_polyline_data[320],
    &s_world_map_route_polyline_data[345],
    &s_world_map_route_polyline_data[366],
    &s_world_map_route_polyline_data[391],
    &s_world_map_route_polyline_data[424],
    &s_world_map_route_polyline_data[449],
    &s_world_map_route_polyline_data[466],
    &s_world_map_route_polyline_data[487],
    &s_world_map_route_polyline_data[512],
    &s_world_map_route_polyline_data[537],
    &s_world_map_route_polyline_data[558],
    &s_world_map_route_polyline_data[583],
    &s_world_map_route_polyline_data[608],
    &s_world_map_route_polyline_data[637],
    &s_world_map_route_polyline_data[662],
    &s_world_map_route_polyline_data[691],
    &s_world_map_route_polyline_data[716],
    &s_world_map_route_polyline_data[745],
    &s_world_map_route_polyline_data[774],
    &s_world_map_route_polyline_data[803],
    &s_world_map_route_polyline_data[828],
    &s_world_map_route_polyline_data[853],
    &s_world_map_route_polyline_data[882],
    &s_world_map_route_polyline_data[907],
    &s_world_map_route_polyline_data[936],
    &s_world_map_route_polyline_data[961],
    &s_world_map_route_polyline_data[986],
    &s_world_map_route_polyline_data[1011],
    &s_world_map_route_polyline_data[1032],
    &s_world_map_route_polyline_data[1057],
    &s_world_map_route_polyline_data[1082],
    &s_world_map_route_polyline_data[1107],
    &s_world_map_route_polyline_data[1132],
    &s_world_map_route_polyline_data[1161],
    &s_world_map_route_polyline_data[1190],
    &s_world_map_route_polyline_data[1211],
};

/* The route outlines, packed: a point count, then that many signed x/y pairs. */
// clang-format off
static u16 s_world_map_route_polyline_data[] = {
    /* 0 */ 12,
    -186, -63, -188, -65, -184, -66, -186, -68, -175, -69, -175, -72,
    -163, -70, -163, -73, -154, -67, -154, -70, -150, -67, -150, -70,
    /* 1 */ 16,
    -190, -58, -187, -58, -191, -53, -188, -53, -194, -47, -191, -47,
    -195, -39, -192, -39, -189, -32, -187, -34, -181, -29, -181, -32,
    -177, -27, -175, -29, -177, -27, -174, -27,
    /* 2 */ 12,
    -176, -21, -173, -21, -176, -16, -173, -16, -175, -5, -172, -5,
    -173, 2, -170, 2, -170, 9, -167, 9, -169, 12, -166, 12,
    /* 3 */ 12,
    -171, -22, -171, -25, -163, -21, -163, -24, -156, -18, -154, -20,
    -151, -13, -149, -15, -142, -10, -142, -13, -136, -10, -136, -13,
    /* 4 */ 12,
    -131, -15, -134, -15, -129, -21, -131, -23, -123, -29, -125, -31,
    -116, -33, -118, -35, -110, -43, -113, -43, -110, -50, -113, -50,
    /* 5 */ 12,
    -110, -54, -112, -56, -106, -61, -109, -61, -106, -71, -109, -71,
    -110, -80, -112, -78, -116, -85, -118, -83, -118, -91, -120, -89,
    /* 6 */ 12,
    -124, -93, -124, -90, -128, -92, -126, -90, -134, -88, -132, -86,
    -136, -81, -134, -79, -140, -75, -138, -73, -146, -72, -144, -70,
    /* 7 */ 10,
    -118, -94, -120, -96, -116, -97, -118, -99, -109, -101, -111, -103,
    -97, -104, -97, -107, -87, -106, -87, -109,
    /* 8 */ 14,
    -86, -105, -83, -105, -86, -99, -83, -99, -82, -92, -80, -94,
    -75, -88, -73, -90, -70, -83, -68, -85, -69, -78, -66, -78,
    -71, -74, -68, -74,
    /* 9 */ 16,
    -71, -68, -68, -68, -71, -64, -68, -64, -68, -58, -66, -60,
    -64, -54, -62, -56, -60, -49, -58, -51, -58, -43, -56, -45,
    -54, -37, -52, -39, -50, -36, -50, -39,
    /* 10 */ 12,
    -48, -34, -45, -34, -49, -29, -46, -29, -53, -24, -51, -22,
    -56, -16, -53, -16, -55, -10, -52, -10, -54, -6, -51, -6,
    /* 11 */ 14,
    -55, -5, -55, -2, -59, -5, -59, -2, -64, -7, -66, -5,
    -69, -13, -71, -11, -72, -22, -74, -20, -79, -26, -79, -23,
    -84, -26, -84, -23,
    /* 12 */ 12,
    -90, -27, -90, -24, -94, -26, -94, -23, -104, -24, -102, -22,
    -111, -17, -109, -15, -120, -14, -120, -11, -130, -14, -130, -11,
    /* 13 */ 10,
    -83, -111, -86, -111, -83, -116, -86, -116, -82, -123, -85, -123,
    -79, -129, -81, -131, -74, -131, -76, -133,
    /* 14 */ 12,
    -70, -132, -70, -135, -65, -132, -65, -135, -60, -131, -58, -133,
    -52, -127, -50, -129, -45, -124, -45, -127, -41, -124, -41, -127,
    /* 15 */ 16,
    -39, -123, -36, -123, -39, -119, -36, -119, -42, -113, -39, -113,
    -44, -106, -41, -106, -42, -100, -40, -102, -33, -94, -33, -97,
    -23, -95, -23, -98, -19, -97, -19, -100,
    /* 16 */ 12,
    -18, -96, -14, -96, -18, -91, -14, -91, -14, -86, -12, -88,
    -10, -82, -8, -84, -8, -77, -5, -77, -8, -73, -5, -73,
    /* 17 */ 8,
    -8, -67, -5, -67, -8, -59, -5, -59, -11, -50, -8, -50,
    -12, -43, -9, -43,
    /* 18 */ 10,
    -14, -42, -14, -39, -21, -41, -21, -38, -30, -40, -30, -37,
    -36, -38, -36, -35, -44, -38, -44, -35,
    /* 19 */ 12,
    -53, -1, -50, -1, -52, 4, -49, 4, -49, 10, -47, 8,
    -42, 14, -42, 11, -36, 15, -36, 12, -32, 15, -32, 12,
    /* 20 */ 12,
    -49, -2, -49, -5, -44, -2, -44, -5, -36, -4, -38, -6,
    -30, -8, -32, -10, -26, -10, -26, -13, -22, -10, -22, -13,
    /* 21 */ 10,
    -15, -10, -15, -13, -8, -9, -8, -12, -1, -6, 0, -8,
    3, -1, 5, -3, 4, 3, 7, 3,
    /* 22 */ 12,
    10, 7, 10, 4, 14, 6, 14, 3, 21, 8, 21, 5,
    24, 10, 26, 8, 29, 12, 29, 9, 31, 12, 31, 9,
    /* 23 */ 12,
    37, 11, 37, 8, 44, 11, 44, 8, 53, 5, 51, 3,
    55, -4, 52, -4, 53, -13, 51, -11, 50, -18, 48, -16,
    /* 24 */ 14,
    46, -23, 44, -21, 43, -28, 41, -26, 41, -35, 38, -35,
    41, -41, 39, -43, 45, -46, 43, -48, 49, -50, 47, -52,
    50, -53, 47, -53,
    /* 25 */ 12,
    51, -59, 48, -59, 50, -63, 47, -63, 47, -71, 45, -69,
    41, -75, 39, -73, 33, -79, 31, -77, 28, -82, 26, -80,
    /* 26 */ 14,
    23, -85, 21, -83, 19, -87, 17, -85, 15, -93, 13, -91,
    8, -100, 6, -98, 0, -103, 0, -100, -7, -103, -7, -100,
    -12, -102, -12, -99,
    /* 27 */ 12,
    53, -54, 53, -57, 60, -52, 62, -54, 68, -46, 70, -48,
    78, -43, 78, -46, 86, -44, 86, -47, 93, -47, 91, -49,
    /* 28 */ 14,
    98, -50, 96, -52, 101, -51, 99, -53, 105, -58, 102, -58,
    104, -64, 101, -64, 105, -69, 103, -71, 108, -73, 106, -75,
    111, -73, 111, -76,
    /* 29 */ 14,
    115, -79, 112, -79, 114, -83, 111, -83, 110, -92, 108, -90,
    106, -104, 104, -102, 101, -114, 99, -112, 95, -120, 93, -118,
    92, -122, 92, -119,
    /* 30 */ 14,
    117, -74, 117, -77, 121, -73, 121, -76, 129, -70, 131, -72,
    134, -63, 136, -65, 138, -55, 140, -57, 143, -50, 145, -52,
    149, -49, 149, -52,
    /* 31 */ 12,
    151, -47, 154, -47, 150, -43, 153, -43, 149, -39, 151, -37,
    144, -33, 146, -31, 141, -25, 144, -25, 141, -21, 144, -21,
    /* 32 */ 12,
    141, -15, 144, -15, 140, -9, 143, -9, 138, -3, 140, -1,
    132, 2, 134, 4, 125, 5, 125, 8, 117, 6, 117, 9,
    /* 33 */ 14,
    111, 7, 111, 10, 105, 9, 107, 11, 101, 13, 103, 15,
    98, 20, 101, 20, 99, 27, 102, 27, 97, 31, 99, 33,
    94, 34, 96, 36,
    /* 34 */ 12,
    90, 34, 90, 37, 86, 33, 84, 35, 82, 29, 80, 31,
    80, 23, 78, 25, 77, 17, 75, 19, 73, 16, 71, 18,
    /* 35 */ 14,
    67, 14, 67, 17, 62, 15, 62, 18, 53, 16, 53, 19,
    47, 19, 47, 22, 40, 18, 38, 20, 36, 15, 34, 17,
    36, 13, 33, 13,
    /* 36 */ 12,
    4, 8, 7, 8, 3, 12, 5, 14, 0, 18, 2, 20,
    -6, 26, -4, 28, -10, 36, -7, 36, -10, 44, -7, 44,
    /* 37 */ 12,
    -8, 51, -6, 49, -6, 55, -4, 53, 0, 58, 0, 55,
    7, 58, 7, 55, 13, 59, 13, 56, 15, 60, 17, 58,
    /* 38 */ 12,
    17, 63, 20, 63, 18, 67, 21, 67, 17, 71, 19, 73,
    13, 77, 15, 79, 6, 82, 8, 84, 4, 88, 7, 88,
    /* 39 */ 10,
    7, 92, 7, 89, 13, 92, 13, 89, 22, 93, 22, 90,
    28, 95, 30, 93, 33, 97, 35, 95,
    /* 40 */ 12,
    40, 100, 40, 97, 42, 101, 44, 99, 46, 104, 48, 102,
    48, 109, 50, 107, 50, 115, 53, 115, 51, 126, 54, 126,
    /* 41 */ 12,
    56, 131, 56, 128, 67, 131, 67, 128, 84, 128, 84, 125,
    101, 120, 99, 118, 117, 113, 117, 110, 128, 109, 128, 106,
    /* 42 */ 12,
    0, 121, 0, 118, 16, 120, 16, 117, 25, 117, 23, 115,
    31, 113, 29, 111, 35, 107, 33, 105, 38, 101, 35, 101,
    /* 43 */ 12,
    -43, 79, -43, 76, -35, 79, -35, 76, -26, 82, -24, 80,
    -17, 87, -15, 85, -6, 91, -6, 88, 1, 92, 1, 89,
    /* 44 */ 14,
    -49, 76, -49, 79, -58, 76, -58, 79, -68, 80, -66, 82,
    -76, 85, -74, 87, -85, 90, -83, 92, -93, 93, -93, 96,
    -100, 95, -100, 98,
    /* 45 */ 14,
    -106, 95, -106, 98, -110, 94, -112, 96, -117, 89, -119, 91,
    -123, 78, -126, 78, -125, 64, -128, 64, -125, 48, -128, 48,
    -127, 41, -130, 41,
    /* 46 */ 10,
    -127, 35, -130, 35, -127, 23, -130, 23, -129, 12, -132, 12,
    -132, -1, -135, -1, -132, -9, -135, -9,
    /* 47 */ 22,
    -103, 100, -100, 100, -100, 107, -98, 105, -93, 116, -91, 114,
    -74, 130, -72, 128, -53, 141, -51, 139, -27, 150, -27, 147,
    -8, 153, -8, 150, 23, 151, 23, 148, 40, 146, 38, 144,
    49, 139, 47, 137, 52, 133, 50, 131,
};
// clang-format on

static void compute_scroll_origin(const SVECTOR* input, VECTOR* output);
static s32 roll_encounter(s32 location, s32 route);
static void apply_edge_scroll(point32_t* delta);

/* Build the world-map location dots from their packed source rows and queue them for
 * drawing. Kind-2 locations use the next dot sequence; a set color variable selects the town or
 * field palette, and a clear visibility variable hides the dot. */
void world_map_init_dots(void) {
    world_map_dot_source_t* src;
    world_map_dot_t* dots = g_world_map_dots;
    world_map_dot_t* dot;
    s32* flags_base;
    CVECTOR* color;
    s32 y;
    s32 alternate_dot;
    s32 queue_index;
    s32 i;

    /* Queue entries are built from the flags column base; &dots[i].render.flags does not match. */
    flags_base = &dots->render.flags;
    dot = dots;
    src = s_world_map_dot_sources;
    g_world_map_dot_pulse_direction = 0;
    g_world_map_dot_pulse_phase = 0;
    g_world_map_dot_count = 0;
    for (i = 0; i < LOCATION_COUNT; i++) {
        g_world_map_dots[i].kind = (u8)(src[i].position_and_kind >> 16);
        g_world_map_dots[i].sub_kind = (u8)(src[i].position_and_kind >> 24);
        /* The x coordinate occupies the packed 32-bit value's low 16 bits. */
        g_world_map_dots[i].position.vx = src[i].position_and_kind;
        y = src[i].y;
        g_world_map_dots[i].render.flags = DISPLAY_OBJECT_ANIMATED;
        g_world_map_dots[i].render.priority = 15;
        /* Direct nested access biases the base to render; retail addresses the color column. */
        color = (CVECTOR*)((u8*)&g_world_map_dots[i] + offsetof(world_map_dot_t, render.color));
        g_world_map_dots[i].position.vz = 0;
        g_world_map_dots[i].position.vy = y;
        color->r = 0x80;
        color->g = 0x80;
        color->b = 0x80;
        alternate_dot = g_world_map_dots[i].kind == WORLD_MAP_DOT_KIND_OTHER;
        g_world_map_dots[i].render.sequence = alternate_dot + DISPLAY_OBJECT_ANIM_MAP_DOT;
        if (script_variable_get(i + SCRIPT_VAR_LOCATION_COLOR_FIRST) != 0) {
            if (i < LOCATION_FIELD_FIRST) {
                g_world_map_dots[i].render.palette = 12;
            } else {
                g_world_map_dots[i].render.palette = 16;
            }
        } else {
            g_world_map_dots[i].render.palette = 0;
        }
        dot->render.anim_counter = 0;
        g_world_map_dots[i].render.frame_index = 0;
        if (script_variable_get(i + SCRIPT_VAR_LOCATION_VISIBLE_FIRST) == 0) {
            g_world_map_dots[i].render.flags |= DISPLAY_OBJECT_HIDDEN;
        }
        dot++;
        queue_index = g_display_object_queue_count;
        g_display_object_queue[queue_index] = (void*)(i * sizeof(world_map_dot_t) + (s32)flags_base);
        g_display_object_queue_count = queue_index + 1;
    }

    g_world_map_dot_count = LOCATION_COUNT;
    world_map_project_dots();
}

/* Projects every world-map dot and hides the ones that are off screen, all of
 * them while WORLD_MAP_FLAG_HIDE_MAP_DOTS is set, and those whose location
 * is not yet visible (SCRIPT_VAR_LOCATION_VISIBLE_FIRST + location).
 *
 * The screen bounds are written as the target's unsigned range tests: x in
 * [-128, 128] and y in [-116, 120]. */
void world_map_project_dots(void) {
    VECTOR position;
    s32 flag;
    s32 i;

    for (i = 0; i < g_world_map_dot_count; i++) {
        RotTrans(&g_world_map_dots[i].position, &position, &flag);
        g_world_map_dots[i].render.position.x = position.vx;
        g_world_map_dots[i].render.position.y = position.vy;
        if (position.vx < -128 || position.vx > 128 || position.vy < -116 || position.vy > 120
            || (g_world_map_flags & WORLD_MAP_FLAG_HIDE_MAP_DOTS)
            || script_variable_get(i + SCRIPT_VAR_LOCATION_VISIBLE_FIRST) == 0) {
            g_world_map_dots[i].render.flags |= DISPLAY_OBJECT_HIDDEN;
        } else {
            g_world_map_dots[i].render.flags &= ~DISPLAY_OBJECT_HIDDEN;
        }
    }
}

/* Pulse the map dots' brightness. The phase counts up to 64 and back down,
 * a step a frame unless WORLD_MAP_FLAG_FREEZE_ANIMATION is set; dots with a
 * palette (colored towns and fields) run from 0x60 to 0xe0 with it and the
 * others the opposite way, so the two kinds pulse out of step.
 *
 * The 64 compare limit reuses the dead `flags` local. With its own `limit`
 * variable the allocator swaps the g_world_map_dot_pulse_direction snapshot ($a0 in the target) and
 * the limit ($v1); reusing the function-scope allocno reproduces the target
 * pair. */
void world_map_pulse_dots(void) {
    s32 flags = g_world_map_flags;
    s32 i;
    s32 phase;
    s32 bright;
    s32 dark;
    u8 state;
    u8 counter;
    CVECTOR* color;

    if (flags & WORLD_MAP_FLAG_HIDE_DISPLAY_OBJECTS) {
        return;
    }

    if (!(flags & WORLD_MAP_FLAG_FREEZE_ANIMATION)) {
        state = g_world_map_dot_pulse_direction;
        flags = 64;
        if (state == 0) {
            counter = g_world_map_dot_pulse_phase + 1;
            g_world_map_dot_pulse_phase = counter;
            if (counter == flags) {
                g_world_map_dot_pulse_direction = state ^ 1;
            }
        } else {
            counter = g_world_map_dot_pulse_phase - 1;
            g_world_map_dot_pulse_phase = counter;
            if (counter == 0) {
                g_world_map_dot_pulse_direction = state ^ 1;
            }
        }
    }

    phase = g_world_map_dot_pulse_phase * 2;
    bright = phase + 0x60;
    dark = -0x20 - phase;
    for (i = 0; i < g_world_map_dot_count; i++) {
        if (!(g_world_map_dots[i].render.flags & DISPLAY_OBJECT_HIDDEN)) {
            /* Direct nested access biases the base to render; retail addresses the color column. */
            color = (CVECTOR*)((u8*)&g_world_map_dots[i] + offsetof(world_map_dot_t, render.color));
            if (g_world_map_dots[i].render.palette != 0) {
                color->r = bright;
                color->g = bright;
                color->b = bright;
            } else {
                color->r = dark;
                color->g = dark;
                color->b = dark;
            }
        }
    }
}

/* Pick the visible map dot with the lowest priority value whose screen
 * position contains the given point, returned as a one-based index (0 when
 * nothing is hit).
 *
 * The point is passed by value in a0/a1; the target reads both members back
 * from the incoming argument home slots. */
s32 world_map_find_dot(point32_t point) {
    s32 best = 0xFFFFFF;
    s32 i;
    s32 hit = 0;
    s32 value;

    for (i = 0; i < g_world_map_dot_count; i++) {
        if (script_variable_get(i + SCRIPT_VAR_LOCATION_VISIBLE_FIRST) == 0) {
            continue;
        }
        if (g_world_map_dots[i].render.flags & (DISPLAY_OBJECT_BLANK | DISPLAY_OBJECT_HIDDEN)) {
            continue;
        }
        value = g_world_map_dots[i].render.position.x;
        if (point.x < value - 10 || value + 10 < point.x) {
            continue;
        }
        value = g_world_map_dots[i].render.position.y;
        if (point.y < value - 14 || value + 6 < point.y) {
            continue;
        }
        value = g_world_map_dots[i].render.priority;
        if (value < best) {
            hit = i + 1;
            best = value;
        }
    }
    return hit;
}

/* Report the cursor step needed to walk the given point onto the map dot it
 * currently overlaps, clamped to +/-2 per axis. Returns the one-based dot
 * index, or 0 when the point hits nothing.
 *
 * The point is passed by value in a0/a1; the target reads both members back
 * from the incoming argument home slots. */
s32 world_map_get_dot_snap(point32_t point, s32* step_x, s32* step_y) {
    s32 hit;
    s32 dot_x;
    s32 dot_y;

    *step_x = 0;
    *step_y = 0;
    hit = world_map_find_dot(point);
    if (hit != 0) {
        dot_x = g_world_map_dots[hit - 1].render.position.x;
        dot_y = g_world_map_dots[hit - 1].render.position.y - 4;
        if (dot_x < point.x) {
            if (dot_x > point.x - 2) {
                *step_x = dot_x - point.x;
            } else {
                *step_x = -2;
            }
        }
        if (point.x < dot_x) {
            if (dot_x < point.x + 2) {
                *step_x = dot_x - point.x;
            } else {
                *step_x = 2;
            }
        }
        if (dot_y < point.y) {
            if (dot_y > point.y - 2) {
                *step_y = dot_y - point.y;
            } else {
                *step_y = -2;
            }
        }
        if (point.y < dot_y) {
            if (dot_y < point.y + 2) {
                *step_y = dot_y - point.y;
            } else {
                *step_y = 2;
            }
        }
    }
    return hit;
}

/* Fills the caller's panel entry buffer with the menu entry ids offered at a
 * world map location and returns how many were written; the two callers store
 * the result as the panel's entry_count and pass the buffer as entries.
 *
 * The Deep Dungeon offers its floors (TEXT_ID_DEEP_DUNGEON_FLOOR_FIRST
 * + i), one more than SCRIPT_VAR_DEEP_DUNGEON_LIST_LENGTH. A town offers
 * the bar, shop and soldier office, and the fur shop as a fourth entry at
 * Dorter, Warjilis and Zarghidas once SCRIPT_VAR_FUR_SHOP_ENABLED is
 * set. Other locations offer nothing.
 */
s32 location_build_menu_entries(s32 location_id, s32* out) {
    s32 count;
    s32 i;

    if (location_id == LOCATION_DEEP_DUNGEON) {
        count = script_variable_get(SCRIPT_VAR_DEEP_DUNGEON_LIST_LENGTH) + 1;
        for (i = 0; i < count; i++) {
            out[i] = TEXT_ID_DEEP_DUNGEON_FLOOR_FIRST + i;
        }
        return count;
    }

    count = 0;
    if (g_location_records[location_id].menu_kind == LOCATION_MENU_TOWN) {
        count = 3;
        out[0] = TEXT_ID_BAR;
        out[1] = TEXT_ID_SHOP;
        out[2] = TEXT_ID_SOLDIER_OFFICE;
        if (script_variable_get(SCRIPT_VAR_FUR_SHOP_ENABLED) != 0
            && (location_id == LOCATION_DORTER || location_id == LOCATION_WARJILIS
                || location_id == LOCATION_ZARGHIDAS)) {
            out[count] = TEXT_ID_FUR_SHOP;
            count++;
        }
    }
    return count;
}

/* Fill `out` with the map-name text ids of the current location's Choice destinations and return
 * how many: -1 at Murond Death City, 0 when the location's color variable is set or no Choice
 * applies; a single destination is taken as is, otherwise list those whose hidden flag is clear. */
static s32 collect_location_choices(s32 location_id, s32* out) {
    s32 available;
    s32 i;
    s32 written;
    s32 map_id;

    if (location_id == LOCATION_MUROND_DEATH_CITY) {
        return -1;
    }
    if (script_variable_get(location_id + SCRIPT_VAR_LOCATION_COLOR_FIRST) != 0) {
        return 0;
    }
    if (!location_script_run(g_world_map_marker_state.marker.location_id, LOCATION_SCRIPT_ACTION_CHOICE)) {
        return 0;
    }
    available = 0;
    for (i = 0; i < 4; i++) {
        if (g_location_script_state.choice_map_ids[i] == 0) {
            break;
        }
        available++;
    }
    if (available == 1) {
        map_id = g_location_script_state.choice_map_ids[0];
        *out = TEXT_ID_MAP_NAME_BASE + map_id - 1;
        return 1;
    }
    written = 0;
    for (i = 0; i < available; i++) {
        map_id = g_location_script_state.choice_map_ids[i];
        if (script_variable_get(g_location_choice_hidden_offsets[map_id - 1] + SCRIPT_VAR_LOCATION_CHOICE_HIDDEN_FIRST)
            == 0) {
            out[written++] = TEXT_ID_MAP_NAME_BASE + map_id - 1;
            if (written == 5) {
                break;
            }
        }
    }
    return written;
}

/* Empty. init_subsystems calls it between drawing the map dots and placing the location marker. */
void world_map_stub_init(void) {
}

/* Draws the visible world-map routes into the auxiliary ordering table as
 * textured semi-transparent ribbons. Each route record is a run of packed
 * (x, y) pairs holding the two edges of the ribbon; every point is projected
 * through RotTransSV into one of four rotating vertex slots and flagged
 * in-bounds when x + 127 and y + 111 fall inside 255 x 227. Once four slots
 * are full they become one POLY_FT4 quad, emitted when either edge-leading
 * vertex was in bounds, and the last pair slides down to slots 0 and 1 so the
 * next pair closes the following segment. Nothing is drawn while
 * WORLD_MAP_FLAG_HIDE_MAP_ROUTES is set, and a route only once it is
 * revealed (SCRIPT_VAR_PATH_VISIBLE_FIRST + route).
 *
 * The count is sign-extended into count_tmp, which the loop guard tests before
 * the copy into count; the `j < count_tmp` guard leaves an unused compare
 * pseudo whose stack slot is the target's otherwise empty 32-bit stack slot at 0x88,
 * and taking `vertex` in the loop header numbers the vertex-base pseudo ahead
 * of it so the base spills to 0x80 as in the target. The 2-byte alignment of
 * SVECTOR makes `verts[0] = verts[2]` take GCC's unaligned block-move path
 * (lwl/lwr, swl/swr) as in the target. */
void world_map_draw_routes(GsOT* ot) {
    s32 flags[4];
    SVECTOR verts[4];
    SVECTOR in;
    POLY_FT4 poly;
    s32 projected;
    u16** table;
    u16* points;
    s32 count;
    s32 i;
    s32 j;
    s16 slot;
    SVECTOR* vertex;
    s16 raw;
    s32 count_tmp;

    if (g_world_map_flags & WORLD_MAP_FLAG_HIDE_MAP_ROUTES) {
        return;
    }

    table = s_world_map_route_polylines;
    SetPolyFT4(&poly);
    SetSemiTrans(&poly, 1);
    setUV4(&poly, 136, 224, 151, 224, 136, 239, 151, 239);
    setRGB0(&poly, g_world_map_brightness_rgb.r, g_world_map_brightness_rgb.g, g_world_map_brightness_rgb.b);
    poly.tpage = GetTPage(0, 0, 448, 256);
    poly.clut = GetClut(16, 488);

    for (i = 0, vertex = verts; i < WORLD_MAP_ROUTE_COUNT; i++) {
        if (script_variable_get(i + SCRIPT_VAR_PATH_VISIBLE_FIRST) == 0) {
            continue;
        }
        slot = 0;
        points = table[i];
        raw = *points++;
        count_tmp = raw;
        in.vz = 0;
        j = 0;
        if (j < count_tmp) {
            count = count_tmp;
            do {
                in.vx = *points++;
                in.vy = *points++;
                RotTransSV(&in, &vertex[slot], &projected);
                if (vertex[slot].vx >= -127 && vertex[slot].vx <= 127 && vertex[slot].vy >= -111
                    && vertex[slot].vy <= 115) {
                    flags[slot] = 1;
                } else {
                    flags[slot] = 0;
                }
                slot++;
                if (slot == 4) {
                    poly.x0 = verts[0].vx;
                    poly.y0 = verts[0].vy;
                    poly.x1 = verts[1].vx;
                    poly.y1 = verts[1].vy;
                    poly.x2 = verts[2].vx;
                    slot -= 2;
                    poly.y2 = verts[2].vy;
                    poly.x3 = verts[3].vx;
                    poly.y3 = verts[3].vy;
                    verts[0] = verts[2];
                    verts[1] = verts[3];
                    if (flags[0] != 0 || flags[2] != 0) {
                        GsSortPoly(&poly, ot, 1);
                    }
                    flags[0] = flags[2];
                    flags[1] = flags[3];
                }
                j++;
            } while (j < count);
        }
    }
}

/* Stages one world-map route segment in the location-entry state.
 *
 * The low byte of `route` is the route id; its bit 8 becomes flags bit 1 and
 * selects the direction, and `step` is the point to start from: the
 * descending arm counts back from the end of the record and takes the heading
 * (turned by 0x800) and distance from the preceding point; the ascending arm
 * takes them from the point itself. Returns the point count minus one.
 *
 * The unused 32-byte local reproduces the target's otherwise empty 0x20 frame.
 * `index` is shared by
 * both arms while each arm has its own point pointer, which fixes the
 * target's register choice for both index computations. The packed 32-bit position values supply x in the low
 * 16 bits and y in the high 16 bits; the `flags` local gives the
 * target's `or` operand order. */
static s32 begin_segment(travel_t* state, u32 route, s32 step) {
    s32 unused[8]; /* unreferenced; measured: keeps the target's stack frame */
    world_map_route_header_t* record;
    s32 index;
    world_map_route_point_t* point_down;
    world_map_route_point_t* point_up;
    s32 word;
    s32 flags;

    /* Direct indexing or separate typed locals move the table load after the route-ID store. */
    record = (world_map_route_header_t*)s_world_map_routes;
    state->route_id = route & TRAVEL_PATH_ROUTE_MASK;
    flags = state->flags;
    state->flags = flags | ((route >> 7) & TRAVEL_REVERSED);
    record = ((world_map_route_header_t**)record)[state->route_id];
    if (state->flags & TRAVEL_REVERSED) {
        state->leg_end_location = record->start_location;
        state->leg_start_location = record->end_location;
        /* Direct point indexing moves the header addition past the shift. */
        index = (record->count - step - 1) * (sizeof(world_map_route_point_t) / sizeof(u32))
            + sizeof(world_map_route_header_t) / sizeof(u32);
        point_down = (world_map_route_point_t*)(index * sizeof(u32) + (s32)record);
        word = point_down->position;
        state->position.vx = word;
        state->position.vy = (point_down->position >> 16);
        state->position.vz = 0;
        word = point_down[-1].position;
        state->target_position.vx = word;
        state->target_position.vy = (point_down[-1].position >> 16);
        state->target_position.vz = 0;
        state->previous_position = state->position;
        state->heading = ((point_down[-1].heading >> 16) + 0x800) & 0xfff;
        state->segment_frames = point_down[-1].distance * 2;
    } else {
        state->leg_start_location = record->start_location;
        state->leg_end_location = record->end_location;
        index = step * (sizeof(world_map_route_point_t) / sizeof(u32)) + sizeof(world_map_route_header_t) / sizeof(u32);
        point_up = (world_map_route_point_t*)(index * sizeof(u32) + (s32)record);
        word = point_up->position;
        state->position.vx = word;
        state->position.vy = (point_up->position >> 16);
        state->position.vz = 0;
        word = point_up[1].position;
        state->target_position.vx = word;
        state->target_position.vy = (point_up[1].position >> 16);
        state->target_position.vz = 0;
        state->previous_position = state->position;
        state->heading = (point_up->heading >> 16);
        state->segment_frames = point_up->distance * 2;
    }

    state->segment_frame = 0;
    return record->count - 1;
}

/* Loads the route joining locations from and to (in either direction) into
 * g_world_map_path_animation: copies its polyline, reversed when the record
 * runs from `to` to `from`, and times each segment by its length.
 *
 * `data` holds the polyline table and then the polyline itself, as the target
 * keeps both in one register. The header's second endpoint is read from the
 * whole 32-bit header value, as the target does. The segment differences read the
 * start point first: that makes the start of the point array the loop's base
 * register, from which the other three coordinates are addressed. The unused
 * local reproduces the target's frame size. */
void world_map_prepare_path_animation(s32 from, s32 to) {
    world_map_route_header_t** records;
    u16* data;
    world_map_route_header_t* record;
    s32 unused[2]; /* unreferenced; measured: keeps the target's stack frame */
    s32 first;
    s32 second;
    s32 dx;
    s32 dy;
    s32 i;

    records = s_world_map_routes;
    g_world_map_path_animation.flags = 0;
    for (i = 0; i < WORLD_MAP_ROUTE_COUNT; i++) {
        record = *records;
        first = record->start_location;
        second = (*(u32*)record & 0xFF0000) >> 16;
        if (first == from && second == to) {
            g_world_map_path_animation.route_id = i;
            break;
        }
        if (second == from && first == to) {
            g_world_map_path_animation.route_id = i;
            g_world_map_path_animation.flags |= WORLD_MAP_PATH_ANIMATION_REVERSED;
            break;
        }
        records++;
    }

    if (i == WORLD_MAP_ROUTE_COUNT) {
        return;
    }

    g_world_map_path_animation.flags |= WORLD_MAP_PATH_ANIMATION_RUNNING;
    first = record->count - 1;
    g_world_map_path_animation.frame_timer = 0;
    g_world_map_path_animation.segment_index = 0;
    g_world_map_path_animation.segment_count = first;
    data = (u16*)s_world_map_route_polylines;
    data = ((u16**)data)[g_world_map_path_animation.route_id];
    g_world_map_path_animation.point_count = *data;
    data++;
    for (i = 0; i < g_world_map_path_animation.point_count; i++) {
        if (g_world_map_path_animation.flags & WORLD_MAP_PATH_ANIMATION_REVERSED) {
            g_world_map_path_animation.coords[i * 2] = data[(g_world_map_path_animation.point_count - i - 1) * 2];
            g_world_map_path_animation.coords[i * 2 + 1]
                = data[(g_world_map_path_animation.point_count - i - 1) * 2 + 1];
        } else {
            g_world_map_path_animation.coords[i * 2] = data[i * 2];
            g_world_map_path_animation.coords[i * 2 + 1] = data[i * 2 + 1];
        }
    }

    for (i = 0; i < g_world_map_path_animation.segment_count; i++) {
        dx = -g_world_map_path_animation.coords[i * 4] + g_world_map_path_animation.coords[i * 4 + 4];
        dy = -g_world_map_path_animation.coords[i * 4 + 1] + g_world_map_path_animation.coords[i * 4 + 5];
        g_world_map_path_animation.segment_frames[i] = csqrt(dx * dx + dy * dy) >> 5;
    }
}

/* Draws the route segments unrolled so far as textured semi-transparent quads:
 * every segment up to segment_index is projected from its four outline points, and
 * the current segment's far edge is interpolated by frame_timer / segment_frames so
 * it unrolls over the segment's time. A negative segment_index or one equal
 * to segment_count stops the animation instead. */
void world_map_draw_path_animation(GsOT* ot) {
    SVECTOR verts[4];
    SVECTOR in;
    POLY_FT4 poly;
    s32 projected;
    s32 i;
    s32 j;
    s32 frames;

    if (!(g_world_map_path_animation.flags & WORLD_MAP_PATH_ANIMATION_RUNNING)) {
        return;
    }

    SetPolyFT4(&poly);
    SetSemiTrans(&poly, 1);
    setUV4(&poly, 136, 224, 151, 224, 136, 239, 151, 239);
    setRGB0(&poly, g_world_map_brightness_rgb.r, g_world_map_brightness_rgb.g, g_world_map_brightness_rgb.b);
    poly.tpage = GetTPage(0, 0, 448, 256);
    poly.clut = GetClut(16, 488);
    if (g_world_map_path_animation.segment_index < 0
        || g_world_map_path_animation.segment_index == g_world_map_path_animation.segment_count) {
        g_world_map_path_animation.flags &= ~WORLD_MAP_PATH_ANIMATION_RUNNING;
        return;
    }

    for (i = 0; i < g_world_map_path_animation.segment_index + 1; i++) {
        if (i == g_world_map_path_animation.segment_index) {
            frames = g_world_map_path_animation.frame_timer;
        } else {
            frames = g_world_map_path_animation.segment_frames[i];
        }
        for (j = 0; j < 4; j++) {
            in.vx = g_world_map_path_animation.coords[i * 4 + j * 2];
            in.vy = g_world_map_path_animation.coords[i * 4 + j * 2 + 1];
            in.vz = 0;
            RotTransSV(&in, &verts[j], &projected);
        }
        if (frames != g_world_map_path_animation.segment_frames[i]) {
            verts[2].vx
                = verts[0].vx + (verts[2].vx - verts[0].vx) * frames / g_world_map_path_animation.segment_frames[i];
            verts[2].vy
                = verts[0].vy + (verts[2].vy - verts[0].vy) * frames / g_world_map_path_animation.segment_frames[i];
            verts[3].vx
                = verts[1].vx + (verts[3].vx - verts[1].vx) * frames / g_world_map_path_animation.segment_frames[i];
            verts[3].vy
                = verts[1].vy + (verts[3].vy - verts[1].vy) * frames / g_world_map_path_animation.segment_frames[i];
        }
        setXY4(&poly, verts[0].vx, verts[0].vy, verts[1].vx, verts[1].vy, verts[2].vx, verts[2].vy, verts[3].vx,
            verts[3].vy);
        GsSortPoly(&poly, ot, 1);
    }
}

/* Depth-first search for the cheapest route path between two locations.
 *
 * Tries every revealed route (SCRIPT_VAR_PATH_VISIBLE_FIRST + route) not already on
 * the path; a route joining from and to completes the path, which is kept
 * when it is shorter, or as long but no more expensive, than the best one.
 * Other routes leaving from recurse from their far end. The frame is kept
 * responsive while searching: past 200 vsyncs the world frame is redrawn.
 *
 * `unused` keeps 16 frame bytes the target reserves and never touches. */
static void find_path(s32 from, s32 to) {
    s32 unused[4]; /* unreferenced; measured: keeps the target's stack frame */
    s32 cost;
    s32 route;
    world_map_route_header_t** table;
    s32 i;
    world_map_route_header_t* record;
    s32 start;
    s32 end;
    s32 length;
    s32 buffer_index;

    if (g_travel_search_depth >= TRAVEL_PATH_CAPACITY) {
        return;
    }

    table = s_world_map_routes;
    for (route = 0; route < WORLD_MAP_ROUTE_COUNT; route++) {
        if (VSync(1) > 200) {
            file_poll_load(&g_file_cd_state);
            music_queue_update();
            world_map_pulse_dots();
            world_map_draw_backdrop_frame();
            buffer_index = GsGetActiveBuff();
            g_gfx_active_buffer_index = buffer_index;
            GsSetWorkBase(g_world_map_primitive_buffers + buffer_index * WORLD_MAP_PACKET_AREA_SIZE);
        }
        if (script_variable_get(route + SCRIPT_VAR_PATH_VISIBLE_FIRST) == 0) {
            continue;
        }
        for (i = 0; i < g_travel_search_depth; i++) {
            if ((g_travel_search_path.routes[i] & TRAVEL_PATH_ROUTE_MASK) == route) {
                break;
            }
        }
        if (i < g_travel_search_depth) {
            continue;
        }
        record = table[route];
        length = g_travel_search_depth + 1;
        start = record->start_location;
        end = record->end_location;
        cost = record->cost;
        if (g_travel.best_length_bound < length) {
            continue;
        }
        if (length == g_travel.best_length_bound && g_travel.best_cost < cost + g_travel_search_cost) {
            continue;
        }
        if (from == start && to == end) {
            g_travel_search_path.routes[g_travel_search_depth] = route;
            /* Both directions record the path through one copy of this
             * code (a second copy loop could not be cross-jumped away). */
            goto found;
        }
        if (to == start && from == end) {
            g_travel_search_path.routes[g_travel_search_depth] = route | TRAVEL_PATH_REVERSED;
        found:
            g_travel.route_path = g_travel_search_path;
            g_travel.best_cost = g_travel_search_cost + cost;
            g_travel.best_length_bound = g_travel.best_path_length = g_travel_search_depth + 1;
            g_travel.flags |= TRAVEL_ACTIVE;
            continue;
        }
        if (from == start) {
            g_travel_search_path.routes[g_travel_search_depth] = route;
            g_travel_search_depth++;
            g_travel_search_cost += cost;
            find_path(end, to);
            g_travel_search_depth--;
            g_travel_search_cost -= cost;
        } else if (from == end) {
            g_travel_search_path.routes[g_travel_search_depth] = route | TRAVEL_PATH_REVERSED;
            g_travel_search_depth++;
            g_travel_search_cost += cost;
            find_path(start, to);
            g_travel_search_depth--;
            g_travel_search_cost -= cost;
        }
    }
}

/* Start travel from from_location to to_location. When the current location's
 * map script stages LoadEvent, that event becomes
 * SCRIPT_VAR_CURRENT_EVENT and the event transition level is pushed;
 * returns 0. Otherwise a staged SetVar2 is applied and
 * find_path searches the cheapest path; when there is
 * one, its first leg starts: the marker turns to the leg's heading, the menu
 * window is hidden, the view pans when the marker is off screen and the
 * destination's picture starts loading. Returns 1.
 *
 * g_travel_search_depth is a separate scalar: as a field of the entry state it becomes
 * the address anchor that the later &g_travel argument is formed from, and
 * the chained 99999 store makes best_cost that anchor as in the target. The
 * location load and the two argument addresses share one base register in the
 * target, which needs them to be members of the one g_world_map_marker_state record. */
s32 travel_start(s32 from_location, s32 to_location) {
    s32 depth;

    if (location_script_run(g_world_map_marker_state.marker.location_id, LOCATION_SCRIPT_ACTION_LOAD_EVENT)) {
        g_display_object_animated_pool[g_menu_stack_records[g_menu_stack_depth - 1].window_index].flags
            |= DISPLAY_OBJECT_HIDDEN;
        g_travel_next_map_id = 0;
        script_variable_set(SCRIPT_VAR_CURRENT_EVENT, g_location_script_state.args[0]);
        world_map_open_event_transition(g_location_script_state.args[1]);
        g_world_map_flags |= WORLD_MAP_FLAG_HIDE_LOCATION_LABEL;
        return 0;
    }
    if (location_script_run(g_world_map_marker_state.marker.location_id, LOCATION_SCRIPT_ACTION_SET_VAR_2)) {
        script_variable_set(g_location_script_state.args[0], g_location_script_state.args[1]);
    }
    g_travel_search_cost = 0;
    g_travel_search_depth = 0;
    g_travel.best_cost = g_travel.best_length_bound = 99999;
    g_travel.flags = 0;
    find_path(from_location, to_location);
    if (!(g_travel.flags & TRAVEL_ACTIVE)) {
        return 1;
    }
    g_travel.route_index = 0;
    if (g_travel.best_path_length == 0) {
        return 1;
    }
    g_travel.segment_count = begin_segment(&g_travel, g_travel.route_path.routes[0], 0);
    g_travel.segment_index = 0;
    g_world_map_marker_state.angle = g_travel.heading;
    depth = g_menu_stack_depth - 1;
    g_travel.menu_level = depth;
    g_display_object_animated_pool[g_menu_stack_records[depth].window_index].flags |= DISPLAY_OBJECT_HIDDEN;
    if (!world_map_start_pan(
            &g_world_map_marker_state.marker.render.position, &g_world_map_marker_state.marker.position)) {
        g_world_map_marker_state.flags |= WORLD_MAP_MARKER_UPDATE_DIRECTION | WORLD_MAP_MARKER_ALTERNATE_DIRECTION_SET;
    }
    g_world_map_marker_state.marker.picture_id = location_load_picture(to_location);
    g_world_map_flags |= WORLD_MAP_FLAG_HIDE_LOCATION_LABEL;
    return 1;
}

/* Advances the world-map movement along the current location route.
 *
 * Each frame interpolates the view coordinates between the step's start and
 * end vertices and scrolls the projection. When a step's frames are used up
 * it starts the next step, or on the last step advances the calendar day,
 * evaluates the arrival conditionals (event, SetVar, random encounter) and
 * either continues to the next route leg or finishes at the location.
 *
 * The two event-push tails are written out in full: GCC 2.7.2 cross-jumps
 * them into the single shared tail the target has, and only per-path CSE of
 * each copy keeps the target's direct g_world_map_marker_state accesses and the &state
 * base register in the flags update. */
void travel_update(void) {
    point32_t delta;
    SVECTOR previous;
    s32 dx;
    s32 dy;
    s32 result;

    if (!(g_travel.flags & TRAVEL_ACTIVE)) {
        return;
    }

    if (g_world_map_pan.flags & WORLD_MAP_PAN_ACTIVE) {
        if (!world_map_update_pan()) {
            g_world_map_marker_state.flags
                |= WORLD_MAP_MARKER_UPDATE_DIRECTION | WORLD_MAP_MARKER_ALTERNATE_DIRECTION_SET;
        }
        g_world_map_marker_state.flags |= WORLD_MAP_MARKER_UPDATE_POSITION;
        return;
    }

    if (g_travel.segment_frame >= g_travel.segment_frames) {
        if (++g_travel.segment_index >= g_travel.segment_count) {
            calendar_advance_day();
            g_world_map_marker_state.marker.position = g_travel.target_position;
            g_world_map_marker_state.flags |= WORLD_MAP_MARKER_UPDATE_POSITION | WORLD_MAP_MARKER_UPDATE_DIRECTION;
            g_world_map_marker_state.marker.location_id = g_travel.leg_end_location;
            script_variable_set(SCRIPT_VAR_LOCATION, g_travel.leg_end_location);
            g_travel.route_index++;
            if (location_script_run(g_world_map_marker_state.marker.location_id, LOCATION_SCRIPT_ACTION_LOAD_EVENT)) {
                g_travel_next_map_id = 0;
                script_variable_set(SCRIPT_VAR_CURRENT_EVENT, g_location_script_state.args[0]);
                world_map_open_event_transition(g_location_script_state.args[1]);
                g_world_map_marker_state.angle = 0;
                g_world_map_marker_state.flags &= ~WORLD_MAP_MARKER_ALTERNATE_DIRECTION_SET;
                g_travel.flags &= ~(TRAVEL_ACTIVE | TRAVEL_REVERSED);
                g_menu_stack_records[g_travel.menu_level].location_transition.location_id
                    = g_world_map_marker_state.marker.location_id;
                return;
            }
            if (location_script_run(g_world_map_marker_state.marker.location_id, LOCATION_SCRIPT_ACTION_SET_VAR_2)) {
                script_variable_set(g_location_script_state.args[0], g_location_script_state.args[1]);
            }
            if (roll_encounter(g_travel.leg_end_location,
                    g_travel.route_path.routes[g_travel.route_index - 1] & TRAVEL_PATH_ROUTE_MASK)) {
                g_world_map_flags |= WORLD_MAP_FLAG_RANDOM_BATTLE;
                g_travel_next_map_id = s_random_battle_map_id;
                script_variable_set(SCRIPT_VAR_CURRENT_ENTD, g_random_battle_entd_id);
                script_variable_set(SCRIPT_VAR_DEPLOYMENT_SQUAD_COUNT, 1);
                script_variable_set(SCRIPT_VAR_DEPLOYMENT_PRIMARY_SQUAD_ID, g_random_battle_squad_id);
                script_variable_set(SCRIPT_VAR_CURRENT_EVENT, 0);
                world_map_open_event_transition(EVENT_TRANSITION_MODE_SPIN);
                g_world_map_marker_state.angle = 0;
                g_world_map_marker_state.flags &= ~WORLD_MAP_MARKER_ALTERNATE_DIRECTION_SET;
                g_travel.flags &= ~(TRAVEL_ACTIVE | TRAVEL_REVERSED);
                g_menu_stack_records[g_travel.menu_level].location_transition.location_id
                    = g_world_map_marker_state.marker.location_id;
                return;
            }
            sound_play_effect(SOUND_SFX_WORLD_MAP_ARRIVE);
            if (g_travel.route_index < g_travel.best_path_length) {
                g_travel.flags &= ~TRAVEL_REVERSED;
                g_travel.segment_count = begin_segment(&g_travel, g_travel.route_path.routes[g_travel.route_index], 0);
                g_travel.segment_index = 0;
                g_world_map_marker_state.angle = g_travel.heading;
                return;
            }
            g_display_object_animated_pool[g_menu_stack_records[g_travel.menu_level].location_transition.window_index]
                .flags ^= DISPLAY_OBJECT_HIDDEN;
            g_display_object_animated_pool[g_menu_stack_records[g_travel.menu_level].location_transition.window_index]
                .position.x = g_world_map_marker_state.marker.render.position.x;
            g_display_object_animated_pool[g_menu_stack_records[g_travel.menu_level].location_transition.window_index]
                .position.y = g_world_map_marker_state.marker.render.position.y - 4;
            g_world_map_flags &= ~WORLD_MAP_FLAG_HIDE_LOCATION_LABEL;
            g_location_selected = g_world_map_marker_state.marker.location_id + 1;
            file_wait_pending();
            g_world_map_marker_state.angle = 0;
            g_world_map_marker_state.flags &= ~WORLD_MAP_MARKER_ALTERNATE_DIRECTION_SET;
            g_travel.flags &= ~(TRAVEL_ACTIVE | TRAVEL_REVERSED);
            g_menu_stack_records[g_travel.menu_level].location_transition.location_id
                = g_world_map_marker_state.marker.location_id;
            result = collect_location_choices(g_world_map_marker_state.marker.location_id,
                g_menu_stack_records[g_menu_stack_depth].location_transition.choice_text_ids);
            /* -1 (Murond Death City) is also below 1; retail tests it separately. */
            if (result != -1 && result > 0) {
                g_menu_stack_records[g_menu_stack_depth].location_transition.pending_result = result;
                menu_stack_dispatch_suspend();
                location_open_menu(g_world_map_marker_state.marker.location_id);
            }
            return;
        } else {
            begin_segment(&g_travel, g_travel.route_id, g_travel.segment_index);
            g_world_map_marker_state.angle = g_travel.heading;
            g_world_map_marker_state.flags |= WORLD_MAP_MARKER_UPDATE_DIRECTION;
        }
    } else {
        g_travel.segment_frame++;
    }

    dx = (g_travel.target_position.vx - g_travel.position.vx) * g_travel.segment_frame / g_travel.segment_frames;
    dy = (g_travel.target_position.vy - g_travel.position.vy) * g_travel.segment_frame / g_travel.segment_frames;
    previous = g_world_map_marker_state.marker.position;
    delta.x = g_travel.previous_position.vx + dx;
    g_world_map_marker_state.marker.position.vx = delta.x;
    delta.y = g_travel.previous_position.vy + dy;
    g_world_map_marker_state.marker.position.vy = delta.y;
    delta.x -= previous.vx;
    delta.y -= previous.vy;
    apply_edge_scroll(&delta);
    g_world_map_marker_state.flags |= WORLD_MAP_MARKER_UPDATE_POSITION;
}

/* Start a projection move (a camera pan) toward a point outside the camera bounds.
 *
 * The motion record snapshots the current origin and stores the target
 * distance in the same 8-bit fractional scale used by its progress field. */
s32 world_map_start_pan(const point32_t* point, const SVECTOR* coordinates) {
    s32 dx;
    s32 dy;

    if (!world_map_point_needs_pan(point)) {
        return 0;
    }

    compute_scroll_origin(coordinates, &g_world_map_pan.target);
    g_world_map_pan.flags |= WORLD_MAP_PAN_ACTIVE;
    g_world_map_pan.origin = g_world_map_projection_view.origin;

    dx = g_world_map_pan.target.vx - g_world_map_pan.origin.vx;
    dy = g_world_map_pan.target.vy - g_world_map_pan.origin.vy;
    g_world_map_pan.progress = 0;
    g_world_map_pan.distance = csqrt(dx * dx + dy * dy) >> 8;
    return 1;
}

/* Whether a point lies outside the view far enough to pan the camera: beyond an
 * edge while the projection origin still has at least 33 of scroll room
 * toward it. Nothing wraps; at the scroll limit the point counts as inside. */
s32 world_map_point_needs_pan(const point32_t* point) {
    if ((point->x < -64 && WORLD_MAP_SCROLL_MAX_X - g_world_map_projection_view.origin.vx >= 33)
        || (point->x >= 73 && g_world_map_projection_view.origin.vx - WORLD_MAP_SCROLL_MIN_X >= 33)) {
        return 1;
    }
    if ((point->y < -64 && WORLD_MAP_SCROLL_MAX_Y - g_world_map_projection_view.origin.vy >= 33)
        || (point->y >= 65 && g_world_map_projection_view.origin.vy - WORLD_MAP_SCROLL_MIN_Y >= 33)) {
        return 1;
    }
    return 0;
}

/* Negate and clamp a signed coordinate pair to the world-scroll limits. */
static void compute_scroll_origin(const SVECTOR* input, VECTOR* output) {
    s32 x = -input->vx;
    s32 y = -input->vy;

    if (x < WORLD_MAP_SCROLL_MIN_X) {
        x = WORLD_MAP_SCROLL_MIN_X;
    }
    if (x > WORLD_MAP_SCROLL_MAX_X) {
        x = WORLD_MAP_SCROLL_MAX_X;
    }
    if (y < WORLD_MAP_SCROLL_MIN_Y) {
        y = WORLD_MAP_SCROLL_MIN_Y;
    }
    if (y > WORLD_MAP_SCROLL_MAX_Y) {
        y = WORLD_MAP_SCROLL_MAX_Y;
    }
    output->vx = x;
    output->vy = y;
}

/* Separate addresses for two fields of g_world_map_pan: using the record's
 * progress reschedules loads, and using target.vx shortens this body. */
extern s32 g_world_map_pan_target_x;

/* Advance one frame of the camera pan started by
 * world_map_start_pan.
 *
 * Interpolates the live projection origin between the snapshotted origin and
 * the clamped target by progress/distance. While progress is still short of
 * distance it is advanced and 1 is returned. On the final frame the origin is
 * snapped to the target, the record's active flag is toggled off, and 0 is
 * returned.
 *
 * The final snap copies the target VECTOR's four 32-bit fields. */
s32 world_map_update_pan(void) {
    s32 progress;
    s32 distance;
    s32 target_x = g_world_map_pan_target_x;
    s32 origin_x = g_world_map_pan.origin.vx;
    s32 delta_x;
    s32 origin_y;

    progress = g_world_map_pan.progress;
    distance = g_world_map_pan.distance;
    target_x = (target_x - origin_x) * progress;
    delta_x = target_x / distance;
    g_world_map_projection_view.origin.vx = origin_x + delta_x;
    origin_y = g_world_map_pan.origin.vy;
    g_world_map_projection_view.origin.vy = origin_y + (g_world_map_pan.target.vy - origin_y) * progress / distance;
    if (progress >= distance) {
        g_world_map_projection_view.origin = g_world_map_pan.target;
        g_world_map_pan.flags ^= WORLD_MAP_PAN_ACTIVE;
        return 0;
    }
    g_world_map_pan.progress = progress + 1;
    return 1;
}

/* Applies a scroll delta to the projection origin when the resulting window
 * origin would leave [-64, 72] horizontally or [-64, 64] vertically, and
 * sets WORLD_MAP_FLAG_DRAW_MAP if the origin's x or y changed. */
static void apply_edge_scroll(point32_t* delta) {
    point32_t position;
    VECTOR saved = g_world_map_projection_view.origin;

    position.x = g_world_map_marker_state.marker.render.position.x + delta->x;
    position.y = g_world_map_marker_state.marker.render.position.y + delta->y;
    if ((delta->x < 0 && position.x < -64) || (delta->x > 0 && position.x >= 73)) {
        world_map_apply_horizontal_scroll(&delta->x, &g_world_map_projection_view.origin.vx);
    }
    if ((delta->y < 0 && position.y < -64) || (delta->y > 0 && position.y >= 65)) {
        world_map_apply_vertical_scroll(delta, &g_world_map_projection_view.origin);
    }
    if (saved.vx != g_world_map_projection_view.origin.vx || saved.vy != g_world_map_projection_view.origin.vy) {
        g_world_map_flags |= WORLD_MAP_FLAG_DRAW_MAP;
    }
}

#define ENTRY_AT(byte_offset)   ((random_battle_road_t*)((byte_offset) + (s32)base))
#define ENTRY_BASE(byte_offset) ((random_battle_road_t*)((s32)base + (byte_offset)))

/* Roll for a random battle on one road into world-map location 24..42.
 *
 * The tier is the first of the road's four whose progress threshold is at or
 * above the road's script variable. A tier chance of 0 never triggers;
 * otherwise a battle happens when a roll of 0..99 is at or below the chance,
 * which is chance + 1 in 100. One of the ENTDs enabled in the tier's mask is
 * then drawn evenly. Returns 1 with the ENTD and map ids set; the squad id is
 * set as soon as the road is found. */
static s32 roll_encounter(s32 location, s32 route) {
    random_battle_road_t(*base)[3];
    s32 offset;
    random_battle_road_t* row;
    u8* tier_column;
    s32 progress;
    s32 chance;
    s32 mask;
    s32 count;
    s32 pick;

    location -= LOCATION_FIELD_FIRST;
    if (location < 0 || location >= LOCATION_FIELD_COUNT) {
        return 0;
    }

    base = g_random_battle_roads;
    offset = location * 72;
    /* Every loop counts in `location`: the target keeps them all in the parameter's register. */
    for (location = 0; location < 3; location++) {
        if (ENTRY_BASE(offset + location * 24)->route == route) {
            break;
        }
    }

    if (location == 3) {
        return 0;
    }

    offset += location * 24;
    row = ENTRY_AT(offset);
    g_random_battle_squad_id = row->deployment_squad_id + 0x200;
    progress = script_variable_get(row->script_variable_id);
    /* Direct tier fields cache the row pointer and remove retail base additions. */
    for (location = 0; location < 4; location++) {
        if (((u8*)(offset + location * sizeof(random_battle_tier_t) + (s32)base))[offsetof(random_battle_road_t, tiers)
                + offsetof(random_battle_tier_t, progress_threshold)]
            >= progress) {
            break;
        }
    }

    if (location == 4) {
        return 0;
    }

    tier_column = (u8*)(location * sizeof(random_battle_tier_t) + offset + (s32)base);
    chance = tier_column[offsetof(random_battle_road_t, tiers) + offsetof(random_battle_tier_t, encounter_chance)];
    if (chance == 0) {
        return 0;
    }

    pick = rand() * 100 >> 15;
    if (chance >= pick) {
        mask = tier_column[offsetof(random_battle_road_t, tiers) + offsetof(random_battle_tier_t, encounter_mask)];
        count = 0;
        for (location = 0; location < 8; location++) {
            if ((mask >> location) & 1) {
                count++;
            }
        }
        pick = (rand() * count >> 15) + 1;
        for (location = 0; location < 8; location++) {
            if ((mask >> location) & 1) {
                pick--;
                if (pick == 0) {
                    break;
                }
            }
        }
        /* Typed indexing folds the base and index differently; derive the byte index from the last ENTD. */
        g_random_battle_entd_id = ((u8*)base)[offset + offsetof(random_battle_road_t, entd_ids[7]) - location];
        s_random_battle_map_id = ENTRY_AT(offset)->battle_map_id;
        return 1;
    }

    return 0;
}

/* Places the player's map marker on SCRIPT_VAR_LOCATION, queues it for
 * drawing, picks its palette from SCRIPT_VAR_RAMZA_APPEARANCE, then
 * centers the projection on it and refreshes the camera.
 *
 * The map-dot position is copied as one SVECTOR, which reproduces the
 * target's unaligned lwl/lwr 32-bit transfers. */
void world_map_init_marker_and_camera(void) {
    VECTOR unused; /* unreferenced; reproduces the target's 0x38-byte frame */
    world_map_marker_t* marker;
    s32 location_id = script_variable_get(SCRIPT_VAR_LOCATION);
    s32 count;
    s32 appearance;

    /* Only the location ID, position and flags go through the pointer, as in the
     * target; the other fields are addressed through the symbol. */
    marker = &g_world_map_marker_state.marker;
    marker->location_id = location_id;
    marker->position = g_world_map_dots[location_id].position;
    g_world_map_marker_state.angle = 0;
    g_world_map_marker_state.flags = WORLD_MAP_MARKER_UPDATE_POSITION | WORLD_MAP_MARKER_UPDATE_DIRECTION;
    count = g_display_object_queue_count;
    g_display_object_queue[count++] = &marker->render;
    marker->render.flags = DISPLAY_OBJECT_ANIMATED;
    g_world_map_marker_state.marker.render.priority = 14;
    g_display_object_queue_count = count;
    g_world_map_marker_state.marker.render.anim_counter = 0;
    g_world_map_marker_state.marker.render.frame_index = 0;
    g_world_map_marker_state.marker.render.color.r = 0x80;
    g_world_map_marker_state.marker.render.color.g = 0x80;
    g_world_map_marker_state.marker.render.color.b = 0x80;
    appearance = script_variable_get(SCRIPT_VAR_RAMZA_APPEARANCE);
    g_world_map_marker_state.marker.render.palette = 0;
    if (appearance == RAMZA_APPEARANCE_CHAPTER_2_3) {
        g_world_map_marker_state.marker.render.palette = 2;
    }
    if (appearance == RAMZA_APPEARANCE_CHAPTER_4) {
        g_world_map_marker_state.marker.render.palette = 3;
    }
    marker->position = g_world_map_dots[marker->location_id].position;
    compute_scroll_origin(&g_world_map_marker_state.marker.position, &g_world_map_projection_view.origin);
    world_map_project_tiles();
    world_map_update_marker();
}

/* Apply pending direction and GTE projection updates to the player marker.
 *
 * The 32-bit direction value is the player marker's sequence: the facing octant picks
 * one of eight marker sequences from DISPLAY_OBJECT_ANIM_MARKER_FIRST, or from
 * DISPLAY_OBJECT_ANIM_MARKER_ALTERNATE_FIRST for the alternate set. The
 * marker's position is projected with RotTrans into its render position. */
void world_map_update_marker(void) {
    VECTOR output;
    s32 transform_flag;
    s32 angle_direction;
    s32 direction;
    s32 flags;

    flags = g_world_map_marker_state.flags;
    if (flags & WORLD_MAP_MARKER_UPDATE_DIRECTION) {
        angle_direction = ((g_world_map_marker_state.angle + 0x100) >> 9) & 7;
        direction = angle_direction + DISPLAY_OBJECT_ANIM_MARKER_FIRST;
        if (flags & WORLD_MAP_MARKER_ALTERNATE_DIRECTION_SET) {
            direction = angle_direction + DISPLAY_OBJECT_ANIM_MARKER_ALTERNATE_FIRST;
        }
        if (g_world_map_marker_state.marker.render.sequence != direction) {
            g_world_map_marker_state.marker.render.sequence = direction;
            g_world_map_marker_state.marker.render.anim_counter = 0;
            g_world_map_marker_state.marker.render.frame_index = 0;
        }
        g_world_map_marker_state.flags = flags ^ WORLD_MAP_MARKER_UPDATE_DIRECTION;
    }

    if (g_world_map_marker_state.flags & WORLD_MAP_MARKER_UPDATE_POSITION) {
        RotTrans(&g_world_map_marker_state.marker.position, &output, &transform_flag);
        g_world_map_marker_state.marker.render.position.x = output.vx;
        g_world_map_marker_state.marker.render.position.y = output.vy;
        g_world_map_marker_state.flags ^= WORLD_MAP_MARKER_UPDATE_POSITION;
    }
}
