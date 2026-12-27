#include "native_runtime_api.h"
#include "native_runtime_load.h"
#include "shared_package_root.h"

#include <auroraapp.h>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include <QScopedPointer>
#include <QTranslator>
#include <cstdio>
#include <cstring>

#ifdef ACL_WITH_REPORT_WEBVIEW
void initReportWebView(int argc, char **argv);
extern "C" int cef_version_info(int entry);
#endif

static int reportNativeRuntimeError(int argc, char **argv, const std::string &error)
{
    std::fprintf(stderr, "ACL: %s\n", error.c_str());
    const char *mode = argc > 1 ? argv[1] : "";
    if (*mode && std::strcmp(mode, "--standalone") != 0) return 1;

    QScopedPointer<QGuiApplication> app(Aurora::Application::application(argc, argv));
    QTranslator translator;
    if (QLocale::system().language() == QLocale::Russian) {
        const QString path = Aurora::Application::pathTo(
            QStringLiteral("qml/androidcompatibilitylayer_ru.qm")).toLocalFile();
        if (translator.load(path)) app->installTranslator(&translator);
        else qWarning("Native runtime error: translation catalog unavailable");
    }
    QScopedPointer<QQuickView> view(Aurora::Application::createView());
    view->setResizeMode(QQuickView::SizeRootObjectToView);
    QObject::connect(view->engine(), &QQmlEngine::quit, app.data(), &QCoreApplication::quit);
    view->rootContext()->setContextProperty(QStringLiteral("nativeRuntimeDiagnostic"),
                                             QString::fromUtf8(error.c_str()));
    view->setSource(Aurora::Application::pathTo(QStringLiteral("qml/NativeRuntimeError.qml")));
    if (view->status() == QQuickView::Error) {
        std::fputs("ACL: native runtime error screen could not be loaded\n", stderr);
        return 1;
    }
    view->showFullScreen();
    app->exec();
    return 1;
}

int main(int argc, char **argv)
{
    std::string pathError;
    const std::string sharedRoot = SharedPackageRoot::current(&pathError);
    if (sharedRoot.empty()) return reportNativeRuntimeError(argc, argv, pathError);
    const std::string nativeRoot = sharedRoot + "/native";
#ifdef ACL_DYNAMIC_STANDALONE_WEBVIEW
    const std::string bridgePath = nativeRoot + "/libacl-webview-bridge-abi1.so";
    const NativeRuntimeLoadResult bridge = loadNativeWebViewBridge(bridgePath.c_str());
    if (!bridge.entry) return reportNativeRuntimeError(argc, argv, bridge.error);
    using WebViewBridge = const NativeRuntimeWebView *(*)();
    const auto bridgeEntry = reinterpret_cast<WebViewBridge>(bridge.entry);
    const NativeRuntimeWebView *dynamicWebView = bridgeEntry();
    if (!dynamicWebView || !dynamicWebView->initialize || !dynamicWebView->installHooks ||
        !dynamicWebView->version)
        return reportNativeRuntimeError(argc, argv, "Shared WebView bridge is invalid");
#endif
    const std::string marker = nativeRoot + "/.native-abi";
    const std::string library = nativeRoot + "/libacl-runtime-abi" ACL_NATIVE_RUNTIME_ABI ".so";
    const NativeRuntimeLoadResult runtime = loadNativeRuntime(
        marker.c_str(), library.c_str(), ACL_NATIVE_RUNTIME_ABI, ACL_STRINGIFY(ACL_RUNTIME_ENTRY));
    if (!runtime.entry) return reportNativeRuntimeError(argc, argv, runtime.error);

#ifdef ACL_WITH_REPORT_WEBVIEW
    const NativeRuntimeWebView webView{initReportWebView, installNativeWebViewGpuCheck, cef_version_info};
    const NativeRuntimeWebView *webViewPtr = &webView;
#elif defined(ACL_DYNAMIC_STANDALONE_WEBVIEW)
    const NativeRuntimeWebView *webViewPtr = dynamicWebView;
#else
    const NativeRuntimeWebView *webViewPtr = nullptr;
#endif
    return reinterpret_cast<NativeRuntimeEntry>(runtime.entry)(argc, argv, webViewPtr);
}
