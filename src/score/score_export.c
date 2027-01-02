/* A score rendered to a file: everything between the two at its usual. */
#include "badger/score.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"

static tb_band_export_result refuse(tb_band_export_report *report, tb_band_export_result result,
                                    const char *what, const char *why)
{
    report->result = result;
    (void)tb_fmt_buffer(report->message, sizeof(report->message), "%s: %s", what, why);
    return result;
}

/* Put a score's parts on a stage of their own, in a room, each to be heard alone where stems are
 * asked for. */
static tb_band_result set_stage(tb_band *band, const tb_musicxml_score *score,
                                const tb_score_export_options *options)
{
    const bool with_stems = options->file != NULL && options->file->with_stems;
    tb_sound_graph *graph = NULL;
    tb_band_result result = tb_score_add_parts(band, score, options->choose, options->user);
    if (result == TB_BAND_OK)
    {
        result = tb_band_make_graph(band, &graph);
    }
    if (result == TB_BAND_OK && with_stems)
    {
        result = tb_band_add_stems(band, graph);
    }
    if (result == TB_BAND_OK)
    {
        result = tb_band_set_graph(band, graph);
    }
    tb_sound_graph_destroy(graph);
    return result;
}

tb_band_export_result tb_score_export(const tb_musicxml_score *score, const char *path,
                                      const tb_score_export_options *options,
                                      tb_band_export_report *report)
{
    const tb_score_export_options none = TB_ZERO;
    const tb_score_export_options *const how = options != NULL ? options : &none;
    tb_band_options made_with = TB_BAND_OPTIONS_INIT;
    tb_band_export_report made = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    tb_sequence *piece = NULL;
    tb_band *band = NULL;
    tb_band_result ready = TB_BAND_OK;
    tb_band_export_result result = TB_BAND_EXPORT_OK;
    TB_ASSERT(score != NULL && path != NULL);
    made_with.rate = how->rate > 0 ? (float)how->rate : made_with.rate;
    const tb_musicxml_result performed =
        tb_score_perform(score, how->performing, NULL, &piece, &error);
    if (performed != TB_MUSICXML_OK)
    {
        result = refuse(&made,
                        performed == TB_MUSICXML_TOO_LARGE ? TB_BAND_EXPORT_TOO_LARGE
                                                           : TB_BAND_EXPORT_INVALID,
                        "the score could not be performed", error.reason);
        goto cleanup;
    }
    ready = tb_band_create(&made_with, &band);
    if (ready == TB_BAND_OK)
    {
        ready = set_stage(band, score, how);
    }
    if (ready != TB_BAND_OK)
    {
        result = refuse(
            &made, ready == TB_BAND_TOO_LARGE ? TB_BAND_EXPORT_TOO_LARGE : TB_BAND_EXPORT_INVALID,
            "no band could be made for the score", tb_band_result_name(ready));
        goto cleanup;
    }
    result = tb_band_export(band, piece, path, how->file, &made);
cleanup:
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
    if (report != NULL)
    {
        *report = made;
    }
    return result;
}
