/*
 * The table of every rewritten routine, made of the tables of the source files.
 */
#include "valis2/valis2.h"

#include <stdlib.h>
#include <string.h>

#include "valis2/act.h"
#include "valis2/ending.h"
#include "valis2/game.h"
#include "valis2/gameplay.h"
#include "valis2/phase.h"
#include "valis2/objects.h"
#include "valis2/routines.h"
#include "valis2/scenery.h"
#include "valis2/sound.h"
#include "valis2/visual.h"
#include "valis2/yuko.h"

/* The routines made at run time from the copies' addresses; out NULL counts them. */
static size_t sound_routines(v2r_routine *out)
{
    size_t n = v2_sound_driver_routines(out, "SND_XDRV", &v2_sound_snd_xdrv);

    return n + v2_sound_driver_routines(out != NULL ? out + n : NULL, "ENDING", &v2_sound_ending);
}

typedef struct table {
    const v2r_routine *routines;
    const size_t *count;
} table;

static const table k_tables[] = {
    {v2_valis2_files, &v2_valis2_file_count},
    {v2_valis2_lzss, &v2_valis2_lzss_count},
    {v2_sound_glang, &v2_sound_glang_count},
    {v2_sound_val1, &v2_sound_val1_count},
    {v2_objects_table, &v2_objects_table_count},
    {v2_object_commands, &v2_object_command_count},
    {v2_object_actions, &v2_object_action_count},
    {v2_object_motion, &v2_object_motion_count},
    {v2_object_sprites, &v2_object_sprite_count},
    {v2_scroll_table, &v2_scroll_table_count},
    {v2_scenery_table, &v2_scenery_table_count},
    {v2_yuko_scenery_table, &v2_yuko_scenery_table_count},
    {v2_collisions_table, &v2_collisions_table_count},
    {v2_items_table, &v2_items_table_count},
    {v2_controls_table, &v2_controls_table_count},
    {v2_yuko_table, &v2_yuko_table_count},
    {v2_yuko_command_table, &v2_yuko_command_table_count},
    {v2_yuko_magic_table, &v2_yuko_magic_table_count},
    {v2_yuko_state_table, &v2_yuko_state_table_count},
    {v2_visual_player_table, &v2_visual_player_table_count},
    {v2_visual_act3_table, &v2_visual_act3_table_count},
    {v2_visual_act4_table, &v2_visual_act4_table_count},
    {v2_visual_act5_table, &v2_visual_act5_table_count},
    {v2_status_bar_table, &v2_status_bar_table_count},
    {v2_act_frame_table, &v2_act_frame_table_count},
    {v2_map_objects_table, &v2_map_objects_table_count},
    {v2_equipment_table, &v2_equipment_table_count},
    {v2_yuko_death_table, &v2_yuko_death_table_count},
    {v2_act_loading_table, &v2_act_loading_table_count},
    {v2_game_flow_table, &v2_game_flow_table_count},
    {v2_developer_menu_table, &v2_developer_menu_table_count},
    {v2_overlays_table, &v2_overlays_table_count},
    {v2_boot_table, &v2_boot_table_count},
    {v2_ending_table, &v2_ending_table_count},
    {v2_opening_table, &v2_opening_table_count},
    {v2_music_mode_table, &v2_music_mode_table_count},
};

const v2r_routine *v2_valis2_routines(size_t *count)
{
    static v2r_routine *all;
    static size_t total;

    if (all == NULL) {
        size_t n = v2_valis2_script_routines(NULL) + v2_valis2_display_routines(NULL) +
                   sound_routines(NULL) + v2_valis2_cutscene_routines(NULL) +
                   v2_file_system_routines(NULL) + v2_file_loading_routines(NULL);

        for (size_t t = 0; t < sizeof k_tables / sizeof k_tables[0]; ++t) {
            n += *k_tables[t].count;
        }
        all = calloc(n, sizeof *all); /* fields a table leaves out are 0 */
        if (all == NULL) {
            *count = 0;
            return NULL;
        }
        for (size_t t = 0; t < sizeof k_tables / sizeof k_tables[0]; ++t) {
            memcpy(all + total, k_tables[t].routines, *k_tables[t].count * sizeof *all);
            total += *k_tables[t].count;
        }
        total += v2_valis2_script_routines(all + total);
        total += v2_valis2_display_routines(all + total);
        total += sound_routines(all + total);
        total += v2_valis2_cutscene_routines(all + total);
        total += v2_file_system_routines(all + total);
        total += v2_file_loading_routines(all + total);
    }
    *count = total;
    return all;
}

static const table k_probe_tables[] = {
    {v2_visual_act3_probes, &v2_visual_act3_probes_count},
    {v2_visual_act4_probes, &v2_visual_act4_probes_count},
    {v2_visual_act5_probes, &v2_visual_act5_probes_count},
    {v2_ending_probes, &v2_ending_probes_count},
    {v2_file_system_probes, &v2_file_system_probes_count},
    {v2_file_loading_probes, &v2_file_loading_probes_count},
    {v2_sound_glang_probes, &v2_sound_glang_probes_count},
};

const v2r_resume *v2_valis2_resumes(size_t *count)
{
    static v2r_resume all[8];
    static size_t total;

    if (total == 0) {
        const struct {
            const v2r_resume *resumes;
            const size_t *count;
        } tables[] = {
            {v2_act_frame_resumes, &v2_act_frame_resumes_count},
            {v2_game_flow_resumes, &v2_game_flow_resumes_count},
            {v2_boot_resumes, &v2_boot_resumes_count},
        };

        for (size_t t = 0; t < sizeof tables / sizeof tables[0]; ++t) {
            for (size_t i = 0; i < *tables[t].count && total < sizeof all / sizeof all[0]; ++i) {
                all[total++] = tables[t].resumes[i];
            }
        }
    }
    *count = total;
    return all;
}

enum { STATE_VERSION = 1 };

bool v2_valis2_save_state(v2_blob *b)
{
    v2_blob_u16(b, STATE_VERSION);
    v2_blob_u8(b, (uint8_t)v2_phase_now());
    v2_text_save_state(b);
    v2_gameplay_save_state(b);
    return !b->failed;
}

bool v2_valis2_load_state(v2_blob_reader *r)
{
    unsigned phase;

    if (v2_blob_get_u16(r) != STATE_VERSION) {
        return false;
    }
    phase = v2_blob_get_u8(r);
    if (phase >= V2_PHASE_COUNT) {
        return false;
    }
    v2_phase_note((v2_phase)phase);
    v2_text_load_state(r);
    return v2_gameplay_load_state(r) && v2_blob_done(r);
}

const v2r_routine *v2_valis2_probe_routines(size_t *count)
{
    static v2r_routine *all;
    static size_t total;

    if (all == NULL) {
        size_t n = 0;

        for (size_t t = 0; t < sizeof k_probe_tables / sizeof k_probe_tables[0]; ++t) {
            n += *k_probe_tables[t].count;
        }
        all = calloc(n, sizeof *all); /* fields a table leaves out are 0 */
        if (all == NULL) {
            *count = 0;
            return NULL;
        }
        for (size_t t = 0; t < sizeof k_probe_tables / sizeof k_probe_tables[0]; ++t) {
            memcpy(all + total, k_probe_tables[t].routines, *k_probe_tables[t].count * sizeof *all);
            total += *k_probe_tables[t].count;
        }
    }
    *count = total;
    return all;
}
