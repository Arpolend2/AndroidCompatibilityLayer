#include "cef_cookie_store.h"

#include "native_webview_cookie.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <string>

/*
 * CEF 126 C API ABI declarations, derived from cef_cookie_capi.h,
 * cef_base_capi.h, cef_types.h and cef_string.h.
 *
 * Copyright (c) 2014, 2024 Marshall A. Greenblatt. All rights reserved.
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *    * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *    * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *    * Neither the name of Google Inc. nor the name Chromium Embedded
 * Framework nor the names of its contributors may be used to endorse
 * or promote products derived from this software without specific prior
 * written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

namespace cef126 {

// Minimal CEF 126 C API declarations. The SDK ships libcef but omits these headers.
struct cef_string_utf16_t
{
    char16_t *str;
    size_t length;
    void (*dtor)(char16_t *);
};

struct cef_basetime_t
{
    int64_t val;
};

struct cef_cookie_t
{
    cef_string_utf16_t name;
    cef_string_utf16_t value;
    cef_string_utf16_t domain;
    cef_string_utf16_t path;
    int secure;
    int httponly;
    cef_basetime_t creation;
    cef_basetime_t last_access;
    int has_expires;
    cef_basetime_t expires;
    int same_site;
    int priority;
};

struct cef_base_ref_counted_t
{
    size_t size;
    void (*add_ref)(cef_base_ref_counted_t *);
    int (*release)(cef_base_ref_counted_t *);
    int (*has_one_ref)(cef_base_ref_counted_t *);
    int (*has_at_least_one_ref)(cef_base_ref_counted_t *);
};

struct cef_set_cookie_callback_t
{
    cef_base_ref_counted_t base;
    void (*on_complete)(cef_set_cookie_callback_t *, int);
};

struct cef_completion_callback_t
{
    cef_base_ref_counted_t base;
    void (*on_complete)(cef_completion_callback_t *);
};

struct cef_delete_cookies_callback_t
{
    cef_base_ref_counted_t base;
    void (*on_complete)(cef_delete_cookies_callback_t *, int);
};

struct cef_cookie_visitor_t
{
    cef_base_ref_counted_t base;
    int (*visit)(cef_cookie_visitor_t *, const cef_cookie_t *, int, int, int *);
};

struct cef_cookie_manager_t
{
    cef_base_ref_counted_t base;
    int (*visit_all_cookies)(cef_cookie_manager_t *, cef_cookie_visitor_t *);
    int (*visit_url_cookies)(cef_cookie_manager_t *, const cef_string_utf16_t *, int, cef_cookie_visitor_t *);
    int (*set_cookie)(cef_cookie_manager_t *, const cef_string_utf16_t *,
                      const cef_cookie_t *, cef_set_cookie_callback_t *);
    int (*delete_cookies)(cef_cookie_manager_t *, const cef_string_utf16_t *,
                          const cef_string_utf16_t *, cef_delete_cookies_callback_t *);
    int (*flush_store)(cef_cookie_manager_t *, cef_completion_callback_t *);
};

static_assert(offsetof(cef_cookie_manager_t, set_cookie)
        == sizeof(cef_base_ref_counted_t) + 2 * sizeof(void *),
        "Unexpected CEF cookie manager layout");
static_assert(offsetof(cef_cookie_t, priority)
        == offsetof(cef_cookie_t, same_site) + sizeof(int),
        "Unexpected CEF cookie layout");
// Offsets read by the aarch64 set_cookie wrapper of Aurora's libcef 126.0.0 (Chromium 6478).
static_assert(sizeof(void *) != 8 || (sizeof(cef_cookie_manager_t) == 80
        && offsetof(cef_cookie_t, secure) == 96 && offsetof(cef_cookie_t, creation) == 104
        && offsetof(cef_cookie_t, has_expires) == 120 && offsetof(cef_cookie_t, expires) == 128
        && offsetof(cef_cookie_t, same_site) == 136 && sizeof(cef_cookie_t) == 144),
        "CEF cookie ABI differs from Aurora libcef");

}

extern "C" int cef_version_info(int entry);
extern "C" cef126::cef_cookie_manager_t *cef_cookie_manager_get_global_manager(void *callback);

namespace {

using cef126::cef_base_ref_counted_t;
using cef126::cef_cookie_manager_t;
using cef126::cef_cookie_t;
using cef126::cef_set_cookie_callback_t;
using cef126::cef_string_utf16_t;

class Utf16String
{
public:
    explicit Utf16String(const QString &value)
        : m_value(reinterpret_cast<const char16_t *>(value.utf16()),
                  static_cast<size_t>(value.size()))
    {
    }

    cef_string_utf16_t apiString()
    {
        return {m_value.empty() ? nullptr : const_cast<char16_t *>(m_value.data()),
                m_value.size(), nullptr};
    }

private:
    std::u16string m_value;
};

class SetCookieCallback
{
public:
    explicit SetCookieCallback(std::function<void(bool)> completion)
        : m_completion(completion)
    {
        m_handle.owner = this;
        m_handle.api.base.size = sizeof(m_handle.api);
        m_handle.api.base.add_ref = addRef;
        m_handle.api.base.release = release;
        m_handle.api.base.has_one_ref = hasOneRef;
        m_handle.api.base.has_at_least_one_ref = hasAtLeastOneRef;
        m_handle.api.on_complete = onComplete;
    }

    ~SetCookieCallback() { complete(false); }
    cef_set_cookie_callback_t *api() { return &m_handle.api; }
    // libcef's CToCpp::Wrap() adopts a reference that the caller must add before passing the struct.
    cef_set_cookie_callback_t *transferToCef()
    {
        addRef(&m_handle.api.base);
        return &m_handle.api;
    }

    static void addRef(cef_base_ref_counted_t *base)
    {
        fromBase(base)->m_refs.fetch_add(1, std::memory_order_relaxed);
    }

    static int release(cef_base_ref_counted_t *base)
    {
        SetCookieCallback *self = fromBase(base);
        const int remaining = self->m_refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (!remaining) delete self;
        return remaining == 0;
    }

    static int hasOneRef(cef_base_ref_counted_t *base)
    {
        return fromBase(base)->m_refs.load(std::memory_order_acquire) == 1;
    }

    static int hasAtLeastOneRef(cef_base_ref_counted_t *base)
    {
        return fromBase(base)->m_refs.load(std::memory_order_acquire) > 0;
    }

    static void onComplete(cef_set_cookie_callback_t *api, int success)
    {
        fromApi(api)->complete(success != 0);
    }

    void complete(bool success)
    {
        if (m_completed.exchange(true, std::memory_order_acq_rel)) return;
        if (m_completion) m_completion(success);
    }
    void discard() { m_completed.store(true, std::memory_order_release); }

private:
    static SetCookieCallback *fromBase(cef_base_ref_counted_t *base)
    {
        return reinterpret_cast<Handle *>(base)->owner;
    }

    static SetCookieCallback *fromApi(cef_set_cookie_callback_t *api)
    {
        return reinterpret_cast<Handle *>(api)->owner;
    }

    struct Handle {
        cef_set_cookie_callback_t api{};
        SetCookieCallback *owner;
    } m_handle;
    std::atomic<int> m_refs{1};
    std::atomic<bool> m_completed{false};
    std::function<void(bool)> m_completion;
};

// Aurora ships CEF 126.0.0 (commit 3157) for Chromium 126.0.6478; the patch number is not an ABI marker.
bool compatibleCefVersion()
{
    const bool compatible = cef_version_info(0) == 126 && cef_version_info(1) == 0
            && cef_version_info(4) == 126 && cef_version_info(6) == 6478;
    static std::atomic<bool> reported{false};
    if (!compatible && !reported.exchange(true))
        qWarning("Native WebView: unsupported CEF cookie ABI %d.%d.%d, Chromium %d.%d.%d",
                 cef_version_info(0), cef_version_info(1), cef_version_info(2),
                 cef_version_info(4), cef_version_info(5), cef_version_info(6));
    return compatible;
}

QJsonObject cookieResult(bool ok, const QJsonValue &value = QJsonValue())
{
    return {{QStringLiteral("ok"), ok}, {QStringLiteral("value"), value}};
}

const char kCefNotAccepted[] = "cefNotAccepted";

// CEF exposes its global manager before the browser context exists and then refuses calls with 0.
QJsonObject cefNotAcceptedResult()
{
    QJsonObject result = cookieResult(false);
    result.insert(QLatin1String(kCefNotAccepted), true);
    return result;
}

template<class Api> class ProfileCallback
{
    struct Handle {
        Api api{};
        ProfileCallback *owner;
    } m_handle;
    std::atomic<int> m_refs{1};
    std::atomic<bool> m_finished{false};
    std::function<void(const QJsonObject &)> m_completion;

public:
    QJsonObject result = cookieResult(false);
    QString action;
    QStringList pairs;

    explicit ProfileCallback(const std::function<void(const QJsonObject &)> &completion)
        : m_completion(completion)
    {
        m_handle.owner = this;
        m_handle.api.base.size = sizeof(Api);
        m_handle.api.base.add_ref = [](cef_base_ref_counted_t *base) {
            fromBase(base)->m_refs.fetch_add(1, std::memory_order_relaxed);
        };
        m_handle.api.base.release = [](cef_base_ref_counted_t *base) {
            ProfileCallback *self = fromBase(base);
            if (self->m_refs.fetch_sub(1, std::memory_order_acq_rel) != 1) return 0;
            delete self;
            return 1;
        };
        m_handle.api.base.has_one_ref = [](cef_base_ref_counted_t *base) {
            return int(fromBase(base)->m_refs.load(std::memory_order_acquire) == 1);
        };
        m_handle.api.base.has_at_least_one_ref = [](cef_base_ref_counted_t *base) {
            return int(fromBase(base)->m_refs.load(std::memory_order_acquire) > 0);
        };
    }

    // CEF releases the visitor even for an empty store, where visit() is never called.
    ~ProfileCallback() { finish(result); }
    Api *api() { return &m_handle.api; }
    // libcef's CToCpp::Wrap() adopts a reference that the caller must add before passing the struct.
    Api *transferToCef()
    {
        m_handle.api.base.add_ref(&m_handle.api.base);
        return &m_handle.api;
    }
    static ProfileCallback *from(Api *api) { return reinterpret_cast<Handle *>(api)->owner; }
    static ProfileCallback *fromBase(cef_base_ref_counted_t *base) {
        return reinterpret_cast<Handle *>(base)->owner;
    }
    void finish(const QJsonObject &value) {
        if (m_finished.exchange(true, std::memory_order_acq_rel)) return;
        m_completion(value);
    }
    void release() { m_handle.api.base.release(&m_handle.api.base); }
};

QString cookieString(const cef_string_utf16_t &value)
{
    return QString::fromUtf16(reinterpret_cast<const ushort *>(value.str), int(value.length));
}

int64_t toCefTime(const QDateTime &dateTime)
{
    const int64_t unixMilliseconds = dateTime.toMSecsSinceEpoch();
    const int64_t cefEpochOffset = 11644473600000LL;
    if (unixMilliseconds > std::numeric_limits<int64_t>::max() / 1000 - cefEpochOffset)
        return std::numeric_limits<int64_t>::max();
    return (unixMilliseconds + cefEpochOffset) * 1000;
}

}

namespace {

// With notAccepted set, a refused or unavailable store reports through it instead of completion.
bool setGlobalCefCookieImpl(const QString &url, const QString &setCookie,
                            const std::function<void(bool)> &completion, bool *notAccepted)
{
    NativeWebViewCookie parsed;
    if (!parseNativeWebViewCookie(url, setCookie, &parsed) || !compatibleCefVersion()) {
        if (completion) completion(false);
        qWarning("Native WebView cookie write rejected");
        return false;
    }

    cef_cookie_manager_t *manager = cef_cookie_manager_get_global_manager(nullptr);
    const size_t requiredSize = offsetof(cef_cookie_manager_t, set_cookie)
            + sizeof(manager->set_cookie);
    if (!manager || manager->base.size < requiredSize || !manager->set_cookie
            || !manager->base.release) {
        if (manager && manager->base.release) manager->base.release(&manager->base);
        if (notAccepted) {
            *notAccepted = true;
            return false;
        }
        if (completion) completion(false);
        qWarning("Native WebView cookie store unavailable");
        return false;
    }

    Utf16String cefUrl(url);
    const cef_string_utf16_t cefUrlValue = cefUrl.apiString();
    Utf16String name(parsed.name);
    Utf16String value(parsed.value);
    Utf16String domain(parsed.domain);
    Utf16String path(parsed.path);
    cef_cookie_t cookie{};
    cookie.name = name.apiString();
    cookie.value = value.apiString();
    cookie.domain = domain.apiString();
    cookie.path = path.apiString();
    cookie.secure = parsed.secure;
    cookie.httponly = parsed.httpOnly;
    cookie.has_expires = parsed.hasExpires;
    if (parsed.hasExpires) cookie.expires.val = toCefTime(parsed.expires);
    cookie.same_site = parsed.sameSite;
    cookie.priority = parsed.priority;

    SetCookieCallback *callback = new SetCookieCallback(completion);
    const int accepted = manager->set_cookie(manager, &cefUrlValue, &cookie, callback->transferToCef());
    manager->base.release(&manager->base);
    if (!accepted && notAccepted) {
        *notAccepted = true;
        callback->discard();
    } else if (!accepted) {
        callback->complete(false);
    }
    SetCookieCallback::release(&callback->api()->base);
    return accepted != 0;
}

}

bool setGlobalCefCookie(const QString &url, const QString &setCookie,
                        const std::function<void(bool)> &completion)
{
    return setGlobalCefCookieImpl(url, setCookie, completion, nullptr);
}

void requestGlobalCefCookies(const QJsonObject &request,
                            const std::function<void(const QJsonObject &)> &completion)
{
    using namespace cef126;
    const QString action = request.value(QStringLiteral("action")).toString();
    if (action == QLatin1String("setCookie")) {
        if (!request.value(QStringLiteral("url")).isString() || !request.value(QStringLiteral("value")).isString()) {
            completion(cookieResult(false));
            return;
        }
        bool notAccepted = false;
        setGlobalCefCookieImpl(request.value(QStringLiteral("url")).toString(),
                               request.value(QStringLiteral("value")).toString(),
                               [completion](bool success) { completion(cookieResult(true, success)); },
                               &notAccepted);
        if (notAccepted) completion(cefNotAcceptedResult());
        return;
    }
    const bool get = action == QLatin1String("getCookie");
    const bool has = action == QLatin1String("hasCookies");
    const bool sessions = action == QLatin1String("removeSessionCookies");
    const bool remove = action == QLatin1String("removeAllCookies");
    const bool flush = action == QLatin1String("flushCookies");
    const QUrl url(request.value(QStringLiteral("url")).toString());
    if ((!get && !has && !sessions && !remove && !flush) || !compatibleCefVersion()
            || (get && (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
                        || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))))) {
        completion(cookieResult(false));
        return;
    }
    cef_cookie_manager_t *manager = cef_cookie_manager_get_global_manager(nullptr);
    if (!manager || manager->base.size < sizeof(cef_cookie_manager_t) || !manager->base.release
            || !manager->visit_url_cookies || !manager->visit_all_cookies
            || !manager->delete_cookies || !manager->flush_store) {
        if (manager && manager->base.release) manager->base.release(&manager->base);
        if (manager) qWarning("Native WebView cookie store unavailable");
        completion(manager ? cookieResult(false) : cefNotAcceptedResult());
        return;
    }
    if (get || has || sessions) {
        typedef ProfileCallback<cef_cookie_visitor_t> Visitor;
        auto finished = [completion, sessions](const QJsonObject &result) {
            if (sessions && result.value(QStringLiteral("ok")).toBool() && result.value(QStringLiteral("value")).toBool()) {
                requestGlobalCefCookies({{QStringLiteral("action"), QStringLiteral("flushCookies")}},
                    [completion, result](const QJsonObject &flushed) {
                        completion(flushed.value(QStringLiteral("ok")).toBool() ? result : flushed);
                    });
            } else completion(result);
        };
        Visitor *visitor = new Visitor(finished);
        visitor->action = action;
        visitor->result = cookieResult(true, get ? QJsonValue() : QJsonValue(false));
        visitor->api()->visit = [](cef_cookie_visitor_t *api, const cef_cookie_t *cookie, int, int, int *erase) {
            Visitor *self = Visitor::from(api);
            *erase = 0;
            if (self->action == QLatin1String("getCookie")) {
                const QString name = cookieString(cookie->name), value = cookieString(cookie->value);
                self->pairs.append(name.isEmpty() ? value : name + QLatin1Char('=') + value);
                self->result = cookieResult(true, self->pairs.join(QStringLiteral("; ")));
            } else if (self->action == QLatin1String("hasCookies")) {
                self->result = cookieResult(true, true);
                return 0;
            } else if (!cookie->has_expires) {
                *erase = 1;
                self->result = cookieResult(true, true);
            }
            return 1;
        };
        Utf16String address(url.toString(QUrl::FullyEncoded));
        const cef_string_utf16_t addressValue = address.apiString();
        const int accepted = get ? manager->visit_url_cookies(manager, &addressValue, 1, visitor->transferToCef())
                                 : manager->visit_all_cookies(manager, visitor->transferToCef());
        manager->base.release(&manager->base);
        if (!accepted) visitor->finish(cefNotAcceptedResult());
        visitor->release();
    } else if (remove) {
        typedef ProfileCallback<cef_delete_cookies_callback_t> Callback;
        Callback *callback = new Callback(completion);
        callback->api()->on_complete = [](cef_delete_cookies_callback_t *api, int count) {
            Callback::from(api)->finish(cookieResult(count >= 0, count > 0));
        };
        const int accepted = manager->delete_cookies(manager, nullptr, nullptr, callback->transferToCef());
        manager->base.release(&manager->base);
        if (!accepted) callback->finish(cefNotAcceptedResult());
        callback->release();
    } else {
        typedef ProfileCallback<cef_completion_callback_t> Callback;
        Callback *callback = new Callback(completion);
        callback->api()->on_complete = [](cef_completion_callback_t *api) {
            Callback::from(api)->finish(cookieResult(true, true));
        };
        const int accepted = manager->flush_store(manager, callback->transferToCef());
        manager->base.release(&manager->base);
        if (!accepted) callback->finish(cefNotAcceptedResult());
        callback->release();
    }
}

namespace {

const int kCookieStartupWaitMs = 4000; // Below the 5 s Android profile-request timeout.
const int kCookieStartupPollMs = 100;
const size_t kCookieStartupQueueLimit = 64;

struct StartupCookieRequest
{
    QJsonObject request;
    std::function<void(const QJsonObject &)> completion;
    qint64 deadline;
};

struct CookieStartupGate
{
    std::deque<StartupCookieRequest> queue;
    QElapsedTimer clock;
    bool ready = false;
    bool pollScheduled = false;
};

CookieStartupGate &cookieStartupGate()
{
    static CookieStartupGate gate;
    return gate;
}

// CEF returns no global manager until its request context is initialized.
bool globalCookieStoreAvailable()
{
    cef_cookie_manager_t *manager = cef_cookie_manager_get_global_manager(nullptr);
    if (!manager) return false;
    if (manager->base.release) manager->base.release(&manager->base);
    return true;
}

void scheduleCookieStartupPoll();

// Retries only CEF's synchronous "not accepted" refusals; rejected cookies and completed operations pass through.
void requestGlobalCefCookiesWithRetry(const QJsonObject &request,
                                      const std::function<void(const QJsonObject &)> &completion,
                                      qint64 deadline, qint64 firstAttempt)
{
    requestGlobalCefCookies(request, [request, completion, deadline, firstAttempt](const QJsonObject &reply) {
        CookieStartupGate &gate = cookieStartupGate();
        const QString action = request.value(QStringLiteral("action")).toString();
        if (!reply.value(QLatin1String(kCefNotAccepted)).toBool()) {
            if (firstAttempt >= 0)
                qInfo("Native WebView: CEF cookie %s accepted after %lld ms retry", qPrintable(action),
                      static_cast<long long>(gate.clock.elapsed() - firstAttempt));
            completion(reply);
            return;
        }
        const qint64 now = gate.clock.elapsed();
        if (now >= deadline) {
            qWarning("Native WebView: CEF cookie store refused %s for %lld ms", qPrintable(action),
                     static_cast<long long>(firstAttempt >= 0 ? now - firstAttempt : 0));
            completion(cookieResult(false));
            return;
        }
        if (firstAttempt < 0)
            qInfo("Native WebView: CEF cookie store not accepting %s yet, retrying", qPrintable(action));
        const qint64 started = firstAttempt >= 0 ? firstAttempt : now;
        QTimer::singleShot(kCookieStartupPollMs, QCoreApplication::instance(),
                           [request, completion, deadline, started]() {
            requestGlobalCefCookiesWithRetry(request, completion, deadline, started);
        });
    });
}

void requestGlobalCefCookiesWithRetry(const QJsonObject &request,
                                      const std::function<void(const QJsonObject &)> &completion,
                                      qint64 deadline)
{
    requestGlobalCefCookiesWithRetry(request, completion, deadline, -1);
}

void drainCookieStartupQueue()
{
    CookieStartupGate &gate = cookieStartupGate();
    if (!gate.ready && globalCookieStoreAvailable()) {
        gate.ready = true;
        qInfo("Native WebView: CEF cookie store ready after %lld ms",
              static_cast<long long>(gate.clock.elapsed()));
    }
    while (!gate.queue.empty()) {
        if (!gate.ready && gate.queue.front().deadline > gate.clock.elapsed()) break;
        StartupCookieRequest pending = std::move(gate.queue.front());
        gate.queue.pop_front();
        if (gate.ready) {
            requestGlobalCefCookiesWithRetry(pending.request, pending.completion, pending.deadline);
        } else {
            qWarning("Native WebView: CEF cookie store not ready after %d ms", kCookieStartupWaitMs);
            pending.completion(cookieResult(false));
        }
    }
    if (!gate.queue.empty()) scheduleCookieStartupPoll();
}

void scheduleCookieStartupPoll()
{
    CookieStartupGate &gate = cookieStartupGate();
    if (gate.pollScheduled) return;
    gate.pollScheduled = true;
    QTimer::singleShot(kCookieStartupPollMs, QCoreApplication::instance(), []() {
        cookieStartupGate().pollScheduled = false;
        drainCookieStartupQueue();
    });
}

}

void requestGlobalCefCookiesAfterStartup(const QJsonObject &request,
                                        const std::function<void(const QJsonObject &)> &completion)
{
    CookieStartupGate &gate = cookieStartupGate();
    if (!gate.clock.isValid()) gate.clock.start();
    if (!compatibleCefVersion()) {
        requestGlobalCefCookies(request, completion);
        return;
    }
    if (gate.queue.empty() && (gate.ready || (gate.ready = globalCookieStoreAvailable()))) {
        requestGlobalCefCookiesWithRetry(request, completion, gate.clock.elapsed() + kCookieStartupWaitMs);
        return;
    }
    if (gate.queue.size() >= kCookieStartupQueueLimit) {
        qWarning("Native WebView: CEF cookie startup queue full");
        completion(cookieResult(false));
        return;
    }
    if (gate.queue.empty()) {
        qInfo("Native WebView: waiting for CEF cookie store");
    }
    gate.queue.push_back({request, completion, gate.clock.elapsed() + kCookieStartupWaitMs});
    if (!gate.ready) scheduleCookieStartupPoll();
}
