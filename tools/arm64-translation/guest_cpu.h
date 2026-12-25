#pragma once

#include "guest_imports.h"
#include "host/mg_host.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/exclusive_monitor.h>

#if !defined(_M_X64) && !defined(__x86_64__)
#error ARM64 translation targets Windows x64.
#endif

namespace megler::arm64 {

using namespace Dynarmic::A64;

inline constexpr VAddr stack_bottom = 0x08000000;
inline constexpr VAddr stack_top = stack_bottom + 256 * 1024;
inline constexpr VAddr callback_stack_bottom = stack_top + 4096;
inline constexpr VAddr callback_stack_top = callback_stack_bottom + 256 * 1024;
inline constexpr VAddr image_bias = 0x100000;
inline constexpr VAddr return_address = 0x1014;
inline constexpr std::uint32_t return_svc = 0x123;
inline constexpr std::uint32_t ret = 0xd65f03c0;

constexpr std::uint32_t svc(std::uint32_t immediate) {
    return 0xd4000001 | (immediate << 5);
}

class Guest final : public UserCallbacks {
public:
    explicit Guest(GuestMemory& memory, const GuestImports* imports = nullptr, Address* thread_pointer = nullptr)
        : memory(memory), imports(imports), cpu(config(this, thread_pointer)) {}

    void prepare(VAddr entry, Address arg0, Address arg1, Address sp) {
        clearExclusive();
        entry_sp = sp;
        cpu.SetPC(entry);
        cpu.SetSP(sp);
        cpu.SetRegister(0, arg0);
        cpu.SetRegister(1, arg1);
        cpu.SetRegister(30, return_address);
    }

    Dynarmic::HaltReason call(VAddr entry, Address arg0 = 0, Address arg1 = 0, Address sp = stack_top) {
        prepare(entry, arg0, arg1, sp);
        return resume();
    }

    Dynarmic::HaltReason callback(Address entry, const HostArguments& args) {
        prepare(entry, args[0], args[1], callback_stack_top);
        for (std::size_t i = 2; i < args.size(); ++i)
            cpu.SetRegister(i, args[i]);
        return resume();
    }

    void prepare(VAddr entry, const HostArguments& args, const HostVectorArguments& vectors, VAddr sp) {
        prepare(entry, args[0], args[1], sp);
        for (std::size_t i = 2; i < args.size(); ++i)
            cpu.SetRegister(i, args[i]);
        for (std::size_t i = 0; i < vectors.size(); ++i)
            cpu.SetVector(i, {vectors[i], 0});
    }

    // Called on a new CPU during the parent's host import. Dynarmic's PC is already past SVC.
    // The child's scheduler owns its TLS pointer. A CPU's exclusive reservation is not inherited.
    void prepareForkChild(const Guest& parent) {
        // The scheduler selects the child's private memory before resuming this CPU.
        clearExclusive();
        entry_sp = parent.entry_sp;
        cpu.SetPC(parent.cpu.GetPC());
        cpu.SetSP(parent.cpu.GetSP());
        cpu.SetRegisters(parent.cpu.GetRegisters());
        cpu.SetVectors(parent.cpu.GetVectors());
        cpu.SetFpcr(parent.cpu.GetFpcr());
        cpu.SetFpsr(parent.cpu.GetFpsr());
        cpu.SetPstate(parent.cpu.GetPstate());
        cpu.SetRegister(0, 0);
    }

    struct Context {
        std::array<std::uint64_t, 31> general;
        std::array<Vector, 32> simd;
        Address pc, sp, entry_sp;
        std::uint32_t fpcr, fpsr, pstate;

        mg_thread_regs registers() const {
            mg_thread_regs snapshot{};
            snapshot.sp = sp;
            snapshot.pc = pc;
            snapshot.flags = pstate;
            snapshot.n = static_cast<int>(general.size());
            std::copy(general.begin(), general.end(), snapshot.r);
            snapshot.kernel = -1;
            return snapshot;
        }
    };

    Context saveContext() const {
        return {cpu.GetRegisters(), cpu.GetVectors(), cpu.GetPC(), cpu.GetSP(),
                entry_sp, cpu.GetFpcr(), cpu.GetFpsr(), cpu.GetPstate()};
    }

    void restoreContext(const Context& saved) {
        cpu.SetRegisters(saved.general);
        cpu.SetVectors(saved.simd);
        cpu.SetPC(saved.pc);
        cpu.SetSP(saved.sp);
        cpu.SetFpcr(saved.fpcr);
        cpu.SetFpsr(saved.fpsr);
        cpu.SetPstate(saved.pstate);
        entry_sp = saved.entry_sp;
    }

    bool timesliceEnded(Dynarmic::HaltReason halt) const {
        return halt == Dynarmic::HaltReason{} && remaining == 0 && !faulted && !returned;
    }

    Dynarmic::HaltReason resume(std::uint64_t ticks = tick_budget) {
        returned = false;
        faulted = false;
        exception.reset();
        fault_address.reset();
        host_error.clear();
        result = 0;
        remaining = ticks;
        do {
            const auto halt = cpu.Run();
            if (Dynarmic::Has(halt, turn_deadline)) {
                const auto outcome = halt & ~(turn_deadline | Dynarmic::HaltReason::CacheInvalidation);
                return !outcome ? Dynarmic::HaltReason::UserDefined3 : outcome;
            }
            if (halt != Dynarmic::HaltReason::CacheInvalidation)
                return halt;
        } while (!faulted && remaining);
        return Dynarmic::HaltReason::UserDefined2;
    }

    void yield() { cpu.HaltExecution(Dynarmic::HaltReason::UserDefined3); }
    void interruptTurn() { cpu.HaltExecution(turn_deadline); }
    void clearTurnInterrupt() { cpu.ClearHalt(turn_deadline); }
    void clearExclusive() {
        cpu.ClearExclusiveState();
        exclusive_monitor.ClearProcessor(0);
    }
    void setReturnValue(Address value) { cpu.SetRegister(0, value); }
    void invalidate(Address address, std::uint64_t size) { cpu.InvalidateCacheRange(address, size); }

    std::string describeFailure(Dynarmic::HaltReason halt) const {
        if (!host_error.empty())
            return host_error;

        char detail[160];
        std::snprintf(detail, sizeof(detail), "PC 0x%llx, address 0x%llx, halt 0x%x, exception %d",
                      static_cast<unsigned long long>(pc()),
                      static_cast<unsigned long long>(fault_address.value_or(0)),
                      static_cast<unsigned>(halt), exception ? static_cast<int>(*exception) : -1);
        return detail;
    }

    bool normalReturn(Dynarmic::HaltReason halt) const {
        return halt == Dynarmic::HaltReason::UserDefined1 && returned && !faulted && cpu.GetSP() == entry_sp;
    }

    bool returned = false;
    bool faulted = false;
    std::optional<Exception> exception;
    std::optional<Address> fault_address;
    std::uint64_t result = 0;
    unsigned host_calls = 0;
    std::string host_error;

    VAddr pc() const { return cpu.GetPC(); }

    mg_thread_regs registers() const {
        mg_thread_regs snapshot{};
        snapshot.sp = cpu.GetSP();
        snapshot.pc = cpu.GetPC();
        snapshot.flags = cpu.GetPstate();
        const auto registers = cpu.GetRegisters();
        snapshot.n = static_cast<int>(registers.size());
        std::copy(registers.begin(), registers.end(), snapshot.r);
        snapshot.kernel = -1;
        return snapshot;
    }

    std::optional<std::uint32_t> MemoryReadCode(VAddr address) override {
        if (address & 3)
            return std::nullopt;
        const auto instruction = memory.read<std::uint32_t>(address, PF_X);
        // Dynarmic decodes CNTPCT_EL0. The virtual counter uses the same clock with no guest offset.
        constexpr std::uint32_t register_mask = 0xffffffe0;
        constexpr std::uint32_t read_virtual_count = 0xd53be040;
        constexpr std::uint32_t read_physical_count = 0xd53be020;
        if (instruction && (*instruction & register_mask) == read_virtual_count)
            return read_physical_count | (*instruction & ~register_mask);
        return instruction;
    }

    std::uint8_t MemoryRead8(VAddr address) override { return read<std::uint8_t>(address); }
    std::uint16_t MemoryRead16(VAddr address) override { return read<std::uint16_t>(address); }
    std::uint32_t MemoryRead32(VAddr address) override { return read<std::uint32_t>(address); }
    std::uint64_t MemoryRead64(VAddr address) override { return read<std::uint64_t>(address); }
    Vector MemoryRead128(VAddr address) override { return read<Vector>(address); }
    void MemoryWrite8(VAddr address, std::uint8_t value) override { write(address, value); }
    void MemoryWrite16(VAddr address, std::uint16_t value) override { write(address, value); }
    void MemoryWrite32(VAddr address, std::uint32_t value) override { write(address, value); }
    void MemoryWrite64(VAddr address, std::uint64_t value) override { write(address, value); }
    void MemoryWrite128(VAddr address, Vector value) override { write(address, value); }
    bool MemoryWriteExclusive8(VAddr a, std::uint8_t v, std::uint8_t old) override { return exclusive(a, v, old); }
    bool MemoryWriteExclusive16(VAddr a, std::uint16_t v, std::uint16_t old) override { return exclusive(a, v, old); }
    bool MemoryWriteExclusive32(VAddr a, std::uint32_t v, std::uint32_t old) override { return exclusive(a, v, old); }
    bool MemoryWriteExclusive64(VAddr a, std::uint64_t v, std::uint64_t old) override { return exclusive(a, v, old); }
    bool MemoryWriteExclusive128(VAddr a, Vector v, Vector old) override { return exclusive(a, v, old); }

    void InterpreterFallback(VAddr, std::size_t) override { fault(); }
    void ExceptionRaised(VAddr address, Exception raised) override {
        fault_address = address;
        exception = raised;
        fault();
    }
    void CallSVC(std::uint32_t immediate) override {
        // The Dynarmic callback observes the PC after SVC.
        if (immediate == GuestImports::trap && imports && !(cpu.GetSP() & 15)) {
            HostArguments arguments{};
            for (std::size_t i = 0; i < arguments.size(); ++i)
                arguments[i] = cpu.GetRegister(i);
            const auto read_vectors = [&] {
                HostVectorArguments vectors{};
                for (std::size_t i = 0; i < vectors.size(); ++i)
                    vectors[i] = cpu.GetVector(i)[0];
                return vectors;
            };
            try {
                const auto output = imports->invoke(cpu.GetPC() - sizeof(std::uint32_t), arguments, cpu.GetSP(), read_vectors);
                if (output.in_vector)
                    cpu.SetVector(0, {output.bits, 0});
                else
                    cpu.SetRegister(0, output.bits);
                ++host_calls;
            } catch (const std::exception& error) {
                host_error = error.what();
                fault();
            }
            return;
        }
        if (immediate == return_svc && cpu.GetPC() == return_address + sizeof(std::uint32_t)) {
            result = cpu.GetRegister(0);
            returned = true;
            cpu.HaltExecution();
            return;
        }
        fault();
    }

    void AddTicks(std::uint64_t ticks) override { remaining -= std::min(remaining, ticks); }
    std::uint64_t GetTicksRemaining() override { return remaining; }
    std::uint64_t GetCNTPCT() override {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }

private:
    static constexpr std::uint64_t tick_budget = 5000000;
    static constexpr auto turn_deadline = Dynarmic::HaltReason::UserDefined4;
    GuestMemory& memory;
    const GuestImports* imports;
    Dynarmic::ExclusiveMonitor exclusive_monitor{1};
    Jit cpu;
    std::uint64_t remaining = tick_budget;
    Address entry_sp = stack_top;

    static UserConfig config(Guest* callbacks, Address* thread_pointer) {
        UserConfig settings{};
        settings.callbacks = callbacks;
        settings.tpidr_el0 = thread_pointer;
        settings.global_monitor = &callbacks->exclusive_monitor;
        settings.cntfrq_el0 = 1000000000;
        settings.wall_clock_cntpct = true;
        settings.check_halt_on_memory_access = true;
        return settings;
    }

    void fault(Dynarmic::HaltReason reason = Dynarmic::HaltReason::UserDefined2) {
        faulted = true;
        cpu.HaltExecution(reason);
    }

    template<class T> T read(VAddr address) {
        if (auto value = memory.read<T>(address))
            return *value;
        fault_address = address;
        fault(Dynarmic::HaltReason::MemoryAbort);
        return {};
    }

    template<class T> bool exclusive(VAddr address, T value, const T& expected) {
        if (read<T>(address) != expected || faulted)
            return false;
        write(address, value);
        return !faulted;
    }

    template<class T> void write(VAddr address, T value) {
        if (!memory.write(address, value)) {
            fault_address = address;
            fault(Dynarmic::HaltReason::MemoryAbort);
        }
    }
};

class GuestDirectoryCallback {
public:
    GuestDirectoryCallback(GuestMemory& memory, const GuestImports& imports, Address& thread_pointer)
        : guest(memory, &imports, &thread_pointer), initial(guest.saveContext()) {}

    void call(Address entry, const HostArguments& args) {
        // Each invocation begins with a fresh register state, using the same translated blocks.
        guest.restoreContext(initial);
        const auto halt = guest.callback(entry, args);
        if (!guest.normalReturn(halt))
            throw std::runtime_error(guest.describeFailure(halt));
    }

    void invalidate(Address address, std::uint64_t size) { guest.invalidate(address, size); }

private:
    Guest guest;
    const Guest::Context initial;
};

} // namespace megler::arm64
