// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "presets.hpp"
#include "readback.hpp"

namespace zen {
// Startup list: 0 = off, 1..3 = user slots, 4..5 = ECO 65/105, 6 = Default.
// Main list has ECO 170 at row 6 and Default at row 7.
// Out-of-policy presets intentionally remain manual-only.
inline constexpr int startup_profile_count=custom_profile_count+3;
inline constexpr bool startup_profile_selectable(int index) {
    return index>=1&&index<=startup_profile_count;
}
inline constexpr int startup_manual_combo(int choice){
    return choice==startup_profile_count?choice+1:choice;
}
struct StartupProfile {
    FullProfile record;
    std::optional<std::array<int,3>> preset_advanced;
    bool use_fused=false;
    bool needs_tune()const {return record.tune.has_value()||preset_advanced.has_value();}
};
inline StartupProfile startup_preset(const LimitPreset& preset){
    if(preset.use_fused)return {{},std::nullopt,true};
    if(experimental_preset(preset.limits))throw std::runtime_error("Experimental profile requires manual confirmation");
    return {{preset.limits,std::nullopt},preset.advanced};
}
inline void validate_startup_record(const StartupProfile& profile){
    if(profile.use_fused){
        if(profile.record.tune||profile.preset_advanced)throw std::runtime_error("Invalid Limit profile");
        return;
    }
    for(unsigned i=0;i<3;++i)validate_limit(static_cast<LimitKind>(i),profile.record.limits[i]);
    if(profile.record.tune)for(unsigned i=0;i<19;++i)validate_tune(i,(*profile.record.tune)[i]);
    if(profile.preset_advanced)for(unsigned i=0;i<3;++i)validate_tune(i,(*profile.preset_advanced)[i]);
}
inline WriteTarget startup_target(const StartupProfile& profile,const LimitValues& before,
                                  const LimitRequest& fused,const std::optional<TuneValues>& tune,Value temp_fuse){
    validate_startup_record(profile);
    const auto limits=profile.use_fused?fused_defaults(fused):profile.record.limits;
    for(unsigned i=0;i<3;++i)
        if(!fused[i]||limits[i]*1000u>*fused[i])
            throw std::runtime_error("Startup profile exceeds Limit or Limit unavailable");
    (void)gui_limit_plan(before,limits,fused);
    WriteTarget target{limits,profile.record.tune};
    if(profile.preset_advanced){
        if(!tune)throw std::runtime_error("Startup advanced readback unavailable");
        target.tune=*tune;
        for(unsigned i=0;i<3;++i)(*target.tune)[i]=(*profile.preset_advanced)[i];
    }
    if(target.tune){
        if(!tune)throw std::runtime_error("Startup advanced readback unavailable");
        validate_tune_change(*tune,*target.tune,temp_fuse);
        if(!temp_fuse||(*target.tune)[0]>*temp_fuse)
            throw std::runtime_error("Startup temperature Limit unavailable or exceeded");
    }
    return target;
}

// Run under the caller's hardware lock; original state is held in memory.
// Reads include every requested field. A setter is never retried; only readbacks
// are polled. Stop if anything other than the field being set changes.
template<class Read,class LimitSetter,class TuneSetter,class Delay>
void execute_startup_profile(const WriteTarget& before,const WriteTarget& target,Read read,
                             LimitSetter set_limit,TuneSetter set_tune,Delay delay){
    auto equal=[](const WriteTarget& a,const WriteTarget& b){return a.limits==b.limits&&a.tune==b.tune;};
    if(before.tune.has_value()!=target.tune.has_value())throw std::runtime_error("Startup snapshot incomplete");
    if(!equal(read(),before))throw std::runtime_error("Startup settings changed before write");
    if(equal(before,target))return;
    auto expected=before;
    auto verified=[&](const WriteTarget& previous){
        for(unsigned attempt=0;attempt<10;++attempt){
            delay();
            auto now=read();
            if(equal(now,expected))return;
            // Delayed readback may still be exactly the previous state.
            if(!equal(now,previous)){
                // Do not ignore a third/unexpected value or unrelated change.
                throw std::runtime_error("Unexpected startup readback");
            }
        }
        throw std::runtime_error("Startup setter readback mismatch");
    };
    for(unsigned i=0;i<3;++i)if(expected.limits[i]!=target.limits[i]){
        if(!equal(read(),expected))throw std::runtime_error("Startup limits changed before setter");
        const auto previous=expected;
        set_limit(i,target.limits[i]);expected.limits[i]=target.limits[i];
        verified(previous);
    }
    if(target.tune)for(unsigned i=0;i<19;++i)if((*expected.tune)[i]!=(*target.tune)[i]){
        if(!equal(read(),expected))throw std::runtime_error("Startup settings changed before setter");
        const auto previous=expected;
        set_tune(i,(*target.tune)[i]);(*expected.tune)[i]=(*target.tune)[i];
        verified(previous);
    }
    if(!equal(read(),target))throw std::runtime_error("Final startup readback mismatch");
}
}
