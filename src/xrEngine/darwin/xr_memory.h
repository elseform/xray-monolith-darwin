#pragma once
#include <cstdint>
#include <string>

// Main-thread telemetry; pressure events only publish atomic requests.
struct XrTextureMemory
{
    uint64_t loaded_bytes = 0, unloaded_bytes = 0;
    unsigned loaded = 0, unloaded = 0;
    int pressure = 0;
    bool eviction = false, sweeping = false;
    unsigned completed_sweeps = 0;
    int age_s = 0, batch = 0;
    bool no_ram = false;
};
XrTextureMemory xr_texture_memory(bool count_textures);
double xr_memory_footprint_mb(); // -1 if unavailable
const char* xr_memory_pressure_name(int level);
extern unsigned int g_mem_log;
void memlog_on_frame();
void memlog_note_load(const char* event);
std::string memlog_capture_context();
