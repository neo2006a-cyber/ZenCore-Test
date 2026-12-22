// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <optional>
#include <stdexcept>
#include <sstream>
#include <string>
#include <cmath>
#include "telemetry.hpp"
namespace zen {
enum class LimitKind : unsigned { PPT, TDC, EDC };
using LimitValues = std::array<unsigned,3>;
using LimitRequest = std::array<std::optional<unsigned>,3>;
inline constexpr const char* limit_names[]{"PPT","TDC","EDC"};
inline constexpr const char* limit_units[]{"W","A","A"};
// Deliberate application policy, NOT hardware safe-operating specifications.
inline constexpr LimitValues minimum_limits{40,25,40}, maximum_limits{200,160,225};
inline constexpr bool write_firmware(uint32_t smu,uint32_t pm) {return smu==0x625700 && pm==0x620205;}
inline unsigned limit_index(LimitKind k) {
    auto i=static_cast<unsigned>(k);
    if(i>=3) throw std::logic_error("Invalid limit kind");
    return i;
}
inline void validate_limit(LimitKind k,unsigned value) {
    auto i=limit_index(k);
    if(value<minimum_limits[i]||value>maximum_limits[i])
        throw std::runtime_error(std::string(limit_names[i])+": outside application range");
}
// Only the exact ECO 170 profile may use the experimental GUI write path.
// Former Disabled values are retained only for recognizing legacy state/tests.
inline constexpr LimitValues eco170_limits{230,160,225}, disabled_limits{1000,1000,1000};
inline constexpr bool experimental_preset(const LimitValues& v) {
    return v==eco170_limits;
}
inline constexpr bool ordinary_value(unsigned i,unsigned v) {
    return i<3&&v>=minimum_limits[i]&&v<=maximum_limits[i];
}
inline void validate_gui_values(const LimitValues& target) {
    if(experimental_preset(target))return;
    for(unsigned i=0;i<3;++i)validate_limit(static_cast<LimitKind>(i),target[i]);
}
// This per-field gate is used only after the full GUI tuple is validated
// and explicitly confirmed; it does not widen the ordinary setter.
inline void validate_setter_value(LimitKind k,unsigned value,bool experimental) {
    const auto i=limit_index(k);
    if(experimental&&value==eco170_limits[i])return;
    validate_limit(k,value);
}
struct GuiLimitPlan {
    bool experimental{}, recovery{};
    bool operator==(const GuiLimitPlan&)const=default;
};
inline GuiLimitPlan gui_limit_plan(const LimitValues& before,const LimitValues& target,
                                   const LimitRequest& fused) {
    GuiLimitPlan plan{experimental_preset(target),false};
    for(unsigned i=0;i<3;++i) {
        if(before[i]==target[i])continue;
        // Niezmienione wartości (np. z BIOS) mogą być poza zakresem aplikacji.
        if(!plan.experimental)validate_limit(static_cast<LimitKind>(i),target[i]);
        if(before[i]<1||before[i]>1000||!fused[i])
            throw std::runtime_error(std::string(limit_names[i])+": current value or Limit getter unavailable");
        if(!plan.experimental&&target[i]*1000u>*fused[i])
            throw std::runtime_error(std::string(limit_names[i])+": target exceeds Limit");
        if(!ordinary_value(i,before[i])||before[i]*1000u>*fused[i]) {
            if(!plan.experimental&&target[i]>before[i])
                throw std::runtime_error(std::string(limit_names[i])+": cannot increase from out-of-policy value");
            plan.recovery=true;
        }
    }
    return plan;
}
inline LimitValues active_limits(const Limits& p) {
    const std::array<Value,3> values{p.ppt_limit,p.tdc_limit,p.edc_limit};
    LimitValues result{};
    for(unsigned i=0;i<3;++i) {
        auto x=values[i];
        if(!x||!std::isfinite(*x)||*x<1||*x>1000||std::abs(*x-std::round(*x))>0.01)
            throw std::runtime_error("PM active limits unavailable or not integral");
        result[i]=static_cast<unsigned>(std::round(*x));
    }
    return result;
}
inline std::string backup_text(const LimitValues& v) {
    std::ostringstream s;
    s<<"ZCT-LIMITS-1 625700 620205 "<<v[0]<<' '<<v[1]<<' '<<v[2]<<'\n';
    return s.str();
}
inline LimitValues parse_backup(std::istream& s) {
    std::string magic,smu,pm,extra;
    LimitValues v{};
    if(!(s>>magic>>smu>>pm>>v[0]>>v[1]>>v[2])||magic!="ZCT-LIMITS-1"||
        smu!="625700"||pm!="620205"||(s>>extra))
        throw std::runtime_error("Invalid backup or wrong firmware");
    for(auto x:v) if(x<1||x>1000)throw std::runtime_error("Invalid backup limit");
    return v;
}
}
