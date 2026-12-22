// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "clocks.hpp"
#include <intrin.h>
using namespace zen;
using Clock=std::chrono::steady_clock;
struct Cpu {
    std::string vendor, brand;
    unsigned family{},model{},stepping{};
    bool supported() const {
        return vendor=="AuthenticAMD" && family==0x1a && model==0x44
            && brand.find("9950X3D")!=std::string::npos;
    }
};
inline Cpu identify() {
    Cpu c;
    int r[4]{};
    char vendor[13]{},brand[49]{};
    __cpuid(r,0);
    std::memcpy(vendor,r+1,4);std::memcpy(vendor+4,r+3,4);std::memcpy(vendor+8,r+2,4);
    c.vendor=vendor;
    __cpuid(r,1);
    auto eax=unsigned(r[0]),base=(eax>>8)&15;
    c.family=base+(base==15?((eax>>20)&255):0);
    c.model=((eax>>4)&15)|((base==6||base==15)?((eax>>12)&0xf0):0);
    c.stepping=eax&15;
    __cpuid(r,int(0x80000000u));
    if (unsigned(r[0])>=0x80000004u) {
        for (int i=0;i<3;++i) {
            __cpuid(r,int(0x80000002u+unsigned(i)));
            std::memcpy(brand+16*i,r,16);
        }
    }
    c.brand=brand;return c;
}
struct L3 {
    unsigned mib{},group{};
    uint64_t mask{};
};
inline std::vector<L3> cache_domains() {
    DWORD n=0;
    GetLogicalProcessorInformationEx(RelationCache,nullptr,&n);
    if (!n) winfail("Cache topology size");
    std::vector<uint8_t> bytes(n);
    if (!GetLogicalProcessorInformationEx(RelationCache,
        reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(bytes.data()),&n))
        winfail("Cache topology");
    std::vector<L3> out;
    for (size_t pos=0;pos<n;) {
        const auto* p=reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(bytes.data()+pos);
        if (n-pos<8 || p->Size<8 || p->Size>n-pos) throw std::runtime_error("Bad cache record");
        if (p->Relationship==RelationCache && p->Cache.Level==3) {
            // 9950X3D fits a single Windows processor group. Do not equate
            // Windows cache domain order to SMN physical CCD numbering.
            if (p->Cache.GroupCount!=1) throw std::runtime_error("Unexpected multi-group L3");
            auto g=p->Cache.GroupMask;
            out.push_back({p->Cache.CacheSize/(1024u*1024u),g.Group,uint64_t(g.Mask)});
        }
        pos+=p->Size;
    }
    std::sort(out.begin(),out.end(),[](auto& a,auto& b){return a.mask<b.mask;});
    return out;
}
// Read cumulative per-logical-processor times in one call. Kernel includes idle.
struct Loads {
    struct ProcessorTimes {
        LARGE_INTEGER idle,kernel,user,dpc,interrupt;
        ULONG interrupts;
    };
    static_assert(sizeof(ProcessorTimes)==48);
    using QueryFn=LONG (NTAPI*)(ULONG,PVOID,ULONG,PULONG);
    QueryFn query{};
    unsigned count{};
    std::array<ProcessorTimes,32> previous{};
    std::array<Value,32> values{};
    bool ready{};
    explicit Loads(const std::vector<L3>&) {
        count=GetActiveProcessorCount(0);
        auto ntdll=GetModuleHandleW(L"ntdll.dll");
        if(ntdll&&GetActiveProcessorGroupCount()==1&&count>0&&count<=32)
            query=reinterpret_cast<QueryFn>(GetProcAddress(ntdll,"NtQuerySystemInformation"));
        collect();
    }
    bool collect(){
        values={};
        if(!query)return false;
        std::array<ProcessorTimes,32> now{};
        ULONG bytes=0;
        constexpr ULONG processor_performance_information=8;
        if(query(processor_performance_information,now.data(),ULONG(count*sizeof(ProcessorTimes)),&bytes)<0||
            bytes!=count*sizeof(ProcessorTimes)){ready=false;return false;}
        bool valid=ready;
        if(ready)for(unsigned i=0;i<count;++i)
            values[i]=cpu_load(previous[i].idle.QuadPart,previous[i].kernel.QuadPart,
                previous[i].user.QuadPart,now[i].idle.QuadPart,now[i].kernel.QuadPart,now[i].user.QuadPart);
        previous=now;ready=true;return valid;
    }
    Value mask_load(uint64_t mask) const {
        if(!mask||mask>>count)return {};
        double sum=0;unsigned n=0;
        for(unsigned i=0;i<count;++i)if(mask&(1ull<<i)){
            if(!values[i])return {};
            sum+=*values[i];++n;
        }
        return sum/n;
    }
    Value total() const {return mask_load((1ull<<count)-1);}
    Value domain(const L3& d) const {return d.group==0?mask_load(d.mask):Value{};}
};
struct Power {
    unsigned exp{};
    uint32_t previous{};
    Clock::time_point last{};
    bool seeded{};
    Value read(Pawn& amd) {
        auto counter=amd.package_energy();
        auto now=Clock::now();
        Value watts;
        if(seeded)watts=package_watts(previous,counter,exp,std::chrono::duration<double>(now-last).count());
        previous=counter;last=now;seeded=true;return watts;
    }
};
