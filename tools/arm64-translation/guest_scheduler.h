#pragma once

#include "core_bridge.h"
#include "guest_cpu.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <list>
#include <map>
#include <memory>
#include <thread>

namespace megler::arm64 {

class GuestScheduler {
public:
    GuestScheduler(GuestMemory& address_space, GuestImports& host_imports, CoreBridge& host_bridge)
        : memory(address_space), imports(host_imports), bridge(host_bridge) {
        bridge.setHostAwait([this](CoreBridge::HostCompletion complete) {
            auto& thread = running();
            thread.host_completion = std::move(complete);
            thread.host_poll = Clock::time_point::min();
            thread.cpu->yield();
        });
        imports.bind("mg_thread_start", [this](const auto& a) { return start(a); });
        // Host TLS keeps its per-thread identity. Generated code reads the
        // current value through the shared JIT's stable TPIDR_EL0 pointer.
        imports.bind("mg_guest_tp_set", [this](const auto& a) {
            bridge.currentThreadPointer() = a[0];
            if (active && active->cpu == worker_cpu.get())
                worker_tp = a[0];
            return 0;
        });
        imports.bind("mg_thread_detach", [this](const auto& a) {
            find(a[0]).detached = true;
            return 0;
        });
        imports.bind("mg_thread_current", [this](const auto&) { return active ? active->handle : root_handle; });
        imports.bind("mg_thread_self_id", [this](const auto&) { return active ? active->id : root_id; });
        imports.bind("mg_thread_live_count", [this](const auto&) {
            if (isChildRunning()) return std::ptrdiff_t{1};
            return std::count_if(threads.begin(), threads.end(), [](const Thread& thread) { return !thread.finished; });
        });
        imports.bind("mg_thread_id", [this](const auto& a) { return a[0] == root_handle ? root_id : find(a[0]).id; });
        imports.bind("mg_thread_stack_bounds", [this](const auto& a) {
            const auto& thread = running();
            if (!memory.write(a[0], thread.bottom) || !memory.write(a[1], thread.top))
                throw std::runtime_error("invalid translated stack bounds output");
            return 0;
        });
        // A guest cannot execute concurrently with this host call. Hold its saved state for the collector.
        imports.bind("mg_thread_suspend", [this](const auto& a) {
            auto* thread = lookup(a[0]);
            if (!thread || thread == active || thread->finished || (!thread->cpu && !thread->saved))
                return false;
            const auto registers = thread->saved ? thread->saved->registers() : thread->cpu->registers();
            if (!memory.write(a[1], registers))
                throw std::runtime_error("invalid translated thread context output");
            ++thread->suspend_count;
            return true;
        });
        imports.bind("mg_thread_resume", [this](const auto& a) {
            if (auto* thread = lookup(a[0]); thread && thread->suspend_count)
                --thread->suspend_count;
            return 0;
        });
        // Guest workers share one host thread and receive a time slice each.
        imports.bind("mg_cpu_count", [](const auto&) { return 1; });
        imports.bind("mg_thread_priority", [this](const auto& a) {
            auto* worker = a[0] ? lookup(a[0]) : active;
            if (a[1] && !memory.write(a[1], std::uint32_t{}))
                throw std::runtime_error("invalid priority lift count output");
            return worker && !worker->finished ? worker->priority : 0;
        });
        imports.bind("mg_thread_name_if_live", [this](const auto& a) {
            auto* worker = lookup(a[0]);
            if (!worker || worker->finished || !a[2]) return false;
            const auto n = std::min<std::size_t>(worker->name.size(), a[2] - 1);
            auto* dst = memory.writable(a[1], n + 1);
            if (!dst) return false;
            std::memcpy(dst, worker->name.data(), n);
            dst[n] = std::byte{};
            return true;
        });
        imports.bind("mg_thread_hold", [this](const auto& a) {
            auto* worker = lookup(a[0]);
            if (!worker || worker->finished) return false;
            ++worker->holds;
            return true;
        });
        imports.bind("mg_thread_let_go", [this](const auto& a) {
            if (auto* worker = lookup(a[0]); worker && worker->holds) --worker->holds;
            return 0;
        });
        imports.bind("mg_thread_set_priority", [this](const auto& a) {
            auto* worker = a[0] ? lookup(a[0]) : active;
            if (!worker || worker->finished)
                return false;
            worker->priority = static_cast<std::int32_t>(a[1]);
            return true;
        });
        imports.bind("mg_thread_runs_app_code", [](const auto&) { return 0; });
        imports.bind("mg_thread_yield", [this](const auto&) {
            running().cpu->yield();
            return 0;
        });
        imports.bind("mg_thread_whole_stack", [this](const auto&) {
            const auto& thread = running();
            if (!memory.writable(thread.bottom, thread.top - thread.bottom))
                throw std::runtime_error("translated thread stack is not committed");
            return 0;
        });
        imports.bind("mg_thread_set_end_hook", [this](const auto& a) {
            if (!isChildRunning()) end_hook = a[0];
            return 0;
        });
        imports.bind("mg_thread_exit", [this](const auto&) {
            if (terminateChild(0)) return 0;
            running().finished = true;
            running().cpu->yield();
            return 0;
        });
        imports.bind("mg_sleep_ns", [this](const auto& a) {
            auto& thread = running();
            thread.wake = Clock::now() + std::chrono::nanoseconds(std::min<Address>(a[0], max_wait_ns));
            thread.cpu->yield();
            return 0;
        });
        imports.bind("mg_cond_wait", [this](const auto& a) {
            lockValue(a[1], 1, 0);
            park(WaitKind::condition, a[0], a[1], Clock::time_point::max());
            return 0;
        });
        imports.bind("mg_cond_wait_ns", [this](const auto& a) {
            lockValue(a[1], 1, 0);
            park(WaitKind::condition, a[0], a[1], waitUntil(a[2]));
            return 1;
        });
        imports.bind("mg_cond_signal", [this](const auto& a) {
            signal(WaitKind::condition, a[0], false);
            return 0;
        });
        imports.bind("mg_cond_broadcast", [this](const auto& a) {
            signal(WaitKind::condition, a[0], true);
            return 0;
        });
        imports.bind("mg_futex_wait", [this](const auto& a) {
            const auto current = memory.read<std::int32_t>(a[0]);
            if (!current || (a[0] & (sizeof(std::int32_t) - 1)))
                throw std::runtime_error("invalid translated futex address");
            if (*current == static_cast<std::int32_t>(a[1])) {
                const auto deadline = a[2] ? waitUntil(a[2]) : Clock::time_point::max();
                park(WaitKind::futex, a[0], 0, deadline);
            }
            return 1;
        });
        imports.bind("mg_futex_wake", [this](const auto& a) {
            signal(WaitKind::futex, a[0], (a[1] & 0xff) != 0);
            return 0;
        });
        imports.bind("mg_lock_acquire", [this](const auto& a) {
            if (memory.read<Address>(a[0]) == 0) {
                lockValue(a[0], 0, 1);
            } else {
                auto& thread = running();
                thread.lock = a[0];
                thread.cpu->yield();
            }
            return 0;
        });
        imports.bind("mg_icache_flush", [this](const auto& a) {
            const auto invalidate_directory = [&](const Thread& thread) {
                if (thread.directory_callback)
                    thread.directory_callback->invalidate(a[0], a[1]);
            };
            if (isChildRunning()) {
                active->cpu->invalidate(a[0], a[1]);
                invalidate_directory(*active);
                return 0;
            }
            if (main) {
                main->cpu->invalidate(a[0], a[1]);
                invalidate_directory(*main);
            }
            if (control.cpu) {
                control.cpu->invalidate(a[0], a[1]);
                invalidate_directory(control);
            }
            if (worker_cpu)
                worker_cpu->invalidate(a[0], a[1]);
            for (const auto& thread : threads)
                invalidate_directory(thread);
            return 0;
        });
    }


    GuestDirectoryCallback* directoryCallback() {
        if (!active)
            return nullptr;
        if (!active->directory_callback)
            active->directory_callback = std::make_unique<GuestDirectoryCallback>(
                memory, imports, bridge.currentThreadPointer());
        return active->directory_callback.get();
    }

    bool isChildRunning() const { return active && active->pid != initial_pid; }

    bool terminateChild(int status) {
        if (!isChildRunning()) return false;
        children.at(active->pid).status = status;
        active->cpu->yield();
        return true;
    }

    Address processCall(const HostArguments& args) {
        const auto operation = args[0];
        if (!active)
            return operation == MEGLER_PROCESS_PID ? initial_pid :
                   operation == MEGLER_PROCESS_PPID ? 1 :
                   operation == MEGLER_PROCESS_CHILD_TID ? 0 : negativeError(38);
        switch (operation) {
        case MEGLER_PROCESS_FORK:
            return forkProcess();
        case MEGLER_PROCESS_PID:
            return active->pid;
        case MEGLER_PROCESS_PPID:
            return active->pid == initial_pid ? 1 : children.at(active->pid).parent;
        case MEGLER_PROCESS_WAIT:
            return waitProcess(static_cast<std::int32_t>(args[1]), args[2], static_cast<unsigned>(args[3]));
        case MEGLER_PROCESS_EXIT:
            terminateChild(args[2] ? (static_cast<unsigned>(args[1]) & 127) :
                           (static_cast<unsigned>(args[1]) & 255) << 8);
            return 0;
        case MEGLER_PROCESS_CHILD_TID:
            return isChildRunning() ? active->pid : 0;
        }
        return negativeError(38);
    }

    void terminateProcess() {
        auto& thread = running();
        process_terminated = true;
        thread.cpu->yield();
    }

    void paceAudio(int frames, int rate) {
        auto& thread = running();
        const auto now = Clock::now();
        if (thread.audio_deadline == Clock::time_point{} || now - thread.audio_deadline > std::chrono::milliseconds(50))
            thread.audio_deadline = now;
        thread.audio_deadline += std::chrono::nanoseconds(static_cast<std::int64_t>(frames) * 1000000000 / rate);
        thread.wake = thread.audio_deadline;
        thread.cpu->yield();
    }

    struct ControlCall {
        Address entry = 0;
        HostArguments args{};
        HostVectorArguments vectors{};
        std::string text;
        bool stopping = false;
    };

    Dynarmic::HaltReason run(Guest& guest, Address entry, Address argument, std::chrono::milliseconds timeout,
                             const std::function<bool()>& exited, const std::function<void()>& on_started,
                             const std::function<std::optional<ControlCall>()>& poll_control) {
        Thread root;
        root.id = root_id;
        root.handle = root_handle;
        root.cpu = &guest;
        root.bottom = stack_bottom;
        root.top = stack_top;
        root.name = "host entry";
        main = &root;
        guest.prepare(entry, argument, 0, stack_top);

        const auto startup_deadline = Clock::now() + std::chrono::seconds(30);
        auto deadline = timeout.count() ? Clock::now() + timeout : startup_deadline;
        std::optional<Dynarmic::HaltReason> started;
        auto next_control_poll = Clock::time_point::min();
        bool stopping = false;
        const auto pollPlayer = [&] {
            if (!started || !poll_control || exited())
                return;
            const auto now = Clock::now();
            if (now < next_control_poll)
                return;
            next_control_poll = now + std::chrono::milliseconds(8);
            if (advanceControl(poll_control)) {
                stopping = true;
                deadline = std::min(deadline, Clock::now() + std::chrono::seconds(5));
            }
        };
        std::vector<Thread*> preferred;
        std::size_t preferred_index = 0;
        while (Clock::now() < deadline) {
            if (runnable(root)) {
                const auto halt = resume(root, bridge.thread_pointer);
                if (!yielded(guest, halt)) {
                    if (!guest.normalReturn(halt) || (guest.result & 0xff) == 0) {
                        main = nullptr;
                        return halt;
                    }
                    root.finished = true;
                    started = halt;
                    if (!timeout.count())
                        deadline = Clock::time_point::max();
                    if (!exited() && on_started)
                        on_started();
                }
            }

            pollPlayer();

            // Every worker keeps its regular turn. Interleave an extra display or
            // audio turn after two regular turns so a ready renderer does not wait
            // behind the entire queue. Keep polling controls between turns.
            preferred.clear();
            for (auto& worker : threads)
                if (worker.priority > 0 && !worker.finished)
                    preferred.push_back(&worker);
            std::size_t pending = threads.size();
            unsigned regular_turns = 0;
            for (auto it = threads.begin(); pending != 0 && !process_terminated; ++it, --pending) {
                if (!runnable(*it))
                    continue;
                if (!runWorker(*it))
                    break;
                pollPlayer();
                if (stopping || ++regular_turns < 2)
                    continue;
                regular_turns = 0;
                for (std::size_t i = 0; i < preferred.size() && !process_terminated; ++i) {
                    auto& worker = *preferred[preferred_index % preferred.size()];
                    ++preferred_index;
                    if (worker.priority <= 0 || !runnable(worker))
                        continue;
                    if (runWorker(worker))
                        pollPlayer();
                    break;
                }
            }

            advanceChildren();
            reapDetachedThreads();
            if (started && exited()) {
                main = nullptr;
                return *started;
            }

            auto next = readyAt(root, deadline);
            for (const auto& [pid, child] : children)
                if (!child.status) next = std::min(next, readyAt(child.thread, deadline, child.memory.get()));
            for (const auto& thread : threads)
                next = std::min(next, readyAt(thread, deadline));
            if (started && poll_control)
                next = std::min(next, next_control_poll);
            if (next != Clock::time_point::max())
                std::this_thread::sleep_until(next);
        }
        main = nullptr;
        std::string reason = "ARM64 application did not finish before the launch deadline";
        for (const auto& thread : threads) {
            if (!thread.saved || thread.finished)
                continue;
            const char* state = thread.suspend_count ? "suspended" : thread.lock ? "lock" :
                thread.wait_kind == WaitKind::condition ? "condition" : thread.wait_kind == WaitKind::futex ? "futex" :
                Clock::now() < thread.wake ? "sleep" : "runnable";
            char details[64];
            std::snprintf(details, sizeof(details), " (%s at 0x%llx)", state,
                          static_cast<unsigned long long>(thread.saved->pc));
            reason += "\n" + thread.name + details;
        }
        throw std::runtime_error(reason);
    }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr Address max_wait_ns = 10000000000ULL;
    static constexpr Address root_handle = 0x71000000;
    static constexpr unsigned root_id = 1, initial_pid = 4242;

    enum class WaitKind { none, condition, futex };

    struct ChildWait {
        std::int32_t target;
        Address status;
    };

    struct Thread {
        std::unique_ptr<Guest> owned;
        std::unique_ptr<GuestDirectoryCallback> directory_callback;
        Guest* cpu = nullptr;
        std::optional<Guest::Context> saved;
        std::string name;
        Address handle = 0;
        unsigned id = 0, suspend_count = 0, holds = 0, pid = initial_pid;
        int priority = 0;
        std::optional<ChildWait> child_wait;
        Address entry = 0, arg = 0, bottom = 0, top = 0, tp = 0;
        CoreBridge::HostCompletion host_completion;
        Clock::time_point host_poll{};
        WaitKind wait_kind = WaitKind::none;
        Address waiting_on = 0, lock = 0;
        Clock::time_point wait_until{}, wake{}, audio_deadline{};
        bool finished = false, detached = false, ending = false;

        void setReturnValue(Address value) {
            if (cpu)
                cpu->setReturnValue(value);
            else
                saved->general.front() = value;
        }
    };

    struct Child {
        Thread thread;
        std::unique_ptr<GuestMemory> memory;
        CoreBridge::ProcessState bridge_state;
        unsigned parent = initial_pid;
        std::optional<int> status;
    };

    // A tick limit cannot account for time spent compiling a new block or in
    // a host call. Request a yield at Dynarmic's next safe dispatch point.
    class TurnTimer {
    public:
        TurnTimer() : worker([this] { watch(); }) {}
        ~TurnTimer() {
            {
                std::lock_guard lock(mutex);
                stopping = true;
            }
            changed.notify_one();
            worker.join();
        }

        Dynarmic::HaltReason run(Guest& guest, std::uint64_t ticks) {
            {
                std::lock_guard lock(mutex);
                armed = &guest;
                deadline = Clock::now() + std::chrono::milliseconds(16);
                if (waiting)
                    changed.notify_one();
            }
            struct StopTurn {
                TurnTimer& timer;
                Guest& guest;
                ~StopTurn() { timer.disarm(guest); }
            } stop{*this, guest};
            return guest.resume(ticks);
        }

    private:
        std::mutex mutex;
        std::condition_variable changed;
        Guest* armed = nullptr;
        Clock::time_point deadline{};
        bool stopping = false, waiting = false;
        std::thread worker;

        void disarm(Guest& guest) {
            std::lock_guard lock(mutex);
            // The timer might have fired as Dynarmic was returning. Remove
            // that request before this CPU can start another turn.
            if (!armed)
                guest.clearTurnInterrupt();
            armed = nullptr;
        }

        void watch() {
            std::unique_lock lock(mutex);
            while (!stopping) {
                if (!armed) {
                    waiting = true;
                    changed.wait(lock, [this] { return stopping || armed; });
                    waiting = false;
                    continue;
                }
                const auto until = deadline;
                changed.wait_until(lock, until, [this] { return stopping; });
                if (!stopping && armed && Clock::now() >= deadline) {
                    armed->interruptTurn();
                    armed = nullptr;
                }
            }
        }
    };

    TurnTimer turn_timer;
    Address worker_tp = 0;
    Guest::Context initial_worker_context{};
    std::unique_ptr<Guest> worker_cpu;
    GuestMemory& memory;
    GuestImports& imports;
    CoreBridge& bridge;
    std::list<Thread> threads;
    std::map<unsigned, Child> children;
    unsigned next_pid = initial_pid + 1;
    Thread* main = nullptr;
    Thread* active = nullptr;
    Address next_stack = guest_worker_stacks_start;
    Address end_hook = 0;
    Thread control;
    Address control_text = 0;
    unsigned next_id = root_id + 2;
    bool process_terminated = false;

    static bool yielded(const Guest& cpu, Dynarmic::HaltReason halt) {
        return halt == Dynarmic::HaltReason::UserDefined3 || cpu.timesliceEnded(halt);
    }

    // The workers execute one at a time in the same address space. Reuse their
    // translated blocks and keep each worker's architectural state separately.
    // A forked process uses its own JIT because its memory can diverge.
    bool runWorker(Thread& thread) {
        worker_tp = thread.tp;
        if (!worker_cpu) {
            worker_cpu = std::make_unique<Guest>(memory, &imports, &worker_tp);
            initial_worker_context = worker_cpu->saveContext();
        }
        auto& cpu = *worker_cpu;
        cpu.restoreContext(thread.saved ? *thread.saved : initial_worker_context);
        if (!thread.saved)
            cpu.prepare(thread.entry, thread.arg, 0, thread.top);
        thread.cpu = &cpu;
        struct ReleaseCpu {
            Thread& thread;
            ~ReleaseCpu() { thread.cpu = nullptr; }
        } release{thread};
        const auto halt = resume(thread, thread.tp);
        if (process_terminated)
            return false;
        if (thread.finished || thread.cpu->normalReturn(halt)) {
            // Run the VM hook and TLS destructors as the exiting worker, before releasing its TLS.
            if (end_hook && !thread.ending) {
                thread.finished = false;
                thread.cpu->prepare(end_hook, 0, 0, thread.top);
            } else if (const auto cleanup = bridge.takeThreadCleanup(thread.tp)) {
                thread.finished = false;
                thread.cpu->prepare(cleanup->first, cleanup->second, 0, thread.top);
            } else {
                thread.finished = true;
            }
            thread.ending = true;
            thread.wake = {};
        } else if (!yielded(*thread.cpu, halt)) {
            throw std::runtime_error(thread.name + ": " + thread.cpu->describeFailure(halt));
        }
        if (!thread.finished)
            thread.saved = cpu.saveContext();
        else
            thread.saved.reset();
        return true;
    }

    bool advanceControl(const std::function<std::optional<ControlCall>()>& poll) {
        bool stopping = false;
        if (!control.cpu || control.finished) {
            auto call = poll();
            if (!call)
                return false;
            if (!control.cpu) {
                control.id = root_id + 1;
                control.handle = root_handle + control.id;
                control.name = "player controls";
                control.bottom = 0x20000;
                control.top = 0x30000;
                memory.map(control.bottom, control.top - control.bottom, PF_R | PF_W);
                control.owned = std::make_unique<Guest>(memory, &imports, &control.tp);
                control.cpu = control.owned.get();
            }
            if (!call->text.empty()) {
                control_text = bridge.copyControlText(call->text);
                call->args[0] = control_text;
            }
            control.cpu->prepare(call->entry, call->args, call->vectors, control.top);
            control.finished = false;
            control.wake = {};
            stopping = call->stopping;
        }
        if (runnable(control)) {
            const auto halt = resume(control, control.tp);
            if (control.cpu->normalReturn(halt)) {
                bridge.releaseControlText(control_text);
                control_text = 0;
                control.finished = true;
            } else if (!yielded(*control.cpu, halt)) {
                throw std::runtime_error(control.name + ": " + control.cpu->describeFailure(halt));
            }
        }
        return stopping;
    }

    static Address negativeError(unsigned error) { return Address{0} - error; }

    Address forkProcess() {
        constexpr std::size_t max_children = 16;
        if (children.size() >= max_children)
            return negativeError(11); // EAGAIN
        auto allocated = memory.mappedBytes();
        for (const auto& [pid, child] : children)
            if (child.memory) allocated += child.memory->mappedBytes();
        if (allocated >= GuestMemory::max_mapped_bytes)
            return negativeError(12); // ENOMEM
        auto snapshot = memory.snapshotPrivate(GuestMemory::max_mapped_bytes - allocated);
        if (!snapshot)
            return negativeError(12);
        const auto pid = next_pid++;
        try {
            auto& child = children.try_emplace(pid).first->second;
            child.memory = std::move(snapshot);
            child.parent = active->pid;
            child.thread.pid = pid;
            child.thread.id = next_id++;
            child.thread.handle = root_handle + child.thread.id;
            child.thread.bottom = active->bottom;
            child.thread.top = active->top;
            child.thread.name = "fork child";
            child.bridge_state = bridge.forkState(bridge.currentThreadPointer(), child.thread.tp);
            // Host imports use the bridge's stable memory reference. The scheduler swaps
            // in the child's mappings and host state for each child timeslice.
            child.thread.owned = std::make_unique<Guest>(memory, &imports, &child.thread.tp);
            child.thread.cpu = child.thread.owned.get();
            child.thread.cpu->prepareForkChild(*active->cpu);
            return pid;
        } catch (const std::bad_alloc&) {
            children.erase(pid);
            return negativeError(12);
        }
    }

    bool matchesChild(unsigned pid, const Child& child, unsigned caller, std::int32_t target) const {
        return child.parent == caller && (target == -1 || static_cast<unsigned>(target) == pid);
    }

    bool childWaitReady(unsigned caller, std::int32_t target) const {
        bool exists = false;
        for (const auto& [pid, child] : children) {
            if (!matchesChild(pid, child, caller, target)) continue;
            if (child.status) return true;
            exists = true;
        }
        return !exists;
    }

    Address waitProcess(std::int32_t target, Address status, unsigned flags) {
        if ((target <= 0 && target != -1) || (flags & ~1u))
            return negativeError(22); // EINVAL
        bool exists = false;
        for (auto it = children.begin(); it != children.end(); ++it) {
            const auto pid = it->first;
            const auto& child = it->second;
            if (!matchesChild(pid, child, active->pid, target)) continue;
            exists = true;
            if (!child.status) continue;
            if (status && !memory.write(status, *child.status))
                return negativeError(14); // EFAULT
            children.erase(it);
            return pid;
        }
        if (!exists)
            return negativeError(10); // ECHILD
        if (!(flags & 1)) { // WNOHANG
            active->child_wait = ChildWait{target, status};
            active->cpu->yield();
        }
        return 0;
    }

    void advanceChildren() {
        for (auto& [pid, child] : children) {
            if (child.status) continue;
            std::swap(memory, *child.memory);
            bridge.swapProcessState(child.bridge_state);
            try {
                if (runnable(child.thread)) {
                    const auto halt = resume(child.thread, child.thread.tp);
                    if (!child.status && !yielded(*child.thread.cpu, halt))
                        child.status = child.thread.cpu->normalReturn(halt) ? 0 : 11; // SIGSEGV
                }
            } catch (...) {
                bridge.swapProcessState(child.bridge_state);
                std::swap(memory, *child.memory);
                throw;
            }
            bridge.swapProcessState(child.bridge_state);
            std::swap(memory, *child.memory);
            if (child.status) {
                child.thread.directory_callback.reset();
                child.thread.owned.reset();
                child.thread.cpu = nullptr;
                child.memory.reset();
                child.bridge_state = {};
                for (auto& [other_pid, other] : children)
                    if (other.parent == pid) other.parent = initial_pid;
            }
        }
    }

    Address start(const HostArguments& args) {
        if (active && active->pid != initial_pid)
            return 0; // Fork retains the calling thread only. Child thread creation is not wired yet.
        if ((args[0] & 3) || !memory.view(args[0], sizeof(std::uint32_t), PF_X) || args[2] > 8 * 1024 * 1024)
            return 0;
        // The renderer, audio, and Java pools can overlap during app startup.
        // Bound the number of CPU contexts as well as the guest memory charged for their stacks.
        constexpr std::size_t max_workers = 192;
        if (threads.size() >= max_workers) {
            bridge.log("ARM64: the guest thread limit was reached (" + std::to_string(max_workers) + ")");
            return 0;
        }

        constexpr auto page = GuestMemory::page_size;
        const auto size = (std::max<Address>(args[2], 65536) + page - 1) & ~(page - 1);
        if (size > GuestMemory::max_mapped_bytes - memory.mappedBytes()) {
            bridge.log("ARM64: the guest memory budget cannot fit another thread stack");
            return 0;
        }
        const auto bottom = next_stack + page;
        memory.map(bottom, size, PF_R | PF_W);
        next_stack = bottom + size;
        auto& thread = threads.emplace_back();
        thread.entry = args[0];
        thread.arg = args[1];
        thread.bottom = bottom;
        thread.top = next_stack;
        thread.name = args[3] ? bridge.readString(args[3], 128) : "guest worker";
        thread.id = next_id++;
        thread.handle = root_handle + thread.id;
        return thread.handle;
    }

    void reapDetachedThreads() {
        for (auto it = threads.begin(); it != threads.end();) {
            if (it->detached && it->finished && !it->holds) {
                bridge.forgetThread(it->tp);
                if (!memory.unmap(it->bottom, it->top - it->bottom))
                    throw std::runtime_error("translated worker stack could not be released");
                it = threads.erase(it);
            } else {
                ++it;
            }
        }
    }

    Thread* lookup(Address handle) {
        if (isChildRunning()) return handle == active->handle ? active : nullptr;
        if (main && handle == main->handle)
            return main;
        if (control.cpu && handle == control.handle)
            return &control;
        for (auto& thread : threads)
            if (thread.handle == handle && !(thread.finished && thread.detached && !thread.holds))
                return &thread;
        return nullptr;
    }

    Thread& find(Address handle) {
        if (auto* thread = lookup(handle))
            return *thread;
        throw std::runtime_error("invalid translated thread handle");
    }

    Thread& running() {
        if (!active)
            throw std::runtime_error("no translated thread is running");
        return *active;
    }

    void lockValue(Address address, Address expected, Address value) {
        if (memory.read<Address>(address) != expected || !memory.write(address, value))
            throw std::runtime_error("invalid translated mutex state");
    }

    static Clock::time_point waitUntil(Address nanoseconds) {
        const auto now = Clock::now();
        const auto available = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::time_point::max() - now).count();
        return now + std::chrono::nanoseconds(std::min<Address>(nanoseconds, available));
    }

    void park(WaitKind kind, Address address, Address lock, Clock::time_point deadline) {
        auto& thread = running();
        thread.wait_kind = kind;
        thread.waiting_on = address;
        thread.wait_until = deadline;
        thread.lock = lock;
        thread.cpu->yield();
    }

    bool runnable(Thread& thread) {
        const auto now = Clock::now();
        if (thread.finished || thread.suspend_count || now < thread.wake)
            return false;
        if (thread.child_wait && !childWaitReady(thread.pid, thread.child_wait->target))
            return false;
        if (thread.host_completion) {
            if (now < thread.host_poll)
                return false;
            const auto result = thread.host_completion();
            if (!result) {
                thread.host_poll = now + std::chrono::milliseconds(8);
                return false;
            }
            thread.setReturnValue(*result);
            thread.host_completion = {};
        }
        if (thread.wait_kind != WaitKind::none) {
            if (now < thread.wait_until)
                return false;
            thread.wait_kind = WaitKind::none;
            thread.setReturnValue(0);
        }
        if (thread.lock) {
            if (memory.read<Address>(thread.lock) != 0)
                return false;
            lockValue(thread.lock, 0, 1);
            thread.lock = 0;
        }
        return true;
    }

    Clock::time_point readyAt(const Thread& thread, Clock::time_point deadline, const GuestMemory* address_space = nullptr) const {
        if (thread.finished || thread.suspend_count)
            return deadline;
        if (thread.child_wait && !childWaitReady(thread.pid, thread.child_wait->target))
            return deadline;
        if (thread.host_completion)
            return std::min(thread.host_poll, deadline);
        if (thread.wait_kind != WaitKind::none)
            return std::min(thread.wait_until, deadline);
        if (thread.lock && (address_space ? *address_space : memory).read<Address>(thread.lock) != 0)
            return deadline;
        return std::min(thread.wake, deadline);
    }

    void signal(WaitKind kind, Address address, bool all) {
        if (isChildRunning()) return; // Only the caller thread survives in a child.
        const auto now = Clock::now();
        const auto wake = [&](Thread& thread) {
            if (thread.wait_kind != kind || thread.waiting_on != address || now >= thread.wait_until)
                return false;
            thread.wait_kind = WaitKind::none;
            return true;
        };
        if (main && wake(*main) && !all)
            return;
        if (wake(control) && !all)
            return;
        for (auto& thread : threads)
            if (wake(thread) && !all)
                return;
    }

    Dynarmic::HaltReason resume(Thread& thread, Address& tp) {
        active = &thread;
        bridge.useThreadPointer(tp);
        // All guest threads time-share one CPU, so a reservation cannot survive preemption.
        thread.cpu->clearExclusive();
        if (const auto wait = std::exchange(thread.child_wait, std::nullopt))
            thread.cpu->setReturnValue(waitProcess(wait->target, wait->status, 1));
        // All guest workers share the host thread. Shorter guest turns keep a
        // renderer or a startup worker from delaying socket readiness and input.
        constexpr std::uint64_t ticks_per_turn = 500000;
        const auto halt = turn_timer.run(*thread.cpu, ticks_per_turn);
        bridge.useThreadPointer(bridge.thread_pointer);
        active = nullptr;
        return halt;
    }
};

} // namespace megler::arm64
