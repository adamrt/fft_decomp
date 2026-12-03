#ifndef MAP_H
#define MAP_H

/* The battle map: map ids, the terrain tiles and their lookups, the terrain tables, the selected tile, tile marks,
 * the map data commands, drawing, the loader, the title card and the event library's map routines. */

#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/types.h"

/* geometry */
/* Horizontal X/Z extent of one terrain tile in map geometry units. */
enum { MAP_TILE_SIZE = 28 };

/* Vertical map geometry units per whole terrain-height step. */
enum { MAP_HEIGHT_STEP = 12 };

/* Terrain storage has two fixed-size layers, independent of the map dimensions. */
enum {
    MAP_TERRAIN_LAYER_COUNT = 2,
    MAP_TILES_PER_LAYER = 256,
    MAP_TILE_COUNT = MAP_TERRAIN_LAYER_COUNT * MAP_TILES_PER_LAYER
};

/* Map x, terrain layer and map y, shared by unit placement and obstacle tests. */
typedef struct map_tile_coordinates {
    s16 x;     /* 0x00 */
    s16 layer; /* 0x02 */
    s16 y;     /* 0x04 */
} map_tile_coordinates_t;
typedef char map_tile_coordinates_size_must_be_6[sizeof(map_tile_coordinates_t) == 6 ? 1 : -1];

/* maps */
/* Battle map ids: SCRIPT_VAR_CURRENT_MAP and the index of
 * g_map_gns_lba. Each is named as its map name text spells it
 * (TEXT_ID_MAP_NAME_BASE + id - 1); a map whose name repeats an earlier one
 * ends in its id. The ten floors of the Deep Dungeon
 * (g_deep_dungeon_battles) have one-word names and take that prefix.
 * Maps 0, 116-119 and 125 have a file on the disc and no name; 120-124, 126
 * and 127 have neither. */
typedef enum map_id {
    MAP_ID_AT_MAIN_GATE_OF_IGROS_CASTLE = 1,
    MAP_ID_BACK_GATE_OF_LESALIA_CASTLE = 2,
    MAP_ID_HALL_OF_ST_MUROND_TEMPLE = 3,
    MAP_ID_OFFICE_OF_LESALIA_CASTLE = 4,
    MAP_ID_ROOF_OF_RIOVANES_CASTLE = 5,
    MAP_ID_AT_THE_GATE_OF_RIOVANES_CASTLE = 6,
    MAP_ID_INSIDE_OF_RIOVANES_CASTLE = 7,
    MAP_ID_RIOVANES_CASTLE = 8,
    MAP_ID_CITADEL_OF_IGROS_CASTLE = 9,
    MAP_ID_INSIDE_OF_IGROS_CASTLE = 10,
    MAP_ID_OFFICE_OF_IGROS_CASTLE = 11,
    MAP_ID_AT_THE_GATE_OF_LIONEL_CASTLE = 12,
    MAP_ID_INSIDE_OF_LIONEL_CASTLE = 13,
    MAP_ID_OFFICE_OF_LIONEL_CASTLE = 14,
    MAP_ID_AT_THE_GATE_OF_LIMBERRY_CASTLE = 15,
    MAP_ID_INSIDE_OF_LIMBERRY_CASTLE = 16,
    MAP_ID_UNDERGROUND_CEMETERY_OF_LIMBERRY_CASTLE = 17,
    MAP_ID_OFFICE_OF_LIMBERRY_CASTLE = 18,
    MAP_ID_AT_THE_GATE_OF_LIMBERRY_CASTLE_19 = 19,
    MAP_ID_INSIDE_OF_ZELTENNIA_CASTLE = 20,
    MAP_ID_ZELTENNIA_CASTLE = 21,
    MAP_ID_MAGIC_CITY_GARILAND = 22,
    MAP_ID_BEOULVE_RESIDENCE = 23,
    MAP_ID_MILITARY_ACADEMYS_AUDITORIUM = 24,
    MAP_ID_YARDOW_FORT_CITY = 25,
    MAP_ID_WEAPON_STORAGE_OF_YARDOW = 26,
    MAP_ID_GOLAND_COAL_CITY = 27,
    MAP_ID_COLLIERY_UNDERGROUND_FIRST_FLOOR = 28,
    MAP_ID_COLLIERY_UNDERGROUND_SECOND_FLOOR = 29,
    MAP_ID_COLLIERY_UNDERGROUND_THIRD_FLOOR = 30,
    MAP_ID_DORTER_TRADE_CITY = 31,
    MAP_ID_SLUMS_IN_DORTER = 32,
    MAP_ID_HOSPITAL_IN_SLUMS = 33,
    MAP_ID_CELLAR_OF_SAND_MOUSE = 34,
    MAP_ID_ZALAND_FORT_CITY = 35,
    MAP_ID_CHURCH_OUTSIDE_THE_TOWN = 36,
    MAP_ID_RUINS_OUTSIDE_ZALAND = 37,
    MAP_ID_GOUG_MACHINE_CITY = 38,
    MAP_ID_UNDERGROUND_PASSAGE_IN_GOLAND = 39,
    MAP_ID_SLUMS_IN_GOUG = 40,
    MAP_ID_BESRODIOS_HOUSE = 41,
    MAP_ID_WARJILIS_TRADE_CITY = 42,
    MAP_ID_PORT_OF_WARJILIS = 43,
    MAP_ID_BERVENIA_FREE_CITY = 44,
    MAP_ID_RUINS_OF_ZELTENNIA_CASTLES_CHURCH = 45,
    MAP_ID_CEMETERY_OF_HEAVENLY_KNIGHT_BALBANES = 46,
    MAP_ID_ZARGHIDAS_TRADE_CITY = 47,
    MAP_ID_SLUMS_OF_ZARGHIDAS = 48,
    MAP_ID_FORT_ZEAKDEN = 49,
    MAP_ID_ST_MUROND_TEMPLE = 50,
    MAP_ID_ST_MUROND_TEMPLE_51 = 51,
    MAP_ID_CHAPEL_OF_ST_MUROND_TEMPLE = 52,
    MAP_ID_ENTRANCE_TO_DEATH_CITY = 53,
    MAP_ID_LOST_SACRED_PRECINCTS = 54,
    MAP_ID_GRAVEYARD_OF_AIRSHIPS = 55,
    MAP_ID_ORBONNE_MONASTERY = 56,
    MAP_ID_UNDERGROUND_BOOK_STORAGE_FIRST_FLOOR = 57,
    MAP_ID_UNDERGROUND_BOOK_STORAGE_SECOND_FLOOR = 58,
    MAP_ID_UNDERGROUND_BOOK_STORAGE_THIRD_FLOOR = 59,
    MAP_ID_UNDERGROUND_BOOK_STORAGE_FOURTH_FLOOR = 60,
    MAP_ID_UNDERGROUND_BOOK_STORAGE_FIFTH_FLOOR = 61,
    MAP_ID_CHAPEL_OF_ORBONNE_MONASTERY = 62,
    MAP_ID_GOLGORAND_EXECUTION_SITE = 63,
    MAP_ID_IN_FRONT_OF_BETHLA_GARRISONS_SLUICE = 64,
    MAP_ID_GRANARY_OF_BETHLA_GARRISON = 65,
    MAP_ID_SOUTH_WALL_OF_BETHLA_GARRISON = 66,
    MAP_ID_NORTH_WALL_OF_BETHLA_GARRISON = 67,
    MAP_ID_BETHLA_GARRISON = 68,
    MAP_ID_MUROND_DEATH_CITY = 69,
    MAP_ID_NELVESKA_TEMPLE = 70,
    MAP_ID_DOLBODAR_SWAMP = 71,
    MAP_ID_FOVOHAM_PLAINS = 72,
    MAP_ID_INSIDE_OF_WINDMILL_SHED = 73,
    MAP_ID_SWEEGY_WOODS = 74,
    MAP_ID_BERVENIA_VOLCANO = 75,
    MAP_ID_ZEKLAUS_DESERT = 76,
    MAP_ID_LENALIA_PLATEAU = 77,
    MAP_ID_ZIGOLIS_SWAMP = 78,
    MAP_ID_YUGUO_WOODS = 79,
    MAP_ID_ARAGUAY_WOODS = 80,
    MAP_ID_GROG_HILL = 81,
    MAP_ID_BED_DESERT = 82,
    MAP_ID_ZIREKILE_FALLS = 83,
    MAP_ID_BARIAUS_HILL = 84,
    MAP_ID_MANDALIA_PLAINS = 85,
    MAP_ID_DOGUOLA_PASS = 86,
    MAP_ID_BARIAUS_VALLEY = 87,
    MAP_ID_FINATH_RIVER = 88,
    MAP_ID_POESKAS_LAKE = 89,
    MAP_ID_GERMINAS_PEAK = 90,
    MAP_ID_THIEVES_FORT = 91,
    MAP_ID_IGROS_BEOULVE_RESIDENCE = 92,
    MAP_ID_BROKE_DOWN_SHED_WOODEN_BUILDING = 93,
    MAP_ID_BROKE_DOWN_SHED_STONE_BUILDING = 94,
    MAP_ID_CHURCH = 95,
    MAP_ID_PUB = 96,
    MAP_ID_INSIDE_CASTLE_GATE_IN_LESALIA = 97,
    MAP_ID_OUTSIDE_CASTLE_GATE_IN_LESALIA = 98,
    MAP_ID_MAIN_STREET_OF_LESALIA = 99,
    MAP_ID_PUBLIC_CEMETARY = 100,
    MAP_ID_FOR_TUTORIAL_1 = 101,
    MAP_ID_FOR_TUTORIAL_2 = 102,
    MAP_ID_WINDMILL_SHED = 103,
    MAP_ID_A_ROOM_OF_BEOULVE_RESIDENCE = 104,
    MAP_ID_DEEP_DUNGEON_TERMINATE = 105,
    MAP_ID_DEEP_DUNGEON_DELTA = 106,
    MAP_ID_DEEP_DUNGEON_NOGIAS = 107,
    MAP_ID_DEEP_DUNGEON_VOYAGE = 108,
    MAP_ID_DEEP_DUNGEON_BRIDGE = 109,
    MAP_ID_DEEP_DUNGEON_VALKYRIES = 110,
    MAP_ID_DEEP_DUNGEON_MLAPAN = 111,
    MAP_ID_DEEP_DUNGEON_TIGER = 112,
    MAP_ID_DEEP_DUNGEON_HORROR = 113,
    MAP_ID_DEEP_DUNGEON_END = 114,
    MAP_ID_BANISHED_FORT = 115,
    MAP_ID_COUNT = 128
} map_id_e;

extern s32 g_map_id;

void map_stop_animations(void);
s32 map_stop_clut_cycles_and_weather_sfx(void);

/* terrain */
/* Low six bits of a terrain tile's first byte. */
typedef enum map_surface_type {
    MAP_SURFACE_NATURAL = 0x00,
    MAP_SURFACE_SAND = 0x01,
    MAP_SURFACE_STALACTITE = 0x02,
    MAP_SURFACE_GRASSLAND = 0x03,
    MAP_SURFACE_THICKET = 0x04,
    MAP_SURFACE_SNOW = 0x05,
    MAP_SURFACE_ROCKY_CLIFF = 0x06,
    MAP_SURFACE_GRAVEL = 0x07,
    MAP_SURFACE_WASTELAND = 0x08,
    MAP_SURFACE_SWAMP = 0x09,
    MAP_SURFACE_MARSH = 0x0a,
    MAP_SURFACE_POISONED_MARSH = 0x0b,
    MAP_SURFACE_LAVA_ROCKS = 0x0c,
    MAP_SURFACE_ICE = 0x0d,
    MAP_SURFACE_WATERWAY = 0x0e,
    MAP_SURFACE_RIVER = 0x0f,
    MAP_SURFACE_LAKE = 0x10,
    MAP_SURFACE_SEA = 0x11,
    MAP_SURFACE_LAVA = 0x12,
    MAP_SURFACE_ROAD = 0x13,
    MAP_SURFACE_WOODEN_FLOOR = 0x14,
    MAP_SURFACE_STONE_FLOOR = 0x15,
    MAP_SURFACE_ROOF = 0x16,
    MAP_SURFACE_STONE_WALL = 0x17,
    MAP_SURFACE_SKY = 0x18,
    MAP_SURFACE_DARKNESS = 0x19,
    MAP_SURFACE_SALT = 0x1a,
    MAP_SURFACE_BOOK = 0x1b,
    MAP_SURFACE_OBSTACLE = 0x1c,
    MAP_SURFACE_RUG = 0x1d,
    MAP_SURFACE_TREE = 0x1e,
    MAP_SURFACE_BOX = 0x1f,
    MAP_SURFACE_BRICK = 0x20,
    MAP_SURFACE_CHIMNEY = 0x21,
    MAP_SURFACE_MUD_WALL = 0x22,
    MAP_SURFACE_BRIDGE = 0x23,
    MAP_SURFACE_WATER_PLANT = 0x24,
    MAP_SURFACE_STAIRS = 0x25,
    MAP_SURFACE_FURNITURE = 0x26,
    MAP_SURFACE_IVY = 0x27,
    MAP_SURFACE_DECK = 0x28,
    MAP_SURFACE_MACHINE = 0x29,
    MAP_SURFACE_IRON_PLATE = 0x2a,
    MAP_SURFACE_MOSS = 0x2b,
    MAP_SURFACE_TOMBSTONE = 0x2c,
    MAP_SURFACE_WATERFALL = 0x2d,
    MAP_SURFACE_COFFIN = 0x2e,
    MAP_SURFACE_CROSS_SECTION = 0x3f
} map_surface_type_e;

enum { MAP_SURFACE_TYPE_COUNT = 64 }; /* the six bits of map_tile_surface_t.type */

typedef struct map_tile_surface {
    u8 type : 6;       /* map_surface_type_e */
    u8 depth_bias : 1; /* camera depth offset 5 instead of 1 for the cursor, units and shadows on this tile */
    u8 _unused_00_bit7 : 1;
} map_tile_surface_t;

/* Packed mark flags in terrain tile byte 0x05. */
enum { MAP_TILE_FLAG_MOVE_DESTINATION = 0x20, MAP_TILE_FLAG_ABILITY_RANGE = 0x40, MAP_TILE_FLAG_TARGETED = 0x80 };

/* Tile byte 0x05. Retail reads the depth as a bitfield: its zero test and
 * its value are separate loads (test_position_for_obstacle). */
typedef struct map_tile_marks {
    u8 ceiling_depth : 5;
    u8 move_destination : 1;
    u8 ability_range : 1;
    u8 targeted : 1;
} map_tile_marks_t;

/* Packed collision flags in terrain tile byte 0x06. */
enum {
    MAP_TILE_FLAG_BLOCKED = 0x01,
    MAP_TILE_FLAG_UNTARGETABLE = 0x02,
    MAP_TILE_COLLISION_MASK = MAP_TILE_FLAG_BLOCKED | MAP_TILE_FLAG_UNTARGETABLE,
    MAP_TILE_FLAG_CANNOT_STOP = 0x80
};

/* Terrain shading darkens the unit palette by 0, 4, 8 or 12 per channel. */
typedef enum map_tile_shading {
    MAP_TILE_SHADING_NORMAL = 0,
    MAP_TILE_SHADING_DARK = 1,
    MAP_TILE_SHADING_DARKER = 2,
    MAP_TILE_SHADING_DARKEST = 3
} map_tile_shading_e;

typedef struct map_tile_flags {
    u8 blocked : 1;
    u8 untargetable : 1;
    u8 shading : 2;
    /* Values 0-5 in the terrain files; map_get_tile_value returns it and a projectile
     * trace keeps the blocking tile's in g_projectile_obstacle_tile_bits. */
    u8 _unknown_00 : 3;
    u8 cannot_stop : 1; /* set by no terrain file */
} map_tile_flags_t;

enum { MAP_TILE_HALF_HEIGHT_MASK = 0x1f, MAP_TILE_DEPTH_VALUE_MASK = 0x07, MAP_TILE_DEPTH_SHIFT = 5 };

/* Tile byte 0x03: five-bit slope half-height and three-bit depth. Both
 * contribute to the height used by movement and targeting geometry. */
typedef struct map_tile_depth {
    u8 half_height : 5;
    u8 depth : 3;
} map_tile_depth_t;

/* map_tile_t.slope_type shapes. The byte holds the height of each side in two bits (east, west,
 * south and north from bit 0): 0 low, 1 sloping, 2 high. An edge rises towards the side it names;
 * a low corner has one raised corner and a high corner has one lowered corner opposite the one it names. */
typedef enum map_slope_type {
    MAP_SLOPE_LOW_CORNER_SOUTH_EAST = 0x11,
    MAP_SLOPE_LOW_CORNER_SOUTH_WEST = 0x14,
    MAP_SLOPE_EDGE_SOUTH = 0x25,
    MAP_SLOPE_LOW_CORNER_NORTH_EAST = 0x41,
    MAP_SLOPE_LOW_CORNER_NORTH_WEST = 0x44,
    MAP_SLOPE_EDGE_EAST = 0x52,
    MAP_SLOPE_EDGE_WEST = 0x58,
    MAP_SLOPE_HIGH_CORNER_SOUTH_EAST = 0x66,
    MAP_SLOPE_HIGH_CORNER_SOUTH_WEST = 0x69,
    MAP_SLOPE_EDGE_NORTH = 0x85,
    MAP_SLOPE_HIGH_CORNER_NORTH_EAST = 0x96,
    MAP_SLOPE_HIGH_CORNER_NORTH_WEST = 0x99
} map_slope_type_e;

/* Direction bits shared by the flat and steep nibbles of tile byte 0x07. */
typedef enum map_tile_camera_block_direction {
    MAP_TILE_CAMERA_BLOCK_NORTHWEST = 0x01,
    MAP_TILE_CAMERA_BLOCK_SOUTHWEST = 0x02,
    MAP_TILE_CAMERA_BLOCK_SOUTHEAST = 0x04,
    MAP_TILE_CAMERA_BLOCK_NORTHEAST = 0x08
} map_tile_camera_block_direction_e;

enum {
    MAP_TILE_CAMERA_BLOCK_DIRECTION_MASK = 0x0f,
    MAP_TILE_CAMERA_BLOCK_STEEP_SHIFT = 4,
    MAP_TILE_CAMERA_BLOCK_STEEP_MASK = 0xf0
};

/* Eight-byte terrain record: map_get_tile indexes
 * (layer * 256 + y * width + x) * 8. The SetTileHeight instruction
 * (SCRIPT_OPCODE_SET_TILE_HEIGHT) in script_execute_event modifies bytes 0, 2
 * and 6: it replaces the untargetable bit and clears the blocked bit. Its
 * bitfield accesses reproduce that handler's separate surface-byte reload and
 * flag-update order. */
typedef struct map_tile {
    map_tile_surface_t surface;               /* 0x00 */
    u8 _unread_01;                            /* 0x01; 0 in every terrain file; reached only by tile data selector 1 */
    u8 height;                                /* 0x02; tile height in whole units */
    map_tile_depth_t depth_half_height;       /* 0x03 */
    u8 slope_type;                            /* 0x04; map_slope_type_e: two bits per exit side */
    map_tile_marks_t ceiling_depth_and_marks; /* 0x05; ceiling depth and the transient map marks */
    map_tile_flags_t flags;
    /* 0x07; low nibble blocks camera directions at a flat pitch; high nibble
     * holds the same direction bits for a steep pitch. */
    u8 camera_block_masks;
} map_tile_t;
typedef char map_tile_size_must_be_8[(sizeof(map_tile_t) == 8) ? 1 : -1];

/* Selectors accepted by map_get_tile_value and map_set_tile_value.
 * Selector 14 is unsupported; setter selector 15 performs a separate operation
 * whose relationship to tile data is not established. No caller passes
 * selector 1 or 10. */
typedef enum map_tile_data_selector {
    MAP_TILE_DATA_SURFACE_TYPE = 0,
    MAP_TILE_DATA_UNKNOWN_01 = 1,
    MAP_TILE_DATA_HEIGHT = 2,
    MAP_TILE_DATA_HALF_HEIGHT = 3,
    MAP_TILE_DATA_DEPTH = 4,
    MAP_TILE_DATA_SLOPE_TYPE = 5,
    MAP_TILE_DATA_CEILING_DEPTH = 6,
    MAP_TILE_DATA_BLOCKED = 7,
    MAP_TILE_DATA_UNTARGETABLE = 8,
    MAP_TILE_DATA_SHADING = 9,
    MAP_TILE_DATA_UNKNOWN_FLAGS_4_6 = 10,
    MAP_TILE_DATA_FLAT_CAMERA_BLOCK_MASK = 11,
    MAP_TILE_DATA_MOVE_DESTINATION_MARK = 12,
    MAP_TILE_DATA_ABILITY_RANGE_MARK = 13
} map_tile_data_selector_e;

extern u8 g_map_terrain_width;
extern u8 g_map_terrain_depth;

/* Battle terrain: two layers of 256 records, indexed
 * (layer * 256 + y * width + x). Callers that walk it with raw byte offsets
 * cast to u8*; the record shape is map_tile_t. */
extern map_tile_t g_map_tile_data[MAP_TILE_COUNT];

map_tile_t* map_get_tile(s32 x, s32 y, u32 layer);
s32 map_get_tile_value(map_tile_data_selector_e field, s32 x, s32 y, s32 layer);
s32 map_set_tile_value(map_tile_data_selector_e field, s32 x, s32 y, s32 layer, s32 value);
s32 map_calculate_surface_height(const SVECTOR* coords, s32 layer);
void map_store_dimensions(SVECTOR* destination);

/* A typed terrain parameter loses the first retail byte-cursor increment. */
void map_copy_tile_data(u8* data);

/* terrain tables */
/* g_terrain_status_flags has one byte per map_surface_type_e; only
 * MAP_SURFACE_POISONED_MARSH has a bit. */
enum {
    TERRAIN_STATUS_FLAG_POISON = 0x80 /* status_prepare_terrain_poison poisons a unit standing there */
};

/* Rows of g_terrain_movement_cost_tables, chosen from the unit's movement
 * abilities by init_pathfind_work; each has one
 * cost per map_surface_type_e. */
typedef enum terrain_cost_table {
    TERRAIN_COST_TABLE_DEFAULT = 0,
    TERRAIN_COST_TABLE_FLY_TELEPORT = 1, /* every surface costs 1 */
    TERRAIN_COST_TABLE_FLOAT = 2,        /* every surface costs 1 */
    TERRAIN_COST_TABLE_WATER = 3,        /* Move in Water and Walk on Water */
    TERRAIN_COST_TABLE_UNDERWATER = 4,
    TERRAIN_COST_TABLE_LAVA = 5,
    TERRAIN_COST_TABLE_COUNT = 6
} terrain_cost_table_e;

/* Costs in those rows that are not a number of Move points. */
enum {
    TERRAIN_COST_WEATHER = 0,   /* replaced by get_weather_terrain_cost */
    TERRAIN_COST_BLOCKED = 0xff /* stays so under Any Ground */
};

/* Two bytes per map_surface_type_e; all 64 pairs are 25, 25. */
extern u8 g_terrain_tile_info_pairs[MAP_SURFACE_TYPE_COUNT][2];
extern u8 g_terrain_elemental_abilities[MAP_SURFACE_TYPE_COUNT];
extern u8 g_terrain_status_flags[MAP_SURFACE_TYPE_COUNT];
extern u8 g_terrain_movement_cost_tables[TERRAIN_COST_TABLE_COUNT][MAP_SURFACE_TYPE_COUNT];

/* selected tile */
/* Provisional 0xa-byte selected-tile record, filled by
 * store_selected_tile_data and copied whole by
 * unit_panel_copy_billboard_out. _unread_02/_unread_04 are the two bytes of
 * the per-surface-type main table g_terrain_tile_info_pairs, 25 and 25
 * for all 64 surface types; nothing reads them back. */
typedef struct map_selected_tile {
    s16 surface_type;   /* 0x00 */
    s16 _unread_02;     /* 0x02 */
    s16 _unread_04;     /* 0x04 */
    s16 display_height; /* 0x06: half height + height * 2 + depth * 2 */
    s16 depth;          /* 0x08 */
} map_selected_tile_t;
typedef char map_selected_tile_size_must_be_10[sizeof(map_selected_tile_t) == 10 ? 1 : -1];

extern map_selected_tile_t g_map_selected_tile_data;

void map_store_selected_tile(SVECTOR* destination);

/* tile marks */
/* map_set_tile_mark_colors modes and the g_map_tile_mark_modes states:
 * one layer per map tile mark (move destination, ability range, targeted). A SHOW or HIDE
 * request recolors the current render buffer; map_draw then does the
 * other buffer and leaves the layer SHOWN or NONE. */
typedef enum map_tile_mark_mode {
    MAP_TILE_MARK_NONE = 0, /* as a mode: restore every polygon and request the three HIDEs */
    MAP_TILE_MARK_SHOW_MOVE = 1,
    MAP_TILE_MARK_SHOW_RANGE = 2,
    MAP_TILE_MARK_HIDE_RANGE = 3,
    MAP_TILE_MARK_HIDE_MOVE = 5,
    MAP_TILE_MARK_SHOW_TARGETS = 7,
    MAP_TILE_MARK_HIDE_TARGETS = 8,
    MAP_TILE_MARK_MOVE_SHOWN = 10,
    MAP_TILE_MARK_RANGE_SHOWN = 11,
    MAP_TILE_MARK_TARGETS_SHOWN = 12
} map_tile_mark_mode_e;

/* Each tile mark layer's map_tile_mark_mode_e state. */
typedef struct map_tile_mark_layers {
    s16 move;    /* move destinations */
    s16 range;   /* ability range */
    s16 targets; /* targeted tiles */
} map_tile_mark_layers_t;
typedef char map_tile_mark_layers_size_must_be_6[(sizeof(map_tile_mark_layers_t) == 6) ? 1 : -1];

void map_set_tile_mark_colors(s32 mode, s32 unused);

/* map data commands */
/* Commands of map_dispatch_data_command, which switches on command
 * - 0x6a. This is its own id space: event Use3DObject (0x54) reaches command
 * 0x80. Names come from the case bodies. */
typedef enum map_data_command {
    MAP_DATA_COMMAND_DISABLE_TEXTURE_ANIMATION = 0x6a,
    MAP_DATA_COMMAND_RESTORE_TEXTURE_ANIMATION = 0x6b,
    MAP_DATA_COMMAND_DISABLE_ALL_TEXTURE_ANIMATIONS = 0x71,
    MAP_DATA_COMMAND_RESTORE_ALL_TEXTURE_ANIMATIONS = 0x72,
    MAP_DATA_COMMAND_DISABLE_OVERLAY_DITHER = 0x7a, /* SetDrawMode dtd 0 */
    MAP_DATA_COMMAND_ENABLE_OVERLAY_DITHER = 0x7b,  /* SetDrawMode dtd 1 */
    MAP_DATA_COMMAND_SET_3D_OBJECT_STATE = 0x80,
    MAP_DATA_COMMAND_GET_3D_OBJECT_STATE = 0x81,
    MAP_DATA_COMMAND_GET_TEXTURE_ANIMATION_ACTIVE = 0x82,
    MAP_DATA_COMMAND_START_TEXTURE_ANIMATION = 0x83,
    MAP_DATA_COMMAND_SPLIT_MESH_PARTS = 0x98,
    MAP_DATA_COMMAND_RELEASE_GNS_HOLD = 0x9a,
    MAP_DATA_COMMAND_SET_TEXTURE_ANIMATION_DURATION = 0x9d
} map_data_command_e;

s32 map_dispatch_data_command(map_data_command_e command, u32 index, s32 object_state, s32 flag);
s32 map_get_object_state(s32 part_index);
s32 map_set_object_state(s32 part_index, s32 state_row);
s32 map_texture_animation_is_active(s32 animation_index);
s32 map_start_texture_animation(s32 animation_index, s32 object_state);

/* drawing */
/* Commands of map_set_untextured_ot_mode: the ordering-table
 * handling of untextured map polygons while an effect draws. */
typedef enum map_effect_data_command {
    MAP_EFFECT_DATA_END = 0x87,
    MAP_EFFECT_DATA_BEGIN = 0x88
} map_effect_data_command_e;

void map_draw(MATRIX* camera_matrix);
s32 map_set_untextured_ot_mode(map_effect_data_command_e command);
void map_freeze(void);
void map_unfreeze(void);

/* loading */
/* Commands of map_update_load, read only while the GNS phase is idle. */
typedef enum map_load_command {
    MAP_LOAD_COMMAND_LOAD_GNS = 0x73, /* always read the GNS; no current caller issues this */
    MAP_LOAD_COMMAND_START = 0x75,
    MAP_LOAD_COMMAND_POLL = 0x76,       /* an unhandled command only advances the load */
    MAP_LOAD_COMMAND_START_HELD = 0x99, /* as START, but hold dispatch until MAP_DATA_COMMAND_RELEASE_GNS_HOLD */
    MAP_LOAD_COMMAND_POLL_HELD = 0x9c
} map_load_command_e;

/* Other returns are the GNS phase: 0 idle, 1 loading resources, 15 starting. */
enum { MAP_LOAD_RESULT_HELD = 0x9b };

/* The step map_update_init_sequence and map_update_deployment_init_sequence return when done. */
enum { MAP_INIT_STEP_DONE = 13 };

/* The four random-battle music tracks map initialization picks from. */
extern u8 g_map_random_battle_music_tracks[4];
extern s32 g_map_deep_dungeon_load_in_progress;

s32 map_update_load(s32 map_id, map_load_command_e command);
s32 map_start_load(void);
s32 map_poll_load(void);
s32 map_mesh_load_palette(s32 palette_mode);
s32 map_update_init_sequence(s32 map_id, s32 step);
s32 map_update_deployment_init_sequence(s32 map_id, s32 step, s32 deployment_running);

/* map title */
/* The title card of the battle map. The BATTLE and WORLD event interpreters
 * (script_execute_event) also load and show it. */
void map_load_title_graphic(void);

/* ATTACK's map-title thread, also used by its deployment screen. */
void attack_map_title_entrypoint(void);

/* event state */
/* Map-destruction handshake between the event interpreter and the frame loop. */
extern s16 g_map_destruction_wait_state;
extern u16 g_map_refresh_pending;

void map_wait_refresh(void);

/* mesh polygon queues */
/* Polygon position and normal records copied from the mesh geometry block.
 * Each XYZ vector occupies eight bytes. The first position's spare 16-bit
 * terrain tile has height level in bit 0, Z in bits 1-7 and X in bits 8-15;
 * 0xfffe marks a polygon without a terrain tile. */
enum { MAP_POLYGON_TILE_NONE = 0xfffe };

typedef struct map_mesh_triangle_positions {
    s16 x0, y0, z0;
    u16 terrain_tile;
    s16 x1, y1, z1;
    s16 polygon_flags;
    s16 x2, y2, z2;
    u16 _unused_16;
} map_mesh_triangle_positions_t;
typedef char map_mesh_triangle_positions_size_must_be_24[sizeof(map_mesh_triangle_positions_t) == 24 ? 1 : -1];

typedef struct map_mesh_quad_positions {
    s16 x0, y0, z0;
    u16 terrain_tile;
    s16 x1, y1, z1;
    s16 polygon_flags;
    s16 x2, y2, z2;
    u16 _unused_16;
    s16 x3, y3, z3;
    u16 _unused_1e;
} map_mesh_quad_positions_t;
typedef char map_mesh_quad_positions_size_must_be_32[sizeof(map_mesh_quad_positions_t) == 32 ? 1 : -1];

typedef struct map_mesh_triangle_normals {
    SVECTOR vertex[3];
} map_mesh_triangle_normals_t;
typedef char map_mesh_triangle_normals_size_must_be_24[sizeof(map_mesh_triangle_normals_t) == 24 ? 1 : -1];

typedef struct map_mesh_quad_normals {
    SVECTOR vertex[4];
} map_mesh_quad_normals_t;
typedef char map_mesh_quad_normals_size_must_be_32[sizeof(map_mesh_quad_normals_t) == 32 ? 1 : -1];

/* polygon_flags of the textured map polygons (GNS_RESOURCE_POLYGON_FLAGS).
 * The four map_queue_ routines skip a polygon whose hide bit for the
 * camera yaw is set. No mesh file sets bits 0, 1 or 14. */
enum {
    /* Working copy of LIT, the bit the queue routines test: the polygon's
     * colors come from its normals this frame. Cleared on a polygon a tile
     * mark tints. */
    MAP_POLYGON_FLAG_LIT_ACTIVE = 0x0001,
    /* Hidden while the yaw is in 45-degree band n: bit 2 + n, where
     * n = ((yaw - 1) & 0xe00) >> 9. Tested every frame. */
    MAP_POLYGON_FLAG_HIDDEN_IN_YAW_BAND_0 = 0x0004,
    /* Hidden while the camera rests on diagonal n: bit 10 + n, where
     * n = yaw >> 10. Tested only when (yaw + 0x200) & 0x3ff is 0. */
    MAP_POLYGON_FLAG_HIDDEN_AT_RESTING_YAW_0 = 0x0400,
    MAP_POLYGON_FLAG_HIDDEN_MASK = 0x3ffc,
    /* Lit from its normals each frame; a polygon without it keeps the flat
     * ambient color. */
    MAP_POLYGON_FLAG_LIT = 0x8000
};

/* The mesh part map.c is drawing: the queues read these instead of taking them as arguments. */
extern map_mesh_triangle_positions_t* g_map_part_textured_triangle_positions;
extern map_mesh_quad_positions_t* g_map_part_textured_quad_positions;
extern map_mesh_triangle_normals_t* g_map_part_textured_triangle_normals;
extern map_mesh_quad_normals_t* g_map_part_textured_quad_normals;
extern s32 g_map_part_textured_quad_count;
extern s32 g_map_part_textured_triangle_count;
extern s32 g_map_part_untextured_quad_count;
extern s32 g_map_part_untextured_triangle_count;
extern map_mesh_triangle_positions_t* g_map_part_untextured_triangle_positions;
extern map_mesh_quad_positions_t* g_map_part_untextured_quad_positions;

/* Hand-written GTE queues (src/battle/map/queue_*.s): each transforms one part's polygons
 * orthographically, skips hidden, off-screen, back-facing and out-of-depth ones, lights the lit
 * textured ones with NCT/NCS and links the prefilled packets into otag. The fourth argument is
 * overwritten before it is read. */
void map_queue_textured_quads(u32* otag, POLY_GT4* prims, s32 yaw, s32* unused_count);
void map_queue_textured_triangles(u32* otag, POLY_GT3* prims, s32 yaw, s32* unused_count);
void map_queue_untextured_quads(u32* otag, POLY_F4* prims, s32 yaw, s32* unused_count);
void map_queue_untextured_triangles(u32* otag, POLY_F3* prims, s32 yaw, s32* unused_count);

#endif
