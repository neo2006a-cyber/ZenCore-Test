// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "pawn.hpp"
#include "startup_profile.hpp"
#include <iostream>
#include <filesystem>
#include <chrono>
#include <thread>
namespace zen {
inline LimitValues read_active(Pawn& smu) {
    return active_limits(decode_limits(0x620205,smu.snapshot(0x994)));
}
inline LimitRequest read_fused(Pawn& smu) {
    LimitRequest result{};
    for(unsigned i=0;i<3;++i) {
        try {
            auto n=smu.fused_limit(static_cast<LimitKind>(i));
            if(n>=1000&&n<=1000000)result[i]=n;
        } catch(const std::exception& e) {
            std::cerr<<"[!] "<<limit_names[i]<<" Limit getter: "<<e.what()<<"\n";
        }
    }
    return result;
}
inline Value read_temp_fuse(Pawn& s) {
    // No guessed conversion: only plausible directly reported whole degrees.
    try{return bounded(s.fused_temp(),60,110);}catch(...){return {};}
}
inline TuneValues read_tune(Pawn& s) {
    TuneValues v{};
    v[0]=integral_value(decode_limits(0x620205,s.snapshot(0x994)).temp_limit);
    v[1]=integral_value(bounded(s.boost_limit(),1,10000));
    v[2]=integral_value(scalar(s.scalar_bits()));
    for(unsigned i=0;i<16;++i)v[i+3]=integral_value(curve(s.curve_offset(i)));
    return v;
}
// The opt-in profile is validated afresh on the exact supported firmware.
// All stages share one mutex and an in-memory original snapshot.
inline void apply_startup_profile(Pawn& s,const StartupProfile& profile,
                                  std::optional<WriteTarget>& requested){
    PciLock lock;
    if(s.code()!=17||!write_firmware(s.version(),s.resolve()))
        throw std::runtime_error("Startup firmware guard failed");
    auto read=[&]{
        WriteTarget snapshot{read_active(s),std::nullopt};
        if(profile.needs_tune())snapshot.tune=read_tune(s);
        return snapshot;
    };
    const auto before=read();
    const auto target=startup_target(profile,before.limits,read_fused(s),before.tune,
                                     profile.needs_tune()?read_temp_fuse(s):Value{});
    requested=target;
    execute_startup_profile(before,target,read,[&](unsigned i,unsigned value){s.set_limit(static_cast<LimitKind>(i),value);},
      [&](unsigned i,int value){s.set_tune(i,value);},
      []{std::this_thread::sleep_for(std::chrono::milliseconds(100));});
}
inline void apply_tune(Pawn& s,const LimitValues& limits,const TuneValues& before,
                       const TuneValues& target) {
    PciLock lock;
    if(s.code()!=17||!write_firmware(s.version(),s.resolve()))
        throw std::runtime_error("Advanced firmware guard failed");
    validate_tune_change(before,target,read_temp_fuse(s));
    if(read_active(s)!=limits||read_tune(s)!=before)
        throw std::runtime_error("Settings changed since preview; no setters called");
    auto expected=before;
    for(unsigned i=0;i<19;++i)if(before[i]!=target[i]){
        if(read_active(s)!=limits||read_tune(s)!=expected)
            throw std::runtime_error("Unexpected settings before advanced setter");
        s.set_tune(i,target[i]);expected[i]=target[i];
        bool verified=false;
        for(unsigned j=0;j<10;++j){
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if(read_active(s)!=limits)throw std::runtime_error("Unexpected PBO limit change");
            auto now=read_tune(s);
            for(unsigned k=0;k<19;++k)if(k!=i&&now[k]!=expected[k])
                throw std::runtime_error("Unexpected change to another advanced field");
            if(now==expected){verified=true;break;}
        }
        if(!verified)throw std::runtime_error("Advanced readback mismatch");
    }
}
// Synchronous verified write transaction. Caller must obtain explicit confirmation.
inline void apply_verified(Pawn& smu,const LimitValues& before,const LimitValues& target,
                           const GuiLimitPlan& plan) {
    PciLock lock;
    const auto fused=read_fused(smu);
    if(read_active(smu)!=before)
        throw std::runtime_error("Active limits changed since confirmation; no setters executed");
    if(gui_limit_plan(before,target,fused)!=plan)
        throw std::runtime_error("Write policy changed since confirmation; no setters executed");
    auto expected=before;
    for(unsigned i=0;i<3;++i) if(target[i]!=before[i]) {
        if(read_active(smu)!=expected)throw std::runtime_error("Unexpected limits before setter");
        smu.set_limit(static_cast<LimitKind>(i),target[i],plan.experimental);
        expected[i]=target[i];
        bool verified=false;
        for(unsigned attempt=0;attempt<10;++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const auto readback=read_active(smu);
            // Stop promptly if unrelated limits change.
            for(unsigned j=0;j<3;++j)if(j!=i&&readback[j]!=expected[j])
                throw std::runtime_error("Unexpected change to another active limit");
            if(readback==expected){verified=true;break;}
        }
        if(!verified)throw std::runtime_error("Setter readback mismatch");
    }
}
}
