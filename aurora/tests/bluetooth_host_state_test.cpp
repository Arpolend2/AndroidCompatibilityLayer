#include "../bluetooth_host.h"

#include <QCoreApplication>
#include <cassert>

extern "C" void megler_bluetooth_push(const megler_bluetooth_event *) {}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    AuroraBluetoothHost host;
    megler_bluetooth_host callbacks = host.callbacks();
    char name[16] = "stale";
    assert(callbacks.state(callbacks.user, name, sizeof(name)) == MEGLER_BT_RADIO_UNKNOWN);
    assert(name[0] == 0);
    host.shutdown();
    return 0;
}
