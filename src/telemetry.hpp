// SPDX-License-Identifier: GPL-3.0-only
// Temperature formulas and Zen 5 PM table offsets adapted from ZenStates-Core
// (Ivan Rusanov and contributors), commit 66af5ae4871a478e492cef1f65db83c0ce2c41f6.
#pragma once
#include <cstdint>
#include <cmath>
#include <optional>
#include <span>
#include <cstring>
namespace zen {
using Value = std::optional<double>;
inline Value bounded(double x, double lo, double hi) {
    if (!std::isfinite(x) || x < lo || x > hi) return {};
    return x;
}
inline Value cpu_load(int64_t idle0,int64_t kernel0,int64_t user0,
                      int64_t idle1,int64_t kernel1,int64_t user1) {
    if(idle0<0||kernel0<0||user0<0||idle1<idle0||kernel1<kernel0||user1<user0)return {};
    double idle=double(idle1-idle0),kernel=double(kernel1-kernel0),user=double(user1-user0);
    if(idle>kernel||kernel+user<=0)return {};
    return bounded(100*(kernel+user-idle)/(kernel+user),0,100);
}
inline Value tctl(uint32_t r) {
    if (r == 0xffffffffu || r == 0) return {};
    return bounded(double(r >> 21)*0.125 - (((r & 0x80000) || (r & 0x30000)==0x30000) ? 49.0 : 0.0), -49, 150);
}
inline Value ccd(uint32_t r) {
    if (r == 0xffffffffu || !(r & 0x800)) return {};
    return bounded(double(r & 0x7ff)*0.125 - 49.0, -49, 150);
}
// Exact known two-CCD tables only. No fallback or experimental layout.
inline constexpr unsigned pm_size(uint32_t version) {
    return version == 0x620205 || version == 0x621202 ? 0x994 : 0;
}
inline Value field(std::span<const uint8_t> data, size_t offset, double lo, double hi) {
    if (offset > data.size() || data.size()-offset < sizeof(float)) return {};
    float value{};
    std::memcpy(&value, data.data()+offset, sizeof value);
    return bounded(value,lo,hi);
}
inline Value package_watts(uint32_t old, uint32_t now, unsigned exponent, double seconds) {
    if (exponent > 31 || !std::isfinite(seconds) || seconds < 0.05 || seconds > 10) return {};
    // 32-bit modular delta; reject interval if even 1000 W could wrap more
    // than once, and reject implausible deltas (reset/suspend/etc).
    if (1000.0*seconds >= std::ldexp(4294967296.0,-int(exponent))) return {};
    if (old == now) return {}; // possible unavailable/stalled counter
    return bounded(std::ldexp(double(uint32_t(now-old)), -int(exponent))/seconds, 0, 1000);
}
// Granite Ridge only: float index maps cross-checked against LHM and gnr-smu.
struct Limits {
    Value ppt, ppt_limit, tdc, tdc_limit, edc, edc_alt, edc_limit, temp_limit;
};
inline Value pm_index(std::span<const uint8_t> p, unsigned i, double lo, double hi) {
    return field(p,size_t(i)*4,lo,hi);
}
inline Limits decode_limits(uint32_t version,std::span<const uint8_t> p) {
    if (!pm_size(version) || p.size()!=pm_size(version)) return {};
    return {pm_index(p,version==0x620205?277:1,0,1000),
            pm_index(p,version==0x620205?2:0,1,1000),
            pm_index(p,9,0,1000),pm_index(p,8,1,1000),
            pm_index(p,51,0,1000),
            version==0x620205?pm_index(p,64,0,1000):Value{},
            pm_index(p,63,1,1000),pm_index(p,10,1,150)};
}
inline Value percent(Value value,Value limit) {
    if (!value || !limit || *limit<=0) return {};
    return bounded(100*(*value)/(*limit),0,10000);
}
inline Value scalar(uint32_t bits) {
    float x; std::memcpy(&x,&bits,4); return bounded(x,0,10);
}
inline Value curve(uint32_t bits) {
    auto lo=bits&0xffffu;
    int x=lo<0x8000u?int(lo):int(lo)-65536;
    return bounded(x,-1000,1000);
}

}
