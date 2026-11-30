#include "handheld_profile.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <cstring>
#include <stdexcept>

namespace {
enum : int { medium = 1, maximum = 2 };
int graphics_quality = medium;
std::filesystem::path graphics_settings;
}

namespace aw {
HandheldProfile handheld_profile() {
    static const auto profile = [] {
        const char* value = std::getenv("AW_HANDHELD_PROFILE");
        if (!value || !*value || std::strcmp(value, "canonical") == 0)
            return HandheldProfile::canonical;
        if (std::strcmp(value, "handheld") == 0)
            return HandheldProfile::handheld;
        throw std::runtime_error("AW_HANDHELD_PROFILE must be canonical or handheld");
    }();
    return profile;
}

bool readable_profile_active() {
    return handheld_profile() == HandheldProfile::handheld && graphics_quality != maximum;
}
bool graphics_quality_is_maximum() {
    return aw_graphics_quality() == maximum;
}
void load_graphics_quality(const char *save_directory) {
    if (handheld_profile() != HandheldProfile::handheld)
        return;
    graphics_settings = std::filesystem::path(save_directory) / "graphics-quality";
    graphics_quality = medium;
    std::ifstream input(graphics_settings);
    int value;
    if (input >> value && value >= 0 && value <= maximum && (input >> std::ws).eof())
        graphics_quality = value;
}
}

extern "C" int aw_graphics_quality() {
    return aw::handheld_profile() == aw::HandheldProfile::handheld ? graphics_quality : -1;
}

extern "C" void aw_set_graphics_quality(unsigned quality) {
    if (quality > maximum || aw_graphics_quality() < 0 || graphics_quality == int(quality))
        return;
    graphics_quality = int(quality);
    if (graphics_settings.empty())
        return;
    auto temporary = graphics_settings.string() + ".tmp-XXXXXX";
    const int fd = mkstemp(temporary.data());
    if (fd >= 0) {
        const char value[] = {char('0' + quality), '\n'};
        const bool written = write(fd, value, sizeof(value)) == sizeof(value);
        if (close(fd) == 0 && written && rename(temporary.c_str(), graphics_settings.c_str()) == 0)
            return;
        unlink(temporary.c_str());
    }
    std::fprintf(stderr, "Could not save graphics quality\n");
}
