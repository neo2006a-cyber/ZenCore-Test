// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "limits_control.hpp"
#include <algorithm>
#include <iterator>
#include <string_view>
namespace zen {
// Temperature C, absolute boost MHz, scalar integer x, then 16 SMU slots.
using TuneValues=std::array<int,19>;
inline constexpr int tune_min(unsigned i){return i==0?60:i==1?3000:i==2?1:-30;}
inline constexpr int tune_max(unsigned i){return i==0?95:i==1?5750:i==2?2:0;}
inline void validate_tune(unsigned i,int v){
    if(i>=19||v<tune_min(i)||v>tune_max(i))throw std::runtime_error("Advanced value outside experimental application range");
}
inline int integral_value(Value x){
    if(!x||!std::isfinite(*x)||*x<-1000||*x>10000||std::abs(*x-std::round(*x))>0.01)
        throw std::runtime_error("Advanced readback missing or non-integral");
    return static_cast<int>(std::round(*x));
}
inline uint32_t curve_arg(unsigned slot,int value){
    if(slot>=16)throw std::logic_error("Invalid SMU core slot");
    validate_tune(slot+3,value);
    return (uint32_t(slot/8)<<28)|(uint32_t(slot%8)<<20)|uint32_t(uint16_t(value));
}
inline std::array<uint32_t,2> tune_command(unsigned field,int value){
    validate_tune(field,value);
    if(field==0)return {0x59,uint32_t(value)};
    if(field==1)return {0x70,uint32_t(value)};
    if(field==2)return {0x5B,uint32_t(value)*100u};
    return {0x06,curve_arg(field-3,value)};
}
inline void validate_tune_change(const TuneValues& before,const TuneValues& target,Value fused_temp){
    for(unsigned i=0;i<19;++i)if(before[i]!=target[i]){
        validate_tune(i,before[i]);validate_tune(i,target[i]);
        if(i==0&&(!fused_temp||std::max(before[i],target[i])>*fused_temp))
            throw std::runtime_error("Temperature Limit unavailable or exceeded; no write");
    }
}
struct FullProfile {LimitValues limits{};std::optional<TuneValues> tune;};
inline std::string full_text(const LimitValues& l,const TuneValues& v){
    std::ostringstream s;s<<"ZCT-FULL-1 625700 620205";
    for(auto x:l)s<<' '<<x;
    for(auto x:v)s<<' '<<x;
    s<<'\n';return s.str();
}
inline FullProfile parse_full(std::istream& source){
    std::string all((std::istreambuf_iterator<char>(source)),{});
    std::istringstream s(all);std::string magic,smu,pm,extra;
    if(!(s>>magic))throw std::runtime_error("Empty profile/backup");
    if(magic=="ZCT-LIMITS-1"){std::istringstream legacy(all);return {parse_backup(legacy),{}};}
    FullProfile r;TuneValues v{};
    if(magic!="ZCT-FULL-1"||!(s>>smu>>pm)||smu!="625700"||pm!="620205")throw std::runtime_error("Invalid profile or firmware");
    for(auto& x:r.limits)if(!(s>>x)||x<1||x>1000)throw std::runtime_error("Invalid PBO backup");
    for(auto& x:v)if(!(s>>x)||x<-1000||x>10000)throw std::runtime_error("Invalid advanced backup");
    if(s>>extra)throw std::runtime_error("Trailing profile data");
    r.tune=v;return r;
}
// The profile record format is deliberately ASCII-only. Reject non-ASCII
// input rather than truncating UTF-16 code units to char (MSVC C4244).
inline FullProfile parse_full_ini(std::wstring_view text){
    std::string ascii;ascii.reserve(text.size());
    for(wchar_t c:text){
        if(static_cast<uint32_t>(c)>0x7fu||c==L'\0')
            throw std::runtime_error("Invalid non-ASCII profile record");
        ascii.push_back(static_cast<char>(c));
    }
    std::istringstream input(ascii);
    return parse_full(input);
}
struct RangeStats {
    Value min,max;
    void add(Value v){if(v){if(!min||*v<*min)min=v;if(!max||*v>*max)max=v;}}
};
}
