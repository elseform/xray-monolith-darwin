#include "stdafx.h"
#include "xr_memory.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <mach/mach.h>

unsigned int g_mem_log = 0;

namespace
{
double now_seconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string memory_context(const XrTextureMemory& memory)
{
    char text[512];
    std::snprintf(text, sizeof(text),
        "# textures_loaded=%u loaded_mb=%.3f textures_unloaded=%u unloaded_mb=%.3f\n"
        "# pressure=%s eviction=%d sweeping=%d age_s=%d batch=%d no_ram_textures=%d\n",
        memory.loaded, double(memory.loaded_bytes) / 1048576.0, memory.unloaded,
        double(memory.unloaded_bytes) / 1048576.0, xr_memory_pressure_name(memory.pressure),
        memory.eviction, memory.sweeping, memory.age_s, memory.batch, memory.no_ram);
    return text;
}

void log_memory(const char* event)
{
    const auto memory = xr_texture_memory(true);
    Msg("* [Mem] event=%s epoch=%lld frame=%u footprint_mb=%.3f loaded=%u loaded_mb=%.3f unloaded=%u unloaded_mb=%.3f pressure=%s eviction=%d sweeping=%d age_s=%d batch=%d no_ram_textures=%d",
        event, (long long)std::time(nullptr), Device.dwFrame, xr_memory_footprint_mb(),
        memory.loaded, double(memory.loaded_bytes) / 1048576.0, memory.unloaded,
        double(memory.unloaded_bytes) / 1048576.0, xr_memory_pressure_name(memory.pressure),
        memory.eviction, memory.sweeping, memory.age_s, memory.batch, memory.no_ram);
}
} // namespace

double xr_memory_footprint_mb()
{
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS
        ? double(info.phys_footprint) / 1048576.0 : -1.0;
}

std::string memlog_capture_context()
{
    return memory_context(xr_texture_memory(true));
}

void memlog_on_frame()
{
    if (!g_mem_log)
        return;
    static double next_log = 0.0;
    static int last_pressure = -1;
    const int pressure = xr_texture_memory(false).pressure;
    const double now = now_seconds();
    if (pressure != last_pressure || now >= next_log)
    {
        log_memory(pressure != last_pressure ? "pressure" : "periodic");
        last_pressure = pressure;
        next_log = now + 60.0;
    }
}

void memlog_note_load(const char* event)
{
    if (g_mem_log)
        log_memory(event);
}
