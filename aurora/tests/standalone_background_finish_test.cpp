#include "../standalone_background_finish.h"
#include <cassert>
#include <thread>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto ownerThread = std::this_thread::get_id();
    for (int status : {0, 1}) {
        int calls = 0, delivered = -1;
        StandaloneBackgroundFinish finish([&](int value) {
            assert(std::this_thread::get_id() == ownerThread);
            ++calls;
            delivered = value;
        });
        std::thread guest([&] {
            assert(finish.finish(status));
            assert(!finish.finish(1 - status));
        });
        guest.join();
        assert(finish.finished() && calls == 0);
        assert(!finish.finish(1 - status));
        QCoreApplication::processEvents();
        assert(calls == 1 && delivered == status);
    }
    auto *discarded = new StandaloneBackgroundFinish([](int) { assert(false); });
    std::thread guest([&] { assert(discarded->finish(0)); });
    guest.join();
    delete discarded;
    QCoreApplication::processEvents();

    StandaloneBackgroundFinish *removed = nullptr;
    bool completed = false;
    removed = new StandaloneBackgroundFinish([&](int status) {
        assert(status == 0);
        delete removed;
        removed = nullptr;
        completed = true;
    });
    assert(removed->finish(0));
    QCoreApplication::processEvents();
    assert(completed && !removed);
    return 0;
}
