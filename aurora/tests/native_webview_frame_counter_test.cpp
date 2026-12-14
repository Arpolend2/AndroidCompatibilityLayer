#include "../native_webview_frame_counter.h"
#include <QCoreApplication>
#include <thread>

class Rendering : public QObject
{
    Q_OBJECT
signals:
    void viewTextureReady();
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Rendering rendering;
    NativeWebViewFrameCounter counter;
    if (!counter.observe(&rendering)) return 1;
    std::thread producer([&]() {
        for (unsigned i = 0; i < 1000; ++i) emit rendering.viewTextureReady();
    });
    producer.join();
    if (counter.take() != 1000 || counter.take() != 0) return 2;
    emit rendering.viewTextureReady();
    counter.reset();
    if (counter.take() != 0) return 3;
    QObject noSignal;
    if (counter.observe(&noSignal)) return 4;
    {
        NativeWebViewFrameCounter temporary;
        if (!temporary.observe(&rendering)) return 5;
    }
    emit rendering.viewTextureReady();
    if (counter.take() != 1) return 6;
    return 0;
}

#include "native_webview_frame_counter_test.moc"
