/* Load ability effects and run their script instances, native callbacks and parent/child timelines. */

#include "fft/battle/action.h"
#include "fft/battle/camera.h"
#include "fft/battle/result.h"
#include "fft/battle/unit_view.h"
#include "fft/battle/weather.h"
#include "fft/effect/effect.h"
#include "fft/effect/effect_emitter_data.h"
#include "fft/effect/effect_file.h"
#include "fft/effect/effect_heap.h"
#include "fft/effect/effect_particle.h"
#include "fft/effect/effect_script.h"
#include "fft/effect/effect_secondary.h"
#include "fft/effect/effect_timeline.h"
#include "fft/game/ability.h"
#include "fft/gfx/animation.h"
#include "fft/gfx/gfx.h"
#include "fft/gfx/sprite.h"
#include "fft/map/map.h"
#include "fft/map/map_light.h"
#include "fft/map/map_palette.h"
#include "fft/map/map_unit.h"
#include "fft/sys/file.h"
#include "fft/sys/memory.h"
#include "fft/sys/music.h"
#include "fft/sys/suzuki.h"
#include "fft/sys/system.h"
#include "psx/gte_inline.h"
#include "psx/libgpu.h"
#include "psx/libgte.h"
#include "psx/types.h"

effect_context_t g_effect_context;
static u8* s_effect_frame_data_start;

/* g_effect_load_state: the steps of effect_update_file_load, which loads the ability's effect file
 * while its charge secondary effect plays. */
typedef enum playback_load_state {
    EFFECT_LOAD_START = 0,           /* start reading the file */
    EFFECT_LOAD_READING = 1,         /* wait for the read */
    EFFECT_LOAD_COUNTDOWN = 2,       /* wait out the 60 frames given to a charge secondary effect */
    EFFECT_LOAD_ENDING_SECONDARY = 3 /* wait for the charge secondary effect to end */
} playback_load_state_e;

/* What an opcode handler returns to run_script_instance. */
typedef enum effect_script_result {
    EFFECT_SCRIPT_RESULT_YIELD = 0,    /* stop for this frame */
    EFFECT_SCRIPT_RESULT_CONTINUE = 1, /* run the next instruction */
    EFFECT_SCRIPT_RESULT_ABORT = 2     /* the script has ended: free the record */
} effect_script_result_e;

/* pc is a signed byte offset into the shared, 16-bit-aligned script stream. */
static inline const effect_script_instruction_t* get_current_script_instruction(effect_record_t* record) {
    return (const effect_script_instruction_t*)(record->script + record->pc);
}

static inline u16 get_current_script_header(effect_record_t* record) {
    /* Loading the 16-bit value here preserves the retail base/offset register order. */
    return *(const u16*)(record->script + record->pc);
}

/* Loaded effect sections and their saved starting positions. */
extern struct suzuki_sound_resource* g_effect_sound_section_ptr;
extern s32 g_effect_sound_data_base;

/* Per-channel call counts. */
extern u8 g_effect_sound_call_counts[4];

extern effect_palette_section_t* g_effect_palette_ptr;
extern const u8* g_effect_script;
extern u8* g_effect_animation_sequences_start;
extern const effect_timing_curves_t* g_effect_timing_curves;

/* ID of the charge secondary effect started with the ability; zero for none. */
extern u8 g_effect_secondary_charge_id;

/* Secondary-animation id per charge animation set, indexed by the low 16 bits of the
 * caller's packed argument. */
extern u8 g_effect_secondary_by_charge_animation[ANIMATION_CHARGE_SET_COUNT];

/* Ability effect loading and playback. */
extern u32 g_heap_battle_end_address;

/* File ID (EFFECT/E###.BIN) of the requested effect. */
extern s16 g_effect_id;

/* Cleared when an ability effect is requested; nothing reads it. */
extern s32 g_effect_request_unread;

/* Disc extents for ability effects; sizes include the final sector.
 * Entry 0 deliberately uses the same file as Cure (entry 1). */
static file_extent_t s_disc_extents[EFFECT_FILE_ID_COUNT] = {
    { 61026, 45056 },
    { 61026, 45056 },
    { 61048, 47104 },
    { 61071, 47104 },
    { 61094, 94208 },
    { 61140, 55296 },
    { 61167, 55296 },
    { 61194, 55296 },
    { 61221, 47104 },
    { 61244, 49152 },
    { 61268, 49152 },
    { 61292, 45056 },
    { 61314, 47104 },
    { 61337, 47104 },
    { 61360, 47104 },
    { 61383, 96256 },
    { 61430, 30720 },
    { 61445, 36864 },
    { 61463, 49152 },
    { 61487, 53248 },
    { 61513, 47104 },
    { 61536, 53248 },
    { 61562, 47104 },
    { 61585, 83968 },
    { 61626, 47104 },
    { 61649, 51200 },
    { 61674, 51200 },
    { 61699, 86016 },
    { 61741, 49152 },
    { 61765, 45056 },
    { 61787, 45056 },
    { 61809, 47104 },
    { 61832, 47104 },
    { 61855, 90112 },
    { 61899, 47104 },
    { 61922, 90112 },
    { 61966, 47104 },
    { 71150, 0 },
    { 71150, 0 },
    { 61991, 47104 },
    { 62014, 24576 },
    { 62026, 53248 },
    { 71150, 0 },
    { 62053, 49152 },
    { 62077, 26624 },
    { 62090, 47104 },
    { 62113, 47104 },
    { 62136, 83968 },
    { 71150, 0 },
    { 62178, 45056 },
    { 62200, 45056 },
    { 62222, 45056 },
    { 62244, 47104 },
    { 62267, 47104 },
    { 62290, 45056 },
    { 62312, 45056 },
    { 62334, 45056 },
    { 62356, 45056 },
    { 62378, 47104 },
    { 62401, 47104 },
    { 62424, 30720 },
    { 62439, 47104 },
    { 62462, 47104 },
    { 62485, 47104 },
    { 71150, 0 },
    { 62509, 100352 },
    { 62558, 83968 },
    { 62599, 90112 },
    { 62643, 88064 },
    { 62686, 55296 },
    { 62713, 104448 },
    { 62764, 92160 },
    { 62809, 83968 },
    { 62850, 92160 },
    { 62895, 96256 },
    { 71150, 0 },
    { 62943, 90112 },
    { 62987, 102400 },
    { 63037, 83968 },
    { 63078, 94208 },
    { 63124, 94208 },
    { 63170, 45056 },
    { 63192, 45056 },
    { 63214, 45056 },
    { 63236, 45056 },
    { 63258, 45056 },
    { 63280, 45056 },
    { 63302, 45056 },
    { 63324, 53248 },
    { 63350, 53248 },
    { 63376, 53248 },
    { 63402, 53248 },
    { 63428, 53248 },
    { 63454, 55296 },
    { 63481, 55296 },
    { 63508, 45056 },
    { 63530, 45056 },
    { 63552, 45056 },
    { 63574, 49152 },
    { 63598, 45056 },
    { 63620, 45056 },
    { 63642, 45056 },
    { 63664, 45056 },
    { 63686, 45056 },
    { 63708, 45056 },
    { 63730, 45056 },
    { 63752, 45056 },
    { 63774, 45056 },
    { 63796, 45056 },
    { 63818, 45056 },
    { 63840, 45056 },
    { 63862, 47104 },
    { 63885, 47104 },
    { 63908, 47104 },
    { 63931, 47104 },
    { 63954, 47104 },
    { 63977, 47104 },
    { 64000, 47104 },
    { 64023, 47104 },
    { 64046, 47104 },
    { 64069, 47104 },
    { 64092, 47104 },
    { 64115, 45056 },
    { 64137, 47104 },
    { 64160, 47104 },
    { 64183, 47104 },
    { 64206, 47104 },
    { 64229, 45056 },
    { 64251, 47104 },
    { 64274, 47104 },
    { 64297, 45056 },
    { 64319, 45056 },
    { 64341, 45056 },
    { 64363, 47104 },
    { 64386, 61440 },
    { 64416, 47104 },
    { 64439, 49152 },
    { 64463, 49152 },
    { 64487, 53248 },
    { 64513, 49152 },
    { 64537, 49152 },
    { 64561, 47104 },
    { 64584, 86016 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 64637, 28672 },
    { 71150, 0 },
    { 64652, 45056 },
    { 64674, 47104 },
    { 64697, 47104 },
    { 64720, 45056 },
    { 64742, 51200 },
    { 64767, 53248 },
    { 71150, 0 },
    { 64794, 55296 },
    { 64821, 51200 },
    { 64846, 47104 },
    { 64869, 51200 },
    { 64894, 51200 },
    { 64919, 49152 },
    { 64943, 49152 },
    { 64967, 49152 },
    { 64991, 49152 },
    { 65015, 47104 },
    { 65038, 49152 },
    { 65062, 96256 },
    { 65109, 30720 },
    { 65124, 88064 },
    { 65167, 47104 },
    { 65190, 47104 },
    { 65213, 47104 },
    { 65236, 47104 },
    { 65259, 47104 },
    { 65282, 47104 },
    { 65305, 47104 },
    { 65328, 47104 },
    { 65351, 47104 },
    { 65374, 47104 },
    { 65397, 47104 },
    { 65420, 47104 },
    { 65443, 45056 },
    { 65465, 45056 },
    { 65487, 45056 },
    { 65509, 49152 },
    { 65533, 51200 },
    { 65558, 45056 },
    { 65580, 45056 },
    { 65602, 45056 },
    { 65624, 45056 },
    { 65646, 45056 },
    { 65668, 45056 },
    { 65690, 45056 },
    { 65712, 45056 },
    { 65734, 45056 },
    { 65756, 45056 },
    { 65778, 49152 },
    { 65802, 49152 },
    { 65826, 49152 },
    { 71150, 0 },
    { 65851, 49152 },
    { 71150, 0 },
    { 65876, 30720 },
    { 65891, 45056 },
    { 65913, 47104 },
    { 65936, 47104 },
    { 65959, 47104 },
    { 65982, 45056 },
    { 66004, 45056 },
    { 66026, 45056 },
    { 66048, 45056 },
    { 66070, 45056 },
    { 66092, 45056 },
    { 66114, 45056 },
    { 66136, 45056 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 66224, 45056 },
    { 71150, 0 },
    { 66247, 81920 },
    { 66287, 88064 },
    { 66330, 88064 },
    { 66373, 49152 },
    { 66397, 49152 },
    { 66421, 86016 },
    { 66463, 45056 },
    { 66485, 88064 },
    { 66528, 83968 },
    { 66569, 30720 },
    { 66584, 30720 },
    { 66599, 83968 },
    { 66640, 90112 },
    { 66684, 94208 },
    { 66730, 106496 },
    { 66782, 45056 },
    { 66804, 88064 },
    { 66847, 55296 },
    { 66874, 88064 },
    { 66917, 53248 },
    { 66943, 59392 },
    { 66972, 53248 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 67003, 53248 },
    { 67029, 65536 },
    { 67061, 53248 },
    { 67087, 94208 },
    { 67133, 94208 },
    { 67179, 45056 },
    { 67201, 47104 },
    { 67224, 47104 },
    { 67247, 47104 },
    { 67270, 47104 },
    { 67293, 45056 },
    { 67315, 47104 },
    { 67338, 47104 },
    { 67361, 47104 },
    { 67384, 45056 },
    { 67406, 47104 },
    { 67429, 45056 },
    { 67451, 47104 },
    { 67474, 49152 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 67512, 81920 },
    { 67552, 81920 },
    { 67592, 81920 },
    { 67632, 83968 },
    { 67673, 83968 },
    { 67714, 81920 },
    { 67754, 81920 },
    { 67794, 81920 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 67844, 47104 },
    { 67867, 30720 },
    { 67882, 28672 },
    { 67896, 30720 },
    { 67911, 47104 },
    { 67934, 47104 },
    { 67957, 47104 },
    { 67980, 47104 },
    { 68003, 49152 },
    { 71150, 0 },
    { 68028, 28672 },
    { 68042, 45056 },
    { 68064, 45056 },
    { 68086, 47104 },
    { 68109, 45056 },
    { 68131, 28672 },
    { 68145, 28672 },
    { 68159, 28672 },
    { 68173, 30720 },
    { 68188, 30720 },
    { 68203, 28672 },
    { 68217, 30720 },
    { 68232, 30720 },
    { 68247, 30720 },
    { 68262, 28672 },
    { 68276, 30720 },
    { 68291, 28672 },
    { 68305, 32768 },
    { 68321, 28672 },
    { 68335, 28672 },
    { 68349, 36864 },
    { 68367, 28672 },
    { 68381, 34816 },
    { 68398, 30720 },
    { 68413, 47104 },
    { 68436, 34816 },
    { 68453, 30720 },
    { 68468, 30720 },
    { 68483, 32768 },
    { 68499, 32768 },
    { 68515, 30720 },
    { 68530, 28672 },
    { 68544, 30720 },
    { 68559, 30720 },
    { 68574, 30720 },
    { 68589, 28672 },
    { 68603, 32768 },
    { 68619, 30720 },
    { 68634, 47104 },
    { 68657, 55296 },
    { 68684, 20480 },
    { 68694, 28672 },
    { 68708, 28672 },
    { 68722, 30720 },
    { 68737, 28672 },
    { 68751, 30720 },
    { 68766, 28672 },
    { 68780, 30720 },
    { 68795, 28672 },
    { 68809, 49152 },
    { 68833, 47104 },
    { 68856, 47104 },
    { 68879, 47104 },
    { 68902, 47104 },
    { 68925, 47104 },
    { 68948, 61440 },
    { 68978, 49152 },
    { 69002, 61440 },
    { 69032, 28672 },
    { 69046, 28672 },
    { 69060, 36864 },
    { 69078, 30720 },
    { 69093, 28672 },
    { 69107, 28672 },
    { 69121, 30720 },
    { 69136, 38912 },
    { 69155, 38912 },
    { 69174, 49152 },
    { 69198, 98304 },
    { 69246, 86016 },
    { 69288, 28672 },
    { 69302, 28672 },
    { 69316, 30720 },
    { 69331, 30720 },
    { 69346, 30720 },
    { 69361, 28672 },
    { 69375, 30720 },
    { 69390, 47104 },
    { 69413, 30720 },
    { 69428, 36864 },
    { 69446, 81920 },
    { 69486, 83968 },
    { 69527, 47104 },
    { 69550, 30720 },
    { 69565, 83968 },
    { 69606, 49152 },
    { 69630, 55296 },
    { 69657, 92160 },
    { 69702, 83968 },
    { 69743, 83968 },
    { 69784, 83968 },
    { 69825, 30720 },
    { 69840, 94208 },
    { 69886, 67584 },
    { 69919, 47104 },
    { 69942, 51200 },
    { 69967, 57344 },
    { 69995, 45056 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 70053, 61440 },
    { 70083, 63488 },
    { 70114, 63488 },
    { 70145, 69632 },
    { 70179, 61440 },
    { 70209, 51200 },
    { 70234, 53248 },
    { 70260, 49152 },
    { 70284, 51200 },
    { 70309, 45056 },
    { 70331, 51200 },
    { 70356, 71680 },
    { 70391, 71680 },
    { 70426, 71680 },
    { 70461, 61440 },
    { 70491, 71680 },
    { 70526, 71680 },
    { 70561, 53248 },
    { 70587, 55296 },
    { 70614, 53248 },
    { 70640, 47104 },
    { 70663, 53248 },
    { 70689, 55296 },
    { 70716, 53248 },
    { 70742, 63488 },
    { 70773, 61440 },
    { 70803, 61440 },
    { 70833, 63488 },
    { 70864, 63488 },
    { 70895, 49152 },
    { 70919, 61440 },
    { 70949, 32768 },
    { 70965, 32768 },
    { 70981, 51200 },
    { 71006, 49152 },
    { 71030, 63488 },
    { 71061, 47104 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71150, 0 },
    { 71106, 45056 },
    { 71128, 45056 },
    { 71150, 0 },
};
static s32 s_effect_playback_phase = 0; /* effect_playback_phase_e */

/* Four zero bytes nothing references. */
static s32 s_unknown_801b63ec = 0;

/* The effect file (EFFECT/E###.BIN) of each action and reaction ability, then of each of the 37 event effects at
 * ABILITY_ID_SUPPORT_FIRST + (id - ABILITY_ID_COUNT); -1 for none. Item abilities carry EFFECT_ABILITY_FLAG_ITEM. */
// clang-format off
static s16 s_ability_effect_files[ABILITY_ID_SUPPORT_FIRST + 37] = {
    [0]                                               = 0,
    [ABILITY_ID_WHITE_MAGIC_CURE]                     = 1,
    [ABILITY_ID_WHITE_MAGIC_CURE_2]                   = 2,
    [ABILITY_ID_WHITE_MAGIC_CURE_3]                   = 3,
    [ABILITY_ID_WHITE_MAGIC_CURE_4]                   = 4,
    [ABILITY_ID_WHITE_MAGIC_RAISE]                    = 5,
    [ABILITY_ID_WHITE_MAGIC_RAISE_2]                  = 6,
    [ABILITY_ID_WHITE_MAGIC_RERAISE]                  = 7,
    [ABILITY_ID_WHITE_MAGIC_REGEN]                    = 8,
    [ABILITY_ID_WHITE_MAGIC_PROTECT]                  = 9,
    [ABILITY_ID_WHITE_MAGIC_PROTECT_2]                = 10,
    [ABILITY_ID_WHITE_MAGIC_SHELL]                    = 11,
    [ABILITY_ID_WHITE_MAGIC_SHELL_2]                  = 12,
    [ABILITY_ID_WHITE_MAGIC_WALL]                     = 13,
    [ABILITY_ID_WHITE_MAGIC_ESUNA]                    = 14,
    [ABILITY_ID_WHITE_MAGIC_HOLY]                     = 15,
    [ABILITY_ID_BLACK_MAGIC_FIRE]                     = 16,
    [ABILITY_ID_BLACK_MAGIC_FIRE_2]                   = 17,
    [ABILITY_ID_BLACK_MAGIC_FIRE_3]                   = 18,
    [ABILITY_ID_BLACK_MAGIC_FIRE_4]                   = 19,
    [ABILITY_ID_BLACK_MAGIC_BOLT]                     = 20,
    [ABILITY_ID_BLACK_MAGIC_BOLT_2]                   = 21,
    [ABILITY_ID_BLACK_MAGIC_BOLT_3]                   = 22,
    [ABILITY_ID_BLACK_MAGIC_BOLT_4]                   = 23,
    [ABILITY_ID_BLACK_MAGIC_ICE]                      = 24,
    [ABILITY_ID_BLACK_MAGIC_ICE_2]                    = 25,
    [ABILITY_ID_BLACK_MAGIC_ICE_3]                    = 26,
    [ABILITY_ID_BLACK_MAGIC_ICE_4]                    = 27,
    [ABILITY_ID_BLACK_MAGIC_POISON]                   = 28,
    [ABILITY_ID_BLACK_MAGIC_FROG]                     = 29,
    [ABILITY_ID_BLACK_MAGIC_DEATH]                    = 30,
    [ABILITY_ID_BLACK_MAGIC_FLARE]                    = 31,
    [ABILITY_ID_TIME_MAGIC_HASTE]                     = 32,
    [ABILITY_ID_TIME_MAGIC_HASTE_2]                   = 33,
    [ABILITY_ID_TIME_MAGIC_SLOW]                      = 34,
    [ABILITY_ID_TIME_MAGIC_SLOW_2]                    = 35,
    [ABILITY_ID_TIME_MAGIC_STOP]                      = 36,
    [ABILITY_ID_TIME_MAGIC_DONT_MOVE]                 = 39,
    [ABILITY_ID_TIME_MAGIC_FLOAT]                     = 40,
    [ABILITY_ID_TIME_MAGIC_REFLECT]                   = 41,
    [ABILITY_ID_ALTIMA_ARCH_ANGEL_TELEPORT_ARRIVAL]   = 43,
    [ABILITY_ID_TIME_MAGIC_QUICK]                     = 44,
    [ABILITY_ID_TIME_MAGIC_DEMI]                      = 45,
    [ABILITY_ID_TIME_MAGIC_DEMI_2]                    = 46,
    [ABILITY_ID_TIME_MAGIC_METEOR]                    = 47,
    [45]                                              = 287,
    [ABILITY_ID_YIN_YANG_MAGIC_BLIND]                 = 288,
    [ABILITY_ID_YIN_YANG_MAGIC_SPELL_ABSORB]          = 289,
    [ABILITY_ID_YIN_YANG_MAGIC_LIFE_DRAIN]            = 290,
    [ABILITY_ID_YIN_YANG_MAGIC_PRAY_FAITH]            = 291,
    [ABILITY_ID_YIN_YANG_MAGIC_DOUBT_FAITH]           = 292,
    [ABILITY_ID_YIN_YANG_MAGIC_ZOMBIE]                = 293,
    [ABILITY_ID_YIN_YANG_MAGIC_SILENCE_SONG]          = 294,
    [ABILITY_ID_YIN_YANG_MAGIC_BLIND_RAGE]            = 295,
    [ABILITY_ID_YIN_YANG_MAGIC_FOXBIRD]               = 396,
    [ABILITY_ID_YIN_YANG_MAGIC_CONFUSION_SONG]        = 397,
    [ABILITY_ID_YIN_YANG_MAGIC_DISPEL_MAGIC]          = 400,
    [ABILITY_ID_YIN_YANG_MAGIC_PARALYZE]              = 404,
    [ABILITY_ID_YIN_YANG_MAGIC_SLEEP]                 = 405,
    [ABILITY_ID_YIN_YANG_MAGIC_PETRIFY]               = 406,
    [ABILITY_ID_SUMMON_MAGIC_MOOGLE]                  = 63,
    [ABILITY_ID_SUMMON_MAGIC_SHIVA]                   = 65,
    [ABILITY_ID_SUMMON_MAGIC_RAMUH]                   = 66,
    [ABILITY_ID_SUMMON_MAGIC_IFRIT]                   = 67,
    [ABILITY_ID_SUMMON_MAGIC_TITAN]                   = 68,
    [ABILITY_ID_SUMMON_MAGIC_GOLEM]                   = 69,
    [ABILITY_ID_SUMMON_MAGIC_CARBUNKLE]               = 70,
    [ABILITY_ID_SUMMON_MAGIC_BAHAMUT]                 = 71,
    [ABILITY_ID_SUMMON_MAGIC_ODIN]                    = 72,
    [ABILITY_ID_SUMMON_MAGIC_LEVIATHAN]               = 73,
    [ABILITY_ID_SUMMON_MAGIC_SALAMANDER]              = 74,
    [ABILITY_ID_SUMMON_MAGIC_SILF]                    = 76,
    [ABILITY_ID_SUMMON_MAGIC_FAIRY]                   = 77,
    [ABILITY_ID_SUMMON_MAGIC_LICH]                    = 78,
    [ABILITY_ID_SUMMON_MAGIC_CYCLOPS]                 = 79,
    [ABILITY_ID_SUMMON_MAGIC_ZODIAC]                  = 80,
    [ABILITY_ID_DRAW_OUT_ASURA]                       = 133,
    [ABILITY_ID_DRAW_OUT_KOUTETSU]                    = 134,
    [ABILITY_ID_DRAW_OUT_BIZEN_BOAT]                  = 135,
    [ABILITY_ID_DRAW_OUT_MURASAME]                    = 136,
    [ABILITY_ID_DRAW_OUT_HEAVENS_CLOUD]               = 137,
    [ABILITY_ID_DRAW_OUT_KIYOMORI]                    = 138,
    [ABILITY_ID_DRAW_OUT_MURAMASA]                    = 139,
    [ABILITY_ID_DRAW_OUT_KIKUICHIMOJI]                = 140,
    [ABILITY_ID_DRAW_OUT_MASAMUNE]                    = 141,
    [ABILITY_ID_DRAW_OUT_CHIRIJIRADEN]                = 142,
    [ABILITY_ID_SONG_ANGEL_SONG]                      = 81,
    [ABILITY_ID_SONG_LIFE_SONG]                       = 82,
    [ABILITY_ID_SONG_CHEER_SONG]                      = 83,
    [ABILITY_ID_SONG_BATTLE_SONG]                     = 84,
    [ABILITY_ID_SONG_MAGIC_SONG]                      = 85,
    [ABILITY_ID_SONG_NAMELESS_SONG]                   = 86,
    [ABILITY_ID_SONG_LAST_SONG]                       = 87,
    [ABILITY_ID_DANCE_WITCH_HUNT]                     = 88,
    [ABILITY_ID_DANCE_WIZNAIBUS]                      = 89,
    [ABILITY_ID_DANCE_SLOW_DANCE]                     = 90,
    [ABILITY_ID_DANCE_POLKA_POLKA]                    = 91,
    [ABILITY_ID_DANCE_DISILLUSION]                    = 92,
    [ABILITY_ID_DANCE_NAMELESS_DANCE]                 = 93,
    [ABILITY_ID_DANCE_LAST_DANCE]                     = 94,
    [ABILITY_ID_PUNCH_ART_SPIN_FIST]                  = 95,
    [ABILITY_ID_PUNCH_ART_REPEATING_FIST]             = 96,
    [ABILITY_ID_PUNCH_ART_WAVE_FIST]                  = 97,
    [ABILITY_ID_PUNCH_ART_EARTH_SLASH]                = 98,
    [ABILITY_ID_PUNCH_ART_SECRET_FIST]                = 99,
    [ABILITY_ID_PUNCH_ART_STIGMA_MAGIC]               = 100,
    [ABILITY_ID_PUNCH_ART_CHAKRA]                     = 101,
    [ABILITY_ID_PUNCH_ART_REVIVE]                     = 102,
    [ABILITY_ID_STEAL_GIL_TAKING]                     = 103,
    [ABILITY_ID_STEAL_HEART]                          = 104,
    [ABILITY_ID_STEAL_HELMET]                         = 105,
    [ABILITY_ID_STEAL_ARMOR]                          = 106,
    [ABILITY_ID_STEAL_SHIELD]                         = 107,
    [ABILITY_ID_STEAL_WEAPON]                         = 108,
    [ABILITY_ID_STEAL_ACCESSORY]                      = 109,
    [ABILITY_ID_STEAL_EXP]                            = 110,
    [ABILITY_ID_TALK_INVITATION]                      = 111,
    [ABILITY_ID_TALK_PERSUADE]                        = 112,
    [ABILITY_ID_TALK_PRAISE]                          = 113,
    [ABILITY_ID_TALK_THREATEN]                        = 114,
    [ABILITY_ID_TALK_PREACH]                          = 115,
    [ABILITY_ID_TALK_SOLUTION]                        = 116,
    [ABILITY_ID_TALK_DEATH_SENTENCE]                  = 117,
    [ABILITY_ID_TALK_NEGOTIATE]                       = 118,
    [ABILITY_ID_TALK_INSULT]                          = 119,
    [ABILITY_ID_TALK_MIMIC_DARAVON]                   = 120,
    [ABILITY_ID_ELEMENTAL_PITFALL]                    = 121,
    [ABILITY_ID_ELEMENTAL_WATER_BALL]                 = 122,
    [ABILITY_ID_ELEMENTAL_HELL_IVY]                   = 123,
    [ABILITY_ID_ELEMENTAL_CARVE_MODEL]                = 124,
    [ABILITY_ID_ELEMENTAL_LOCAL_QUAKE]                = 125,
    [ABILITY_ID_ELEMENTAL_KAMAITACHI]                 = 126,
    [ABILITY_ID_ELEMENTAL_DEMON_FIRE]                 = 127,
    [ABILITY_ID_ELEMENTAL_QUICKSAND]                  = 128,
    [ABILITY_ID_ELEMENTAL_SAND_STORM]                 = 129,
    [ABILITY_ID_ELEMENTAL_BLIZZARD]                   = 130,
    [ABILITY_ID_ELEMENTAL_GUSTY_WIND]                 = 131,
    [ABILITY_ID_ELEMENTAL_LAVA_BALL]                  = 132,
    [ABILITY_ID_BATTLE_SKILL_HEAD_BREAK]              = -1,
    [ABILITY_ID_BATTLE_SKILL_ARMOR_BREAK]             = -1,
    [ABILITY_ID_BATTLE_SKILL_SHIELD_BREAK]            = -1,
    [ABILITY_ID_BATTLE_SKILL_WEAPON_BREAK]            = -1,
    [ABILITY_ID_BATTLE_SKILL_MAGIC_BREAK]             = -1,
    [ABILITY_ID_BATTLE_SKILL_SPEED_BREAK]             = -1,
    [ABILITY_ID_BATTLE_SKILL_POWER_BREAK]             = -1,
    [ABILITY_ID_BATTLE_SKILL_MIND_BREAK]              = -1,
    [ABILITY_ID_BASIC_SKILL_ACCUMULATE]               = -1,
    [ABILITY_ID_BASIC_SKILL_DASH]                     = 154,
    [ABILITY_ID_BASIC_SKILL_THROW_STONE]              = -1,
    [ABILITY_ID_BASIC_SKILL_HEAL]                     = 156,
    [ABILITY_ID_GUTS_YELL]                            = 157,
    [ABILITY_ID_GUTS_CHEER_UP]                        = 158,
    [ABILITY_ID_GUTS_WISH]                            = 161,
    [ABILITY_ID_GUTS_SCREAM]                          = 159,
    [ABILITY_ID_GUTS_ULTIMA]                          = 160,
    [ABILITY_ID_HOLY_SWORD_STASIS_SWORD]              = 163,
    [ABILITY_ID_HOLY_SWORD_SPLIT_PUNCH]               = 164,
    [ABILITY_ID_HOLY_SWORD_CRUSH_PUNCH]               = 165,
    [ABILITY_ID_HOLY_SWORD_LIGHTNING_STAB]            = 166,
    [ABILITY_ID_HOLY_SWORD_HOLY_EXPLOSION]            = 167,
    [ABILITY_ID_MIGHTY_SWORD_SHELLBUST_STAB]          = 168,
    [ABILITY_ID_MIGHTY_SWORD_BLASTAR_PUNCH]           = 169,
    [ABILITY_ID_MIGHTY_SWORD_HELLCRY_PUNCH]           = 170,
    [ABILITY_ID_MIGHTY_SWORD_ICEWOLF_BITE]            = 171,
    [ABILITY_ID_DARK_SWORD]                           = 172,
    [ABILITY_ID_DARK_SWORD_NIGHT_SWORD]               = 173,
    [ABILITY_ID_ALL_MAGIC_DARK_HOLY]                  = 174,
    [ABILITY_ID_HOLY_MAGIC_DEATHSPELL_2]              = 175,
    [ABILITY_ID_STARRY_HEAVEN_GALAXY_STOP]            = 176,
    [ABILITY_ID_TRUTH_HEAVEN_THUNDER]                 = 177,
    [ABILITY_ID_TRUTH_ASURA]                          = 178,
    [ABILITY_ID_TRUTH_DIAMOND_SWORD]                  = 179,
    [ABILITY_ID_TRUTH_HYDRAGON_PIT]                   = 180,
    [ABILITY_ID_TRUTH_SPACE_STORAGE]                  = 181,
    [ABILITY_ID_TRUTH_SKY_DEMON]                      = 182,
    [ABILITY_ID_UN_TRUTH_HEAVEN_BOLTBACK]             = 183,
    [ABILITY_ID_UN_TRUTH_ASURA_BACK]                  = 184,
    [ABILITY_ID_UN_TRUTH_DIAMOND_SWORD_BACK]          = 185,
    [ABILITY_ID_UN_TRUTH_DRAGON_PIT_BACK]             = 186,
    [ABILITY_ID_UN_TRUTH_SPACE_STORAGE_BACK]          = 187,
    [ABILITY_ID_UN_TRUTH_SKY_DEMON_BACK]              = 188,
    [ABILITY_ID_USE_HAND_SEAL]                        = 189,
    [ABILITY_ID_USE_HAND_SHADOW_STITCH]               = 190,
    [ABILITY_ID_USE_HAND_STOP_BRACELET]               = 191,
    [ABILITY_ID_ALTIMA_HOLY_ANGEL_TELEPORT_ARRIVAL]   = 192,
    [ABILITY_ID_BYBLOS_SHOCK]                         = 193,
    [ABILITY_ID_BYBLOS_DIFFERENCE]                    = 194,
    [ABILITY_ID_FEAR_SEAL]                            = 195,
    [ABILITY_ID_FEAR_CHICKEN_RACE]                    = 196,
    [ABILITY_ID_HOLD_TIGHT]                           = 197,
    [ABILITY_ID_FEAR_DARKNESS]                        = 198,
    [ABILITY_ID_FEAR_LOSE_VOICE]                      = 199,
    [ABILITY_ID_FEAR_LOSS]                            = 200,
    [ABILITY_ID_FEAR_SPELL]                           = 201,
    [ABILITY_ID_FEAR_NIGHTMARE]                       = 202,
    [ABILITY_ID_FEAR_DEATH_COLD]                      = 203,
    [ABILITY_ID_DESTROY_SWORD_MAGIC_RUIN]             = 204,
    [ABILITY_ID_DESTROY_SWORD_SPEED_RUIN]             = 205,
    [ABILITY_ID_DESTROY_SWORD_POWER_RUIN]             = 206,
    [ABILITY_ID_DESTROY_SWORD_MIND_RUIN]              = 208,
    [ABILITY_ID_BLOOD_SUCK]                           = 210,
    [ABILITY_ID_USE_HAND_ALLURE]                      = 211,
    [ABILITY_ID_IMPURE_BIO_DARKNESS]                  = 212,
    [ABILITY_ID_IMPURE_BIO_POISON]                    = 213,
    [ABILITY_ID_IMPURE_BIO_OIL]                       = 214,
    [ABILITY_ID_IMPURE_BIO_2_FROG]                    = 215,
    [ABILITY_ID_IMPURE_BIO_2_SLOW]                    = 216,
    [ABILITY_ID_IMPURE_BIO_2_SILENCE]                 = 217,
    [ABILITY_ID_IMPURE_BIO_2_PETRIFY]                 = 218,
    [ABILITY_ID_IMPURE_BIO_3_UNDEAD]                  = 219,
    [ABILITY_ID_ALL_MAGIC_BIO_3_DEAD]                 = 220,
    [ABILITY_ID_IMPURE_BIO_3_PETRIFY]                 = 221,
    [ABILITY_ID_HOLY_MAGIC_MBARRIER]                  = 222,
    [ABILITY_ID_SNIPE_LEG_AIM]                        = -1,
    [ABILITY_ID_SNIPE_ARM_AIM]                        = -1,
    [ABILITY_ID_SNIPE_SEAL_EVIL]                      = -1,
    [ABILITY_ID_DIMENSION_MAGIC_MELT]                 = 228,
    [ABILITY_ID_DIMENSION_MAGIC_TORNADO]              = 229,
    [ABILITY_ID_ALL_MAGIC_QUAKE]                      = 230,
    [ABILITY_ID_ALTIMA_HOLY_ANGEL_TELEPORT_DEPARTURE] = 231,
    [ABILITY_ID_ALTIMA_ARCH_ANGEL_TELEPORT_DEPARTURE] = 232,
    [ABILITY_ID_JA_MAGIC_TOAD_2]                      = 233,
    [ABILITY_ID_JA_MAGIC_GRAVI_2]                     = 234,
    [ABILITY_ID_JA_MAGIC_FLARE_2]                     = 235,
    [ABILITY_ID_JA_MAGIC_BLIND_2]                     = 236,
    [ABILITY_ID_MONSTER_GRENADE_SMALL_BOMB]           = 237,
    [ABILITY_ID_MONSTER_EXPLOSIVE_SMALL_BOMB]         = 238,
    [ABILITY_ID_JA_MAGIC_CONFUSE_2]                   = 239,
    [ABILITY_ID_JA_MAGIC_SLEEP_2]                     = 240,
    [ABILITY_ID_ULTIMATE_MAGIC_ULTIMA]                = 241,
    [ABILITY_ID_COMPLETE_MAGIC_ALL_ULTIMA]            = 242,
    [ABILITY_ID_SATURATION_MUTE]                      = 243,
    [ABILITY_ID_SATURATION_DESPAIR_2]                 = 244,
    [ABILITY_ID_SATURATION_RETURN_2]                  = 245,
    [ABILITY_ID_MAGIC_SWORD_BLIND]                    = 49,
    [ABILITY_ID_MAGIC_SWORD_ASPEL]                    = 50,
    [ABILITY_ID_WHITE_AID_DRAIN]                      = 51,
    [ABILITY_ID_MAGIC_SWORD_FAITH]                    = 52,
    [ABILITY_ID_MAGIC_SWORD_INNOCENT]                 = 53,
    [ABILITY_ID_MAGIC_SWORD_ZOMBIE]                   = 54,
    [ABILITY_ID_WHITE_AID_SILENCE]                    = 55,
    [ABILITY_ID_MAGIC_SWORD_BERSERK]                  = 56,
    [ABILITY_ID_MAGIC_SWORD_CHICKEN]                  = 57,
    [ABILITY_ID_WHITE_AID_CONFUSE]                    = 58,
    [ABILITY_ID_MAGIC_SWORD_DESPAIR]                  = 59,
    [ABILITY_ID_WHITE_AID_DONT_ACT]                   = 60,
    [ABILITY_ID_WHITE_AID_SLEEP]                      = 61,
    [ABILITY_ID_MAGIC_SWORD_BREAK]                    = 62,
    [ABILITY_ID_DRAGON_ICE_BRACELET]                  = 388,
    [ABILITY_ID_DRAGON_FIRE_BRACELET]                 = 389,
    [ABILITY_ID_DRAGON_THUNDER_BRACELET]              = 390,
    [ABILITY_ID_DRAGON_TAME]                          = 310,
    [ABILITY_ID_DRAGON_CARE]                          = 311,
    [ABILITY_ID_DRAGON_POWER_UP]                      = 312,
    [ABILITY_ID_DRAGON_LEVEL_UP]                      = 313,
    [ABILITY_ID_DRAGON_HOLY_BRACELET]                 = 314,
    [ABILITY_ID_MAGIC_SWORD_SHOCK]                    = 246,
    [ABILITY_ID_LIMIT_BRAVER]                         = 247,
    [ABILITY_ID_LIMIT_CROSS_SLASH]                    = 249,
    [ABILITY_ID_LIMIT_BLADE_BEAM]                     = 248,
    [ABILITY_ID_LIMIT_CLIMHAZZARD]                    = 255,
    [ABILITY_ID_LIMIT_METEORAIN]                      = 256,
    [ABILITY_ID_LIMIT_FINISH_TOUCH]                   = 257,
    [ABILITY_ID_LIMIT_OMNISLASH]                      = 259,
    [ABILITY_ID_LIMIT_CHERRY_BLOSSOM]                 = 258,
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_ATTACK]         = 316,
    [ABILITY_ID_MONSTER_BLACK_CHOCOBO_CHOCO_BALL]     = 317,
    [ABILITY_ID_MONSTER_BLACK_CHOCOBO_CHOCO_METEOR]   = 318,
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_ESUNA]          = 319,
    [ABILITY_ID_MONSTER_CHOCOBO_CHOCO_CURE]           = 320,
    [ABILITY_ID_MONSTER_GOBLIN_TACKLE]                = 321,
    [ABILITY_ID_MONSTER_GOBLIN_PUNCH]                 = 322,
    [ABILITY_ID_MONSTER_BLACK_GOBLIN_TURN_PUNCH]      = 323,
    [ABILITY_ID_MONSTER_GOBLIN_EYE_GOUGE]             = 324,
    [ABILITY_ID_MONSTER_GOBBLEDEGUCK_MUTILATE]        = 325,
    [ABILITY_ID_MONSTER_BOMB_BITE]                    = 326,
    [ABILITY_ID_MONSTER_BOMB_SMALL_BOMB]              = 327,
    [ABILITY_ID_MONSTER_BOMB_SELF_DESTRUCT]           = 328,
    [ABILITY_ID_MONSTER_GRENADE_FLAME_ATTACK]         = 329,
    [ABILITY_ID_MONSTER_EXPLOSIVE_SPARK]              = 330,
    [ABILITY_ID_MONSTER_RED_PANTHER_SCRATCH]          = 331,
    [ABILITY_ID_MONSTER_RED_PANTHER_CAT_KICK]         = 332,
    [ABILITY_ID_MONSTER_CUAR_BLASTER]                 = 333,
    [ABILITY_ID_MONSTER_RED_PANTHER_POISON_NAIL]      = 334,
    [ABILITY_ID_MONSTER_VAMPIRE_BLOOD_SUCK]           = 335,
    [ABILITY_ID_MONSTER_PISCO_DEMON_TENTACLE]         = 336,
    [ABILITY_ID_MONSTER_PISCO_DEMON_BLACK_INK]        = 337,
    [ABILITY_ID_MONSTER_SQUIDLARKIN_ODD_SOUNDWAVE]    = 338,
    [ABILITY_ID_MONSTER_SQUIDLARKIN_MIND_BLAST]       = 339,
    [ABILITY_ID_MONSTER_MINDFLARE_LEVEL_BLAST]        = 340,
    [ABILITY_ID_MONSTER_SKELETON_KNIFE_HAND]          = 341,
    [ABILITY_ID_MONSTER_SKELETON_THUNDER_SOUL]        = 342,
    [ABILITY_ID_MONSTER_SKELETON_AQUA_SOUL]           = 343,
    [ABILITY_ID_MONSTER_BONE_SNATCH_ICE_SOUL]         = 344,
    [ABILITY_ID_MONSTER_LIVING_BONE_WIND_SOUL]        = 345,
    [ABILITY_ID_MONSTER_GHOUL_THROW_SPIRIT]           = 346,
    [ABILITY_ID_MONSTER_REVNANT_ZOMBIE_TOUCH]         = 347,
    [ABILITY_ID_MONSTER_GHOUL_SLEEP_TOUCH]            = 348,
    [ABILITY_ID_MONSTER_GUST_DRAIN_TOUCH]             = 349,
    [ABILITY_ID_MONSTER_GHOUL_GREASE_TOUCH]           = 350,
    [ABILITY_ID_MONSTER_FLOTIBALL_WING_ATTACK]        = 154,
    [ABILITY_ID_MONSTER_AHRIMAN_LOOK_OF_DEVIL]        = 352,
    [ABILITY_ID_MONSTER_FLOTIBALL_LOOK_OF_FRIGHT]     = 353,
    [ABILITY_ID_MONSTER_PLAGUE_CIRCLE]                = 354,
    [ABILITY_ID_MONSTER_AHRIMAN_DEATH_SENTENCE]       = 355,
    [ABILITY_ID_MONSTER_JURAVIS_SCRATCH_UP]           = 356,
    [ABILITY_ID_MONSTER_STEEL_HAWK_BEAK]              = 357,
    [ABILITY_ID_MONSTER_STEEL_HAWK_SHINE_LOVER]       = 358,
    [ABILITY_ID_MONSTER_JURAVIS_FEATHER_BOMB]         = 359,
    [ABILITY_ID_MONSTER_COCATORIS_BEAKING]            = 360,
    [ABILITY_ID_MONSTER_URIBO_STRAIGHT_DASH]          = 361,
    [ABILITY_ID_MONSTER_PORKY_NOSE_BRACELET]          = 362,
    [ABILITY_ID_MONSTER_URIBO_OINK]                   = 363,
    [ABILITY_ID_MONSTER_PORKY_POOH]                   = 364,
    [ABILITY_ID_MONSTER_WILDBOW_PLEASE_EAT]           = 365,
    [ABILITY_ID_MONSTER_WOODMAN_LEAF_DANCE]           = 366,
    [ABILITY_ID_MONSTER_WOODMAN_PROTECT_SPIRIT]       = 367,
    [ABILITY_ID_MONSTER_TRENT_CLAM_SPIRIT]            = 368,
    [ABILITY_ID_MONSTER_TRENT_SPIRIT_OF_LIFE]         = 369,
    [ABILITY_ID_MONSTER_TAIJU_MAGIC_SPIRIT]           = 370,
    [ABILITY_ID_MONSTER_BULL_DEMON_SHAKE_OFF]         = 371,
    [ABILITY_ID_MONSTER_MINITAURUS_WAVE_AROUND]       = 372,
    [ABILITY_ID_MONSTER_SACRED_MIMIC_TITAN]           = 373,
    [ABILITY_ID_MONSTER_BULL_DEMON_GATHER_POWER]      = 374,
    [ABILITY_ID_MONSTER_MINITAURUS_BLOW_FIRE]         = 375,
    [ABILITY_ID_MONSTER_MORBOL_TENTACLE]              = 376,
    [ABILITY_ID_MONSTER_MORBOL_LICK]                  = 377,
    [ABILITY_ID_MONSTER_OCHU_GOO]                     = 378,
    [ABILITY_ID_MONSTER_MORBOL_BAD_BRACELET]          = 379,
    [ABILITY_ID_MONSTER_GREAT_MORBOL_MOLDBALL_VIRUS]  = 380,
    [ABILITY_ID_MONSTER_BEHEMOTH_STAB_UP]             = 381,
    [ABILITY_ID_MONSTER_BEHEMOTH_SUDDEN_CRY]          = 382,
    [ABILITY_ID_NIGHT_MAGIC_HURRICANE]                = 383,
    [ABILITY_ID_NIGHT_MAGIC_ULMAGUEST]                = 384,
    [ABILITY_ID_DARK_MAGIC_GIGA_FLARE]                = 385,
    [ABILITY_ID_MONSTER_DRAGON_DASH]                  = 386,
    [ABILITY_ID_MONSTER_DRAGON_TAIL_SWING]            = 387,
    [ABILITY_ID_BREATH_ICE_BRACELET]                  = 388,
    [ABILITY_ID_BREATH_FIRE_BRACELET]                 = 389,
    [ABILITY_ID_BREATH_THUNDER_BRACELET]              = 390,
    [ABILITY_ID_MONSTER_HYUDRA_TRIPLE_ATTACK]         = 391,
    [ABILITY_ID_MONSTER_HYUDRA_TRIPLE_BRACELET]       = 392,
    [ABILITY_ID_MONSTER_HYDRA_TRIPLE_THUNDER]         = 393,
    [ABILITY_ID_MONSTER_HYDRA_TRIPLE_FLAME]           = 394,
    [ABILITY_ID_MONSTER_TIAMAT_DARK_WHISPER]          = 395,
    [ABILITY_ID_DARK_CLOUD_SNAKE_CARRIER]             = 401,
    [ABILITY_ID_DARK_CLOUD_POISON_FROG]               = 402,
    [ABILITY_ID_PHANTOM_MIDGAR_SWARM]                 = 403,
    [ABILITY_ID_DARK_MAGIC_LIFEBREAK]                 = 407,
    [ABILITY_ID_NIGHT_MAGIC_NANOFLARE]                = 408,
    [ABILITY_ID_CHAOS_GRAND_CROSS]                    = 409,
    [ABILITY_ID_WORK_DESTROY]                         = 410,
    [ABILITY_ID_WORK_COMPRESS]                        = 411,
    [ABILITY_ID_WORK_DISPOSE]                         = 412,
    [ABILITY_ID_WORK_CRUSH]                           = 413,
    [ABILITY_ID_BYBLOS_ENERGY]                        = 398,
    [ABILITY_ID_BYBLOS_PARASITE]                      = 399,
    [357]                                             = 510,
    [358]                                             = 510,
    [359]                                             = 510,
    [360]                                             = 510,
    [361]                                             = 510,
    [362]                                             = 510,
    [363]                                             = 510,
    [364]                                             = 510,
    [365]                                             = 510,
    [366]                                             = 510,
    [ABILITY_ID_FROG_ATTACK]                          = -1,
    [ABILITY_ID_ITEM_POTION]                          = EFFECT_ABILITY_FLAG_ITEM | 260,
    [ABILITY_ID_ITEM_HI_POTION]                       = EFFECT_ABILITY_FLAG_ITEM | 263,
    [ABILITY_ID_ITEM_X_POTION]                        = EFFECT_ABILITY_FLAG_ITEM | 266,
    [ABILITY_ID_ITEM_ETHER]                           = EFFECT_ABILITY_FLAG_ITEM | 269,
    [ABILITY_ID_ITEM_HI_ETHER]                        = EFFECT_ABILITY_FLAG_ITEM | 272,
    [ABILITY_ID_ITEM_ELIXIR]                          = EFFECT_ABILITY_FLAG_ITEM | 273,
    [ABILITY_ID_ITEM_ANTIDOTE]                        = EFFECT_ABILITY_FLAG_ITEM | 261,
    [ABILITY_ID_ITEM_EYE_DROP]                        = EFFECT_ABILITY_FLAG_ITEM | 262,
    [ABILITY_ID_ITEM_ECHO_GRASS]                      = EFFECT_ABILITY_FLAG_ITEM | 265,
    [ABILITY_ID_ITEM_MAIDENS_KISS]                    = EFFECT_ABILITY_FLAG_ITEM | 271,
    [ABILITY_ID_ITEM_SOFT]                            = EFFECT_ABILITY_FLAG_ITEM | 267,
    [ABILITY_ID_ITEM_HOLY_WATER]                      = EFFECT_ABILITY_FLAG_ITEM | 270,
    [ABILITY_ID_ITEM_REMEDY]                          = EFFECT_ABILITY_FLAG_ITEM | 264,
    [ABILITY_ID_ITEM_PHOENIX_DOWN]                    = EFFECT_ABILITY_FLAG_ITEM | 268,
    [ABILITY_ID_THROW_SHURIKEN]                       = -1,
    [ABILITY_ID_THROW_KNIFE]                          = -1,
    [ABILITY_ID_THROW_SWORD]                          = -1,
    [ABILITY_ID_THROW_HAMMER]                         = -1,
    [ABILITY_ID_THROW_KATANA]                         = -1,
    [ABILITY_ID_THROW_NINJA_SWORD]                    = -1,
    [ABILITY_ID_THROW_AXE]                            = -1,
    [ABILITY_ID_THROW_SPEAR]                          = -1,
    [ABILITY_ID_THROW_STICK]                          = -1,
    [ABILITY_ID_THROW_KNIGHT_SWORD]                   = -1,
    [ABILITY_ID_THROW_DICTIONARY]                     = -1,
    [ABILITY_ID_THROW_BALL]                           = EFFECT_ABILITY_FLAG_ITEM | 285,
    [ABILITY_ID_JUMP_LEVEL_2]                         = -1,
    [ABILITY_ID_JUMP_LEVEL_3]                         = -1,
    [ABILITY_ID_JUMP_LEVEL_4]                         = -1,
    [ABILITY_ID_JUMP_LEVEL_5]                         = -1,
    [ABILITY_ID_JUMP_LEVEL_8]                         = -1,
    [ABILITY_ID_JUMP_VERTICAL_2]                      = -1,
    [ABILITY_ID_JUMP_VERTICAL_3]                      = -1,
    [ABILITY_ID_JUMP_VERTICAL_4]                      = -1,
    [ABILITY_ID_JUMP_VERTICAL_5]                      = -1,
    [ABILITY_ID_JUMP_VERTICAL_6]                      = -1,
    [ABILITY_ID_JUMP_VERTICAL_7]                      = -1,
    [ABILITY_ID_JUMP_VERTICAL_8]                      = -1,
    [ABILITY_ID_CHARGE_PLUS_1]                        = -1,
    [ABILITY_ID_CHARGE_PLUS_2]                        = -1,
    [ABILITY_ID_CHARGE_PLUS_3]                        = -1,
    [ABILITY_ID_CHARGE_PLUS_4]                        = -1,
    [ABILITY_ID_CHARGE_PLUS_5]                        = -1,
    [ABILITY_ID_CHARGE_PLUS_7]                        = -1,
    [ABILITY_ID_CHARGE_PLUS_10]                       = -1,
    [ABILITY_ID_CHARGE_PLUS_20]                       = -1,
    [ABILITY_ID_MATH_CT]                              = 1,
    [ABILITY_ID_MATH_LEVEL]                           = 1,
    [ABILITY_ID_MATH_EXP]                             = 1,
    [ABILITY_ID_MATH_HEIGHT]                          = 1,
    [ABILITY_ID_MATH_PRIME_NUMBER]                    = 1,
    [ABILITY_ID_MATH_5]                               = 1,
    [ABILITY_ID_MATH_4]                               = 1,
    [ABILITY_ID_MATH_3]                               = 1,
    [ABILITY_ID_REACTION_PA_SAVE]                     = -1,
    [ABILITY_ID_REACTION_MA_SAVE]                     = -1,
    [ABILITY_ID_REACTION_SPEED_SAVE]                  = -1,
    [ABILITY_ID_REACTION_SUNKEN_STATE]                = 189,
    [ABILITY_ID_REACTION_CAUTION]                     = 374,
    [ABILITY_ID_REACTION_DRAGON_SPIRIT]               = 273,
    [ABILITY_ID_REACTION_REGENERATOR]                 = 8,
    [ABILITY_ID_REACTION_BRAVE_UP]                    = 56,
    [ABILITY_ID_REACTION_FAITH_UP]                    = 52,
    [ABILITY_ID_REACTION_HP_RESTORE]                  = 263,
    [ABILITY_ID_REACTION_MP_RESTORE]                  = 272,
    [ABILITY_ID_REACTION_CRITICAL_QUICK]              = 44,
    [ABILITY_ID_REACTION_MEATBONE_SLASH]              = -1,
    [ABILITY_ID_REACTION_COUNTER_MAGIC]               = -1,
    [ABILITY_ID_REACTION_COUNTER_TACKLE]              = -1,
    [ABILITY_ID_REACTION_COUNTER_FLOOD]               = -1,
    [ABILITY_ID_REACTION_ABSORB_USED_MP]              = 269,
    [ABILITY_ID_REACTION_GILGAME_HEART]               = 103,
    [ABILITY_ID_REACTION_REFLECT]                     = -1,
    [ABILITY_ID_REACTION_AUTO_POTION]                 = 260,
    [ABILITY_ID_REACTION_COUNTER]                     = -1,
    [443]                                             = -1,
    [ABILITY_ID_REACTION_DISTRIBUTE]                  = 260,
    [ABILITY_ID_REACTION_MP_SWITCH]                   = -1,
    [ABILITY_ID_REACTION_DAMAGE_SPLIT]                = 341,
    [ABILITY_ID_REACTION_WEAPON_GUARD]                = -1,
    [ABILITY_ID_REACTION_FINGER_GUARD]                = -1,
    [ABILITY_ID_REACTION_ABANDON]                     = -1,
    [ABILITY_ID_REACTION_CATCH]                       = -1,
    [ABILITY_ID_REACTION_BLADE_GRASP]                 = -1,
    [ABILITY_ID_REACTION_ARROW_GUARD]                 = -1,
    [ABILITY_ID_REACTION_HAMEDO]                      = -1,
    [ABILITY_ID_SUPPORT_FIRST + 0]                    = 457,
    [ABILITY_ID_SUPPORT_FIRST + 1]                    = 458,
    [ABILITY_ID_SUPPORT_FIRST + 2]                    = 459,
    [ABILITY_ID_SUPPORT_FIRST + 3]                    = 456,
    [ABILITY_ID_SUPPORT_FIRST + 4]                    = 461,
    [ABILITY_ID_SUPPORT_FIRST + 5]                    = 462,
    [ABILITY_ID_SUPPORT_FIRST + 6]                    = 463,
    [ABILITY_ID_SUPPORT_FIRST + 7]                    = 465,
    [ABILITY_ID_SUPPORT_FIRST + 8]                    = 466,
    [ABILITY_ID_SUPPORT_FIRST + 9]                    = 452,
    [ABILITY_ID_SUPPORT_FIRST + 10]                   = 474,
    [ABILITY_ID_SUPPORT_FIRST + 11]                   = 475,
    [ABILITY_ID_SUPPORT_FIRST + 12]                   = 476,
    [ABILITY_ID_SUPPORT_FIRST + 13]                   = 477,
    [ABILITY_ID_SUPPORT_FIRST + 14]                   = 478,
    [ABILITY_ID_SUPPORT_FIRST + 15]                   = 455,
    [ABILITY_ID_SUPPORT_FIRST + 16]                   = 467,
    [ABILITY_ID_SUPPORT_FIRST + 17]                   = 468,
    [ABILITY_ID_SUPPORT_FIRST + 18]                   = 469,
    [ABILITY_ID_SUPPORT_FIRST + 19]                   = 470,
    [ABILITY_ID_SUPPORT_FIRST + 20]                   = 471,
    [ABILITY_ID_SUPPORT_FIRST + 21]                   = 472,
    [ABILITY_ID_SUPPORT_FIRST + 22]                   = 460,
    [ABILITY_ID_SUPPORT_FIRST + 23]                   = 479,
    [ABILITY_ID_SUPPORT_FIRST + 24]                   = 450,
    [ABILITY_ID_SUPPORT_FIRST + 25]                   = 454,
    [ABILITY_ID_SUPPORT_FIRST + 26]                   = 464,
    [ABILITY_ID_SUPPORT_FIRST + 27]                   = 473,
    [ABILITY_ID_SUPPORT_FIRST + 28]                   = 483,
    [ABILITY_ID_SUPPORT_FIRST + 29]                   = 451,
    [ABILITY_ID_SUPPORT_FIRST + 30]                   = 481,
    [ABILITY_ID_SUPPORT_FIRST + 31]                   = 482,
    [ABILITY_ID_SUPPORT_FIRST + 32]                   = 480,
    [ABILITY_ID_SUPPORT_FIRST + 33]                   = 453,
    [ABILITY_ID_SUPPORT_FIRST + 34]                   = 486,
    [ABILITY_ID_SUPPORT_FIRST + 35]                   = 484,
    [ABILITY_ID_SUPPORT_FIRST + 36]                   = 485,
};
// clang-format on

extern effect_file_header_t* g_effect_file_data_ptrs[EFFECT_FILE_ID_COUNT];
extern u8 g_effect_load_state; /* playback_load_state_e */
extern s16 g_effect_load_countdown;

/* State-record selection and dispatch. */
extern s16 g_effect_current_record_index;
extern s16 g_effect_root_record_index;

/* Heads of the allocated and available record lists, chained through effect_record_t.next_index.
 * The available head is unsigned; the allocated head matches retail only when declared s16. */
extern s16 g_effect_allocated_record_head;
extern u16 g_effect_available_record_head;
extern effect_callback_t g_effect_native_callbacks[EFFECT_NATIVE_CALLBACK_COUNT];
extern effect_callback_t g_effect_callback_slots[];

/* Written by effect-script opcode 05; no game source reads it. */
extern u16 g_effect_opcode_store_high_nibble_value;

static void free_script_instance(s16 record_index);

static s32 run_script_instance(s16 index);

static s16 start_script_instance(const u8* script, s16 start_pc, s16 parent_index);

static s32 evaluate_parent_timing_curve(effect_record_t* record);

static s32 evaluate_child_timing_curve(effect_record_t* record);

static effect_callback_t get_native_callback(s16 callback_id);

/* Upload effect file `index`'s two CLUTs to the effect CLUT rows and its texture to
 * VRAM x 0x180, 0x80 bytes a row or 0x100 for a wide image. The section's address is
 * kept in g_effect_palette_ptr, where the effect heap later starts. */
static void upload_palette_and_texture(s16 index) {
    RECT rect;
    effect_file_header_t* base = g_effect_file_data_ptrs[index];
    effect_palette_section_t* data = (effect_palette_section_t*)((u8*)base + base->palette_and_texture);
    s32 size;
    s32 raw_size;
    s32 height;

    g_effect_palette_ptr = data;
    map_palette_load_data(data->primary_clut, MAP_CLUT_ROW_EFFECT, 0, 1);
    map_palette_load_data(data->secondary_clut, MAP_CLUT_ROW_EFFECT_SECOND, 0, 1);
    /* The image size is a 24-bit little-endian byte count; the rows follow from the width. */
    raw_size = data->image_size[0] + (data->image_size[1] << 8);
    raw_size = (data->image_size[2] << 16) + raw_size;
    /* The byte count passes through height before size: the bytes need both copies. */
    height = raw_size;
    size = height;
    if (data->wide_image) {
        height = size / 0x100;
        rect.x = 384;
        rect.y = 0;
        rect.w = 128;
        rect.h = height;
        LoadImage(&rect, data->pixels);
    } else {
        height = size / 0x80;
        rect.x = 384;
        rect.y = 0;
        rect.w = 64;
        rect.h = height;
        LoadImage(&rect, data->pixels);
    }
}

/* Rewind g_effect_frame_data to its saved start for EFFECT_PLAYBACK_PHASE_RESTART_SCRIPT.
 * Nothing stores the start pointer or selects that phase, so retail never runs it. */
static void reset_frame_data_pointer(void) {
    g_effect_frame_data = s_effect_frame_data_start;
}

/* Rewind g_effect_animation_sequences to its saved start for
 * EFFECT_PLAYBACK_PHASE_RESTART_SCRIPT, a path retail never takes (see
 * reset_frame_data_pointer). */
static void reset_animation_sequences_pointer(void) {
    g_effect_animation_sequences = g_effect_animation_sequences_start;
}

/* Point g_effect_frame_data at the sprite group table of effect file effect_id's frame
 * section, past the section's 4-byte group count. */
static void set_frame_data_pointer(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];
    effect_sprite_section_t* section = (effect_sprite_section_t*)((u8*)header + header->frame_data);

    g_effect_frame_data = (u8*)section->groups;
}

/* Point g_effect_animation_sequences 4 bytes into effect file effect_id's animation
 * sequence section, past its leading 32-bit value. */
static void set_animation_sequences_pointer(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];

    g_effect_animation_sequences = (u8*)header + header->animation_sequences + 4;
}

/* Bind effect file effect_id's script section as g_effect_script. */
static void set_script_pointer(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];

    g_effect_script = (const u8*)header + header->script;
}

/* Bind effect file effect_id's animation curve table as
 * g_effect_animation_curve_data. */
static void bind_animation_curves(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];

    g_effect_animation_curve_data = (const effect_animation_curve_table_t*)((u8*)header + header->animation_curve);
}

/* Bind effect file effect_id's particle-system section (gravity, inertia threshold and the emitter
 * records) as g_effect_geometry_table. */
static void bind_particle_system(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];

    g_effect_geometry_table = (const effect_geometry_table_t*)((u8*)header + header->particle_system);
}

/* Bind effect file effect_id's timeline section as g_effect_timeline and its embedded child
 * timeline as g_effect_child_timeline. */
static void bind_timeline_sections(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];
    effect_timeline_t* timeline;

    timeline = (effect_timeline_t*)((u8*)header + header->timeline);
    g_effect_timeline = timeline;
    g_effect_child_timeline = &timeline->child;
}

/* Replace the effect sounds: unregister the sound resource of the previous effect
 * file, then register this file's sound section and take its id as the base for
 * the effect's sound ids. A file without a sound section clears both globals. */
static void load_sound_section(s16 index) {
    effect_file_header_t* base;
    s32 offset;

    if (g_effect_sound_section_ptr != 0) {
        suzuki_sound_remove_resource(g_effect_sound_section_ptr);
    }

    base = g_effect_file_data_ptrs[index];
    offset = base->sound_section;
    if (offset != 0) {
        g_effect_sound_section_ptr = (suzuki_sound_resource_t*)((u8*)base + offset);
        suzuki_sound_append_resource(g_effect_sound_section_ptr);
        g_effect_sound_data_base = SUZUKI_SOUND_ID(g_effect_sound_section_ptr->id, 0);
    } else {
        g_effect_sound_section_ptr = 0;
        g_effect_sound_data_base = 0;
    }
}

/* Bind effect file effect_id's flags section as g_effect_flags_section. */
static void init_flags_section_pointer(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];

    g_effect_flags_section = (const effect_flags_section_t*)((u8*)header + header->flags_section);
}

/* Bind effect file effect_id's timing-curve section as
 * g_effect_timing_curves; a zero section offset binds the file header
 * itself. */
static void set_timing_curves_pointer(s16 effect_id) {
    effect_file_header_t* header = g_effect_file_data_ptrs[effect_id];

    g_effect_timing_curves = (const effect_timing_curves_t*)((u8*)header + header->timing_curves);
}

/* Time scale of the parent timeline's frame record->timeline.frame: one of the
 * 4-bit values the effect file's timing-curve section packs two to a byte, low
 * nibble first. */
static s32 evaluate_parent_timing_curve(effect_record_t* record) {
    s16 packed_index = record->timeline.frame;
    s32 offset = packed_index / 2;
    s32 packed_value = g_effect_timing_curves->parent_timeline[offset];

    if (packed_index & 1) {
        packed_value >>= 4;
    }
    return packed_value & 0xf;
}

/* Time scale of the child timeline's frame record->timeline.frame: one of the
 * 4-bit values the effect file's timing-curve section packs two to a byte, low
 * nibble first. */
static s32 evaluate_child_timing_curve(effect_record_t* record) {
    s16 packed_index = record->timeline.frame;
    s32 offset = packed_index / 2;
    s32 packed_value = g_effect_timing_curves->child_timeline[offset];

    if (packed_index & 1) {
        packed_value >>= 4;
    }
    return packed_value & 0xf;
}

/* Look up a native overlay callback by its resident catalog index. */
static effect_callback_t get_native_callback(s16 callback_id) {
    return g_effect_native_callbacks[callback_id];
}

/* Read effect file effect_id's disc sector and byte length from s_disc_extents; a
 * length of 0 means the file is missing. */
static void get_disc_extent(s32 effect_id, s32* lba, s32* byte_length) {
    u32 stack_padding[2]; /* retail reserves an 8-byte frame it never uses */

    *lba = s_disc_extents[effect_id].sector;
    *byte_length = s_disc_extents[effect_id].size;
}

/* Report an effect stub and return zero. */
s32 effect_report_0x320_return_zero(void) {
    system_report(1, 0x320);
    return 0;
}

/* Report an effect stub. */
void effect_report_0x320_1(void) {
    system_report(1, 0x320);
}

/* Calls the empty system_report with (1, 0x320) from a 0x100-byte frame it
 * does not use. No code calls it. */
void effect_report_0x320_2(void) {
    s32 unused[0x40];
    system_report(1, 0x320);
}

/* Seek the CD to the effect file of g_effect_id: the read request
 * has no destination, so the loader only seeks. An effect whose file has no size
 * is replaced by the Cure effect, as in effect_update_file_load's first
 * state, which requests the same file with a destination. Nothing in the game
 * calls it. */
void effect_request_file_seek(void) {
    s32 lba;
    s32 byte_length;

    get_disc_extent(g_effect_id, &lba, &byte_length);
    if (byte_length == 0) {
        g_effect_id = EFFECT_FILE_CURE;
        get_disc_extent(EFFECT_FILE_CURE, &lba, &byte_length);
    }
    file_request_read_bytes(lba, byte_length, 0);
}

/*
 * Effect-file load state machine: state 0 starts loading the ability's effect
 * file (falling back to effect 1 when its size is zero) 0x3500 bytes into the
 * event overlay area, state 1 polls the load, state 2 waits out the countdown
 * (60 frames when a secondary effect is active), finalizes the secondary
 * effect and lowers the music when the flags section sets EFFECT_FLAG_QUIET_MUSIC, and
 * state 3 waits for the secondary effect phase to end. Returns nonzero while
 * work remains. A load state outside 0-3 leaves `result` unset: the test then
 * reads whatever the caller left in $a0.
 */
s32 effect_update_file_load(void) {
    s32 result;
    s32 lba;
    s32 byte_length;
    u8* destination = g_heap_companion_overlay_load_address + 0x3500;

    if (g_effect_id >= 0) {
        switch (g_effect_load_state) {
        case EFFECT_LOAD_START:
            if (g_effect_secondary_charge_id != 0) {
                g_effect_load_countdown = 60;
            } else {
                g_effect_load_countdown = 0;
            }
            get_disc_extent(g_effect_id, &lba, &byte_length);
            if (byte_length == 0) {
                g_effect_id = EFFECT_FILE_CURE;
                get_disc_extent(EFFECT_FILE_CURE, &lba, &byte_length);
            }
            result = file_request_read_bytes(lba, byte_length, destination);
            if (result == 0) {
                g_effect_load_state = EFFECT_LOAD_READING;
                result = 1;
            }
            break;
        case EFFECT_LOAD_READING:
            result = file_get_load_state();
            if (result == 0) {
                g_effect_load_state = EFFECT_LOAD_COUNTDOWN;
                result = 1;
            }
            break;
        case EFFECT_LOAD_COUNTDOWN:
            if (g_effect_load_countdown != 0) {
                result = 1;
                break;
            }
            if (g_effect_secondary_charge_id != 0) {
                effect_secondary_finalize(g_effect_secondary_charge_id);
            }
            g_effect_load_state = EFFECT_LOAD_ENDING_SECONDARY;
            init_flags_section_pointer(g_effect_id);
            /* An `lw` of the section's leading 32-bit value, not a byte test. */
            if (g_effect_flags_section->flags & EFFECT_FLAG_QUIET_MUSIC) {
                music_set_volume(0x40, 0xF0);
            }
            result = 1;
            break;
        case EFFECT_LOAD_ENDING_SECONDARY:
            result = effect_secondary_get_phase(g_effect_secondary_charge_id) != EFFECT_SECONDARY_PHASE_ENDED;
            break;
        }
        if (g_effect_load_countdown > 0) {
            g_effect_load_countdown--;
        }
        return result != 0;
    }
    return 0;
}

/*
 * Select the effect file for an ability and start its charge secondary effect.
 *
 * `packed` carries the ability's charge animation set in its low 16 bits and
 * its element mask in its high 16 bits. `ability` is an ability id or, from
 * ABILITY_ID_COUNT up, one of the effects past the abilities. A thrown ball
 * (ABILITY_ID_THROW_BALL) takes the Fire, Ice or Bolt effect by the ball's
 * element; a ball of any other element stores no effect id, so
 * g_effect_id keeps the previous one. A negative table entry
 * means the ability has no effect file: only the two fixed secondary
 * animations for the equipment-break and Charge ability ranges are started,
 * and nothing is retained.
 */
void effect_playback_request(u32 packed, s32 ability, const effect_context_t* source) {
    g_effect_load_state = EFFECT_LOAD_START;
    if (ability < ABILITY_ID_COUNT) {
        if (ability == ABILITY_ID_THROW_BALL) {
            s32 ball = effect_get_element_index(packed >> 16);
            if (ball == EFFECT_ELEMENT_INDEX_FIRE)
                g_effect_id = EFFECT_FILE_FIRE;
            else if (ball == EFFECT_ELEMENT_INDEX_WATER)
                g_effect_id = EFFECT_FILE_ICE;
            else if (ball == EFFECT_ELEMENT_INDEX_LIGHTNING)
                g_effect_id = EFFECT_FILE_BOLT;
        } else {
            g_effect_id = s_ability_effect_files[ability];
        }
    } else {
        /* Event IDs continue after the action/reaction ability rows. */
        g_effect_id = s_ability_effect_files[ability - ABILITY_ID_COUNT + ABILITY_ID_SUPPORT_FIRST];
    }

    if (g_effect_id >= 0) {
        g_effect_id &= EFFECT_ABILITY_FILE_MASK;
        s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_REQUESTED;
        if (g_effect_secondary_by_charge_animation[packed & 0xffff] != 0) {
            g_effect_secondary_charge_id = effect_secondary_init_animation(
                g_effect_secondary_by_charge_animation[packed & 0xffff], packed >> 16, source);
        } else {
            g_effect_secondary_charge_id = 0;
        }
        g_effect_sound_call_counts[3] = 0;
        g_effect_sound_call_counts[2] = 0;
        g_effect_sound_call_counts[1] = 0;
        g_effect_sound_call_counts[0] = 0;
        g_effect_context = *source;
        g_effect_request_unread = 0;
        return;
    }

    if (ability >= ABILITY_ID_BATTLE_SKILL_HEAD_BREAK && ability <= ABILITY_ID_BATTLE_SKILL_MIND_BREAK)
        effect_secondary_init_animation(EFFECT_SECONDARY_ANIMATION_EQUIP_BREAK, 0, source);
    if ((ability >= ABILITY_ID_CHARGE_FIRST && ability < ABILITY_ID_MATH_FIRST)
        || ability == ABILITY_ID_BASIC_SKILL_ACCUMULATE)
        effect_secondary_init_animation(EFFECT_SECONDARY_ANIMATION_RED_ORBS, 0, source);
}

/* Returns 1 when the ability has no effect file (effect id 0xffff), 0 for
 * Vertical Jump8, all Charge abilities and Accumulate. The target's range
 * starts at Vertical Jump8 rather than Charge +1. */
u32 effect_ability_has_no_effect(s32 ability_id) {
    u32 result;

    if (ability_id >= ABILITY_ID_JUMP_VERTICAL_8 && ability_id < ABILITY_ID_MATH_FIRST) {
        return 0;
    }
    if (ability_id == ABILITY_ID_BASIC_SKILL_ACCUMULATE) {
        result = 0;
    } else {
        result = s_ability_effect_files[ability_id] < 0;
    }
    return result;
}

/* 1 when the ability's entry in s_ability_effect_files carries
 * EFFECT_ABILITY_FLAG_ITEM. A negative entry (an ability without an effect
 * file) is complemented before the test. */
s32 effect_is_item_ability(s32 ability_id) {
    s32 entry = s_ability_effect_files[ability_id];
    if (entry < 0) {
        entry = ~entry;
    }
    return (entry & EFFECT_ABILITY_FLAG_ITEM) > 0;
}

/* Releases a requested effect: update_playback_phase starts it on its
 * next frame. */
void effect_playback_start(void) {
    if (s_effect_playback_phase == EFFECT_PLAYBACK_PHASE_REQUESTED) {
        s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_INIT_PALETTE;
    }
}

/* Drops a requested effect that has not been released. */
void effect_playback_cancel_request(void) {
    if (s_effect_playback_phase == EFFECT_PLAYBACK_PHASE_REQUESTED) {
        s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_IDLE;
    }
}

/* The current effect playback phase (effect_playback_phase_e). */
s32 effect_playback_get_phase(void) {
    return s_effect_playback_phase;
}

/* Runs the loaded effect file one frame and returns 1 while it plays.
 *
 * Once effect_playback_start releases a requested effect, the file's two CLUT
 * rows and its texture go to VRAM; the memory from that last section of the
 * file on then becomes the effect heap, the section pointers are bound and
 * the root record starts the script. Each later frame runs every allocated
 * record's script until it yields, freeing the records whose scripts end, and
 * the effect is over when none is left. Phase 5 has no case and would return
 * `result` unset, but nothing stores 5 or RESTART_SCRIPT (6), so the restart
 * path is dead in retail. */
static s32 update_playback_phase(void) {
    s32 result;
    s32 id = g_effect_allocated_record_head;
    s32 next;

    switch (s_effect_playback_phase) {
    case EFFECT_PLAYBACK_PHASE_IDLE:
        result = 0;
        break;
    case EFFECT_PLAYBACK_PHASE_REQUESTED:
        result = 1;
        break;
    case EFFECT_PLAYBACK_PHASE_INIT_PALETTE:
        map_freeze();
        unit_view_hide_tile_depth();
        upload_palette_and_texture(g_effect_id);
        s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_START_SCRIPT;
        g_effect_opcode_store_high_nibble_value = 0;
        system_reset_frame_pacing();
        result = 1;
        break;
    case EFFECT_PLAYBACK_PHASE_START_SCRIPT:
        effect_heap_init(
            (effect_heap_node_t*)g_effect_palette_ptr, g_heap_battle_end_address - (u32)g_effect_palette_ptr);
        effect_init_playback_pools();
        effect_camera_seed_tracks();
        system_clear_min_vsync_interval();
        set_frame_data_pointer(g_effect_id);
        set_animation_sequences_pointer(g_effect_id);
        set_script_pointer(g_effect_id);
        bind_animation_curves(g_effect_id);
        bind_particle_system(g_effect_id);
        bind_timeline_sections(g_effect_id);
        load_sound_section(g_effect_id);
        init_flags_section_pointer(g_effect_id);
        set_timing_curves_pointer(g_effect_id);
        if (g_effect_context.math_skill_flag != 0) {
            if (g_effect_flags_section->spawn_delay_override != 0) {
                g_effect_timeline->spawn_delay = g_effect_flags_section->spawn_delay_override;
            } else {
                g_effect_timeline->spawn_delay = 100;
            }
        }
        g_effect_root_record_index = start_script_instance(g_effect_script, 0, 0);
        s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_RUNNING;
        map_set_untextured_ot_mode(MAP_EFFECT_DATA_BEGIN);
        result = 1;
        break;
    case EFFECT_PLAYBACK_PHASE_RUNNING:
        g_effect_otag = gfx_get_battle_otag();
        effect_render_init_frame();
        while (id != 0) {
            next = g_effect_state_records[id].next_index;
            g_effect_current_record_index = id;
            g_effect_state_records[id].frame_counter++;
            if (run_script_instance(id) == 0) {
                free_script_instance(id);
            }
            id = next;
        }
        if (g_effect_allocated_record_head != 0) {
            result = 1;
        } else {
            if (g_effect_flags_section->flags & EFFECT_FLAG_QUIET_MUSIC) {
                music_restore_volume(0x78);
            }
            if (g_effect_sound_section_ptr != 0) {
                suzuki_sound_remove_resource(g_effect_sound_section_ptr);
                g_effect_sound_section_ptr = 0;
            }
            map_set_untextured_ot_mode(MAP_EFFECT_DATA_END);
            map_unfreeze();
            unit_view_show_tile_depth();
            system_clear_min_vsync_interval();
            s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_IDLE;
            result = 0;
        }
        break;
    case EFFECT_PLAYBACK_PHASE_RESTART_SCRIPT:
        effect_heap_init(
            (effect_heap_node_t*)g_effect_palette_ptr, g_heap_battle_end_address - (u32)g_effect_palette_ptr);
        effect_init_playback_pools();
        reset_frame_data_pointer();
        reset_animation_sequences_pointer();
        g_effect_root_record_index = start_script_instance(g_effect_script, 0, 0);
        s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_RUNNING;
        return 1;
    }
    return result;
}

/* The effect system's frame: the effect file, the secondary effects and the
 * effect camera moves. Returns 1 while an effect of either kind runs. */
s32 effect_playback_update(void) {
    s32 stage_result = update_playback_phase();
    s32 related_result = effect_secondary_update();

    effect_camera_update_tracks();

    if (stage_result != 0 || related_result != 0) {
        return 1;
    }
    return 0;
}

/* Chain state records 1-16 into the available list (record 0 is the sentinel), empty the allocated
 * list and set playback idle. */
void effect_script_init_instances(void) {
    s32 i;

    g_effect_state_records[0].next_index = 0;
    g_effect_available_record_head = 1;
    for (i = 1; i < EFFECT_STATE_RECORD_CAPACITY; i++) {
        g_effect_state_records[i].record_index = i;
        g_effect_state_records[i].next_index = i + 1;
        g_effect_state_records[i].last_native_callback = 0;
    }
    g_effect_state_records[i].next_index = 0;
    g_effect_state_records[i].record_index = i;
    g_effect_allocated_record_head = 0;
    g_effect_current_record_index = 0;
    s_effect_playback_phase = EFFECT_PLAYBACK_PHASE_IDLE;
}

/* Allocate one effect record and link it into the in-use list. */
static s16 alloc_script_instance(void) {
    u16* available = &g_effect_available_record_head;
    s16* allocated;
    s16 index = *available;
    u16 next_available = g_effect_state_records[index].next_index;
    u16 next_allocated;

    allocated = &g_effect_allocated_record_head;
    next_allocated = *allocated;
    *available = next_available;
    g_effect_state_records[index].next_index = next_allocated;
    *allocated = index;
    g_effect_state_records[index].flags |= EFFECT_RECORD_FLAG_ALLOCATED;
    return index;
}

/* Tear down effect state record record_index and return it to the free list.
 *
 * Frees every work record on its list, releases the four handler work slots,
 * clears the spawning record's reference to it, then unlinks it from the
 * allocated list; the inverse of alloc_script_instance. The
 * separate `particle` copy keeps the call's work argument loaded at the loop
 * edges, as in the target, and the list-head pointers keep the target's
 * materialized global address. */
static void free_script_instance(s16 record_index) {
    effect_work_record_t* work;
    effect_work_record_t* particle;
    s16 head;
    s16 i;
    s16 parent;
    s16 cur;

    particle = work = g_effect_state_records[record_index].work_head;
    head = g_effect_allocated_record_head;
    /* Retail bug: work->next is read after the record has gone back to the free
     * chain, so it points at the old free head rather than the next record of
     * this list. The walk only ends correctly on an empty list (or a one-record
     * list with no free records), so an effect's records must be gone before
     * its script ends. */
    while (work != 0) {
        effect_particle_free_record(record_index, particle);
        particle = work = work->next;
    }
    for (i = 0; i < EFFECT_RECORD_CALLBACK_SLOT_COUNT; i++) {
        if (g_effect_state_records[record_index].work_slots[i] != 0) {
            effect_heap_free_block(g_effect_state_records[record_index].work_slots[i]);
            g_effect_state_records[record_index].work_slots[i] = 0;
        }
        g_effect_state_records[record_index].callbacks[i] = 0;
    }
    parent = g_effect_state_records[record_index].parent_index;
    if (parent != 0 && (g_effect_state_records[parent].flags & EFFECT_RECORD_FLAG_ALLOCATED)) {
        for (i = 0; i < EFFECT_SCRIPT_CHILD_SLOT_COUNT; i++) {
            if (g_effect_state_records[parent].child_indices[i] == record_index) {
                g_effect_state_records[parent].child_indices[i] = 0;
            }
        }
    }
    if (head == record_index) {
        u16* available;

        g_effect_allocated_record_head = g_effect_state_records[record_index].next_index;
        available = &g_effect_available_record_head;
        g_effect_state_records[record_index].next_index = *available;
        *available = head;
    } else {
        u16* available_after_unlink;

        while ((cur = g_effect_state_records[head].next_index) != record_index) {
            head = cur;
        }
        g_effect_state_records[head].next_index = g_effect_state_records[cur].next_index;
        available_after_unlink = &g_effect_available_record_head;
        g_effect_state_records[cur].next_index = *available_after_unlink;
        *available_after_unlink = cur;
    }
    g_effect_state_records[record_index].flags &= ~EFFECT_RECORD_FLAG_ALLOCATED;
}

/* Clears a record's child-timeline state and sets the effect target it plays
 * on. */
static void reset_child_timeline(effect_record_t* record, s16 target_index) {
    s32 index;

    for (index = 0; index < EFFECT_CHILD_TRACK_RESET_SLOT_COUNT; index++) {
        record->timeline.state.child.step[index] = 0;
        record->timeline.state.child.remaining.reset_slots[index] = 0;
        record->timeline.state.child.keyframe.reset_slots[index] = 0;
    }
    record->timeline.frame = 0;
    record->timeline.target_index = target_index;
}

/* Clear all 26 16-bit values in each bank, including the extra reset slots. */
static void reset_parent_timeline(effect_record_t* record) {
    s32 index;

    for (index = 0; index < EFFECT_PARENT_TRACK_RESET_SLOT_COUNT; index++) {
        record->timeline.state.parent.step.reset_slots[index] = 0;
        record->timeline.state.parent.remaining.reset_slots[index] = 0;
        record->timeline.state.parent.keyframe.reset_slots[index] = 0;
    }
    record->timeline.state.parent.spawn_countdown = 0;
    record->timeline.frame = 0;
    record->timeline.state.parent.spawned_count = 0;
}

/* Allocate an effect state record for a script and reset its per-handler state.
 * Returns the record index, or 0 when none is available. */
static s16 start_script_instance(const u8* script, s16 start_pc, s16 parent_index) {
    s16 index = alloc_script_instance();
    s16 i;
    effect_record_t* record;

    if (index == 0) {
        return 0;
    }
    record = &g_effect_state_records[index];
    record->parent_index = parent_index;
    record->script = script;
    record->pc = start_pc;
    for (i = 0; i < EFFECT_SCRIPT_COUNTER_COUNT; i++) {
        record->counters[i] = 0;
        record->child_indices[i] = 0;
    }
    for (i = 0; i < EFFECT_RECORD_CALLBACK_SLOT_COUNT; i++) {
        record->callbacks[i] = 0;
        record->callback_phase[i] = EFFECT_CALLBACK_PHASE_IDLE;
        record->work_slots[i] = 0;
    }
    record->flags = EFFECT_RECORD_FLAG_ALLOCATED;
    record->work_head = 0;
    record->work_count = 0;
    record->frame_counter = -1;
    reset_child_timeline(record, 0);
    reset_parent_timeline(record);
    return index;
}

/* EFFECT_OPCODE_INVALID (0x2e)
 * Also every opcode after it through 0x77: calls the empty stub reporter and returns no defined value. In retail
 * $v0 still holds this handler's address, which run_script_instance treats as 'continue'
 * without the pc moving, so an invalid opcode hangs the script loop. */
static effect_script_result_e effect_opcode_invalid(effect_record_t* unused_record) {
    system_report(1, 0x22);
    /* Retail leaves the dispatch result undefined after an invalid opcode. */
}

/* EFFECT_OPCODE_JUMP_AND_YIELD (0x00)
 * Jump to the script offset in the second 16-bit value and end the
 * record's run for this frame. */
static effect_script_result_e effect_opcode_jump_and_yield(effect_record_t* record) {
    record->pc = get_current_script_instruction(record)->immediate.value;
    return EFFECT_SCRIPT_RESULT_YIELD;
}

/* EFFECT_OPCODE_JUMP (0x01)
 * Jump to the script offset in the second 16-bit value. */
static effect_script_result_e effect_opcode_jump(effect_record_t* record) {
    record->pc = get_current_script_instruction(record)->immediate.value;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SPAWN_CHILD (0x02)
 * Start a child record at the script offset in the second 16-bit value, parented to the
 * running record, and keep its index in the child slot named by the high nibble of the second
 * byte; slots above 3 are not kept. */
static effect_script_result_e effect_opcode_spawn_child(effect_record_t* record) {
    effect_script_parameters_t parameters;
    s16 slot;
    s16 child;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);

    parameters = instruction->header.parameters;
    slot = parameters.child.slot;
    child = start_script_instance(record->script, instruction->immediate.value, g_effect_current_record_index);
    if (slot < EFFECT_SCRIPT_CHILD_SLOT_COUNT) {
        record->child_indices[slot] = child;
    }
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_FREE_CHILD (0x03)
 * Free the child record in the child slot named by bits 4-5 of
 * the instruction's second byte. */
static effect_script_result_e effect_opcode_free_child(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    s16 child = record->child_indices[parameters.free_child.slot];
    if (child != 0)
        free_script_instance(child);
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_END (0x04)
 * End the script; run_script_instance's caller then frees the
 * record. */
static effect_script_result_e effect_opcode_end(effect_record_t* unused_record) {
    return EFFECT_SCRIPT_RESULT_ABORT;
}

/* EFFECT_OPCODE_STORE_HIGH_NIBBLE (0x05)
 * Store the high nibble of the instruction's second byte.
 * Retail clears this global before the script runs but never reads it. */
static effect_script_result_e effect_opcode_store_high_nibble(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);

    effect_script_parameters_t parameters = instruction->header.parameters;
    g_effect_opcode_store_high_nibble_value = parameters.opcode_05.high_nibble;
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_REGISTER_NATIVE_CALLBACK (0x06)
 * Put the native callback whose catalog id is the second 16-bit value in the
 * callback slot named by the top six bits of the instruction's second byte.
 * A particle keyframe whose action names the slot binds it to the record. */
static effect_script_result_e effect_opcode_register_native_callback(effect_record_t* record) {
    const effect_script_instruction_t* command = get_current_script_instruction(record);
    effect_script_parameters_t parameters = command->header.parameters;
    u32 slot = parameters.callback.slot;
    g_effect_callback_slots[slot] = get_native_callback(command->immediate.value);
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_CALL_NATIVE_CALLBACK (0x07)
 * Call the native callback whose catalog id is the second 16-bit value with
 * the record index and the top six bits of the instruction's second byte as
 * its callback slot, and remember it in the record. */
static effect_script_result_e effect_opcode_call_native_callback(effect_record_t* record) {
    const effect_script_instruction_t* command = get_current_script_instruction(record);
    effect_script_parameters_t parameters = command->header.parameters;
    u32 slot = parameters.callback.slot;
    effect_callback_t handler = get_native_callback(command->immediate.value);
    record->last_native_callback = handler;
    handler(record->record_index, slot, 0, 0);
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SET_CAMERA_POSITION (0x08)
 * Move the camera to the position in the three 16-bit values that
 * follow (x, y, z in world units). */
static effect_script_result_e effect_opcode_set_camera_position(effect_record_t* record) {
    VECTOR coords;

    /* Opcodes 08, 0b and 0e find the instruction again for each component: the bytes reload it. */
    setVector(&coords, get_current_script_instruction(record)->vector.x * ONE,
        get_current_script_instruction(record)->vector.y * ONE, get_current_script_instruction(record)->vector.z * ONE);
    camera_set_real_coords(&coords);
    record->pc += 8;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SAVE_CAMERA_POSITION (0x09)
 * Save the camera position (opcode 0a restores it). */
static effect_script_result_e effect_opcode_save_camera_position(effect_record_t* record) {
    camera_save_real_coords();
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_RESTORE_CAMERA_POSITION (0x0a)
 * Restore the camera position opcode 09 saved. */
static effect_script_result_e effect_opcode_restore_camera_position(effect_record_t* record) {
    camera_restore_real_coords();
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SET_CAMERA_ROTATION (0x0b)
 * Set the camera rotation from the three 16-bit values that follow. */
static effect_script_result_e effect_opcode_set_camera_rotation(effect_record_t* record) {
    SVECTOR rotation;

    setVector(&rotation, get_current_script_instruction(record)->vector.x,
        get_current_script_instruction(record)->vector.y, get_current_script_instruction(record)->vector.z);
    camera_set_rotation(&rotation);
    record->pc += 8;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SAVE_CAMERA_ROTATION (0x0c)
 * Save the camera rotation (opcode 0d restores it). */
static effect_script_result_e effect_opcode_save_camera_rotation(effect_record_t* record) {
    camera_save_rotation();
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_RESTORE_CAMERA_ROTATION (0x0d)
 * Restore the camera rotation opcode 0c saved. */
static effect_script_result_e effect_opcode_restore_camera_rotation(effect_record_t* record) {
    camera_restore_rotation();
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SET_CAMERA_ZOOM (0x0e)
 * Set the camera zoom from the three 16-bit values that follow (ONE is
 * no zoom). */
static effect_script_result_e effect_opcode_set_camera_zoom(effect_record_t* record) {
    VECTOR zoom;

    setVector(&zoom, get_current_script_instruction(record)->vector.x, get_current_script_instruction(record)->vector.y,
        get_current_script_instruction(record)->vector.z);
    camera_set_zoom(&zoom);
    record->pc += 8;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SAVE_CAMERA_ZOOM (0x0f)
 * Save the camera zoom (opcode 24 restores it). */
static effect_script_result_e effect_opcode_save_camera_zoom(effect_record_t* record) {
    camera_save_zoom();
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SET_SELECTED_COUNTER (0x10)
 * Set the counter selected by the top two bits of the
 * instruction's second byte to the second 16-bit value. */
static effect_script_result_e effect_opcode_set_selected_counter(effect_record_t* record) {
    effect_script_parameters_t parameters;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);

    parameters = instruction->header.parameters;
    record->counters[parameters.counter.slot] = instruction->immediate.value;
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_COUNTER_EQUAL (0x11)
 * Jump to the offset in the third 16-bit value when the counter
 * selected by the top two bits of the second byte equals the second 16-bit value;
 * otherwise step over the 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_counter_equal(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    if (record->counters[parameters.counter.slot] == instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_COUNTER_AT_LEAST (0x12)
 * Jump to the offset in the third 16-bit value when the counter selected by the top two
 * bits of the second byte is at least the second 16-bit value; otherwise step over the 6-byte
 * instruction. */
static effect_script_result_e effect_opcode_jump_if_counter_at_least(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    if (record->counters[parameters.counter.slot] >= instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_COUNTER_GREATER (0x13)
 * Jump to the offset in the third 16-bit value when the counter
 * selected by the top two bits of the second byte exceeds the second
 * 16-bit value; otherwise step over the 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_counter_greater(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    if (record->counters[parameters.counter.slot] > instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_COUNTER_AT_MOST (0x14)
 * Jump to the offset in the third 16-bit value when the counter
 * selected by the top two bits of the second byte is at most the second
 * 16-bit value; otherwise step over the 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_counter_at_most(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    if (record->counters[parameters.counter.slot] <= instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_COUNTER_LESS (0x15)
 * Jump to the offset in the third 16-bit value when the counter
 * selected by the top two bits of the second byte is below the second
 * 16-bit value; otherwise step over the 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_counter_less(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    if (record->counters[parameters.counter.slot] < instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_PARTICLE_COUNT_EQUAL (0x16)
 * Jump to the offset in the third 16-bit value when the record has exactly as many
 * particles as the second 16-bit value; otherwise step over the 6-byte instruction. Retail scripts
 * test 0 to end once the last particle is gone. */
static effect_script_result_e effect_opcode_jump_if_particle_count_equal(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    if (record->work_count == instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_PARTICLE_COUNT_GREATER (0x17)
 * Jump to the offset in the third 16-bit value when the record has
 * more particles than the second 16-bit value says; otherwise step over the
 * 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_particle_count_greater(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    if (instruction->branch.comparison < record->work_count) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_PARTICLE_COUNT_LESS (0x18)
 * Jump to the offset in the third 16-bit value when the record has
 * fewer particles than the second 16-bit value says; otherwise step over the
 * 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_particle_count_less(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    if (record->work_count < instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_CHILD_COUNT_EQUAL (0x19)
 * Jump to the offset in the third 16-bit value when the number of
 * occupied child slots equals the second 16-bit value; otherwise step over the
 * 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_child_count_equal(effect_record_t* record) {
    s16 i;
    s16 count;
    s16 target = get_current_script_instruction(record)->branch.comparison;

    count = 0;
    for (i = 0; i < EFFECT_SCRIPT_CHILD_SLOT_COUNT; i++) {
        if (record->child_indices[i] != 0) {
            count++;
        }
    }
    if (count == target) {
        record->pc = get_current_script_instruction(record)->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_CHILD_ACTIVE (0x1a)
 * Jump to the offset in the second 16-bit value when the child slot named by the second
 * byte's high nibble holds a record; otherwise step over the 4-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_child_active(effect_record_t* record) {
    effect_script_parameters_t parameters;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);

    parameters = instruction->header.parameters;
    if (record->child_indices[parameters.child.slot] != 0) {
        record->pc = instruction->immediate.value;
    } else {
        record->pc += 4;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_CHILD_INACTIVE (0x1b)
 * Jump to the offset in the second 16-bit value when the child slot
 * named by the second byte's high nibble is empty; otherwise step over the
 * 4-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_child_inactive(effect_record_t* record) {
    effect_script_parameters_t parameters;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);

    parameters = instruction->header.parameters;
    if (record->child_indices[parameters.child.slot] == 0) {
        record->pc = instruction->immediate.value;
    } else {
        record->pc += 4;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_COUNTER_NOT_EQUAL (0x1c)
 * Jump to the offset in the third 16-bit value when the counter
 * selected by the second byte's top two bits differs from the second
 * 16-bit value; otherwise step over the 6-byte instruction. */
static effect_script_result_e effect_opcode_jump_if_counter_not_equal(effect_record_t* record) {
    effect_script_parameters_t parameters;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);

    parameters = instruction->header.parameters;
    if (record->counters[parameters.counter.slot] != instruction->branch.comparison) {
        record->pc = instruction->branch.target_offset;
    } else {
        record->pc += 6;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_AFTER_CHILD_TIMELINE_DURATION (0x1d)
 * Jump to the offset in the second 16-bit value once the record's
 * timeline frame reaches the child timeline's duration; otherwise step over
 * the 4-byte instruction. */
static effect_script_result_e effect_opcode_jump_after_child_timeline_duration(effect_record_t* record) {
    if (record->timeline.frame >= g_effect_child_timeline->duration) {
        const effect_script_instruction_t* instruction = get_current_script_instruction(record);

        record->pc = instruction->immediate.value;
    } else {
        record->pc += 4;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_AFTER_TOTAL_DURATION (0x1e)
 * Jump to the offset in the second 16-bit value once the record's
 * timeline frame reaches the end of the parent timeline (phase 1, a spawn
 * delay for each target after the first, the last child's duration and phase
 * 2); otherwise step over the 4-byte instruction. */
static effect_script_result_e effect_opcode_jump_after_total_duration(effect_record_t* record) {
    effect_timeline_t* timing = g_effect_timeline;

    if (record->timeline.frame >= timing->phase1_duration + timing->phase2_duration
            + (g_effect_context.target_count - 1) * timing->spawn_delay + timing->child.duration) {
        const effect_script_instruction_t* instruction = get_current_script_instruction(record);

        record->pc = instruction->immediate.value;
    } else {
        record->pc += 4;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_JUMP_IF_TARGET_COUNT_EQUAL (0x1f)
 * Jump when the target count equals the header's six-bit selector.
 * Retail scripts use zero to end an effect with no targets. */
static effect_script_result_e effect_opcode_jump_if_target_count_equal(effect_record_t* record) {
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    effect_script_parameters_t parameters = instruction->header.parameters;
    if (g_effect_context.target_count == parameters.targets.count) {
        record->pc = instruction->immediate.value;
    } else {
        record->pc += 4;
    }
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_INCREMENT_SELECTED_COUNTER (0x20)
 * Add 1 to the counter selected by the top two bits of the
 * instruction's second byte. */
static effect_script_result_e effect_opcode_increment_selected_counter(effect_record_t* record) {
    effect_script_parameters_t parameters;

    parameters = get_current_script_instruction(record)->header.parameters;
    record->counters[parameters.counter.slot]++;
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_DECREMENT_SELECTED_COUNTER (0x21)
 * Subtract 1 from the counter selected by the top two bits of the
 * instruction's second byte. */
static effect_script_result_e effect_opcode_decrement_selected_counter(effect_record_t* record) {
    effect_script_parameters_t parameters;

    parameters = get_current_script_instruction(record)->header.parameters;
    record->counters[parameters.counter.slot]--;
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_ADD_IMMEDIATE_TO_SELECTED_COUNTER (0x22)
 * Add the second 16-bit value to the counter selected by the top two
 * bits of the instruction's second byte. */
static effect_script_result_e effect_opcode_add_immediate_to_selected_counter(effect_record_t* record) {
    effect_script_parameters_t parameters;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    u16 amount;

    parameters = instruction->header.parameters;
    amount = instruction->immediate.value;
    record->counters[parameters.counter.slot] += amount;
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SUBTRACT_IMMEDIATE_FROM_SELECTED_COUNTER (0x23)
 * Subtract the second 16-bit value from the counter selected by the
 * top two bits of the instruction's second byte. */
static effect_script_result_e effect_opcode_subtract_immediate_from_selected_counter(effect_record_t* record) {
    effect_script_parameters_t parameters;
    const effect_script_instruction_t* instruction = get_current_script_instruction(record);
    u16 amount;

    parameters = instruction->header.parameters;
    amount = instruction->immediate.value;
    record->counters[parameters.counter.slot] -= amount;
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_RESTORE_CAMERA_ZOOM (0x24)
 * Restore the camera zoom opcode 0f saved. */
static effect_script_result_e effect_opcode_restore_camera_zoom(effect_record_t* record) {
    camera_restore_zoom();
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/*
 * EFFECT_OPCODE_UPDATE_ALL_PARTICLES (0x25)
 * Update every particle on the record's work list.
 *
 * Loads the camera matrix into the GTE and integrates the list's motion. Each
 * particle then ends its life once it is within a non-zero homing threshold
 * of its anchor on all three axes, runs its kind handler, spawns its mid-life
 * child and advances its curve frame. When its countdown (or, for lifetime
 * -1, its animation) ends it spawns its death child and is freed.
 *
 * The loop's locals are declared in its body: the block note ahead of the
 * exit test stops GCC from rolling the test to the loop end, which keeps the
 * target's top-tested loop. The death child is tested with an if/else chain
 * whose arms are identical (cross-jumping merges them): `mode == 1 || mode ==
 * 2` is folded into an unsigned range test that the target does not contain.
 */
static effect_script_result_e effect_opcode_update_all_particles(effect_record_t* record) {
    effect_work_record_t* work = record->work_head;

    gte_SetRotMatrix(&g_camera_matrix);
    gte_SetTransMatrix(&g_camera_matrix);
    effect_particle_integrate_motion(record->work_head);

    for (;;) {
        effect_work_record_t* node;
        s32 threshold;
        s32 delta;

        if (work == 0) {
            break;
        }
        node = work;
        threshold
            = (node->flags & EFFECT_EMITTER_FLAG_ARRIVAL_DISTANCE_MASK) >> EFFECT_EMITTER_FLAG_ARRIVAL_DISTANCE_SHIFT;
        work = node->next;
        if (threshold != 0) {
            delta = (node->motion.position.x >> 12) - node->target.x;
            if (delta < threshold && -threshold < delta) {
                delta = (node->motion.position.y >> 12) - node->target.y;
                if (delta < threshold && -threshold < delta) {
                    delta = (node->motion.position.z >> 12) - node->target.z;
                    if (delta < threshold && -threshold < delta) {
                        node->lifetime = EFFECT_PARTICLE_LIFETIME_ANIMATION_DRIVEN;
                    }
                }
            }
        }

        g_effect_particle_render_handlers[(u16)node->kind_flags >> 12](record, node);

        if ((node->flags & EFFECT_EMITTER_FLAG_CHILD_MID_LIFE_MASK) == EFFECT_EMITTER_FLAG_CHILD_MID_LIFE_MODE_1
            || (node->flags & EFFECT_EMITTER_FLAG_CHILD_MID_LIFE_MASK) == EFFECT_EMITTER_FLAG_CHILD_MID_LIFE_MODE_2) {
            effect_emitter_spawn_particles(
                record->record_index, record->frame_counter, node->child_emitter_mid_life, node);
        }

        node->curve_frame++;
        if (node->curve_frame == EFFECT_ANIMATION_CURVE_FRAMES) {
            node->curve_frame = 0;
        }

        if (node->lifetime == EFFECT_PARTICLE_LIFETIME_ANIMATION_DRIVEN) {
            if (node->data->frame_timer != 0) {
                continue;
            }
        } else if (--node->lifetime != 0) {
            continue;
        }

        if ((node->flags & EFFECT_EMITTER_FLAG_CHILD_ON_DEATH_MASK) == EFFECT_EMITTER_FLAG_CHILD_ON_DEATH_MODE_1) {
            effect_emitter_spawn_particles(
                record->record_index, record->frame_counter, node->child_emitter_on_death, node);
        } else if ((node->flags & EFFECT_EMITTER_FLAG_CHILD_ON_DEATH_MASK)
            == EFFECT_EMITTER_FLAG_CHILD_ON_DEATH_MODE_2) {
            effect_emitter_spawn_particles(
                record->record_index, record->frame_counter, node->child_emitter_on_death, node);
        }
        effect_particle_free_record(record->record_index, node);
    }

    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_SPAWN_EMITTER_PARTICLES (0x26)
 * Spawn this frame's particles of the emitter named by bits 10-13
 * of the 16-bit instruction header, at the record's frame counter. */
static effect_script_result_e effect_opcode_spawn_emitter_particles(effect_record_t* record) {
    /* A 16-bit header cache preserves the address operands; a direct field read changes them. */
    u16 header;

    header = get_current_script_header(record);

    effect_emitter_spawn_particles(record->record_index, record->frame_counter, (header >> 10) & 0xf, 0);
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_INIT_PARTICLE_PHYSICS (0x27)
 * Take the gravity vector and the inertia threshold from the
 * effect file's particle-system section. */
static effect_script_result_e effect_opcode_init_particle_physics(effect_record_t* record) {
    effect_set_gravity(&g_effect_geometry_table->gravity);
    effect_set_inertia_threshold(g_effect_geometry_table->inertia_threshold);
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/*
 * Dispatch one keyframe's action flags to a single effect target: bits 4-6
 * and 8-15 trigger unit reactions (bit 3 selects the caster entry), bits 0-2
 * register a callback slot.
 */
static void run_keyframe_actions(u16 flags, u8 target, effect_record_t* state) {
    s32 map_unit_id;
    u32 animation;
    u16 slot;

    if (flags & EFFECT_KEYFRAME_ACTION_FLAG_CASTER_ONLY) {
        map_unit_id = -1;
        if (g_effect_context.targets[EFFECT_CASTER_ENTRY].target_type == EFFECT_TARGET_TYPE_UNIT) {
            map_unit_id = g_effect_context.targets[EFFECT_CASTER_ENTRY].data.unit.map_unit_id;
        }
    } else {
        map_unit_id = -1;
        if (g_effect_context.targets[target].target_type == EFFECT_TARGET_TYPE_UNIT) {
            map_unit_id = g_effect_context.targets[target].data.unit.map_unit_id;
        }
    }
    if ((flags & EFFECT_KEYFRAME_ACTION_FLAG_POST_ACTION_DISPLAY) && map_unit_id != -1) {
        result_map_unit_prepare_display(map_unit_id);
    }
    if ((flags & EFFECT_KEYFRAME_ACTION_FLAG_UPDATE_DISPLAY) && map_unit_id != -1) {
        map_unit_update_display(map_unit_id);
    }
    if ((flags & EFFECT_KEYFRAME_ACTION_FLAG_TARGET_ANIMATION) && map_unit_id != -1) {
        action_map_unit_start_target_response(map_unit_id);
    }
    animation = (flags & EFFECT_KEYFRAME_ACTION_ANIMATION_MASK) >> EFFECT_KEYFRAME_ACTION_ANIMATION_SHIFT;
    if (animation != 0 && map_unit_id != -1) {
        animation_map_unit_request(map_unit_id, animation);
    }
    if (flags & EFFECT_KEYFRAME_ACTION_CALLBACK_MASK) {
        slot = (flags & EFFECT_KEYFRAME_ACTION_CALLBACK_MASK) - 1;
        state->callback_phase[slot] = EFFECT_CALLBACK_PHASE_INIT;
        state->callbacks[slot] = g_effect_callback_slots[slot];
    }
}

/* Pick the sound id effect sound channel channel plays next, by the channel's mode and how many
 * times it has been used; each call counts one use. A mode above 4 has no case: retail then
 * returns whatever the caller left in $a2. */
static s32 select_sound_id(s32 channel) {
    s32 count = g_effect_sound_call_counts[channel]++;
    s32 sound;

    switch (g_effect_flags_section->channels[channel].mode) {
    case EFFECT_SOUND_MODE_FIRST:
        sound = g_effect_flags_section->channels[channel].sound_ids[0];
        break;
    case EFFECT_SOUND_MODE_ALTERNATE:
        sound = g_effect_flags_section->channels[channel].sound_ids[count & 1];
        break;
    case EFFECT_SOUND_MODE_FIRST_THEN_SECOND:
        if (count == 0) {
            sound = g_effect_flags_section->channels[channel].sound_ids[0];
        } else {
            sound = g_effect_flags_section->channels[channel].sound_ids[1];
        }
        break;
    case EFFECT_SOUND_MODE_FIRST_THEN_ALTERNATE:
        if (count != 0) {
            sound = g_effect_flags_section->channels[channel].sound_ids[1 + (count & 1)];
        } else {
            sound = g_effect_flags_section->channels[channel].sound_ids[0];
        }
        break;
    case EFFECT_SOUND_MODE_CYCLE:
        sound = g_effect_flags_section->channels[channel].sound_ids[count % 3];
        break;
    }
    return sound;
}

/* EFFECT_OPCODE_STEP_CHILD_TIMELINE (0x28)
 * Advance the record's child timeline one frame for its target: the particle channels,
 * the surroundings, caster, target and screen color tracks and the sound tracks. The root record
 * also drives the camera keyframes, and EFFECT_FLAG_TIMING_CURVE_CHILD sets the time scale. A
 * reflected hit instead starts the Reflect animation on a unit target and jumps to the child
 * timeline's end. */
static effect_script_result_e effect_opcode_step_child_timeline(effect_record_t* record) {
    map_background_gradient_colors_t colors;
    effect_context_t init;
    effect_record_timeline_t* timeline;
    effect_keyframe_table_t* table;
    effect_palette_track_t* track;
    effect_background_track_t* screen;
    effect_child_sound_track_t* sound;
    s32 i;
    s16 k;
    s16 surroundings_keyframe;
    s16 caster_keyframe;
    s16 target_keyframe;
    s16 screen_keyframe;
    s16 sound_keyframe;
    s32 index;
    s32 preset;
    s32 sel;
    u16* actions;
    u16 slot;
    s16 step;
    s16 red;
    s16 green;
    s16 blue;
    u8 target;
    s32 mode;
    s32 kind;
    s32 sound_index;

    target = record->timeline.target_index;
    timeline = &record->timeline;

    if (g_effect_context.targets[target].data.unit.result_animation != EFFECT_HIT_REFLECTED) {
        for (i = 0; i < EFFECT_PARTICLE_CHANNEL_COUNT; i++) {
            table = &g_effect_child_timeline->particle[i];
            if (timeline->state.child.remaining.tracks.particle[i] == 0) {
                /* Keyframe 0 is the start: enter keyframe 1 and run its actions. */
                if (timeline->state.child.keyframe.tracks.particle[i] == 0) {
                    timeline->state.child.remaining.tracks.particle[i] = table->frame_start[1] - table->frame_start[0];
                    timeline->state.child.step[i] = 0;
                    timeline->state.child.keyframe.tracks.particle[i]++;
                    run_keyframe_actions(table->action[1], target, record);
                }
                /* Pass through keyframes of zero length, running each one's actions. */
                while (timeline->state.child.remaining.tracks.particle[i] == 0) {
                    k = timeline->state.child.keyframe.tracks.particle[i];
                    timeline->state.child.keyframe.tracks.particle[i] = k + 1;
                    timeline->state.child.remaining.tracks.particle[i]
                        = table->frame_start[k + 1] - table->frame_start[k];
                    timeline->state.child.step[i] = 0;
                    run_keyframe_actions(table->action[k + 1], target, record);
                }
            }

            /* emitter holds the emitter index plus one; 0 means the keyframe spawns nothing. */
            index = table->emitter[timeline->state.child.keyframe.tracks.particle[i] - 1];
            if (index != 0) {
                step = timeline->state.child.step[i]++;
                actions = table->action;
                sel = actions[timeline->state.child.keyframe.tracks.particle[i]] & EFFECT_KEYFRAME_ACTION_CALLBACK_MASK;
                if (sel != 0) {
                    slot = sel - 1;
                    /* With two frames left in the keyframe, the callback runs in its destroy phase. */
                    if (timeline->state.child.remaining.tracks.particle[i] == 2) {
                        record->callback_phase[slot] = EFFECT_CALLBACK_PHASE_DESTROY;
                    }
                    record->callbacks[slot](record->record_index, slot, index - 1, step);
                } else {
                    effect_emitter_spawn_particles(record->record_index, step, index - 1, 0);
                }
            }

            timeline->state.child.remaining.tracks.particle[i]--;
        }

        track = &g_effect_child_timeline->surroundings;
        surroundings_keyframe = timeline->state.child.keyframe.tracks.surroundings;
        if (surroundings_keyframe < track->count - 1) {
            if (timeline->state.child.remaining.tracks.surroundings == 0) {
                timeline->state.child.keyframe.tracks.surroundings = surroundings_keyframe + 1;
                index = surroundings_keyframe;
                /* Track durations count units of 8 frames; 0 still takes one frame. */
                i = track->duration[index];
                if (i == 0) {
                    i = 1;
                } else {
                    i *= 8;
                }
                timeline->state.child.remaining.tracks.surroundings = i;
                preset = track->preset[index];
                if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                    red = track->color[index].r;
                    green = track->color[index].g;
                    blue = track->color[index].b;
                    map_palette_color_field(
                        preset & EFFECT_COLOR_KEYFRAME_MODE_MASK, track->duration[index], red, green, blue);
                    for (i = 0; i < g_effect_context.spectator_count; i++) {
                        sprite_palette_apply_modulation_to_units(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK,
                            track->duration[index], g_effect_context.spectator_ids[i], red, green, blue);
                    }
                    /* The darkness color has 8-bit channels; the offsets are 5-bit palette steps. */
                    if (!(g_weather_flags & WEATHER_FLAG_IGNORE_WEATHER)) {
                        map_light_start_darkness_blend(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK, track->duration[index],
                            red * 8, green * 8, blue * 8);
                    }
                }
            }
            timeline->state.child.remaining.tracks.surroundings--;
        }

        track = &g_effect_child_timeline->caster;
        caster_keyframe = timeline->state.child.keyframe.tracks.caster;
        if (caster_keyframe < track->count - 1) {
            if (timeline->state.child.remaining.tracks.caster == 0) {
                timeline->state.child.keyframe.tracks.caster = caster_keyframe + 1;
                index = caster_keyframe;
                i = track->duration[index];
                if (i == 0) {
                    i = 1;
                } else {
                    i *= 8;
                }
                timeline->state.child.remaining.tracks.caster = i;
                preset = track->preset[index];
                if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                    red = track->color[index].r;
                    green = track->color[index].g;
                    blue = track->color[index].b;
                    if (g_effect_context.targets[EFFECT_CASTER_ENTRY].target_type == EFFECT_TARGET_TYPE_UNIT) {
                        sprite_palette_apply_modulation_to_units(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK,
                            track->duration[index], g_effect_context.targets[EFFECT_CASTER_ENTRY].data.unit.map_unit_id,
                            red, green, blue);
                    }
                }
            }
            timeline->state.child.remaining.tracks.caster--;
        }

        track = &g_effect_child_timeline->target;
        target_keyframe = timeline->state.child.keyframe.tracks.target;
        if (target_keyframe < track->count - 1) {
            if (timeline->state.child.remaining.tracks.target == 0) {
                timeline->state.child.keyframe.tracks.target = target_keyframe + 1;
                index = target_keyframe;
                i = track->duration[index];
                if (i == 0) {
                    i = 1;
                } else {
                    i *= 8;
                }
                timeline->state.child.remaining.tracks.target = i;
                preset = track->preset[index];
                if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                    red = track->color[index].r;
                    green = track->color[index].g;
                    blue = track->color[index].b;
                    if (g_effect_context.targets[target].target_type == EFFECT_TARGET_TYPE_UNIT) {
                        sprite_palette_apply_modulation_to_units(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK,
                            track->duration[index], g_effect_context.targets[target].data.unit.map_unit_id, red, green,
                            blue);
                    }
                }
            }
            timeline->state.child.remaining.tracks.target--;
        }

        screen = &g_effect_child_timeline->screen;
        screen_keyframe = timeline->state.child.keyframe.tracks.screen;
        if (screen_keyframe < screen->count - 1) {
            if (timeline->state.child.remaining.tracks.screen == 0) {
                timeline->state.child.keyframe.tracks.screen = screen_keyframe + 1;
                index = screen_keyframe;
                i = screen->duration[index];
                if (i == 0) {
                    i = 1;
                } else {
                    i *= 8;
                }
                timeline->state.child.remaining.tracks.screen = i;
                preset = screen->preset[index];
                mode = preset & EFFECT_COLOR_KEYFRAME_MODE_MASK;
                if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                    red = screen->color[index].r * 2;
                    green = screen->color[index].g * 2;
                    blue = screen->color[index].b * 2;
                    map_light_modify_background(mode, screen->duration[index], red, green, blue);
                    /* Unlike the surroundings track, this one moves the darkness only when weather is ignored. */
                    if (g_weather_flags & WEATHER_FLAG_IGNORE_WEATHER) {
                        map_light_start_darkness_blend(mode, screen->duration[index], red, green, blue);
                    }
                } else {
                    colors.colors[MAP_BACKGROUND_GRADIENT_TOP].r = screen->color[index].r;
                    colors.colors[MAP_BACKGROUND_GRADIENT_TOP].g = screen->color[index].g;
                    colors.colors[MAP_BACKGROUND_GRADIENT_TOP].b = screen->color[index].b;
                    colors.colors[MAP_BACKGROUND_GRADIENT_BOTTOM].r = screen->second_color[index].r;
                    colors.colors[MAP_BACKGROUND_GRADIENT_BOTTOM].g = screen->second_color[index].g;
                    colors.colors[MAP_BACKGROUND_GRADIENT_BOTTOM].b = screen->second_color[index].b;
                    map_light_set_background(screen->duration[index], &colors);
                    if (g_weather_flags & WEATHER_FLAG_IGNORE_WEATHER) {
                        map_light_set_darkness(screen->duration[index], &colors.colors[MAP_BACKGROUND_GRADIENT_TOP]);
                    }
                }
            }
            timeline->state.child.remaining.tracks.screen--;
        }

        for (i = 0; i < EFFECT_SOUND_TRACK_COUNT; i++) {
            sound = &g_effect_child_timeline->sound[i];
            sound_keyframe = timeline->state.child.keyframe.tracks.sound[i];
            if (sound_keyframe < sound->count) {
                if (timeline->state.child.remaining.tracks.sound[i] == 0) {
                    timeline->state.child.keyframe.tracks.sound[i] = sound_keyframe + 1;
                    index = sound_keyframe;
                    timeline->state.child.remaining.tracks.sound[i] = sound->duration[index];
                    kind = sound->channel[index];
                    /* Channel values 0 and 1 play nothing; 2 and up pick effect sound channel kind - 2. */
                    if (kind >= 2) {
                        sound_index = select_sound_id(kind - 2);
                        if (sound_index != 0) {
                            suzuki_sound_play_sfx(sound_index + g_effect_sound_data_base);
                        }
                    }
                }
                timeline->state.child.remaining.tracks.sound[i]--;
            }
        }

        if (record->parent_index == 0) {
            effect_camera_start_child_keyframe_moves(timeline->frame);
        }
        if (g_effect_flags_section->flags & EFFECT_FLAG_TIMING_CURVE_CHILD) {
            system_set_min_vsync_interval(evaluate_child_timing_curve(record));
        }
        timeline->frame++;
    } else {
        /* A reflected hit shows Reflect on a unit target and skips to the child timeline's end. */
        if (g_effect_context.targets[target].target_type == EFFECT_TARGET_TYPE_UNIT) {
            init.targets[EFFECT_CASTER_ENTRY] = g_effect_context.targets[EFFECT_CASTER_ENTRY];
            init.targets[0] = g_effect_context.targets[target];
            effect_secondary_init_animation(EFFECT_SECONDARY_ANIMATION_REFLECT, g_effect_timeline->spawn_delay, &init);
        }
        record->timeline.frame = g_effect_child_timeline->duration;
    }

    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/*
 * Dispatch one keyframe's action flags to every live effect target: bits 4-6
 * and 8-15 trigger unit reactions, and bit 3 restricts each of them to the
 * caster entry instead of the whole target list; bits 0-2 register a callback
 * slot.
 */
static void run_keyframe_actions_for_all_targets(u16 flags, effect_record_t* state) {
    s32 map_unit_id;
    u16 animation;
    u16 slot;
    s32 i;

    if (flags & EFFECT_KEYFRAME_ACTION_FLAG_CASTER_ONLY) {
        map_unit_id = -1;
        if (g_effect_context.targets[EFFECT_CASTER_ENTRY].target_type == EFFECT_TARGET_TYPE_UNIT) {
            map_unit_id = g_effect_context.targets[EFFECT_CASTER_ENTRY].data.unit.map_unit_id;
        }
    }
    if (flags & EFFECT_KEYFRAME_ACTION_FLAG_POST_ACTION_DISPLAY) {
        if (flags & EFFECT_KEYFRAME_ACTION_FLAG_CASTER_ONLY) {
            if (map_unit_id != -1) {
                result_map_unit_prepare_display(map_unit_id);
            }
        } else {
            for (i = 0; i < g_effect_context.target_count; i++) {
                if (g_effect_context.targets[i].target_type == EFFECT_TARGET_TYPE_UNIT) {
                    result_map_unit_prepare_display(g_effect_context.targets[i].data.unit.map_unit_id);
                }
            }
        }
    }
    if (flags & EFFECT_KEYFRAME_ACTION_FLAG_UPDATE_DISPLAY) {
        if (flags & EFFECT_KEYFRAME_ACTION_FLAG_CASTER_ONLY) {
            if (map_unit_id != -1) {
                map_unit_update_display(map_unit_id);
            }
        } else {
            for (i = 0; i < g_effect_context.target_count; i++) {
                if (g_effect_context.targets[i].target_type == EFFECT_TARGET_TYPE_UNIT) {
                    map_unit_update_display(g_effect_context.targets[i].data.unit.map_unit_id);
                }
            }
        }
    }
    if (flags & EFFECT_KEYFRAME_ACTION_FLAG_TARGET_ANIMATION) {
        if (flags & EFFECT_KEYFRAME_ACTION_FLAG_CASTER_ONLY) {
            if (map_unit_id != -1) {
                action_map_unit_start_target_response(map_unit_id);
            }
        } else {
            for (i = 0; i < g_effect_context.target_count; i++) {
                if (g_effect_context.targets[i].target_type == EFFECT_TARGET_TYPE_UNIT) {
                    action_map_unit_start_target_response(g_effect_context.targets[i].data.unit.map_unit_id);
                }
            }
        }
    }
    animation = (flags & EFFECT_KEYFRAME_ACTION_ANIMATION_MASK) >> EFFECT_KEYFRAME_ACTION_ANIMATION_SHIFT;
    if (animation != 0) {
        if (flags & EFFECT_KEYFRAME_ACTION_FLAG_CASTER_ONLY) {
            if (map_unit_id != -1) {
                animation_map_unit_request(map_unit_id, animation);
            }
        } else {
            for (i = 0; i < g_effect_context.target_count; i++) {
                if (g_effect_context.targets[i].target_type == EFFECT_TARGET_TYPE_UNIT) {
                    animation_map_unit_request(g_effect_context.targets[i].data.unit.map_unit_id, animation);
                }
            }
        }
    }
    if (flags & EFFECT_KEYFRAME_ACTION_CALLBACK_MASK) {
        slot = (flags & EFFECT_KEYFRAME_ACTION_CALLBACK_MASK) - 1;
        state->callback_phase[slot] = EFFECT_CALLBACK_PHASE_INIT;
        state->callbacks[slot] = g_effect_callback_slots[slot];
    }
}

/* Advances one particle channel of the parent timeline by a frame: enters the
 * keyframes that have come due, running each one's 16-bit action value for every
 * effect target, then spawns the current keyframe's emitter, through the
 * handler of the action's callback slot when it names one. The handler is
 * told to destroy its work on the call made with two frames of the keyframe
 * left. index, remaining and step are the channel's keyframe, the frames left
 * in it and the frames it has run. */
static void advance_particle_track(
    effect_record_t* state, effect_keyframe_table_t* table, s16* index, s16* remaining, s16* step) {
    s16 k;
    s32 sel;
    u16* actions;
    u16 slot;
    s32 emitter;

    if (table->last_index >= *index) {
        while (*remaining == 0) {
            k = *index;
            *index = k + 1;
            /* Integer-first pointer addition preserves the native shared-address operands. */
            run_keyframe_actions_for_all_targets(*(k + 1 + table->action), state);
            *remaining = table->frame_start[k + 1] - table->frame_start[k];
            *step = 0;
            if (table->last_index < *index) {
                return;
            }
        }
        if (table->last_index >= *index) {
            emitter = table->emitter[*index - 1];
            if (emitter != 0) {
                actions = table->action;
                sel = actions[*index] & EFFECT_KEYFRAME_ACTION_CALLBACK_MASK;
                slot = sel - 1;
                if (sel != 0) {
                    if (*remaining == 2) {
                        state->callback_phase[slot] = EFFECT_CALLBACK_PHASE_DESTROY;
                    }
                    state->callbacks[slot](state->record_index, slot, emitter - 1, *step);
                } else {
                    effect_emitter_spawn_particles(state->record_index, *step, emitter - 1, 0);
                }
                *step = *step + 1;
            }
            *remaining = *remaining - 1;
        }
    }
}

/* Advance the surroundings color track one frame.
 *
 * When an APPLY keyframe starts, its color is applied to the field, to the
 * palette of every spectator unit (those that are neither a target nor the
 * caster) and, unless the map ignores weather, to the darkness color (offsets
 * scaled to 8-bit channels). The
 * loop counter reuses the frame-count variable, which keeps both in $s0 as in
 * the target. */
static void advance_surroundings_palette_track(effect_palette_track_t* track, s16* keyframe, s16* remaining_frames) {
    s16 current;
    s32 index;
    s32 i;
    s32 preset;
    s16 red;
    s16 green;
    s16 blue;

    current = *keyframe;
    if (current < track->count - 1) {
        if (*remaining_frames == 0) {
            *keyframe = current + 1;
            index = current;
            i = track->duration[index];
            if (i != 0) {
                i *= 8;
            } else {
                i = 1;
            }
            *remaining_frames = i;
            preset = track->preset[index];
            if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                red = track->color[index].r;
                green = track->color[index].g;
                blue = track->color[index].b;
                map_palette_color_field(
                    preset & EFFECT_COLOR_KEYFRAME_MODE_MASK, track->duration[index], red, green, blue);
                for (i = 0; i < g_effect_context.spectator_count; i++) {
                    sprite_palette_apply_modulation_to_units(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK,
                        track->duration[index], g_effect_context.spectator_ids[i], red, green, blue);
                }
                if (!(g_weather_flags & WEATHER_FLAG_IGNORE_WEATHER)) {
                    map_light_start_darkness_blend(
                        preset & EFFECT_COLOR_KEYFRAME_MODE_MASK, track->duration[index], red * 8, green * 8, blue * 8);
                }
            }
        }
        *remaining_frames = *remaining_frames - 1;
    }
}

/* Advance the caster color track one frame: an APPLY keyframe recolors the
 * caster. */
static void advance_caster_palette_track(
    effect_palette_track_t* track, s16* keyframe, s16* remaining_frames, s32 caster_map_unit_id) {
    s16 current;
    s32 index;
    s32 timer;
    s32 preset;
    s8 red;
    s8 green;
    s8 blue;

    current = *keyframe;
    if (current < track->count - 1) {
        if (*remaining_frames == 0) {
            *keyframe = current + 1;
            index = current;
            timer = track->duration[index];
            if (timer != 0) {
                timer *= 8;
            } else {
                timer = 1;
            }
            *remaining_frames = timer;
            preset = track->preset[index];
            if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                red = track->color[index].r;
                green = track->color[index].g;
                blue = track->color[index].b;
                sprite_palette_apply_modulation_to_units(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK,
                    track->duration[index], caster_map_unit_id, red, green, blue);
            }
        }
        *remaining_frames = *remaining_frames - 1;
    }
}

/* Advance the target color track of the parent timeline one frame: an APPLY
 * keyframe recolors every unit target of the effect.
 *
 * The frame timer and the loop counter are separate locals here: the target
 * keeps the timer in $v0 and the counter in $s1. */
static void advance_target_palette_track(effect_palette_track_t* track, s16* keyframe, s16* remaining_frames) {
    s16 current;
    s32 index;
    s32 i;
    s32 timer;
    s32 preset;
    s16 red;
    s16 green;
    s16 blue;

    current = *keyframe;
    if (current < track->count - 1) {
        if (*remaining_frames == 0) {
            *keyframe = current + 1;
            index = current;
            timer = track->duration[index];
            if (timer != 0) {
                timer *= 8;
            } else {
                timer = 1;
            }
            *remaining_frames = timer;
            preset = track->preset[index];
            if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                red = track->color[index].r;
                green = track->color[index].g;
                blue = track->color[index].b;
                for (i = 0; i < g_effect_context.target_count; i++) {
                    if (g_effect_context.targets[i].target_type == EFFECT_TARGET_TYPE_UNIT) {
                        sprite_palette_apply_modulation_to_units(preset & EFFECT_COLOR_KEYFRAME_MODE_MASK,
                            track->duration[index], g_effect_context.targets[i].data.unit.map_unit_id, red, green,
                            blue);
                    }
                }
            }
        }
        *remaining_frames = *remaining_frames - 1;
    }
}

/* Advance the screen color track one frame.
 *
 * A starting APPLY keyframe modulates the background gradient by its doubled
 * color (and the darkness color when the map ignores weather); otherwise both
 * colors become the new gradient stops, with the first also driving the
 * darkness color when the map ignores weather. */
static void advance_map_background_track(effect_background_track_t* track, s16* keyframe, s16* remaining_frames) {
    map_background_gradient_colors_t colors;
    s16 current;
    s32 index;
    s16 duration;
    u8 preset;
    s32 mode;
    s32 red;
    s32 green;
    s32 blue;

    current = *keyframe;
    if (current < track->count - 1) {
        if (*remaining_frames == 0) {
            *keyframe = current + 1;
            index = current;
            duration = track->duration[index];
            if (duration != 0) {
                duration *= 8;
            } else {
                duration = 1;
            }
            *remaining_frames = duration;
            preset = track->preset[index];
            if (preset & EFFECT_COLOR_KEYFRAME_APPLY) {
                mode = preset & EFFECT_COLOR_KEYFRAME_MODE_MASK;
                red = track->color[index].r * 2;
                green = track->color[index].g * 2;
                blue = track->color[index].b * 2;
                map_light_modify_background(mode, track->duration[index], red, green, blue);
                if (g_weather_flags & WEATHER_FLAG_IGNORE_WEATHER) {
                    map_light_start_darkness_blend(mode, track->duration[index], red, green, blue);
                }
            } else {
                colors.colors[MAP_BACKGROUND_GRADIENT_TOP].r = track->color[index].r;
                colors.colors[MAP_BACKGROUND_GRADIENT_TOP].g = track->color[index].g;
                colors.colors[MAP_BACKGROUND_GRADIENT_TOP].b = track->color[index].b;
                colors.colors[MAP_BACKGROUND_GRADIENT_BOTTOM].r = track->second_color[index].r;
                colors.colors[MAP_BACKGROUND_GRADIENT_BOTTOM].g = track->second_color[index].g;
                colors.colors[MAP_BACKGROUND_GRADIENT_BOTTOM].b = track->second_color[index].b;
                map_light_set_background(track->duration[index], &colors);
                if (g_weather_flags & WEATHER_FLAG_IGNORE_WEATHER) {
                    map_light_set_darkness(track->duration[index], &colors.colors[MAP_BACKGROUND_GRADIENT_TOP]);
                }
            }
        }
        *remaining_frames = *remaining_frames - 1;
    }
}

/*
 * Advances one sound track of the parent timeline by a frame. The 0x1e-byte
 * track holds nine 16-bit durations at 0x00, nine channel bytes at 0x12
 * (0 and 1 none, otherwise a sound channel of the flags section + 2) and its
 * entry count at 0x1c; entering an entry plays the channel's next sound.
 * Sound ids are relative to g_effect_sound_data_base, the effect sound
 * section's id set by load_sound_section.
 */
static void advance_parent_sound_track(
    effect_sound_track_t* schedule, s16* entry_index, s16* countdown, u8* unused_sound_state) {
    s16 index = *entry_index;
    s32 effect_kind;
    s32 sound_index;

    if (index < schedule->entry_count) {
        if (*countdown == 0) {
            *entry_index = index + 1;
            *countdown = schedule->durations[index];
            effect_kind = schedule->channels[index];

            if (effect_kind >= 2) {
                sound_index = select_sound_id(effect_kind - 2);

                if (sound_index != 0) {
                    suzuki_sound_play_sfx(g_effect_sound_data_base + sound_index);
                }
            }
        }
        *countdown -= 1;
    }
}

/* EFFECT_OPCODE_STEP_PARENT_TIMELINE (0x29)
 * Advance the record's parent timeline by one frame. The second
 * 16-bit value is the script offset its child records start at.
 *
 * Before phase1_duration the phase 1 particle channels, color tracks and
 * sound tracks run (and the time scale follows the timing curve under
 * EFFECT_FLAG_TIMING_CURVE_PHASE1); afterwards one child record per effect
 * target is started, spawn_delay frames apart. Phase 2 runs from
 * phase1_duration + (target_count - 1) * spawn_delay + child_duration. The
 * camera tracks advance every frame. */
static effect_script_result_e effect_opcode_step_parent_timeline(effect_record_t* record) {
    effect_record_timeline_t* timeline;
    s32 i;
    s16 child;
    u8 unused_stack[16]; /* Unread locals that size the target's 0x48-byte frame. */

    timeline = &record->timeline;
    if (timeline->frame >= g_effect_timeline->phase1_duration) {
        while (timeline->state.parent.spawn_countdown == 0
            && timeline->state.parent.spawned_count < g_effect_context.target_count) {
            const effect_script_instruction_t* instruction = get_current_script_instruction(record);

            child = start_script_instance(record->script, instruction->immediate.value, record->record_index);
            g_effect_state_records[child].timeline.target_index = timeline->state.parent.spawned_count;
            timeline->state.parent.spawned_count++;
            timeline->state.parent.spawn_countdown += g_effect_timeline->spawn_delay;
        }
        timeline->state.parent.spawn_countdown--;
    } else {
        for (i = 0; i < EFFECT_PARTICLE_CHANNEL_COUNT; i++) {
            advance_particle_track(record, &g_effect_timeline->particle_channels[0][i],
                &timeline->state.parent.keyframe.tracks.particle[0][i],
                &timeline->state.parent.remaining.tracks.particle[0][i],
                &timeline->state.parent.step.tracks.particle[0][i]);
        }
        advance_surroundings_palette_track(&g_effect_timeline->color_tracks[0].surroundings,
            &timeline->state.parent.keyframe.tracks.surroundings[0],
            &timeline->state.parent.remaining.tracks.surroundings[0]);
        if (g_effect_context.targets[EFFECT_CASTER_ENTRY].target_type == EFFECT_TARGET_TYPE_UNIT) {
            advance_caster_palette_track(&g_effect_timeline->color_tracks[0].caster,
                &timeline->state.parent.keyframe.tracks.caster[0], &timeline->state.parent.remaining.tracks.caster[0],
                g_effect_context.targets[EFFECT_CASTER_ENTRY].data.unit.map_unit_id);
        }
        advance_target_palette_track(&g_effect_timeline->color_tracks[0].target,
            &timeline->state.parent.keyframe.tracks.target[0], &timeline->state.parent.remaining.tracks.target[0]);
        advance_map_background_track(&g_effect_timeline->color_tracks[0].screen,
            &timeline->state.parent.keyframe.tracks.screen[0], &timeline->state.parent.remaining.tracks.screen[0]);
        advance_parent_sound_track(&g_effect_timeline->sound_tracks[0][0],
            &timeline->state.parent.keyframe.tracks.sound[0][0], &timeline->state.parent.remaining.tracks.sound[0][0],
            &timeline->state.parent.step.tracks.sound[0][0][1]);
        advance_parent_sound_track(&g_effect_timeline->sound_tracks[0][1],
            &timeline->state.parent.keyframe.tracks.sound[1][0], &timeline->state.parent.remaining.tracks.sound[1][0],
            &timeline->state.parent.step.tracks.sound[1][0][1]);
        advance_parent_sound_track(&g_effect_timeline->sound_tracks[0][2],
            &timeline->state.parent.keyframe.tracks.sound[2][0], &timeline->state.parent.remaining.tracks.sound[2][0],
            &timeline->state.parent.step.tracks.sound[2][0][1]);
        if (g_effect_flags_section->flags & EFFECT_FLAG_TIMING_CURVE_PHASE1) {
            system_set_min_vsync_interval(evaluate_parent_timing_curve(record));
        }
    }
    i = g_effect_timeline->phase1_duration + (g_effect_context.target_count - 1) * g_effect_timeline->spawn_delay
        + g_effect_timeline->child.duration;
    if (timeline->frame >= i) {
        for (i = 0; i < EFFECT_PARTICLE_CHANNEL_COUNT; i++) {
            advance_particle_track(record, &g_effect_timeline->particle_channels[1][i],
                &timeline->state.parent.keyframe.tracks.particle[1][i],
                &timeline->state.parent.remaining.tracks.particle[1][i],
                &timeline->state.parent.step.tracks.particle[1][i]);
        }
        advance_surroundings_palette_track(&g_effect_timeline->color_tracks[1].surroundings,
            &timeline->state.parent.keyframe.tracks.surroundings[1],
            &timeline->state.parent.remaining.tracks.surroundings[1]);
        if (g_effect_context.targets[EFFECT_CASTER_ENTRY].target_type == EFFECT_TARGET_TYPE_UNIT) {
            advance_caster_palette_track(&g_effect_timeline->color_tracks[1].caster,
                &timeline->state.parent.keyframe.tracks.caster[1], &timeline->state.parent.remaining.tracks.caster[1],
                g_effect_context.targets[EFFECT_CASTER_ENTRY].data.unit.map_unit_id);
        }
        advance_target_palette_track(&g_effect_timeline->color_tracks[1].target,
            &timeline->state.parent.keyframe.tracks.target[1], &timeline->state.parent.remaining.tracks.target[1]);
        advance_map_background_track(&g_effect_timeline->color_tracks[1].screen,
            &timeline->state.parent.keyframe.tracks.screen[1], &timeline->state.parent.remaining.tracks.screen[1]);
        advance_parent_sound_track(&g_effect_timeline->sound_tracks[1][0],
            &timeline->state.parent.keyframe.tracks.sound[0][1], &timeline->state.parent.remaining.tracks.sound[0][1],
            &timeline->state.parent.step.tracks.sound[0][1][1]);
        advance_parent_sound_track(&g_effect_timeline->sound_tracks[1][1],
            &timeline->state.parent.keyframe.tracks.sound[1][1], &timeline->state.parent.remaining.tracks.sound[1][1],
            &timeline->state.parent.step.tracks.sound[1][1][1]);
        advance_parent_sound_track(&g_effect_timeline->sound_tracks[1][2],
            &timeline->state.parent.keyframe.tracks.sound[2][1], &timeline->state.parent.remaining.tracks.sound[2][1],
            &timeline->state.parent.step.tracks.sound[2][1][1]);
    }
    effect_camera_start_parent_keyframe_moves(timeline->frame);
    timeline->frame++;
    record->pc += 4;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_RESET_CHILD_TIMELINE (0x2a)
 * Clear the child-timeline state that opcode 28 steps and select effect target 0. */
static effect_script_result_e effect_opcode_reset_child_timeline(effect_record_t* record) {
    reset_child_timeline(record, 0);
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_RESET_PARENT_TIMELINE (0x2b)
 * Clear the parent-timeline state (frame, spawn counters and
 * keyframe tracks) that opcode 29 steps. */
static effect_script_result_e effect_opcode_reset_parent_timeline(effect_record_t* record) {
    reset_parent_timeline(record);
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_NOP_2C (0x2c)
 * Nothing. */
static effect_script_result_e effect_opcode_nop_2c(effect_record_t* record) {
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* EFFECT_OPCODE_NOP_2D (0x2d)
 * Nothing. */
static effect_script_result_e effect_opcode_nop_2d(effect_record_t* record) {
    record->pc += 2;
    return EFFECT_SCRIPT_RESULT_CONTINUE;
}

/* Handlers by opcode; EFFECT_OPCODE_INVALID's handler also fills every slot after it. */
// clang-format off
static effect_script_result_e (*s_effect_opcode_handlers[120])(effect_record_t*) = {
    [EFFECT_OPCODE_JUMP_AND_YIELD]                           = effect_opcode_jump_and_yield,
    [EFFECT_OPCODE_JUMP]                                     = effect_opcode_jump,
    [EFFECT_OPCODE_SPAWN_CHILD]                              = effect_opcode_spawn_child,
    [EFFECT_OPCODE_FREE_CHILD]                               = effect_opcode_free_child,
    [EFFECT_OPCODE_END]                                      = effect_opcode_end,
    [EFFECT_OPCODE_STORE_HIGH_NIBBLE]                        = effect_opcode_store_high_nibble,
    [EFFECT_OPCODE_REGISTER_NATIVE_CALLBACK]                 = effect_opcode_register_native_callback,
    [EFFECT_OPCODE_CALL_NATIVE_CALLBACK]                     = effect_opcode_call_native_callback,
    [EFFECT_OPCODE_SET_CAMERA_POSITION]                      = effect_opcode_set_camera_position,
    [EFFECT_OPCODE_SAVE_CAMERA_POSITION]                     = effect_opcode_save_camera_position,
    [EFFECT_OPCODE_RESTORE_CAMERA_POSITION]                  = effect_opcode_restore_camera_position,
    [EFFECT_OPCODE_SET_CAMERA_ROTATION]                      = effect_opcode_set_camera_rotation,
    [EFFECT_OPCODE_SAVE_CAMERA_ROTATION]                     = effect_opcode_save_camera_rotation,
    [EFFECT_OPCODE_RESTORE_CAMERA_ROTATION]                  = effect_opcode_restore_camera_rotation,
    [EFFECT_OPCODE_SET_CAMERA_ZOOM]                          = effect_opcode_set_camera_zoom,
    [EFFECT_OPCODE_SAVE_CAMERA_ZOOM]                         = effect_opcode_save_camera_zoom,
    [EFFECT_OPCODE_SET_SELECTED_COUNTER]                     = effect_opcode_set_selected_counter,
    [EFFECT_OPCODE_JUMP_IF_COUNTER_EQUAL]                    = effect_opcode_jump_if_counter_equal,
    [EFFECT_OPCODE_JUMP_IF_COUNTER_AT_LEAST]                 = effect_opcode_jump_if_counter_at_least,
    [EFFECT_OPCODE_JUMP_IF_COUNTER_GREATER]                  = effect_opcode_jump_if_counter_greater,
    [EFFECT_OPCODE_JUMP_IF_COUNTER_AT_MOST]                  = effect_opcode_jump_if_counter_at_most,
    [EFFECT_OPCODE_JUMP_IF_COUNTER_LESS]                     = effect_opcode_jump_if_counter_less,
    [EFFECT_OPCODE_JUMP_IF_PARTICLE_COUNT_EQUAL]             = effect_opcode_jump_if_particle_count_equal,
    [EFFECT_OPCODE_JUMP_IF_PARTICLE_COUNT_GREATER]           = effect_opcode_jump_if_particle_count_greater,
    [EFFECT_OPCODE_JUMP_IF_PARTICLE_COUNT_LESS]              = effect_opcode_jump_if_particle_count_less,
    [EFFECT_OPCODE_JUMP_IF_CHILD_COUNT_EQUAL]                = effect_opcode_jump_if_child_count_equal,
    [EFFECT_OPCODE_JUMP_IF_CHILD_ACTIVE]                     = effect_opcode_jump_if_child_active,
    [EFFECT_OPCODE_JUMP_IF_CHILD_INACTIVE]                   = effect_opcode_jump_if_child_inactive,
    [EFFECT_OPCODE_JUMP_IF_COUNTER_NOT_EQUAL]                = effect_opcode_jump_if_counter_not_equal,
    [EFFECT_OPCODE_JUMP_AFTER_CHILD_TIMELINE_DURATION]       = effect_opcode_jump_after_child_timeline_duration,
    [EFFECT_OPCODE_JUMP_AFTER_TOTAL_DURATION]                = effect_opcode_jump_after_total_duration,
    [EFFECT_OPCODE_JUMP_IF_TARGET_COUNT_EQUAL]               = effect_opcode_jump_if_target_count_equal,
    [EFFECT_OPCODE_INCREMENT_SELECTED_COUNTER]               = effect_opcode_increment_selected_counter,
    [EFFECT_OPCODE_DECREMENT_SELECTED_COUNTER]               = effect_opcode_decrement_selected_counter,
    [EFFECT_OPCODE_ADD_IMMEDIATE_TO_SELECTED_COUNTER]        = effect_opcode_add_immediate_to_selected_counter,
    [EFFECT_OPCODE_SUBTRACT_IMMEDIATE_FROM_SELECTED_COUNTER] = effect_opcode_subtract_immediate_from_selected_counter,
    [EFFECT_OPCODE_RESTORE_CAMERA_ZOOM]                      = effect_opcode_restore_camera_zoom,
    [EFFECT_OPCODE_UPDATE_ALL_PARTICLES]                     = effect_opcode_update_all_particles,
    [EFFECT_OPCODE_SPAWN_EMITTER_PARTICLES]                  = effect_opcode_spawn_emitter_particles,
    [EFFECT_OPCODE_INIT_PARTICLE_PHYSICS]                    = effect_opcode_init_particle_physics,
    [EFFECT_OPCODE_STEP_CHILD_TIMELINE]                      = effect_opcode_step_child_timeline,
    [EFFECT_OPCODE_STEP_PARENT_TIMELINE]                     = effect_opcode_step_parent_timeline,
    [EFFECT_OPCODE_RESET_CHILD_TIMELINE]                     = effect_opcode_reset_child_timeline,
    [EFFECT_OPCODE_RESET_PARENT_TIMELINE]                    = effect_opcode_reset_parent_timeline,
    [EFFECT_OPCODE_NOP_2C]                                   = effect_opcode_nop_2c,
    [EFFECT_OPCODE_NOP_2D]                                   = effect_opcode_nop_2d,
    [EFFECT_OPCODE_INVALID]                                  = effect_opcode_invalid,
    /* 0x2f through 0x77 */
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid, effect_opcode_invalid,
    effect_opcode_invalid,
};
// clang-format on

/* Run record `index`'s script from its pc, one opcode handler after another,
 * until a handler returns YIELD or ABORT. This runner returns 1 on YIELD
 * (resume next frame) and 0 on ABORT (the caller frees the record). */
static s32 run_script_instance(s16 index) {
    effect_record_t* rec;
    /* A narrow result preserves the retail sign extension before the tests. */
    s16 result;

    rec = &g_effect_state_records[index];
    for (;;) {
        result = s_effect_opcode_handlers[get_current_script_header(rec) & EFFECT_SCRIPT_OPCODE_MASK](rec);
        if (result == EFFECT_SCRIPT_RESULT_ABORT) {
            return 0;
        }
        if (result == EFFECT_SCRIPT_RESULT_YIELD) {
            return 1;
        }
    }
}
