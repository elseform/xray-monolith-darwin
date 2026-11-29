#include "../xrEngine/darwin/DarwinEnvMutation.h"
#include <cassert>

int main()
{
    using namespace darwin_env;
    for (const auto& key : retired_debug_keys()) unsetenv(key.c_str());
    unsetenv("DARWIN_DEBUG");
    assert(!debug());
    setenv("DARWIN_DEBUG", "1", 1);
    assert(debug());
    setenv("DARWIN_DEBUG", "0", 1);
    setenv("DARWIN_DEBUG_RENDER", "1", 1);
    normalize_environment();
    assert(!debug()); // Explicit master off wins over retired settings.
    assert(!std::getenv("DARWIN_DEBUG_RENDER"));
    unsetenv("DARWIN_DEBUG");
    setenv("DARWIN_DEBUG_FS", "0", 1);
    setenv("DARWIN_DEBUG_PHYSICS", "1", 1);
    normalize_environment();
    assert(debug());
    for (const auto& key : retired_debug_keys()) assert(!std::getenv(key.c_str()));

    const auto values = migrate_values({{"DARWIN_DEBUG_FS", "0"},
        {"DARWIN_DEBUG_RENDER", "1"}, {"CUSTOM", "keep"}});
    assert(values.at("DARWIN_DEBUG") == "1" && values.at("CUSTOM") == "keep");
    assert(values.size() == 2);
    const auto disabled = migrate_values({{"DARWIN_DEBUG", "0"}, {"XRAY_PH_OWNER_TRACE", "1"}});
    assert(disabled.size() == 1 && disabled.at("DARWIN_DEBUG") == "0");
    const auto all_off = migrate_values({{"DARWIN_DEBUG_STARTUP", "0"}, {"DARWIN_DEBUG_AI", "0"}});
    assert(all_off.size() == 1 && all_off.at("DARWIN_DEBUG") == "0");

    const auto text = migrate_text("# retained\nexport DARWIN_DEBUG_FS=0\nDARWIN_DEBUG_RENDER=1\nCUSTOM=keep\n");
    assert(text.find("DARWIN_DEBUG=1") != std::string::npos);
    assert(text.find("DARWIN_DEBUG_FS") == std::string::npos);
    assert(text.find("DARWIN_DEBUG_RENDER") == std::string::npos);
    assert(text.find("# retained\n") == 0 && text.find("CUSTOM=keep\n") != std::string::npos);
    assert(migrate_text(text) == text);
    assert(migrate_text("DARWIN_DEBUG_RENDER=1\nDARWIN_DEBUG=0") == "DARWIN_DEBUG=0");
    assert(migrate_text("DARWIN_DEBUG=0\nDARWIN_DEBUG_RENDER=1") == "DARWIN_DEBUG=0");
    assert(migrate_text("DARWIN_DEBUG_FS=0") == "DARWIN_DEBUG=0");
    unsetenv("DARWIN_DEBUG");
}
