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
    int width, height;
    const char *sized = parseIconRequest("icon-m-search@48x64", &width, &height);
    if (!sized || std::strcmp(sized, "icon-m-search") || width != 48 || height != 64) return 1;
    if (!parseIconRequest("icon-m-search", &width, &height) || width || height) return 1;
    if (parseIconRequest("icon-m-search@0x64", &width, &height)
            || parseIconRequest("icon-m-search@48x1025", &width, &height)
            || parseIconRequest("icon-m-search@48x64x1", &width, &height)
            || parseIconRequest("icon-m-not-allowed@48x64", &width, &height)) return 1;
    std::puts("preview_theme_icon_names_test passed");
    return 0;
}
