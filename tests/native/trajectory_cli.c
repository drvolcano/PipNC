/* Development-only analytic-program/trajectory oracle; no EtherCAT or sockets.
 * Build: cc -std=c11 -O2 -Wall -Wextra -Werror this.c $(pkg-config --cflags
 * --libs libcjson) -lm -o trajectory-cli
 * stdin: {"preview": <compiler preview>, "origin":[X,Y,Z],
 * "config": {min,max,max_speed,kv,max_error,tracking_tolerance,tolerance,
 * acceleration,deceleration: each an exact finite XYZ array},
 * "acceleration":100,"deceleration":100,"simulate":true,
 * "rapid_speed_mm_s":0, "max_steps":optional positive integer <=200000000}.
 * Explicit F is mm/min in compiler blocks and is converted to mm/s. Rapid0
 * means native AUTO; source/preview objects are never changed. M5/M9 and G40
 * metadata are no-ops; every other non-motion block is rejected.
 * The optional plant is only a numerical model: 1ms, four delayed samples,
 * signed16-bit velocity at 100mm/s full scale, 1280 counts/mm on all axes.
 * It cannot prove physical tracking, reference wiring, or RT/network timing.
 */
#include "../../src/backend/ethercat/trajectory.h"
#include "../../src/backend/ethercat/motion.h"
#include "../../src/backend/json.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#define INPUT_LIMIT (64U * 1024U * 1024U)
#define STEP_LIMIT UINT64_C(200000000)
#define DT .001
#define COUNTS_PER_MM 1280.
#define RAW_FULL_SPEED 100.

static TrajectoryState state;
static char error[256];
static unsigned input_blocks, noops, lines, arcs, auto_rapids;
static unsigned source_index, source_line, prepare_calls;
static unsigned failed_prepare_phase, failed_prepare_index;
static unsigned smooth_junctions, blends, stop_boundaries;
static double maximum_requested, minimum_cap = INFINITY, maximum_deviation;
static char document_key[65];

static const cJSON *item(const cJSON *o, const char *key) {
    return cJSON_GetObjectItemCaseSensitive(o, key);
}
static bool named(const cJSON *o, const char *key, const char *value) {
    const cJSON *v = item(o, key);
    return cJSON_IsString(v) && !strcmp(v->valuestring, value);
}
static bool number(const cJSON *v, double *out) {
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble)) return false;
    *out = v->valuedouble;
    return true;
}
static bool xyz(const cJSON *v, double out[3]) {
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 3) return false;
    for (int i = 0; i < 3; i++) if (!number(cJSON_GetArrayItem(v, i), &out[i])) return false;
    return true;
}
static bool fail(const char *reason) {
    snprintf(error, sizeof(error), "%s", reason ? reason : "unknown");
    return false;
}
static bool config_read(const cJSON *o, TrajectoryConfig *c) {
    if (!cJSON_IsObject(o) || cJSON_GetArraySize(o) != 9) return fail("config: expected nine XYZ arrays");
    const char *keys[] = {"min", "max", "max_speed", "kv", "max_error", "tracking_tolerance", "tolerance", "acceleration", "deceleration"};
    double *values[] = {c->min, c->max, c->max_speed, c->kv, c->max_error, c->tracking_tolerance, c->tolerance, c->acceleration, c->deceleration};
    for (unsigned i = 0; i < 9; i++) if (!xyz(item(o, keys[i]), values[i])) {
        snprintf(error, sizeof(error), "config.%s: expected finite XYZ array", keys[i]);
        return false;
    }
    return true;
}
static const cJSON *preview_read(const cJSON *o) {
    /* Also accept a compiler result/envelope under the wrapper's preview. */
    for (unsigned i = 0; i < 4 && cJSON_IsObject(o); i++) {
        if (cJSON_IsArray(item(o, "blocks"))) return o;
        const cJSON *next = item(o, "preview");
        if (!next) next = item(o, "result");
        if (!next) next = item(o, "data");
        o = next;
    }
    return NULL;
}
static bool segment_read(const cJSON *b, const double origin[3], double rapid,
                         TrajectorySegment *s) {
    memset(s, 0, sizeof(*s));
    double plane = 17., line;
    if (!number(item(b, "source_line"), &line) || line < 1. || line > UINT_MAX || floor(line) != line)
        return fail("source_line: expected positive integer");
    s->source_line = (unsigned)line;
    source_line = s->source_line;
    s->kind = named(b, "type", "line") ? 1 : 2;
    if (item(b, "plane") && !number(item(b, "plane"), &plane)) return fail("plane: expected17/18/19");
    if (plane != 17. && plane != 18. && plane != 19.) return fail("plane: expected17/18/19");
    s->plane = (int)plane;
    if (!xyz(item(b, "start"), s->start) || !xyz(item(b, "end"), s->end)) return fail("geometry: finite start/end XYZ required");
    const cJSON *is_rapid = item(b, "rapid");
    if (!cJSON_IsBool(is_rapid) || (s->kind == 2 && cJSON_IsTrue(is_rapid))) return fail("rapid: expected boolean, arcs cannot be rapid");
    s->rapid=cJSON_IsTrue(is_rapid);
    if (cJSON_IsTrue(is_rapid)) {
        s->feed = rapid;
        if (!rapid) auto_rapids++;
    } else {
        double feed;
        if (!number(item(b, "feed"), &feed) || feed <= 0.) return fail("feed: positive finite mm/min required");
        s->feed = feed / 60.;
    }
    if (item(b, "blend_tolerance_mm") && !number(item(b, "blend_tolerance_mm"), &s->blend_tolerance_mm)) return fail("blend tolerance: finite number required");
    for (unsigned i = 0; i < 3; i++) {
        s->start[i] += origin[i];
        s->end[i] += origin[i];
    }
    if (s->kind == 2) {
        const cJSON *centre = item(b, "centre"), *cw = item(b, "clockwise");
        if (!cJSON_IsArray(centre) || cJSON_GetArraySize(centre) != 2 || !cJSON_IsBool(cw)) return fail("arc: centre[2] and clockwise boolean required");
        unsigned a[3];
        trajectory_axes(s->plane, a);
        memcpy(s->center, s->start, sizeof(s->center));
        for (unsigned i = 0; i < 2; i++) {
            double v;
            if (!number(cJSON_GetArrayItem(centre, (int)i), &v)) return fail("arc: centre must be finite");
            s->center[a[i]] = v + origin[a[i]];
        }
        double first = atan2(s->start[a[1]] - s->center[a[1]], s->start[a[0]] - s->center[a[0]]);
        double last = atan2(s->end[a[1]] - s->center[a[1]], s->end[a[0]] - s->center[a[0]]);
        s->sweep = fmod((cJSON_IsTrue(cw) ? first - last : last - first) + 4. * TRAJECTORY_PI, 2. * TRAJECTORY_PI);
        if (s->sweep < 1e-12) s->sweep = 2. * TRAJECTORY_PI;
        if (cJSON_IsTrue(cw)) s->sweep = -s->sweep;
    }
    if (s->kind == 1) lines++; else arcs++;
    maximum_requested = fmax(maximum_requested, s->feed);
    return true;
}
static bool upload(const cJSON *preview, const double origin[3], double rapid,
                   TrajectoryConfig config, double accel, double decel) {
    const cJSON *blocks = item(preview, "blocks"), *b;
    const cJSON *key = item(preview, "document_key");
    if (cJSON_IsString(key) && strlen(key->valuestring) == 64) memcpy(document_key, key->valuestring, 65);
    unsigned motions = 0;
    cJSON_ArrayForEach(b, blocks) {
        input_blocks++;
        if (named(b, "type", "line") || named(b, "type", "arc")) motions++;
        else if (((named(b, "type", "spindle") || named(b, "type", "coolant")) && cJSON_IsFalse(item(b, "enabled"))) ||
                 (named(b, "type", "compensation") && cJSON_IsNumber(item(b, "mode")) &&
                  (cJSON_GetNumberValue(item(b, "mode")) == 40. || cJSON_GetNumberValue(item(b, "mode")) == 41. || cJSON_GetNumberValue(item(b, "mode")) == 42.)) ||
                 named(b,"type","tool_select")) noops++;
        else return fail("unsupported block: geometry qualification accepts line/arc, output-OFF and resolved compensation/tool-selection metadata only");
    }
    if (trajectory_begin(&state, 1, motions, config, accel, decel)) return fail(state.error);
    cJSON_ArrayForEach(b, blocks) {
        if (!named(b, "type", "line") && !named(b, "type", "arc")) continue;
        TrajectorySegment segment;
        if (!segment_read(b, origin, rapid, &segment)) return false;
        if (trajectory_append(&state, 1, source_index, segment)) return fail(state.error);
        source_index++;
    }
    if (trajectory_commit(&state, 1)) return fail(state.error);
    while (state.preparing) {
        if (++prepare_calls > 100000) return fail("prepare work bound exceeded");
        if (trajectory_prepare_step(&state, 4) < 0) {
            failed_prepare_phase = state.prepare_phase;
            failed_prepare_index = state.prepare_index ? state.prepare_index - 1 : 0;
            return fail(state.error);
        }
    }
    if (!state.ready) return fail("planning did not produce READY");
    for (unsigned i = 0; i + 1 < state.count; i++) {
        if (state.meta[i].smooth) smooth_junctions++;
        if (state.meta[i].blend) blends++;
    }
    for (unsigned i = 0; i < state.piece_count; i++) {
        minimum_cap = fmin(minimum_cap, state.pieces[i].limit);
        maximum_deviation = fmax(maximum_deviation, state.pieces[i].deviation);
        if (state.pieces[i].stop_after) stop_boundaries++;
    }
    return true;
}

typedef struct {
    double origin[3], physical[3], queue[4][3], last_output[3];
    double peak_velocity[3], peak_acceleration[3], min_actual[3], max_actual[3];
    double peak_vector_speed, peak_vector_acceleration, peak_correction, peak_following;
    double final_actual[3], endpoint_axis[3];
    int64_t count[3], tail_delta[3];
    uint16_t raw[3];
    uint64_t steps, moving_steps, cruise_steps;
    unsigned transitions, sampled_sources, crossed_sources;
    bool sampled[TRAJECTORY_MAX_SEGMENTS], crossed[TRAJECTORY_MAX_SEGMENTS];
    bool final_hold, hooks_ok;
} Plant;
static Plant plant;
static void plant_feedback(double actual[3]) {
    for (unsigned i = 0; i < 3; i++) actual[i] = plant.origin[i] + (double)plant.count[i] / COUNTS_PER_MM;
}
static bool plant_emit(const double output[3]) {
    unsigned slot = (unsigned)(plant.steps % 4);
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(output[i]) || fabs(output[i]) > RAW_FULL_SPEED + 1e-9) return fail("plant signed16 velocity range exceeded");
        plant.physical[i] += plant.queue[slot][i] * DT;
        long raw_velocity = lround(output[i] * 32767. / RAW_FULL_SPEED);
        if (raw_velocity < -32767 || raw_velocity > 32767) return fail("plant signed16 conversion overflow");
        plant.queue[slot][i] = (double)raw_velocity * RAW_FULL_SPEED / 32767.;
        int64_t physical = llround(plant.physical[i] * COUNTS_PER_MM);
        uint16_t raw = (uint16_t)(physical + 65000 + i * 200);
        int32_t delta = (int32_t)(uint16_t)(raw - plant.raw[i]);
        if (delta >= 32768) delta -= 65536;
        plant.count[i] += delta;
        plant.raw[i] = raw;
    }
    plant.steps++;
    return true;
}
static bool check_outputs(const double actual[3]) {
    double change[3];
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(actual[i]) || actual[i] < state.config.min[i] - 1e-9 || actual[i] > state.config.max[i] + 1e-9) return fail("measured native machine bound exceeded");
        plant.min_actual[i] = fmin(plant.min_actual[i], actual[i]);
        plant.max_actual[i] = fmax(plant.max_actual[i], actual[i]);
        if (fabs(state.output[i]) > state.config.max_speed[i] + 1e-8) return fail("axis output speed cap exceeded");
        change[i] = state.output[i] - plant.last_output[i];
        plant.last_output[i] = state.output[i];
        plant.peak_velocity[i] = fmax(plant.peak_velocity[i], fabs(state.output[i]));
        plant.peak_acceleration[i] = fmax(plant.peak_acceleration[i], fabs(change[i]) / DT);
        MotionAxis guard = {0};
        guard.config.limits_enabled = true;
        guard.config.min_mm = state.config.min[i];
        guard.config.max_mm = state.config.max[i];
        guard.config.deceleration = state.decel;
        if (fabs(motion_limit_velocity(&guard, state.output[i], actual[i], DT)) + 1e-8 < fabs(state.output[i])) return fail("external per-axis braking envelope would trip");
    }
    double acceleration = trajectory_norm(change) / DT;
    if (acceleration > state.budget + 1e-6) return fail("vector output acceleration cap exceeded");
    plant.peak_vector_acceleration = fmax(plant.peak_vector_acceleration, acceleration);
    plant.peak_vector_speed = fmax(plant.peak_vector_speed, trajectory_norm(state.output));
    plant.peak_correction = fmax(plant.peak_correction, trajectory_norm(state.correction));
    plant.peak_following = fmax(plant.peak_following, trajectory_norm(state.following));
    return true;
}
static bool simulate(uint64_t limit) {
    memcpy(plant.origin, state.pieces[0].start, sizeof(plant.origin));
    for (unsigned i = 0; i < 3; i++) {
        plant.raw[i] = (uint16_t)(65000 + i * 200);
        plant.min_actual[i] = plant.max_actual[i] = plant.origin[i];
    }
    if (trajectory_start(&state, 1, plant.origin)) return fail(state.error);
    while (state.active) {
        if (plant.steps >= limit) return fail("simulation step limit exceeded");
        double actual[3];
        plant_feedback(actual);
        unsigned before = state.piece_index;
        if (trajectory_step(&state, actual, DT, true)) return fail(state.error);
        if (!check_outputs(actual)) return false;
        if (state.piece_index < before) return fail("piece index moved backwards");
        plant.transitions += state.piece_index - before;
        for (unsigned i = before; i <= state.piece_index; i++) {
            unsigned source = state.pieces[i].source_index;
            if (!plant.crossed[source]) { plant.crossed[source] = true; plant.crossed_sources++; }
        }
        if (!plant.sampled[state.segment_index]) { plant.sampled[state.segment_index] = true; plant.sampled_sources++; }
        if (state.velocity > 0.) plant.moving_steps++;
        if (state.profile_valid && state.profile_tc > 0. && state.profile_time >= state.profile_ta && state.profile_time < state.profile_ta + state.profile_tc) plant.cruise_steps++;
        if (!plant_emit(state.output)) return false;
    }
    if (!state.finished || state.fault || state.quality_invalid) return fail("simulation did not finish cleanly");
    int64_t held[3];
    memcpy(held, plant.count, sizeof(held));
    const double zero[3] = {0};
    for (unsigned j = 0; j < 20; j++) if (!plant_emit(zero)) return false;
    plant_feedback(plant.final_actual);
    for (unsigned i = 0; i < 3; i++) {
        plant.tail_delta[i] = plant.count[i] - held[i];
        plant.endpoint_axis[i] = plant.final_actual[i] - state.pieces[state.piece_count - 1].end[i];
        if (llabs(plant.tail_delta[i]) > 2) return fail("post-completion HOLD moved by more than two counter increments");
        if (fabs(plant.endpoint_axis[i]) > state.config.tolerance[i] + 1e-9) return fail("final axis endpoint exceeds settle tolerance");
        if (plant.final_actual[i] < state.config.min[i] - 1e-9 || plant.final_actual[i] > state.config.max[i] + 1e-9) return fail("post-completion endpoint outside native bounds");
    }
    if (plant.crossed_sources != state.count || plant.transitions + 1 != state.piece_count) return fail("not every admitted source/piece was traversed");
    plant.final_hold = plant.hooks_ok = true;
    return true;
}
static void array(cJSON *o, const char *key, const double v[3]) {
    cJSON_AddItemToObject(o, key, cJSON_CreateDoubleArray(v, 3));
}
static cJSON *quality(TrajectoryQuality q) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "samples", (double)q.samples);
    cJSON_AddNumberToObject(o, "following_rms_mm", trajectory_metric_rms(q.following, q.samples));
    cJSON_AddNumberToObject(o, "following_max_mm", q.following.maximum);
    cJSON_AddNumberToObject(o, "local_contour_rms_mm", trajectory_metric_rms(q.contour, q.samples));
    cJSON_AddNumberToObject(o, "local_contour_max_mm", q.contour.maximum);
    cJSON_AddNumberToObject(o, "correction_max_mm_s", q.correction_max);
    return o;
}
static cJSON *report(bool ok, bool simulated) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", ok);
    cJSON_AddBoolToObject(o, "hardware_free", true);
    cJSON_AddStringToObject(o, "scope", "software-model-only; not physical/RT/network qualification");
    if (*document_key) cJSON_AddStringToObject(o, "document_key", document_key);
    if (!ok) cJSON_AddStringToObject(o, "error", *error ? error : "unknown");
    cJSON_AddStringToObject(o, "phase", trajectory_phase_name(&state));
    cJSON_AddNumberToObject(o, "source_block_count", input_blocks);
    cJSON_AddNumberToObject(o, "source_motion_count", state.count);
    cJSON_AddNumberToObject(o, "off_metadata_count", noops);
    cJSON_AddNumberToObject(o, "line_count", lines);
    cJSON_AddNumberToObject(o, "arc_count", arcs);
    cJSON_AddNumberToObject(o, "auto_rapid_count", auto_rapids);
    cJSON_AddNumberToObject(o, "piece_count", state.piece_count);
    cJSON_AddNumberToObject(o, "prepare_calls_budget4", prepare_calls);
    cJSON_AddNumberToObject(o, "failed_prepare_phase", failed_prepare_phase);
    cJSON_AddNumberToObject(o, "failed_prepare_index", failed_prepare_index);
    if (*error && failed_prepare_phase == 7 && failed_prepare_index < state.piece_count) {
        const TrajectoryCurve *p = &state.pieces[failed_prepare_index];
        cJSON_AddNumberToObject(o, "failed_piece_source_line", p->source_line);
        cJSON_AddNumberToObject(o, "failed_piece_length_mm", p->length);
        cJSON_AddNumberToObject(o, "failed_piece_limit_mm_s", p->limit);
        if (failed_prepare_index >= 30) {
            cJSON_AddNumberToObject(o, "failed_density_span_mm", p->distance + p->length - state.pieces[failed_prepare_index - 30].distance);
            cJSON_AddNumberToObject(o, "failed_density_threshold_mm", state.max_feed * .010000001);
        }
    }
    cJSON_AddNumberToObject(o, "length_mm", state.length);
    cJSON_AddNumberToObject(o, "planned_motion_seconds", state.total);
    cJSON_AddNumberToObject(o, "max_requested_feed_mm_s", maximum_requested);
    cJSON_AddNumberToObject(o, "max_effective_feed_cap_mm_s", state.max_feed);
    cJSON_AddNumberToObject(o, "min_effective_feed_cap_mm_s", isfinite(minimum_cap) ? minimum_cap : 0.);
    cJSON_AddNumberToObject(o, "planned_peak_mm_s", state.peak);
    cJSON_AddNumberToObject(o, "smooth_junctions", smooth_junctions);
    cJSON_AddNumberToObject(o, "blend_pieces", blends);
    cJSON_AddNumberToObject(o, "stop_boundaries", stop_boundaries);
    cJSON_AddNumberToObject(o, "maximum_blend_certificate_mm", maximum_deviation);
    cJSON_AddNumberToObject(o, "last_input_source_line", source_line);
    cJSON_AddNumberToObject(o, "current_source_index", state.segment_index);
    cJSON_AddNumberToObject(o, "current_source_line", state.source_line);
    cJSON_AddNumberToObject(o, "current_piece_index", state.piece_index);
    cJSON_AddNumberToObject(o, "fault_axis", state.fault_axis);
    if (simulated) {
        cJSON *p = cJSON_AddObjectToObject(o, "simulation");
        cJSON_AddNumberToObject(p, "dt_s", DT);
        cJSON_AddNumberToObject(p, "feedback_delay_cycles", 4);
        cJSON_AddNumberToObject(p, "counts_per_mm", COUNTS_PER_MM);
        cJSON_AddNumberToObject(p, "signed16_full_speed_mm_s", RAW_FULL_SPEED);
        cJSON_AddNumberToObject(p, "steps_including_hold_flush", (double)plant.steps);
        cJSON_AddNumberToObject(p, "elapsed_including_hold_flush_s", plant.steps * DT);
        cJSON_AddNumberToObject(p, "piece_transitions", plant.transitions);
        cJSON_AddNumberToObject(p, "source_motions_entered", plant.crossed_sources);
        cJSON_AddNumberToObject(p, "source_motions_traversed", plant.final_hold ? plant.crossed_sources : 0);
        cJSON_AddNumberToObject(p, "source_motions_sampled", plant.sampled_sources);
        cJSON_AddBoolToObject(p, "final_hold", plant.final_hold);
        cJSON_AddBoolToObject(p, "synthetic_ready_and_ref7_do0", plant.hooks_ok);
        cJSON_AddStringToObject(p, "reference_model", "constant synthetic REF7/DO0/ready; no drive/bus/reference-edge simulation");
        array(p, "max_output_velocity_mm_s", plant.peak_velocity);
        array(p, "max_output_acceleration_mm_s2", plant.peak_acceleration);
        array(p, "min_actual_mm", plant.min_actual);
        array(p, "max_actual_mm", plant.max_actual);
        array(p, "final_actual_mm", plant.final_actual);
        array(p, "final_endpoint_error_mm", plant.endpoint_axis);
        double tail[3]; for (unsigned i = 0; i < 3; i++) tail[i] = (double)plant.tail_delta[i];
        array(p, "post_completion_hold_delta_counts", tail);
        cJSON_AddNumberToObject(p, "max_output_vector_speed_mm_s", plant.peak_vector_speed);
        cJSON_AddNumberToObject(p, "max_output_vector_acceleration_mm_s2", plant.peak_vector_acceleration);
        cJSON_AddNumberToObject(p, "max_correction_mm_s", plant.peak_correction);
        cJSON_AddNumberToObject(p, "max_following_norm_mm", plant.peak_following);
        cJSON_AddNumberToObject(p, "native_quality_invalid_samples", (double)state.quality_invalid);
        cJSON *q = cJSON_AddObjectToObject(p, "native_quality");
        cJSON_AddItemToObject(q, "all", quality(state.quality[0]));
        cJSON_AddItemToObject(q, "moving", quality(state.quality[1]));
        cJSON_AddItemToObject(q, "cruise", quality(state.quality[2]));
    }
    return o;
}
int main(void) {
    size_t size = 0, capacity = 65536;
    char *input = malloc(capacity);
    cJSON *query = NULL;
    bool ok = false, simulated = false;
    if (!input) { fail("input allocation failed"); goto done; }
    while (!feof(stdin)) {
        if (size == capacity) {
            if (capacity == INPUT_LIMIT) { fail("stdin exceeds64MiB"); goto done; }
            size_t next = capacity * 2;
            char *expanded = realloc(input, next);
            if (!expanded) { fail("input allocation failed"); goto done; }
            input = expanded; capacity = next;
        }
        size += fread(input + size, 1, capacity - size, stdin);
        if (ferror(stdin)) { fail("stdin read failed"); goto done; }
    }
    const char *end;
    query = cJSON_ParseWithLengthOpts(input, size, &end, false);
    if (!query || !cJSON_IsObject(query)) { fail("one JSON wrapper object required"); goto done; }
    while ((size_t)(end - input) < size && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) end++;
    if ((size_t)(end - input) != size) { fail("trailing data after JSON document"); goto done; }
    TrajectoryConfig config = {0};
    double origin[3], accel, decel, rapid = 0.;
    if (!config_read(item(query, "config"), &config)) goto done;
    if (!xyz(item(query, "origin"), origin)) { fail("origin: finite machine XYZ array required"); goto done; }
    if (!number(item(query, "acceleration"), &accel) || !number(item(query, "deceleration"), &decel)) { fail("finite acceleration/deceleration required"); goto done; }
    const cJSON *mode = item(query, "simulate");
    if (!cJSON_IsBool(mode)) { fail("simulate: explicit boolean required"); goto done; }
    simulated = cJSON_IsTrue(mode);
    if (item(query, "rapid_speed_mm_s") && (!number(item(query, "rapid_speed_mm_s"), &rapid) || rapid < 0.)) { fail("rapid_speed_mm_s: finite nonnegative cap required"); goto done; }
    const cJSON *preview = preview_read(item(query, "preview"));
    if (!preview) { fail("preview.blocks missing"); goto done; }
    if (!upload(preview, origin, rapid, config, accel, decel)) goto done;
    if (simulated) {
        double step_bound = ceil((state.total * 2. + 30. + state.piece_count * .1) / DT);
        if (item(query, "max_steps")) {
            if (!number(item(query, "max_steps"), &step_bound) || step_bound < 1. || floor(step_bound) != step_bound) { fail("max_steps: positive integer required"); goto done; }
        }
        if (!isfinite(step_bound) || step_bound > (double)STEP_LIMIT) { fail("simulation budget exceeds200million steps; plan-only remains available"); goto done; }
        if (!simulate((uint64_t)step_bound)) goto done;
    }
    ok = true;
done:
    free(input);
    cJSON_Delete(query);
    cJSON *out = report(ok, simulated);
    char *serialized = native_json_precise_numbers(out) ? cJSON_PrintUnformatted(out) : NULL;
    bool printed = serialized && puts(serialized) >= 0 && fflush(stdout) == 0;
    if (!serialized) fputs("{\"ok\":false,\"error\":\"output allocation failed\"}\n", stdout);
    cJSON_free(serialized);
    cJSON_Delete(out);
    return ok && printed ? EXIT_SUCCESS : EXIT_FAILURE;
}
