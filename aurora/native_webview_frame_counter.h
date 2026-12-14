#pragma once

#include <QObject>
#include <atomic>

class NativeWebViewFrameCounter : public QObject
{
    Q_OBJECT
public:
    explicit NativeWebViewFrameCounter(QObject *parent = nullptr) : QObject(parent) {}

    bool observe(QObject *rendering)
    {
        return QObject::connect(rendering, SIGNAL(viewTextureReady()),
                                this, SLOT(textureReady()), Qt::DirectConnection);
    }

    void reset() { frames.store(0, std::memory_order_relaxed); }
    unsigned take() { return frames.exchange(0, std::memory_order_relaxed); }

private slots:
    void textureReady() { frames.fetch_add(1, std::memory_order_relaxed); }

private:
    std::atomic<unsigned> frames{0};
};
