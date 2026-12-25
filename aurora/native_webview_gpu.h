#pragma once

class QObject;
using NativeWebViewGpuCheck = bool (*)(QObject *);
using NativeWebViewInputSource = QObject *(*)(QObject *);
enum class NativeWebViewTouchPhase { Press, Move, Release, Cancelled };
using NativeWebViewTouchSender = bool (*)(QObject *, NativeWebViewTouchPhase, int, double, double);
using NativeWebViewWheelSender = bool (*)(QObject *, double, double, double, double);

// Only the CEF-linked launcher installs a probe. The common scene stays CEF-free.
inline NativeWebViewGpuCheck &nativeWebViewGpuCheck()
{
    static NativeWebViewGpuCheck check = nullptr;
    return check;
}

inline NativeWebViewInputSource &nativeWebViewInputSource()
{
    static NativeWebViewInputSource source = nullptr;
    return source;
}

inline NativeWebViewTouchSender &nativeWebViewTouchSender()
{
    static NativeWebViewTouchSender sender = nullptr;
    return sender;
}

inline NativeWebViewWheelSender &nativeWebViewWheelSender()
{
    static NativeWebViewWheelSender sender = nullptr;
    return sender;
}

struct NativeWebViewHooks;
void installNativeWebViewGpuCheck(NativeWebViewHooks *hooks);
