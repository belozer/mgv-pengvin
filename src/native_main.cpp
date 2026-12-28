#include "common.h"
#include "voice_pak.h"
#include "perf_diag.h"
#include "pengvin_mod.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <stdlib.h>
#include <ctype.h>
#include <unistd.h>

VoiceHookState g_vh;
static const pengvin_host_api_t *g_host = nullptr;
static uint64_t g_hook_slot = 0;
static pengvin_config_id_t g_cfg_gain_en = 0;
static pengvin_config_id_t g_cfg_gain_ru = 0;
static bool g_cfg_gain_en_registered = false;
static bool g_cfg_gain_ru_registered = false;

static float clamp_gain(double value) {
    if (!(value >= 0.0)) return 0.0f;
    if (value > 2.0) return 2.0f;
    return (float)value;
}

static void on_gain_en_changed(uintptr_t, pengvin_config_id_t, double value) {
    const float gain = clamp_gain(value);
    g_vh.gain_en.store(gain, std::memory_order_relaxed);
    vh_menu_sync_gain(false, gain);
}
static void on_gain_ru_changed(uintptr_t, pengvin_config_id_t, double value) {
    const float gain = clamp_gain(value);
    g_vh.gain_ru.store(gain, std::memory_order_relaxed);
    vh_menu_sync_gain(true, gain);
}

uint64_t vh_qpc_us() {
    struct timespec t{}; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000ULL + (uint64_t)t.tv_nsec / 1000ULL;
}

void vh_log(const char *fmt, ...) {
    if (!g_host || !g_host->log) return;
    char buf[2048]; va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    g_host->log(g_host->ctx, PENGVIN_LOG_INFO, (pengvin_utf8_t){(const uint8_t*)buf, strlen(buf)});
}

bool vh_is_readable(const void *p, size_t n) {
    return g_host && g_host->memory.is_readable && p &&
        g_host->memory.is_readable((uintptr_t)p, n);
}
bool vh_is_rw(const void *p, size_t n) {
    if (!vh_is_readable(p, n) || !p || n == 0) return false;
    const uintptr_t lo = (uintptr_t)p;
    const uintptr_t hi = lo + n;
    if (hi < lo) return false;
    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps) return false;
    char line[512];
    bool writable = false;
    while (fgets(line, sizeof(line), maps)) {
        unsigned long long map_lo = 0, map_hi = 0;
        char perms[5] = {};
        if (sscanf(line, "%llx-%llx %4s", &map_lo, &map_hi, perms) != 3) continue;
        if (lo >= (uintptr_t)map_lo && hi <= (uintptr_t)map_hi) {
            writable = perms[1] == 'w';
            break;
        }
    }
    fclose(maps);
    return writable;
}
bool vh_patch_qword(uint64_t *slot, uint64_t value) {
    if (!g_host || !g_host->memory.write) return false;
    return g_host->memory.write((uintptr_t)slot, (const uint8_t*)&value, sizeof(value));
}

bool vh_stage_patch(uintptr_t addr, const uint8_t *expected,
                    const uint8_t *new_bytes, size_t len) {
    if (!g_host || !g_host->hooks.stage_patch) return false;
    return g_host->hooks.stage_patch(
        g_host->hooks.ctx, addr, expected, new_bytes, len
    );
}
void vh_load_config() {
    if (!g_host || !g_host->config.register_float) {
        vh_log("PengVIn Config API unavailable; using default voice gains");
        return;
    }

    g_cfg_gain_ru = g_host->config.register_float(
        g_host->config.ctx,
        PENGVIN_UTF8_LIT("gain_ru"),
        PENGVIN_UTF8_LIT("Russian voice volume"),
        PENGVIN_UTF8_LIT("Volume of the Russian dubbing voice."),
        1.0, 0.0, 2.0, 0.05, on_gain_ru_changed, 0);
    g_cfg_gain_ru_registered = true;
    g_cfg_gain_en = g_host->config.register_float(
        g_host->config.ctx,
        PENGVIN_UTF8_LIT("gain_en"),
        PENGVIN_UTF8_LIT("Original voice volume"),
        PENGVIN_UTF8_LIT("Volume of the original English voice under the dubbing."),
        0.25, 0.0, 2.0, 0.05, on_gain_en_changed, 0);
    g_cfg_gain_en_registered = true;

    if (g_cfg_gain_ru_registered && g_host->config.get_float) {
        const float gain = clamp_gain(g_host->config.get_float(g_host->config.ctx, g_cfg_gain_ru));
        g_vh.gain_ru.store(gain, std::memory_order_relaxed);
        vh_menu_sync_gain(true, gain);
    }
    if (g_cfg_gain_en_registered && g_host->config.get_float) {
        const float gain = clamp_gain(g_host->config.get_float(g_host->config.ctx, g_cfg_gain_en));
        g_vh.gain_en.store(gain, std::memory_order_relaxed);
        vh_menu_sync_gain(false, gain);
    }

    vh_log("mixer settings registered (RU id=%u, EN id=%u; range 0..200%%)",
           g_cfg_gain_ru, g_cfg_gain_en);
}

void vh_set_gain_config(bool russian, float gain) {
    const float value = clamp_gain(gain);
    if (russian) {
        g_vh.gain_ru.store(value, std::memory_order_relaxed);
        vh_menu_sync_gain(true, value);
        if (g_host && g_host->config.set_float && g_cfg_gain_ru_registered)
            g_host->config.set_float(g_host->config.ctx, g_cfg_gain_ru, value);
    } else {
        g_vh.gain_en.store(value, std::memory_order_relaxed);
        vh_menu_sync_gain(false, value);
        if (g_host && g_host->config.set_float && g_cfg_gain_en_registered)
            g_host->config.set_float(g_host->config.ctx, g_cfg_gain_en, value);
    }
}

// PengVIn owns persistence for registered Config API values.
void vh_save_config() {}

static bool init_voice_dir() {
    const char *home = getenv("HOME");
    if (!home || !home[0]) {
        vh_log("voice_dir: HOME is not set");
        return false;
    }

    char config_path[MAX_PATH];
    snprintf(config_path, sizeof(config_path),
             "%s/.config/PengVIn/config.toml", home);

    FILE *f = fopen(config_path, "r");
    if (!f) {
        vh_log("voice_dir: cannot open %s", config_path);
        return false;
    }

    char line[4096];
    char game_dir[MAX_PATH] = {};
    bool found = false;

    while (fgets(line, sizeof(line), f)) {
        char *p = line;

        while (isspace((unsigned char)*p)) ++p;

        // game — корневой параметр TOML, до первой секции.
        if (strncmp(p, "game", 4) != 0 ||
            (p[4] != ' ' && p[4] != '\t' && p[4] != '=')) {
            continue;
        }

        char *eq = strchr(p, '=');
        if (!eq) continue;

        char *value = eq + 1;
        while (isspace((unsigned char)*value)) ++value;

        if (*value != '"') continue;
        ++value;

        char *end = strchr(value, '"');
        if (!end) continue;

        size_t len = (size_t)(end - value);
        if (len == 0 || len >= sizeof(game_dir)) continue;

        memcpy(game_dir, value, len);
        game_dir[len] = '\0';
        found = true;
        break;
    }

    fclose(f);

    if (!found) {
        vh_log("voice_dir: game entry not found in config.toml");
        return false;
    }

    // Убираем завершающие слеши.
    size_t len = strlen(game_dir);
    while (len > 0 && game_dir[len - 1] == '/') {
        game_dir[--len] = '\0';
    }

    int n = snprintf(g_vh.voice_dir, sizeof(g_vh.voice_dir),
                     "%s/mgv_voice", game_dir);

    if (n < 0 || (size_t)n >= sizeof(g_vh.voice_dir)) {
        g_vh.voice_dir[0] = '\0';
        vh_log("voice_dir: resulting path is too long");
        return false;
    }

    char idx_path[MAX_PATH];
    n = snprintf(idx_path, sizeof(idx_path), "%s/voices.idx",
                 g_vh.voice_dir);

    if (n < 0 || (size_t)n >= sizeof(idx_path) ||
        access(idx_path, R_OK) != 0) {
        vh_log("voice_dir: voices.idx not found or unreadable: %s",
               idx_path);
        g_vh.voice_dir[0] = '\0';
        return false;
    }

    vh_log("voice_dir: using %s", g_vh.voice_dir);
    return true;
}

static bool read_u64(uintptr_t addr, uint64_t &v) {
    return g_host->memory.read && g_host->memory.read(addr, (uint8_t*)&v, sizeof(v));
}
static bool validate_game(uintptr_t base) {
    if (!base || g_host->title_image_size != 0x0B06D000u || g_host->title_timestamp != 0x6AF783D4u)
        return false;
    uint64_t vt0=0, vt27=0;
    if (!read_u64(base + rva::WP_VTABLE, vt0) ||
        !read_u64(base + rva::WP_VTABLE + 27u*8u, vt27)) return false;
    if (vt0 != base + rva::GENERATE_FRAME || vt27 != base + rva::WP_VT27_FN) return false;
    static const uint8_t expected[8] = {0x0f,0xb7,0x81,0xaa,0x00,0x00,0x00,0xc3};
    uint8_t actual[8]{};
    if (!g_host->memory.read(base + rva::WP_VT27_FN, actual, sizeof(actual))) return false;
    return memcmp(actual, expected, sizeof(expected)) == 0;
}

static void native_shutdown(uintptr_t) {
    vh_log("shutdown requested; mixer worker is process-lifetime in this initial port");
}

extern "C" __attribute__((visibility("default")))
bool pengvin_mod_entry(const pengvin_host_api_t *host, pengvin_mod_callbacks_t *callbacks) {
    if (!host || !callbacks || host->abi_version != PENGVIN_MOD_ABI_VERSION ||
        host->size < offsetof(pengvin_host_api_t, hooks) + sizeof(host->hooks)) return false;
    if (!host->memory.read || !host->memory.is_readable || !host->hooks.stage_patch) return false;
    g_host = host;
    if (host->size >= offsetof(pengvin_host_api_t, mod_dir) + sizeof(host->mod_dir) &&
        host->mod_dir.data && host->mod_dir.len < sizeof(g_vh.mod_dir)) {
        memcpy(g_vh.mod_dir, host->mod_dir.data, host->mod_dir.len);
        g_vh.mod_dir[host->mod_dir.len] = '\0';
    } else if (host->data_dir.data && host->data_dir.len < sizeof(g_vh.mod_dir)) {
        memcpy(g_vh.mod_dir, host->data_dir.data, host->data_dir.len);
        g_vh.mod_dir[host->data_dir.len] = '\0';
    }

    init_voice_dir();

    vh_log("MGV voice hook native Linux bootstrap; ABI %u.%u", PENGVIN_MOD_ABI_VERSION, PENGVIN_MOD_ABI_MINOR);
    if (!validate_game(host->title_base)) {
        vh_log("unsupported game image: base=%p size=0x%x timestamp=0x%x; hook not installed",
               (void*)host->title_base, host->title_image_size, host->title_timestamp);
        return false;
    }
    g_vh.img_base = host->title_base;
    g_vh.img_size = host->title_image_size;
    g_vh.text_lo = host->title_base + 0x1000;
    g_vh.text_hi = host->title_base + host->title_image_size;
    uint64_t orig = 0;
    g_hook_slot = host->title_base + rva::WP_VTABLE + 27u*8u;
    if (!read_u64(g_hook_slot, orig) || orig != host->title_base + rva::WP_VT27_FN) {
        vh_log("WavePlayer vtable slot changed; refusing hook"); return false;
    }
    g_vh.orig_wp_vt27 = orig;
    uint64_t replacement = (uint64_t)(uintptr_t)&vh_hook_WavePlayer_vt27;
    if (!host->hooks.stage_patch(host->hooks.ctx, g_hook_slot,
            (const uint8_t*)&orig, (const uint8_t*)&replacement, sizeof(replacement))) {
        vh_log("PengVIn refused WavePlayer vtable patch"); return false;
    }
    vh_load_config();
    vh_init_mixer();
    vh_init_menu_sliders();
    vh_init_tv_hook();
#ifdef MGV_PERF_DIAG
    vh_start_perf_diag();
#endif
    callbacks->size = sizeof(*callbacks);
    callbacks->shutdown = native_shutdown;
    vh_log("WavePlayer vt[27] patch staged; voice mixer and Audio menu integration initialized");
    return true;
}
