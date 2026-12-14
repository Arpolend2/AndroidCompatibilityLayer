#include "../cef_cookie_store.cpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <cstdio>
#include <vector>

namespace {
using namespace cef126;
struct StoredCookie { QString name, value; bool persistent; };
std::vector<StoredCookie> stored;
std::function<void()> pending;
cef_cookie_manager_t manager{};
int managerRefs = 0, version = 126, completions = 0, flushes = 0;
bool accepted = true, completeSet = true, includeHttpOnly = false, managerReady = true;
QJsonObject result;

void check(bool value, const char *why) { if (!value) qFatal("CEF cookie test: %s", why); }

// Mirrors libcef CToCpp::Wrap(): CEF adopts the reference added by the caller and releases it when done.
template<class Api, class Callback> int enqueue(Api *api, Callback callback) {
    check(!api->base.has_one_ref(&api->base), "callback reference was not transferred to CEF");
    if (!accepted) {
        api->base.release(&api->base);
        return 0;
    }
    check(!pending, "overlapping fake CEF operations");
    pending = [api, callback]() { callback(); api->base.release(&api->base); };
    return 1;
}

void drain() {
    while (pending) {
        std::function<void()> work = std::move(pending);
        pending = nullptr;
        work();
    }
}

int visit(cef_cookie_visitor_t *visitor) {
    return enqueue(visitor, [visitor]() {
        for (size_t i = 0, count = 0, total = stored.size(); i < stored.size(); ++count) {
            Utf16String name(stored[i].name), value(stored[i].value);
            cef_cookie_t cookie{};
            cookie.name = name.apiString();
            cookie.value = value.apiString();
            cookie.has_expires = stored[i].persistent;
            int erase = 0;
            const int next = visitor->visit(visitor, &cookie, int(count), int(total), &erase);
            if (erase) stored.erase(stored.begin() + i);
            else ++i;
            if (!next) break;
        }
    });
}

void request(const QJsonObject &value) {
    completions = 0;
    result = QJsonObject();
    requestGlobalCefCookies(value, [](const QJsonObject &reply) { ++completions; result = reply; });
    check(managerRefs == 0, "manager reference leaked");
}
void success() {
    drain();
    check(completions == 1 && result.value("ok").toBool(), "operation did not complete exactly once");
}
}

extern "C" int cef_version_info(int entry) {
    return entry == 0 ? version : entry == 1 ? 0 : entry == 2 ? 0
            : entry == 4 ? 126 : entry == 5 ? 0 : entry == 6 ? 6478 : entry == 7 ? 183 : -1;
}
extern "C" cef126::cef_cookie_manager_t *cef_cookie_manager_get_global_manager(void *) {
    if (!managerReady) return nullptr;
    ++managerRefs;
    return &manager;
}

int main(int argc, char **argv)
{
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
        std::fprintf(stderr, "%s\n", qPrintable(message));
    });
    QCoreApplication app(argc, argv);
    manager.base.size = sizeof(manager);
    manager.base.release = [](cef_base_ref_counted_t *) { return --managerRefs == 0 ? 1 : 0; };
    manager.visit_all_cookies = [](cef_cookie_manager_t *, cef_cookie_visitor_t *visitor) { return visit(visitor); };
    manager.visit_url_cookies = [](cef_cookie_manager_t *, const cef_string_utf16_t *url, int httpOnly, cef_cookie_visitor_t *visitor) {
        check(cookieString(*url) == QLatin1String("https://example.test/"), "cookie URL");
        includeHttpOnly = httpOnly == 1;
        return visit(visitor);
    };
    manager.set_cookie = [](cef_cookie_manager_t *, const cef_string_utf16_t *, const cef_cookie_t *cookie,
                             cef_set_cookie_callback_t *callback) {
        check(cookie->httponly && cookie->secure && cookieString(cookie->name) == QLatin1String("sid"), "cookie attributes lost");
        return enqueue(callback, [callback]() {
            if (completeSet) {
                callback->on_complete(callback, 1);
                callback->on_complete(callback, 1);
            }
        });
    };
    manager.delete_cookies = [](cef_cookie_manager_t *, const cef_string_utf16_t *url,
                                 const cef_string_utf16_t *name, cef_delete_cookies_callback_t *callback) {
        check(!url && !name, "all-cookie deletion became origin-scoped");
        return enqueue(callback, [callback]() {
            const int count = int(stored.size());
            stored.clear();
            callback->on_complete(callback, count);
        });
    };
    manager.flush_store = [](cef_cookie_manager_t *, cef_completion_callback_t *callback) {
        ++flushes;
        return enqueue(callback, [callback]() { callback->on_complete(callback); });
    };

    const QJsonObject get{{"action", "getCookie"}, {"url", "https://example.test/"}};
    request(get);
    check(completions == 0, "read completed before CEF released visitor");
    success();
    check(result.value("value").isNull() && includeHttpOnly, "empty store / HttpOnly enumeration");
    stored = {{"long-path", "one", false}, {"short-path", "two", true}};
    request(get); success();
    check(result.value("value").toString() == QLatin1String("long-path=one; short-path=two"), "CEF cookie order changed");
    request({{"action", "hasCookies"}}); success();
    check(result.value("value").toBool(), "hasCookies");
    request({{"action", "removeSessionCookies"}});
    check(completions == 0, "session deletion reported before visitor completed");
    success();
    check(result.value("value").toBool() && stored.size() == 1 && stored[0].persistent && flushes == 1,
          "session deletion removed persistent cookies or did not flush");
    request({{"action", "removeAllCookies"}}); success();
    check(result.value("value").toBool() && stored.empty(), "all-cookie deletion");
    request({{"action", "removeAllCookies"}}); success();
    check(!result.value("value").toBool(), "empty deletion reported removal");
    request({{"action", "flushCookies"}}); success();
    check(flushes == 2, "flush callback");
    const QJsonObject set{{"action", "setCookie"}, {"url", "https://example.test/"},
                         {"value", "sid=value; Secure; HttpOnly"}};
    request(set); success();
    check(result.value("value").toBool(), "set cookie");
    completeSet = false;
    request(set); success();
    check(!result.value("value").toBool(), "discarded CEF set callback hung or reported success");
    accepted = false;
    request(get);
    check(completions == 1 && !result.value("ok").toBool(), "rejected visit hung");
    accepted = true;
    version = 125;
    request(get);
    check(completions == 1 && !result.value("ok").toBool() && !pending, "unverified ABI accessed");
    version = 126;
    manager.base.size = sizeof(cef_base_ref_counted_t);
    request(get);
    check(completions == 1 && !result.value("ok").toBool() && managerRefs == 0, "short ABI or reference leak");
    manager.base.size = sizeof(manager);
    managerReady = false;
    completions = 0;
    requestGlobalCefCookiesAfterStartup(get, [](const QJsonObject &reply) {
        ++completions;
        result = reply;
    });
    check(completions == 0 && !cookieStartupGate().queue.empty(), "startup request did not wait for CEF");
    cookieStartupGate().queue.front().deadline = cookieStartupGate().clock.elapsed();
    drainCookieStartupQueue();
    check(completions == 1 && !result.value("ok").toBool(), "startup timeout did not fail");
    managerReady = false;
    completions = 0;
    requestGlobalCefCookiesAfterStartup(get, [](const QJsonObject &reply) {
        ++completions;
        result = reply;
    });
    QTimer::singleShot(0, []() { managerReady = true; });
    QEventLoop loop;
    QTimer::singleShot(kCookieStartupPollMs + 50, &loop, SLOT(quit()));
    loop.exec();
    check(completions == 0 && bool(pending), "startup request was not dispatched when CEF became ready");
    success();
    auto afterStartup = [](const QJsonObject &value) {
        completions = 0;
        result = QJsonObject();
        requestGlobalCefCookiesAfterStartup(value, [](const QJsonObject &reply) { ++completions; result = reply; });
    };
    auto wait = [](int ms) {
        QEventLoop retryLoop;
        QTimer::singleShot(ms, &retryLoop, SLOT(quit()));
        retryLoop.exec();
    };
    completeSet = true;
    accepted = false;
    afterStartup(set);
    check(completions == 0 && !pending && managerRefs == 0, "write refused before CEF context was reported instead of retried");
    accepted = true;
    wait(kCookieStartupPollMs + 50);
    check(completions == 0 && bool(pending), "refused write was not retried");
    success();
    check(result.value("value").toBool() && !result.contains(QLatin1String(kCefNotAccepted)), "retried write result");
    completeSet = false;
    afterStartup(set);
    success();
    check(!result.value("value").toBool(), "cookie rejected by CEF rules was retried");
    completeSet = true;
    accepted = false;
    afterStartup(get);
    wait(kCookieStartupWaitMs + 2 * kCookieStartupPollMs);
    check(completions == 1 && !result.value("ok").toBool() && !result.contains(QLatin1String(kCefNotAccepted)),
          "permanently refused request did not fail at the startup deadline");
    accepted = true;
    qInfo("CEF cookie store: async lifetime, empty store, HttpOnly, ordering, deletion, flush, ABI, startup and refusal-retry guards OK");
    return 0;
}
