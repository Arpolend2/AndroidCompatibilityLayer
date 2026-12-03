#include "../../src/drivers/mg_java_shortcuts.h"

extern "C" int bridge_test_main(void);

int main()
{
    mg_shortcut_snapshot snapshot;
    if (!mg_java_shortcuts_snapshot(&snapshot) || snapshot.count != 0) return 1;
    return bridge_test_main();
}
