// SPDX-License-Identifier: GPL-3.0-only
// Windows logical processor clocks, independent from physical SMU slots.
#pragma once
#include "pawn.hpp"
#include "telemetry.hpp"
#include <chrono>
#include <bit>
#include <algorithm>
namespace zen {
struct OsCore {
    unsigned group{};
    uint64_t mask{};
};
inline std::vector<OsCore> os_cores() {
    DWORD n=0;
    GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&n);
    if(!n)winfail("Core topology size");
    std::vector<uint8_t> bytes(n);
    if(!GetLogicalProcessorInformationEx(RelationProcessorCore,
        reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(bytes.data()),&n))winfail("Core topology");
    std::vector<OsCore> out;
    for(size_t pos=0;pos<n;){
        auto p=reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(bytes.data()+pos);
        if(n-pos<8||p->Size<8||p->Size>n-pos)throw std::runtime_error("Bad core record");
        if(p->Relationship==RelationProcessorCore){
            if(p->Processor.GroupCount!=1)throw std::runtime_error("Unexpected core group");
            auto g=p->Processor.GroupMask[0];
            OsCore c{g.Group,uint64_t(g.Mask)};
            if(!c.mask)throw std::runtime_error("Empty core mask");
            out.push_back(c);
        }
        pos+=p->Size;
    }
    std::sort(out.begin(),out.end(),[](auto& a,auto& b){return a.mask<b.mask;});
    return out;
}
}
