#pragma once
// Main-thread calls only. No mode changes until explicitly enabled at game start.
void xr_function_keys_focus(bool focused);
// Collects helper replies without blocking; call once per full event pump.
void xr_function_keys_update();
void xr_function_keys_shutdown();
