/*
 * ps3_native_config -- Configuration management for PS3 games
 *
 * Provides cellSysutil configuration functions on Linux.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <map>
#include <fstream>
#include <nlohmann/json.hpp>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

using json = nlohmann::json;

static std::map<std::string, json> g_config;
static std::string g_config_dir;

extern "C" {

int32_t ps3_native_config_init(const char* config_dir)
{
    g_config_dir = config_dir ? config_dir : "";

    /* Load common configs */
    std::ifstream f(g_config_dir + "/config.json");
    if (f.is_open()) {
        try {
            g_config["common"] = nlohmann::parse_from_stream(f);
        } catch (...) {}
    }

    return CELL_OK;
}

int32_t ps3_native_config_get_int(const char* key, int32_t* out_value, int32_t default_val)
{
    std::string k = key;
    auto it = g_config.find(k);
    if (it != g_config.end() && it->second.is_number_integer()) {
        *out_value = it->second.get<int32_t>();
        return CELL_OK;
    }
    *out_value = default_val;
    return CELL_OK;
}

int32_t ps3_native_config_get_string(const char* key, char* out_buf, uint32_t buf_size, const char* default_val)
{
    std::string k = key;
    auto it = g_config.find(k);
    if (it != g_config.end() && it->second.is_string()) {
        std::string val = it->second.get<std::string>();
        strncpy(out_buf, val.c_str(), buf_size - 1);
        out_buf[buf_size - 1] = '\0';
        return CELL_OK;
    }
    if (default_val) {
        strncpy(out_buf, default_val, buf_size - 1);
        out_buf[buf_size - 1] = '\0';
    }
    return CELL_OK;
}

int32_t ps3_native_config_set_int(const char* key, int32_t value)
{
    g_config[key] = value;
    return CELL_OK;
}

} /* extern "C" */
