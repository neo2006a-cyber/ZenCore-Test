// SPDX-License-Identifier: GPL-3.0-only
// PawnIO transport adapted from ZenStates-Core/PawnIo/PawnIo.cs,
// which credits LibreHardwareMonitor's PawnIo.cs.
#pragma once
#include <windows.h>
#include <cstdint>
#include <array>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
#include "tune_control.hpp"
#include "readback.hpp"
#include <thread>
#include <chrono>

namespace zen {
[[noreturn]] inline void winfail(const char* operation, DWORD error = GetLastError()) {
    throw Win32Failure(operation,static_cast<uint32_t>(error));
}
class Handle {
    HANDLE value_ = INVALID_HANDLE_VALUE;
public:
    explicit Handle(HANDLE h) : value_(h) {}
    ~Handle() { if (value_ && value_ != INVALID_HANDLE_VALUE) CloseHandle(value_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return value_; }
    bool valid() const { return value_ && value_ != INVALID_HANDLE_VALUE; }
};
class PciLock {
    Handle mutex_{CreateMutexW(nullptr,FALSE,L"Global\\Access_PCI")};
public:
    PciLock() {
        if (!mutex_.valid()) winfail("Access_PCI mutex");
        const auto w = WaitForSingleObject(mutex_.get(),5000);
        if (w == WAIT_TIMEOUT) throw std::runtime_error("Access_PCI timeout");
        if (w != WAIT_OBJECT_0 && w != WAIT_ABANDONED) winfail("Access_PCI wait");
    }
    ~PciLock() { ReleaseMutex(mutex_.get()); }
};
// No public arbitrary IOCTL or register write API. Calls below are fixed.
class Pawn {
    static constexpr DWORD load_code = (41394u << 16) | (0x821u << 2);
    static constexpr DWORD exec_code = (41394u << 16) | (0x841u << 2);
    Handle device_{CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO",GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
    enum class Call { Smn, Msr, Code, Version, Resolve, Update, Read, Query };
    void execute(Call call,std::span<const uint64_t> in,std::span<uint64_t> out) {
        const char* names[] = {"ioctl_read_smn","ioctl_read_msr","ioctl_get_code_name",
          "ioctl_get_smu_version","ioctl_resolve_pm_table","ioctl_update_pm_table","ioctl_read_pm_table","ioctl_send_smu_command"};
        auto name=names[static_cast<unsigned>(call)];
        std::array<uint8_t,88> input{};
        std::memcpy(input.data(),name,std::strlen(name));
        if (in.size()>(call==Call::Query?7u:1u)) throw std::logic_error("unexpected input length");
        if (!in.empty()) std::memcpy(input.data()+32,in.data(),in.size_bytes());
        DWORD n=0;
        if (!DeviceIoControl(device_.get(),exec_code,input.data(),DWORD(32+in.size_bytes()),
             out.empty()?nullptr:out.data(),DWORD(out.size_bytes()),&n,nullptr)) winfail(name);
        if (n != out.size_bytes()) throw std::runtime_error(std::string(name)+": short/unexpected response ("+std::to_string(n)+" bytes)");
    }
    uint64_t one(Call call, std::span<const uint64_t> in = {}) {
        uint64_t x{}; execute(call,in,std::span<uint64_t>(&x,1)); return x;
    }
    // RSMU setters and fused getters from ZenStates-Core Zen4Settings.cs
    // and SetSmuLimit.cs; Zen5Settings inherits Zen4Settings. No MP1 fallback.
    uint32_t limit_command(LimitKind k, bool set, unsigned value=0,bool experimental=false) {
        constexpr uint32_t setters[]{0x56,0x57,0x58};
        constexpr uint32_t getters[]{0xD9,0xDB,0xDC};
        auto i=limit_index(k);
        std::array<uint64_t,7> in{};
        in[0]=set?setters[i]:getters[i];
        if(set){validate_setter_value(k,value,experimental);in[1]=uint64_t(value)*1000;}
        std::array<uint64_t,6> out{};
        execute(Call::Query,in,out);
        return uint32_t(out[0]);
    }
    // Private fixed command dispatch. No caller-supplied command or arbitrary argument.
    enum class Query { Scalar, Boost, Curve, FusedTemp };
    uint32_t query(Query q, unsigned slot=0) {
        std::array<uint64_t,7> in{};
        switch(q) {
            case Query::FusedTemp: in[0]=0xDE; break;
            case Query::Scalar: in[0]=0x6D; break;
            case Query::Boost: in[0]=0x6E; break;
            case Query::Curve:
                if(slot>=16) throw std::logic_error("invalid physical core");
                in[0]=0xD5; in[1]=uint64_t(slot/8)<<28 | uint64_t(slot%8)<<20; break;
            default: throw std::logic_error("unknown query");
        }
        std::array<uint64_t,6> out{};
        execute(Call::Query,in,out);
        return uint32_t(out[0]);
    }
public:
    enum class Module { Amd=101, Smu=102 };
    explicit Pawn(Module m) {
        if (!device_.valid()) winfail("Open PawnIO (install official driver; try elevated console)");
        auto res = FindResourceW(nullptr,MAKEINTRESOURCEW(static_cast<int>(m)),RT_RCDATA);
        if (!res) winfail("Find module resource");
        auto bytes=SizeofResource(nullptr,res);
        auto loaded=LoadResource(nullptr,res);
        auto ptr=loaded?LockResource(loaded):nullptr;
        if (!ptr || !bytes) throw std::runtime_error("Missing embedded module");
        DWORD n=0;
        if (!DeviceIoControl(device_.get(),load_code,ptr,bytes,nullptr,0,&n,nullptr))
            winfail("PawnIO signed module load");
    }
    uint32_t temperature_register(unsigned sensor) {
        constexpr uint64_t regs[]{0x59800,0x59B08,0x59B0C};
        if (sensor>=3) throw std::logic_error("unknown temperature sensor");
        return uint32_t(one(Call::Smn,std::span(regs+sensor,1)));
    }
    uint64_t energy_unit() {
        const uint64_t reg=0xC0010299; return one(Call::Msr,std::span(&reg,1));
    }
    uint32_t package_energy() {
        const uint64_t reg=0xC001029B; return uint32_t(one(Call::Msr,std::span(&reg,1)));
    }
    uint32_t fused_limit(LimitKind k) {return limit_command(k,false);}
    void set_limit(LimitKind k,unsigned value,bool experimental=false) {
        // Defensive recheck of hardware identity and exact tested layout.
        if(code()!=17||!write_firmware(version(),resolve()))
            throw std::runtime_error("Write firmware guard failed");
        (void)limit_command(k,true,value,experimental);
    }
    uint32_t fused_temp() {return query(Query::FusedTemp);}
    // ZenStates-Core Zen4Settings + Zen5Settings (inherits), fixed RSMU only.
    // No overclock-mode switching, MP1 fallback or automatic retries.
    void set_tune(unsigned field,int value) {
        validate_tune(field,value);
        if(code()!=17||!write_firmware(version(),resolve()))
            throw std::runtime_error("Write firmware guard failed");
        std::array<uint64_t,7> in{};
        auto command=tune_command(field,value);in[0]=command[0];in[1]=command[1];
        std::array<uint64_t,6> out{};
        execute(Call::Query,in,out);
    }
    uint32_t scalar_bits() { return query(Query::Scalar); }
    uint32_t boost_limit() { return query(Query::Boost); }
    uint32_t curve_offset(unsigned physical_slot) { return query(Query::Curve,physical_slot); }
    uint32_t code() { return uint32_t(one(Call::Code)); }
    uint32_t version() { return uint32_t(one(Call::Version)); }
    uint32_t resolve() {
        std::array<uint64_t,2> x{}; execute(Call::Resolve,{},x);
        if (!x[0] || !x[1]) throw std::runtime_error("PM table not resolved");
        return uint32_t(x[0]);
    }
    std::vector<uint8_t> snapshot(unsigned bytes) {
        if (bytes != 0x994) throw std::logic_error("unsupported PM table size");
        std::vector<uint64_t> raw((bytes+7)/8);
        retry_pm_transfer([&]{execute(Call::Update,{},{});},
            [](unsigned attempt){std::this_thread::sleep_for(std::chrono::milliseconds(100*attempt));});
        // Only consume DRAM after a successful fresh transfer.
        execute(Call::Read,{},raw);
        std::vector<uint8_t> result(bytes);
        std::memcpy(result.data(),raw.data(),bytes);
        return result;
    }
};
}
