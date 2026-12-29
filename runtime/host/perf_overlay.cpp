// perf_overlay.cpp - the performance overlay (perf_overlay.h).
//
// Ported from Super3D 0.7.0's metrics panel (runtime/src/overlay/overlay.cpp: presented() and draw_metrics();
// MIT License, Copyright (c) 2026 vfjoo888), itself modelled on Savage Wind's perf_overlay_draw. The same readouts,
// colours and graph: names in colour with values beside them (green at the target frame rate, amber a little under,
// red well under), the frame times of the last 300 frames from 0 to 50 ms with lines at 16.7 and 33.3 ms, on a
// translucent rounded card. Super3D draws it with ImGui; here it is drawn in software with recomp-common's dot font,
// in the colours of Super3D's "Cobalt" theme (a dark one, which sits better over an arcade picture than its light
// default).
#include "perf_overlay.h"

#include "recomp-common/text.h"
#include "rh_ui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

using recomp::text::Canvas;
using recomp::text::Color;
using recomp::text::TextWidth;

constexpr size_t kHistory = 300;
std::array<double, kHistory> s_intervals{}; // ms between presents
std::array<int, kHistory> s_frames{};       // board frames run for each
size_t s_next = 0, s_count = 0;
uint64_t s_previous_ns = 0;
double s_target = 60.0;
std::vector<uint32_t> s_pixels;

// The long window: the last 3600 frame times (about a minute) and their histogram in 0.1 ms bins, kept as frames come
// and go, so the lows and the histogram cost the same however long the window is
constexpr size_t kLong = 3600;
constexpr int kBins = 1000;                   // 0.1 ms each, 0-100 ms; the last bin takes everything slower
std::array<float, kLong> s_long{};
std::array<uint32_t, kBins> s_bins{};
size_t s_long_next = 0, s_long_count = 0;
size_t s_long_hitches = 0;                    // frames in the window over the hitch threshold

// The stages of the frame being timed, and the hitch log
double s_stages[PERF_STAGE_COUNT] = {};
double s_audio_ms = 0;
unsigned s_underruns = 0, s_underruns_seen = 0;
char s_pacing[32] = "";
char s_backend[32] = "";
uint64_t s_presents = 0, s_hitches_total = 0;
uint64_t s_log_window_ns = 0, s_suppressed = 0;
int s_logged_in_window = 0;
const char *const kStageNames[PERF_STAGE_COUNT] = {"events", "emulate", "audio", "host", "wait", "present"};

int BinOf(double ms) { return std::clamp(static_cast<int>(ms * 10.0), 0, kBins - 1); }
double HitchMs() { return 1500.0 / s_target; }

void LongAdd(double ms) {
    if (s_long_count == kLong) {
        const float old = s_long[s_long_next];
        s_bins[BinOf(old)]--;
        if (old > HitchMs()) s_long_hitches--;
    } else {
        s_long_count++;
    }
    s_long[s_long_next] = static_cast<float>(ms);
    s_bins[BinOf(ms)]++;
    if (ms > HitchMs()) s_long_hitches++;
    s_long_next = (s_long_next + 1) % kLong;
}

// The mean rate of the slowest `fraction` of the window's frames, in frames per second (0 with no frames)
double Low(double fraction) {
    if (!s_long_count) return 0;
    const size_t want = std::max<size_t>(1, static_cast<size_t>(std::ceil(static_cast<double>(s_long_count) * fraction)));
    size_t taken = 0;
    double sum = 0;
    for (int b = kBins - 1; b >= 0 && taken < want; b--) {
        const size_t n = std::min<size_t>(s_bins[b], want - taken);
        sum += static_cast<double>(n) * (b + 0.5) / 10.0;
        taken += n;
    }
    return sum > 0 ? static_cast<double>(taken) * 1000.0 / sum : 0;
}

void LogHitch(uint64_t now_ns, double ms) {
    if (now_ns - s_log_window_ns > 1000000000ull) {    // at most 10 lines a second; the rest are counted
        if (s_suppressed) std::fprintf(stderr, "[perf] (%llu more hitches not shown)\n", static_cast<unsigned long long>(s_suppressed));
        s_log_window_ns = now_ns;
        s_logged_in_window = 0;
        s_suppressed = 0;
    }
    if (++s_logged_in_window > 10) {
        s_suppressed++;
        return;
    }
    char line[256];
    int at = std::snprintf(line, sizeof line, "[perf] hitch: %.1f ms at present %llu (", ms, static_cast<unsigned long long>(s_presents));
    for (int i = 0; i < PERF_STAGE_COUNT && at > 0 && at < static_cast<int>(sizeof line); i++)
        at += std::snprintf(line + at, sizeof line - at, "%s%s %.1f", i ? ", " : "", kStageNames[i], s_stages[i]);
    if (at > 0 && at < static_cast<int>(sizeof line))
        std::snprintf(line + at, sizeof line - at, ") sound %.0f ms buffered%s", s_audio_ms,
                      s_underruns != s_underruns_seen ? ", ran dry" : "");
    // In one write: stderr is unbuffered, and fprintf's write per character held the next frame up by as much as 300 ms
    const size_t n = std::min(std::strlen(line), sizeof line - 2);
    line[n] = '\n';
    std::fwrite(line, 1, n + 1, stderr);
}

// Super3D's Cobalt theme
constexpr Color kAccent{79, 158, 255, 255}, kAccent2{130, 217, 255, 255}, kText{244, 247, 252, 255},
    kTextDim{172, 184, 204, 255}, kGood{74, 222, 128, 255}, kWarn{250, 204, 21, 255}, kBad{248, 113, 113, 255};
constexpr uint32_t kPanel = 0x001D140Fu; // (red low; its alpha is the menu's opacity: perf_overlay_set_opacity)
int s_opacity = 75;

// The Native row: the share of the last half second's guest work that translated code ran, %; below 0, no row
constexpr int kExecutionFrames = 30;
double s_native = -1;
uint64_t s_native_from = 0, s_interpreted_from = 0;
int s_execution_frames = 0;

Color WithAlpha(Color c, int a) {
    c.a = static_cast<uint8_t>(std::clamp(a, 0, 255));
    return c;
}

// A rectangle blended over the card, keeping the card's own alpha (where the card is clear, so is this)
void Blend(int width, int height, float x, float y, float w, float h, Color c) {
    const int x0 = std::max(0, static_cast<int>(std::floor(x))), y0 = std::max(0, static_cast<int>(std::floor(y)));
    const int x1 = std::min(width, static_cast<int>(std::ceil(x + w))), y1 = std::min(height, static_cast<int>(std::ceil(y + h)));
    for (int py = y0; py < y1; py++) {
        uint32_t *row = s_pixels.data() + static_cast<size_t>(py) * static_cast<size_t>(width);
        for (int px = x0; px < x1; px++) {
            const uint32_t under = row[px];
            const uint32_t ua = under >> 24;
            if (!ua) continue;
            const uint32_t r = ((under & 0xFF) * (255u - c.a) + c.r * c.a) / 255u;
            const uint32_t g = (((under >> 8) & 0xFF) * (255u - c.a) + c.g * c.a) / 255u;
            const uint32_t b = (((under >> 16) & 0xFF) * (255u - c.a) + c.b * c.a) / 255u;
            const uint32_t a = ua + (255u - ua) * c.a / 255u;
            row[px] = (a << 24) | (b << 16) | (g << 8) | r;
        }
    }
}

// A line `thick` pixels wide, as squares along it
void Line(int width, int height, float x0, float y0, float x1, float y1, float thick, Color c) {
    const float dx = x1 - x0, dy = y1 - y0;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::fabs(dx), std::fabs(dy)))));
    for (int i = 0; i <= steps; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        Blend(width, height, x0 + dx * t - thick / 2, y0 + dy * t - thick / 2, thick, thick, c);
    }
}

} // namespace

extern "C" {

void perf_overlay_stages(const double ms[PERF_STAGE_COUNT], double audio_ms, unsigned underruns) {
    std::memcpy(s_stages, ms, sizeof s_stages);
    s_audio_ms = audio_ms;
    s_underruns = underruns;
}

void perf_overlay_set_pacing(const char *text) {
    std::snprintf(s_pacing, sizeof s_pacing, "%s", text ? text : "");
}

void perf_overlay_set_opacity(int percent) { s_opacity = std::clamp(percent, 0, 100); }

void perf_overlay_set_backend(const char *text) {
    std::snprintf(s_backend, sizeof s_backend, "%s", text ? text : "");
}

void perf_overlay_execution(uint64_t native, uint64_t interpreted) {
    // (unsigned differences: a state loaded may set the counts back, which starts the measure again)
    const uint64_t n = native - s_native_from, i = interpreted - s_interpreted_from;
    const bool back = (n | i) >> 63;
    if (s_execution_frames && !back && ++s_execution_frames <= kExecutionFrames) return;
    if (s_execution_frames && !back && n + i) s_native = 100.0 * static_cast<double>(n) / (static_cast<double>(n) + static_cast<double>(i));
    s_native_from = native;
    s_interpreted_from = interpreted;
    s_execution_frames = 1;
}

void perf_overlay_presented(uint64_t now_ns, int board_frames, double target_hz) {
    if (target_hz > 0) s_target = target_hz;
    if (s_previous_ns && now_ns > s_previous_ns) {
        const double ms = static_cast<double>(now_ns - s_previous_ns) / 1e6;
        if (ms > 0 && ms < 10000) {
            s_intervals[s_next] = ms;
            s_frames[s_next] = board_frames;
            s_next = (s_next + 1) % kHistory;
            s_count = std::min(kHistory, s_count + 1);
            LongAdd(ms);
            s_presents++;
            if (ms > HitchMs()) {
                s_hitches_total++;
                LogHitch(now_ns, ms);
            }
        }
    }
    s_underruns_seen = s_underruns;
    s_previous_ns = now_ns;
}

void perf_overlay_summary(void) {
    std::fprintf(stderr, "[perf] %llu frames timed, %llu hitches (over %.1f ms); last minute: 1%% low %.1f FPS, 0.1%% low %.1f FPS, %u audio underruns\n",
                 static_cast<unsigned long long>(s_presents), static_cast<unsigned long long>(s_hitches_total), HitchMs(),
                 Low(0.01), Low(0.001), s_underruns);
}

void perf_overlay_reset(void) {
    s_previous_ns = 0; // (the next present starts a new interval; the history stays, as the graph's past)
}

const uint32_t *perf_overlay_draw(int out_height, int *width_out, int *height_out) {
    // The samples, oldest first
    std::array<float, kHistory> samples{};
    std::array<int, kHistory> frames{};
    const size_t count = s_count;
    const size_t start = (s_next + kHistory - count) % kHistory;
    for (size_t i = 0; i < count; ++i) {
        samples[i] = static_cast<float>(s_intervals[(start + i) % kHistory]);
        frames[i] = s_frames[(start + i) % kHistory];
    }
    // FPS over the last 60 presents, the 1% low over all of them, the speed: board frames run against the board's rate
    double sum = 0, run = 0;
    const size_t recent = std::min<size_t>(count, 60);
    for (size_t i = count - recent; i < count; ++i) {
        sum += samples[i];
        run += frames[i];
    }
    const double fps = sum > 0 ? static_cast<double>(recent) * 1000.0 / sum : 0.0;
    const double speed = sum > 0 ? run * 1000.0 / sum / s_target * 100.0 : 100.0;
    const double low = Low(0.01), low01 = Low(0.001);
    const double target = s_target;

    // Sizes: Super3D's, in pixels at 1080 lines, scaled with the window
    // (the toasts take the same scale, dot and corners: rh_ui.cpp)
    const float k = rh_ui_card_scale(out_height);
    const float dot = static_cast<float>(rh_ui_card_dot(out_height)); // (the font's dot: 14 pixel capitals at 1080 lines)
    const float padX = 16 * k, padY = 12 * k, gapX = 12 * k, lineH = 10 * dot, graphW = std::round(300 * k),
                graphH = std::round(64 * k), radius = rh_ui_card_radius(out_height);

    struct Row {
        const char *name;
        char value[24];
        const char *unit;
        Color colour;
    };
    const auto rate = [&](double v) { return v >= target * 0.95 ? kGood : v >= target * 0.75 ? kWarn : kBad; };
    std::vector<Row> rows;
    {
        Row r{"FPS", {}, "", rate(fps)};
        std::snprintf(r.value, sizeof r.value, "%.0f", fps);
        rows.push_back(r);
    }
    if (fps > 0) {
        Row r{"Frame", {}, "ms", kText};
        std::snprintf(r.value, sizeof r.value, "%.1f", 1000.0 / fps);
        rows.push_back(r);
    }
    {
        Row r{"1% low", {}, "FPS", rate(low)};
        std::snprintf(r.value, sizeof r.value, "%.0f", low);
        rows.push_back(r);
    }
    {
        Row r{"0.1% low", {}, "FPS", rate(low01)};
        std::snprintf(r.value, sizeof r.value, "%.0f", low01);
        rows.push_back(r);
    }
    {
        Row r{"Hitches", {}, "/min", s_long_hitches ? kBad : kGood};
        std::snprintf(r.value, sizeof r.value, "%zu", s_long_hitches);
        rows.push_back(r);
    }
    {
        Row r{"Speed", {}, "%", speed >= 97 ? kText : kWarn};
        std::snprintf(r.value, sizeof r.value, "%.0f", speed);
        rows.push_back(r);
    }
    {
        Row r{"Sound", {}, "ms", s_audio_ms > 5 ? kText : kWarn};
        if (s_underruns) r.colour = kWarn;
        std::snprintf(r.value, sizeof r.value, "%.0f", s_audio_ms);
        rows.push_back(r);
    }
    if (s_underruns) {
        Row r{"Dry", {}, "times", kWarn};
        std::snprintf(r.value, sizeof r.value, "%u", s_underruns);
        rows.push_back(r);
    }
    if (s_native >= 0) {
        Row r{"Native", {}, "%", kText};
        std::snprintf(r.value, sizeof r.value, "%.1f", s_native);
        rows.push_back(r);
    }
    if (*s_pacing) {
        Row r{"Sync", {}, "", kTextDim};
        std::snprintf(r.value, sizeof r.value, "%s", s_pacing);
        rows.push_back(r);
    }
    if (*s_backend) { /* (family standard rule 5: the card names the rendering backend in use) */
        Row r{"GPU", {}, "", kText};
        std::snprintf(r.value, sizeof r.value, "%s", s_backend);
        rows.push_back(r);
    }
    float nameW = 0, valueW = 0;
    for (const Row &r : rows) {
        nameW = std::max(nameW, TextWidth(r.name, dot));
        float w = TextWidth(r.value, dot);
        if (*r.unit) w += 5 * k + TextWidth(r.unit, dot);
        valueW = std::max(valueW, w);
    }
    const bool graph = count > 1;
    const float innerW = std::max(nameW + gapX + valueW, graph ? graphW : 0.0f);
    const int width = static_cast<int>(std::ceil(2 * padX + innerW));
    const float histH = std::round(40 * k);
    const int height = static_cast<int>(std::ceil(2 * padY + rows.size() * lineH + (graph ? 2 * k + 3 * k + graphH + 6 * k + histH : 0)));

    // The card: rounded corners, at the menu's opacity (the text and the graph's lines stay as they are)
    s_pixels.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    rh_ui_card_back(s_pixels.data(), width, height, radius, static_cast<uint32_t>(s_opacity * 255 / 100) << 24 | kPanel);
    const Canvas canvas{s_pixels.data(), width, height};

    // The readouts: name, value, unit (dim)
    float y = padY + dot; // (room above for the font's two dots over the line)
    for (const Row &r : rows) {
        canvas.Chars(padX, y, dot, r.name, std::strlen(r.name), kAccent2);
        const float vx = padX + nameW + gapX;
        canvas.Chars(vx, y, dot, r.value, std::strlen(r.value), r.colour);
        if (*r.unit) canvas.Chars(vx + TextWidth(r.value, dot) + 5 * k, y, dot, r.unit, std::strlen(r.unit), kTextDim);
        y += lineH;
    }

    // The frame times, 0-50 ms, with lines at 16.7 and 33.3 ms
    if (graph) {
        const float gx = padX, gy = y - dot + 2 * k;
        Blend(width, height, gx, gy, graphW, graphH, WithAlpha({255, 255, 255, 0}, 12));
        const auto yOf = [&](float ms) { return gy + graphH - std::clamp(ms / 50.0f, 0.0f, 1.0f) * graphH; };
        for (float ms : {16.7f, 33.3f}) Blend(width, height, gx, yOf(ms), graphW, 1, WithAlpha({255, 255, 255, 0}, 36));
        const float dx = graphW / static_cast<float>(kHistory - 1);
        const float x0 = gx + graphW - dx * static_cast<float>(count - 1);
        const float late = static_cast<float>(1000.0 / target * 1.05); // (Super3D: 17.5 ms at 60 Hz)
        for (size_t i = 0; i < count; ++i) {
            const float x = x0 + dx * static_cast<float>(i), top = yOf(samples[i]);
            const Color c = samples[i] > 33.4f ? WithAlpha(kBad, 120) : samples[i] > late ? WithAlpha(kWarn, 90) : WithAlpha(kAccent, 34);
            Blend(width, height, x, top, dx + 0.5f, gy + graphH - top, c);
        }
        const float thick = std::max(1.0f, std::round(1.5f * k));
        for (size_t i = 1; i < count; ++i) {
            Line(width, height, x0 + dx * static_cast<float>(i - 1), yOf(samples[i - 1]), x0 + dx * static_cast<float>(i),
                 yOf(samples[i]), thick, WithAlpha(kAccent, 230));
        }

        // The histogram of the last minute's frame times: 50 bars of 1 ms from 0 to 50 ms (the last takes all slower
        // frames), on a log scale so a handful of slow frames still shows beside thousands of good ones
        const float hy = gy + graphH + 6 * k;
        Blend(width, height, gx, hy, graphW, histH, WithAlpha({255, 255, 255, 0}, 12));
        constexpr int kBars = 50;
        std::array<uint32_t, kBars> bars{};
        for (int b = 0; b < kBins; b++) bars[std::min(kBars - 1, b / 10)] += s_bins[b];
        const float top = static_cast<float>(std::log1p(static_cast<double>(std::max<size_t>(1, s_long_count))));
        const float bw = graphW / kBars;
        for (int i = 0; i < kBars; i++) {
            if (!bars[i]) continue;
            const float h = std::max(1.0f, histH * static_cast<float>(std::log1p(static_cast<double>(bars[i]))) / top);
            const float ms = static_cast<float>(i) + 0.5f;
            const Color c = ms > HitchMs() ? kBad : ms > late ? kWarn : kAccent;
            Blend(width, height, gx + bw * static_cast<float>(i), hy + histH - h, std::max(1.0f, bw - 1), h, WithAlpha(c, 200));
        }
        for (float ms : {16.7f, 33.3f}) Blend(width, height, gx + graphW * ms / 50.0f, hy, 1, histH, WithAlpha({255, 255, 255, 0}, 60));
    }
    *width_out = width;
    *height_out = height;
    return s_pixels.data();
}

} // extern "C"
