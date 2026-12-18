#ifndef DEPLOY_H
#define DEPLOY_H

/* Deployment before a battle: BATTLE's side of it and ATTACK's placement screen. */

#include "fft/game/entd.h"
#include "fft/game/party_unit.h"
#include "psx/types.h"

/* deployment records */
/* Deployment records share the byte written by ATTACK and read by BATTLE. */
typedef struct unit_deployment_flags {
    u8 facing : 4;
    u8 off_field : 1;
    u8 _unused_00_bit5 : 2;
    u8 upper_level : 1;
} unit_deployment_flags_t;

typedef struct unit_deployment_coordinates {
    u8 party_id;
    u8 x;
    u8 y;
    unit_deployment_flags_t flags;
} unit_deployment_coordinates_t;
typedef char unit_deployment_coordinates_size_must_be_4[(sizeof(unit_deployment_coordinates_t) == 4) ? 1 : -1];

/* BATTLE's side */
/* The ENTD slots precede the five deployed-party slots in battle storage. */
enum { DEPLOY_UNIT_SLOT_FIRST = ENTD_UNITS_PER_ENCOUNTER, DEPLOY_UNIT_SLOT_COUNT = 5 };

extern s32 g_deploy_skipped;

/* Coordinates are ready, or deployment was skipped: releases map-init step 8.
 * The deployment thread can still be displaying its title and fading out. */
extern s32 g_deploy_finished;
extern unit_deployment_coordinates_t g_deploy_deployed_unit_map_coordinates[6];

s32 deploy_update_event(u32* ot, u32 buttons);
s32 deploy_submit_frame(u32* ordering_table);
s32 deploy_update_input(void);
void deploy_mark_finished(void);
void deploy_init_placed_units(void);
s32 deploy_init_units(unit_deployment_coordinates_t* formation, s32 unused_1);
void deploy_init_debug_red_team_units(unit_deployment_coordinates_t* formation, s32 unused_1);

/* Loads ATTACK.OUT with its scenario conditions and graphics and starts the deployment screen (returns 0), or
 * starts the thread that releases the deployment gate when skipped (returns 1).
 * The battle loop drives map loading in either case. */
s32 deploy_start(void);

/* Thread body: marks the deployment finished, for a battle that skips the deployment screen. */
void deploy_skip_thread(void);

/* squads and roster */
/* The roster id of a deployment tile or placement record that holds no unit
 * (g_deploy_roster_id_by_tile, g_deploy_roster_ids_by_squad and
 * unit_deployment_coordinates_t.party_id). */
enum { DEPLOY_ROSTER_ID_NONE = 0xff };

/* Each squad places its units on a 5-by-5 grid of tiles around its center. */
enum { DEPLOY_SQUAD_COUNT = 4, DEPLOY_GRID_SIZE = 5, DEPLOY_GRID_TILE_COUNT = DEPLOY_GRID_SIZE * DEPLOY_GRID_SIZE };

/* Twelve-byte deployment-area record. The roster-fieldability routine proves
 * the stride, unit limit and map id; the valid-deployment-tile accessors
 * establish the 5-by-5 bitmap. */
typedef struct deploy_squad {
    u32 valid_tile_bitmap; /* 0x00; 5-by-5 deployment mask */
    s8 center_x;           /* 0x04 */
    s8 center_y;           /* 0x05 */
    u8 upper_level;        /* 0x06 */
    u8 orientation_flags;  /* 0x07; original and rotated orientations */
    u8 unit_limit;         /* 0x08 */
    u8 map_id;             /* 0x09 */
    u16 placement_id;      /* 0x0a */
} deploy_squad_t;
typedef char deploy_squad_size_must_be_12[(sizeof(deploy_squad_t) == 12) ? 1 : -1];

extern deploy_squad_t* g_deploy_squad_data;
extern s32 g_deploy_current_squad;
extern s32 g_deploy_current_squad_id;
extern s32 g_deploy_tiles_only_mode;
extern u8 g_deploy_roster_id_by_tile[DEPLOY_GRID_SIZE][DEPLOY_GRID_SIZE];
extern u8 g_deploy_roster_ids_by_squad[DEPLOY_SQUAD_COUNT][DEPLOY_GRID_TILE_COUNT];
extern s32 g_deploy_slot_offsets[5];
extern s32 g_deploy_fieldable_unit_count;
extern u8 g_deploy_unit_fieldable[PARTY_ROSTER_SLOT_COUNT];
extern u8 g_deploy_roster_unit_deployable[PARTY_ROSTER_SLOT_COUNT];
extern s32 g_deploy_selected_roster_index;

/* Run ATTACK's deployment screen on the calling thread. */
void attack_deployment_entrypoint(void);
void deploy_init_roster(void);
void deploy_find_deployable_units(void);
s32 deploy_is_roster_unit_deployed(s32 roster_id);
s32 deploy_has_roster_unit_on_tiles(s32 roster_id);
unit_deployment_coordinates_t* deploy_get_coordinate_slots(void);

/* unit sprites */
extern u8 g_formation_sprite_tall_cell[];

void deploy_prepare_sprites(void);
void deploy_load_sprites(void);

/* deployment help */
void deploy_help_cursor_thread(void);
void deploy_build_help_strings(void);

#endif
