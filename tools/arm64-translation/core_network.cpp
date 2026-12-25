#include "core_bridge.h"
#include "host/mg_host.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <future>

namespace megler::arm64 {
namespace {

struct ResolveResult {
    int status = MG_EAI_FAIL, count = 0;
    std::unique_ptr<mg_sockaddr, decltype(&std::free)> addresses{nullptr, std::free};
    std::unique_ptr<char, decltype(&std::free)> canonical{nullptr, std::free};
};

} // namespace

void CoreBridge::bindNetwork(GuestImports& imports) {
    static_assert(sizeof(mg_sockaddr) == 32);
    const auto integer = [](Address value) { return static_cast<std::int32_t>(value); };
    const auto result = [](int value) { return static_cast<std::uint32_t>(value); };
    const auto socket = [this](Address handle) {
        const auto found = state.sockets.find(handle);
        if (found == state.sockets.end())
            throw std::runtime_error("invalid translated socket handle");
        return found->second.get();
    };
    const auto keep = [this](mg_sock* opened) -> Address {
        if (!opened) return 0;
        const auto handle = state.next_handle++;
        state.sockets.emplace(handle, std::shared_ptr<mg_sock>(opened, mg_sock_close));
        return handle;
    };
    const auto address = [this](Address guest) {
        return guest ? reinterpret_cast<const mg_sockaddr*>(readable(guest, sizeof(mg_sockaddr))) : nullptr;
    };
    const auto output = [this](Address guest) {
        return guest ? reinterpret_cast<mg_sockaddr*>(writable(guest, sizeof(mg_sockaddr))) : nullptr;
    };
    const auto error = [this](Address guest) {
        return guest ? reinterpret_cast<int*>(writable(guest, sizeof(int))) : nullptr;
    };
    const auto buffer = [this](Address guest, u32 size) {
        return size ? writable(guest, size) : nullptr;
    };

    // Socket waiters recheck readiness from the guest scheduler. Host callbacks never enter guest code.
    imports.bind("mg_sock_set_notify", [](const auto&) { return 0; });
    imports.bind("mg_sock_open", [=](const auto& a) {
        return keep(mg_sock_open(integer(a[0]), integer(a[1]), integer(a[2]), error(a[3])));
    });
    imports.bind("mg_sock_close", [this](const auto& a) {
        state.sockets.erase(a[0]);
        return 0;
    });
    imports.bind("mg_sock_bind", [=](const auto& a) {
        return mg_sock_bind(socket(a[0]), address(a[1]), error(a[2]));
    });
    imports.bind("mg_sock_listen", [=](const auto& a) {
        return mg_sock_listen(socket(a[0]), integer(a[1]), error(a[2]));
    });
    imports.bind("mg_sock_accept", [=](const auto& a) {
        return keep(mg_sock_accept(socket(a[0]), output(a[1]), error(a[2])));
    });
    imports.bind("mg_sock_connect", [=](const auto& a) {
        return mg_sock_connect(socket(a[0]), address(a[1]), error(a[2]));
    });
    imports.bind("mg_sock_send", [=, this](const auto& a) {
        const auto size = static_cast<u32>(a[2]);
        return result(mg_sock_send(socket(a[0]), size ? readable(a[1], size) : nullptr,
                                   size, integer(a[3]), address(a[4]), error(a[5])));
    });
    imports.bind("mg_sock_recv", [=](const auto& a) {
        const auto size = static_cast<u32>(a[2]);
        return result(mg_sock_recv(socket(a[0]), buffer(a[1], size), size, integer(a[3]),
                                   output(a[4]), error(a[5]), error(a[6])));
    });
    imports.bind("mg_sock_shutdown", [=](const auto& a) {
        return mg_sock_shutdown(socket(a[0]), integer(a[1]), error(a[2]));
    });
    imports.bind("mg_sock_name", [=](const auto& a) {
        return mg_sock_name(socket(a[0]), a[1] != 0, output(a[2]), error(a[3]));
    });
    imports.bind("mg_sock_ready", [=](const auto& a) { return result(mg_sock_ready(socket(a[0]))); });
    imports.bind("mg_sock_error", [=](const auto& a) { return result(mg_sock_error(socket(a[0]))); });
    imports.bind("mg_sock_pending", [=](const auto& a) { return result(mg_sock_pending(socket(a[0]))); });
    imports.bind("mg_sock_at_mark", [=](const auto& a) { return mg_sock_at_mark(socket(a[0])); });
    imports.bind("mg_sock_set", [=](const auto& a) {
        return mg_sock_set(socket(a[0]), integer(a[1]), integer(a[2]), error(a[3]));
    });
    imports.bind("mg_sock_get", [=](const auto& a) {
        return mg_sock_get(socket(a[0]), integer(a[1]), error(a[2]), error(a[3]));
    });
    imports.bind("mg_sock_multicast", [=](const auto& a) {
        return mg_sock_multicast(socket(a[0]), a[1] != 0, address(a[2]), address(a[3]),
                                 static_cast<u32>(a[4]), error(a[5]));
    });

    imports.bind("mg_net_interfaces", [=, this](const auto& a) {
        const int max = integer(a[1]);
        auto* interfaces = max > 0 ? reinterpret_cast<mg_netif*>(writable(a[0], sizeof(mg_netif) * max)) : nullptr;
        return result(mg_net_interfaces(interfaces, max));
    });
    imports.bind("mg_net_dns_servers", [=, this](const auto& a) {
        const int max = integer(a[1]);
        if (max <= 0) return 0;
        auto* servers = reinterpret_cast<char (*)[48]>(writable(a[0], 48ull * max));
        return mg_net_dns_servers(servers, max);
    });

    // DNS can block on Windows. Only the result is applied on the scheduler, with the caller's memory in scope.
    imports.bind("mg_net_resolve", [=, this](const auto& a) -> Address {
        auto* addresses = reinterpret_cast<Address*>(writable(a[3], sizeof(Address)));
        auto* count = error(a[4]);
        auto* canonical = a[5] ? reinterpret_cast<Address*>(writable(a[5], sizeof(Address))) : nullptr;
        *addresses = 0;
        *count = 0;
        if (canonical) *canonical = 0;
        const auto resolve = [name = readString(a[0], 1024), family = integer(a[1]), flags = integer(a[2]), want_name = a[5] != 0] {
            ResolveResult found;
            mg_sockaddr* addresses = nullptr;
            char* canonical = nullptr;
            found.status = mg_net_resolve(name.c_str(), family, flags, &addresses, &found.count, want_name ? &canonical : nullptr);
            found.addresses.reset(addresses);
            found.canonical.reset(canonical);
            return found;
        };
        const auto finish = [this, a](const ResolveResult& found) {
            if (found.status == MG_EAI_OK) {
                const auto size = sizeof(mg_sockaddr) * found.count;
                const auto list = allocate(size, false);
                std::memcpy(writable(list, size), found.addresses.get(), size);
                memory.write(a[3], list);
                memory.write(a[4], found.count);
                if (found.canonical)
                    memory.write(a[5], copyControlText(found.canonical.get()));
            }
            return static_cast<Address>(found.status);
        };
        if (!await_host) return finish(resolve());
        auto job = std::make_shared<std::future<ResolveResult>>(std::async(std::launch::async, resolve));
        await_host([job, finish]() -> std::optional<Address> {
            if (job->wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return std::nullopt;
            return finish(job->get());
        });
        return MG_EAI_AGAIN;
    });
    imports.bind("mg_net_name_of", [=, this](const auto& a) -> Address {
        const auto resolve = [value = *address(a[0])] {
            std::pair<int, std::array<char, 1025>> found{};
            found.first = mg_net_name_of(&value, found.second.data(), found.second.size());
            return found;
        };
        const auto finish = [this, a](const auto& found) {
            if (found.first == MG_EAI_OK && a[2]) {
                const auto size = std::min<std::size_t>(std::strlen(found.second.data()), a[2] - 1);
                auto* target = writable(a[1], size + 1);
                std::memcpy(target, found.second.data(), size);
                target[size] = std::byte{};
            }
            return static_cast<Address>(found.first);
        };
        if (!await_host) return finish(resolve());
        auto job = std::make_shared<std::future<decltype(resolve())>>(std::async(std::launch::async, resolve));
        await_host([job, finish]() -> std::optional<Address> {
            if (job->wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return std::nullopt;
            return finish(job->get());
        });
        return MG_EAI_AGAIN;
    });
}

} // namespace megler::arm64

