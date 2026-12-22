// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "tune_control.hpp"

namespace zen {
struct LimitPreset {
    const wchar_t* name;
    LimitValues limits;
    // Temperature limit, maximum boost and scalar. No Curve Optimizer values.
    std::array<int,3> advanced;
    bool use_fused=false;
};
inline constexpr int custom_profile_count=3;
inline constexpr std::array<LimitPreset,4> presets{{
    {L"ECO 65", {88,75,150}, {95,5750,1}},
    {L"ECO 105", {142,110,170}, {95,5750,1}},
    {L"ECO 170", eco170_limits, {95,5750,1}},
    {L"Default", {}, {}, true},
}};
// First combo row is the neutral placeholder, not a stored profile.
inline constexpr int profile_from_combo(int index) {
    return index<=0?-1:index-1;
}
inline constexpr bool custom_profile(int index) {
    return index>=0&&index<custom_profile_count;
}
inline constexpr const LimitPreset* selected_preset(int index) {
    if(index<custom_profile_count)return nullptr;
    const int i=index-custom_profile_count;
    return i<static_cast<int>(presets.size())?
        &presets[static_cast<std::size_t>(i)]:nullptr;
}
// The GUI and SMU setters use whole watts/amps. Do not silently round
// a missing, fractional or out-of-policy fuse to a different target.
inline LimitValues fused_defaults(const LimitRequest& fused){
    LimitValues result{};
    for(unsigned i=0;i<3;++i){
        if(!fused[i]||*fused[i]%1000u!=0)
            throw std::runtime_error(std::string(limit_names[i])+": Limit unavailable or not integral");
        result[i]=*fused[i]/1000u;
        validate_limit(static_cast<LimitKind>(i),result[i]);
    }
    return result;
}
inline LimitValues preset_limits(const LimitPreset& preset,const LimitRequest& fused){
    return preset.use_fused?fused_defaults(fused):preset.limits;
}
// This is an extra preflight for predefined profiles, not an alternative to
// the existing write transaction's validation and fresh hardware readback.
inline GuiLimitPlan validate_preset(const LimitPreset& preset,const LimitValues& before,
                                    const LimitRequest& fused) {
    if(!preset.use_fused)for(unsigned i=0;i<3;++i)validate_tune(i,preset.advanced[i]);
    return gui_limit_plan(before,preset_limits(preset,fused),fused);
}
}
