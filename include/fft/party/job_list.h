#ifndef JOB_LIST_H
#define JOB_LIST_H

/* The job page that the Unit List, the Status screen and Formation show: building the list and its row values. */

#include "psx/types.h"

/* job list */
/* Step of the job list menus (WORLD learn and view-abilities menus, BUNIT job menu, the JOBSTTS page); each list's
 * handler returns the next step. In JOBSTTS, JOBS is job_list_update, ABILITIES is ability_list_update and CLOSE makes
 * jobstts_entrypoint close the screen. */
typedef enum menu_job_list_step {
    MENU_JOB_LIST_STEP_CLOSE = -1,
    MENU_JOB_LIST_STEP_JOBS = 0,
    MENU_JOB_LIST_STEP_ABILITIES = 1
} menu_job_list_step_e;

/* The job highlighted in the job list. */
extern s16 g_job_list_selected_id;

s32 job_list_update(void);

/* WORLD and JOBSTTS each build their own body. */
#ifdef FFT_EVENT_BUNIT
s32 job_list_build(s32 unit_id, s16* job_ids, s32 unused_2);
#else
s32 job_list_build(u8 unit_index, s16* job_ids, s32 mode);
#endif

/* row callbacks */
/* Slots of g_menu_row_callbacks that the job list display scripts call. */
typedef enum job_list_callback {
    JOB_LIST_CALLBACK_LEVEL = 0,
    JOB_LIST_CALLBACK_JP = 2,
    JOB_LIST_CALLBACK_NEXT_LEVEL_JP = 5,
    JOB_LIST_CALLBACK_TOTAL_JP = 6,
    JOB_LIST_CALLBACK_MASTERED = 13
} job_list_callback_e;

/* Row callbacks of the job lists: the menu script calls them for a row's level and JP numbers. */
extern s16 g_job_list_job_ids[];
extern s32 g_job_list_job_current_level;
extern u32 g_job_list_job_next_level_jp_requirement;

/* The JP, total JP and mastery the job list calculators last cached for the row being drawn. */
extern u32 g_job_current_jp;
extern u32 g_job_current_total_jp;
extern s32 g_job_current_mastered;

/* Row callbacks of the learn and view job lists (WORLD, BUNIT, JOBSTTS): the level and JP values of the chosen job;
 * the row is ignored. */
s32 job_list_get_level(s32 unused_row);
s32 job_list_get_next_level_jp(s32 unused_row);
s32 job_list_is_mastered(s32 unused_row);
s32 job_list_get_total_jp(s32 unused_row);
s32 job_list_get_jp(s32 unused_row);

#endif
