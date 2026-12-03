#ifndef ANDROID_COMPATIBILITY_LAYER_STANDALONE_SPLASH_GATE_H
#define ANDROID_COMPATIBILITY_LAYER_STANDALONE_SPLASH_GATE_H

#include <QObject>
#include <functional>

class QQuickWindow;

class StandaloneSplashGate : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool presented READ presented NOTIFY presentedChanged)
public:
    StandaloneSplashGate(QQuickWindow *window, const std::function<bool()> &sceneReady);
    bool presented() const { return m_presented; }

signals:
    void presentedChanged();

private slots:
    void sceneSwapped();

private:
    bool m_presented = false;
};

#endif
