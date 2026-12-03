#include "../preview_theme_icon.cpp"

#include <cstdio>
#include <cstring>

extern "C" void megler_set_theme_icon_source(void *, megler_theme_icon_read) {}
extern "C" void megler_set_theme_background(uint32_t) {}
extern "C" void megler_set_material_you_colors(const uint32_t *, const uint32_t *) {}

int main()
{
    for (const char *name : themeIconNames) {
        const char *actual = iconName(name);
        if (!actual || std::strcmp(actual, name) != 0) {
            std::fprintf(stderr, "icon name is not allowed: %s\n", name);
            return 1;
        }
    }
    if (iconName(nullptr) || iconName("") || iconName("icon-m-search/../icon-m-close")
            || iconName("icon-m-search.png")) return 1;
    std::puts("preview_theme_icon_names_test passed");
    return 0;
}
