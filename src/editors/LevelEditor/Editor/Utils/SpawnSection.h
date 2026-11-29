#pragma once

inline const char* EditorSpawnClass(const char* section)
{
	if (!section || !*section || !pSettings || !pSettings->line_exist(section, "class"))
		return nullptr;

	const char* value = pSettings->r_string(section, "class");
	return value && *value && strlen(value) <= 8 ? value : nullptr;
}
