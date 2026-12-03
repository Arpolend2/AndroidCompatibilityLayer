#include "../preview.cpp"
#include <cstdio>

int main()
{
    struct Case { int state; long long actions; int key; };
    const Case cases[] = {
        {0, MediaPlay | MediaPause | MediaNext | MediaPlayPause, 0},
        {MediaPlaying, MediaPause, 127},
        {MediaPlaying, MediaPlayPause, 85},
        {MediaPlaying, MediaPlay, 0},
        {MediaPaused, MediaPlay, 126},
        {MediaPaused, MediaPlayPause, 85},
        {MediaStopped, MediaPlay, 126},
        {MediaPaused, MediaPause, 0},
        {6, MediaPlay | MediaPause | MediaPlayPause, 0},
        {7, MediaPlayPause, 0},
        {MediaPlaying, MediaPause | MediaPlayPause, 127},
        {MediaPaused, MediaPlay | MediaPlayPause, 126}
    };
    for (const Case &test : cases) {
        if (coverToggleKey(test.state, test.actions) != test.key) {
            std::fprintf(stderr, "wrong key for state %d and actions %lld\n", test.state, test.actions);
            return 1;
        }
    }
    struct IconCase { const char *label; const char *icon; };
    const IconCase icons[] = {
        {"  SEARCH  ", "image://theme/icon-cover-search"},
        {u8"Камера", "image://theme/icon-cover-camera"},
        {u8"Новое сообщение", "image://theme/icon-cover-compose"},
        {"New tab", "image://theme/icon-cover-new-tab"},
        {"", ""},
        {"Search history", ""},
        {"Open", ""}
    };
    for (const IconCase &test : icons) {
        if (coverShortcutIconForLabel(QString::fromUtf8(test.label)) != QString::fromLatin1(test.icon)) {
            std::fprintf(stderr, "wrong shortcut icon for '%s'\n", test.label);
            return 1;
        }
    }
    return 0;
}
