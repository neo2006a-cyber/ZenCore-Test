// SPDX-License-Identifier: GPL-3.0-only
#include "pawn.hpp"
#include "telemetry.hpp"
#include "clocks.hpp"
#include "limit_session.hpp"
#include <intrin.h>
#include <algorithm>
#include <bit>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <thread>
#include <fstream>
#include <filesystem>
#include <map>

#include "platform.hpp"

struct Stats {
    unsigned count{};
    double min{},max{},sum{};
    std::string unit;
    void add(double v,const char* u){
        if(!count)min=max=v;
        else {min=std::min(min,v);max=std::max(max,v);}
        sum+=v;++count;unit=u;
    }
};
struct Report {
    std::ofstream csv;
    std::map<std::string,Stats> stats;
    bool summary{};
    unsigned sample{};
    double elapsed{};
    void record(const char* name,Value v,const char* unit){
        if(csv.is_open()){
            csv<<sample<<','<<std::fixed<<std::setprecision(3)<<elapsed<<','<<name<<',';
            if(v)csv<<*v;
            csv<<','<<unit<<'\n';
            if(!csv)throw std::runtime_error("CSV write failed");
        }
        if(summary&&sample&&v)stats[name].add(*v,unit);
    }
};
Report* active_report=nullptr;
void print_value(const char* label, Value v,const char* unit) {
    std::cout<<"  "<<std::left<<std::setw(38)<<label<<std::right;
    if(v) std::cout<<std::fixed<<std::setprecision(3)<<*v<<" "<<unit;
    else std::cout<<"N/A";
    std::cout<<"\n";
    if(active_report)active_report->record(label,v,unit);
}
void report_error(const char* name,const std::exception& e){std::cerr<<"[!] "<<name<<": "<<e.what()<<"\n";}
struct Options {unsigned samples=1, interval=1000;bool info=false,dump=false,clocks=false,queries=true,summary=false;std::string csv,restore; LimitRequest changes{}; bool apply=false; bool control() const {return !restore.empty()||changes[0]||changes[1]||changes[2];}};
unsigned number(const char* s,unsigned lo,unsigned hi) {
    std::string str(s);
    if(str.empty()||str.find_first_not_of("0123456789")!=std::string::npos) throw std::runtime_error("Invalid numeric argument");
    auto n=std::stoul(str);
    if(n<lo||n>hi)throw std::runtime_error("Argument out of range");
    return unsigned(n);
}
Options parse(int argc,char** argv){
    Options o;
    for(int i=1;i<argc;++i){
        std::string a=argv[i];
        if(a=="--info")o.info=true;
        else if(a=="--dump-pm")o.dump=true;
        else if(a=="--core-clocks")o.clocks=true;
        else if(a=="--no-smu-queries")o.queries=false;
        else if(a=="--summary")o.summary=true;
        else if(a=="--apply")o.apply=true;
        else if(a=="--restore"&&i+1<argc){if(!o.restore.empty())throw std::runtime_error("Duplicate restore");o.restore=argv[++i];if(o.restore.empty())throw std::runtime_error("Empty restore filename");}
        else if((a=="--set-ppt"||a=="--set-tdc"||a=="--set-edc")&&i+1<argc){
            unsigned j=a=="--set-ppt"?0:a=="--set-tdc"?1:2;
            if(o.changes[j])throw std::runtime_error("Duplicate limit");
            o.changes[j]=number(argv[++i],minimum_limits[j],maximum_limits[j]);
        }
        else if(a=="--csv"&&i+1<argc)o.csv=argv[++i];
        else if(a=="--samples"&&i+1<argc)o.samples=number(argv[++i],1,3600);
        else if(a=="--interval"&&i+1<argc)o.interval=number(argv[++i],250,5000);
        else throw std::runtime_error("Unknown or incomplete option: "+a);
    }
    if(o.apply&&!o.control())throw std::runtime_error("No limit request");
    if(!o.restore.empty()&&(o.changes[0]||o.changes[1]||o.changes[2]))throw std::runtime_error("Cannot combine restore and set");
    if(o.control()&&(o.info||o.dump||o.clocks||o.summary||!o.queries||!o.csv.empty()||o.samples!=1||o.interval!=1000))
        throw std::runtime_error("Limit control and telemetry options are separate");
    return o;
}
void print_pm(std::span<const uint8_t> p,uint32_t ver,bool full_topology,bool dump) {
    auto l=decode_limits(ver,p);
    print_value("PPT active limit (PM)",l.ppt_limit,"W");
    print_value("PPT current (PM)",l.ppt,"W");
    print_value("PPT utilization",percent(l.ppt,l.ppt_limit),"%");
    print_value("TDC active limit (PM)",l.tdc_limit,"A");
    print_value("TDC current (PM)",l.tdc,"A");
    print_value("TDC utilization",percent(l.tdc,l.tdc_limit),"%");
    print_value("EDC active limit (PM)",l.edc_limit,"A");
    print_value("EDC live current (unverified)",{},"A");
    if(ver==0x620205){
        print_value("EDC candidate (index 64)*",l.edc_alt,"A");
        print_value("EDC candidate utilization*",percent(l.edc_alt,l.edc_limit),"%");
    }
    print_value("CPU active temp limit (PM)",l.temp_limit,"C");
    print_value("CPU package temp (PM)",pm_index(p,11,-49,150),"C");
    if(ver==0x620205&&full_topology){
        print_value("IOD hotspot candidate*",pm_index(p,278,-49,150),"C");
        for(unsigned slot=0;slot<16;++slot){
            std::string prefix="SMU core "+std::to_string(slot)+" ";
            print_value((prefix+"temp").c_str(),pm_index(p,333+slot,-49,150),"C");
            print_value((prefix+"power candidate*").c_str(),pm_index(p,301+slot,0,500),"W");
        }
    }
    print_value("FCLK (100 MHz reference)",field(p,0x11c,0,10000),"MHz");
    print_value("UCLK (100 MHz reference)",field(p,0x12c,0,10000),"MHz");
    print_value("MCLK (100 MHz reference)",field(p,0x13c,0,10000),"MHz");
    print_value("CLDO VDDP",field(p,0x434,0,3),"V");
    print_value("CLDO VDDG IOD",field(p,0x40c,0,3),"V");
    print_value("CLDO VDDG CCD",field(p,0x414,0,3),"V");
    const char* names[]={"VDDCR_VDD","VDDCR_SOC","VDD_MISC"};
    for(unsigned i=0;i<3;++i){
        auto base=0xc0+0x14*i;
        auto v=field(p,base+4,0,3),a=field(p,base+8,0,1000);
        print_value((std::string(names[i])+" VID").c_str(),field(p,base,0,3),"V");
        print_value((std::string(names[i])+" voltage").c_str(),v,"V");
        print_value((std::string(names[i])+" current").c_str(),a,"A");
        print_value((std::string(names[i])+" power (V*I)").c_str(),v&&a?Value((*v)*(*a)):Value{},"W");
        print_value((std::string(names[i])+" VRM temp").c_str(),field(p,base+0x10,-49,150),"C");
    }
    if(dump){
        std::cout<<"PM raw table: offset,hex,float\n";
        for(size_t i=0;i+4<=p.size();i+=4){
            uint32_t u;float f;std::memcpy(&u,p.data()+i,4);std::memcpy(&f,p.data()+i,4);
            std::cout<<"0x"<<std::hex<<i<<",0x"<<u<<std::dec<<","<<f<<"\n";
        }
    }
}
int main(int argc,char** argv) {
    try {
        if(argc==2&&(std::string(argv[1])=="--help"||std::string(argv[1])=="-h")){
            std::cout<<"ZenCore-Test 0.8.3 | GPL-3.0-only\n"
              "Usage: ZenCore-Test [--info] [--samples 1..3600] [--interval 250..5000] [--dump-pm] [--core-clocks] [--no-smu-queries] [--summary] [--csv file]\n"
              "--info: CPUID and Windows cache topology only (no driver/MMIO).\n"
              "Limit preview: --set-ppt W [--set-tdc A] [--set-edc A] or --restore file\n"
              "Optional: --apply; type APPLY to confirm. No automatic backup file.\n"
              "Default: one sample after 1000 ms, no settings changes.\n";return 0;
        }
        const auto o=parse(argc,argv);
        std::cout<<"ZenCore-Test 0.8.3 | Windows x64 | "<<(o.control()?"manual limit control":"telemetry only")<<"\n";
        auto c=identify();
        std::cout<<c.brand<<" ["<<c.vendor<<"] family 0x"<<std::hex<<c.family<<" model 0x"<<c.model
                 <<" stepping "<<c.stepping<<std::dec<<"\n";
        std::vector<L3> domains;
        try{domains=cache_domains();}catch(const std::exception& e){report_error("Windows topology",e);}
        for(size_t i=0;i<domains.size();++i){
            const auto& d=domains[i];
            std::cout<<"L3 domain "<<i<<": "<<d.mib<<" MiB; group "<<d.group<<", mask 0x"<<std::hex<<d.mask<<std::dec
                <<"; "<<std::popcount(d.mask)<<" threads";
            if(c.supported()&&d.mib==96)std::cout<<" [3D V-Cache]";
            if(c.supported()&&d.mib==32)std::cout<<" [standard L3]";
            std::cout<<"\n";
        }
        std::cout<<"Windows L3 domain numbers are not physical CCD sensor numbers.\n";
        if(o.info)return 0;
        if(!c.supported() || GetActiveProcessorGroupCount()!=1 || GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)>32){
            std::cerr<<"Refusing hardware access: expected AMD 9950X3D, family 1Ah, model 44h, one Windows processor group.\n";return 2;
        }
        std::vector<OsCore> cores;
        try{cores=os_cores();}catch(const std::exception& e){report_error("Core topology",e);}
        const bool full_topology=cores.size()==16&&domains.size()==2&&
            ((domains[0].mib==96&&domains[1].mib==32)||(domains[0].mib==32&&domains[1].mib==96));
        Report report;
        report.summary=o.summary;
        if(!o.csv.empty()){
            if(std::filesystem::exists(o.csv))throw std::runtime_error("CSV already exists; choose a new filename");
            report.csv.open(o.csv,std::ios::out|std::ios::trunc);
            if(!report.csv)throw std::runtime_error("Cannot open CSV");
            report.csv<<"sample,elapsed_s,sensor,value,unit\n";
        }
        active_report=&report;
        std::unique_ptr<Pawn> amd,smu;
        uint32_t pmver=0,smuver=0;
        bool power_ok=false;
        Power power;
        try{
            PciLock lock;amd=std::make_unique<Pawn>(Pawn::Module::Amd);
            power.exp=unsigned((amd->energy_unit()>>8)&31);
            power_ok=true;
        }catch(const std::exception& e){report_error("AMD module/energy counter",e);}
        try{
            PciLock lock;smu=std::make_unique<Pawn>(Pawn::Module::Smu);
            if(smu->code()!=17){smu.reset();throw std::runtime_error("PawnIO did not identify Granite Ridge");}
            auto ver=smuver=smu->version();
            std::cout<<"SMU version: "<<((ver>>16)&255)<<"."<<((ver>>8)&255)<<"."<<(ver&255)
               <<" (0x"<<std::hex<<ver<<std::dec<<")\n";
            pmver=smu->resolve();
            std::cout<<"PM table version: 0x"<<std::hex<<pmver<<std::dec<<"\n";
            if(!pm_size(pmver))std::cerr<<"[!] PM layout not whitelisted; decoding disabled.\n";
        }catch(const std::exception& e){report_error("SMU initialization",e);smu.reset();}
        if(o.control()){
            if(!smu||!amd||!full_topology||c.stepping!=0||!write_firmware(smuver,pmver)||
                GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)!=32||domains[0].group!=0||
                domains[1].group!=0||std::popcount(domains[0].mask)!=16||
                std::popcount(domains[1].mask)!=16||(domains[0].mask&domains[1].mask)!=0)
                throw std::runtime_error("Limit control requires exact 9950X3D topology and SMU 625700 / PM 620205");
            return control_limits(*smu,o.changes,o.apply,o.restore);
        }
        bool failed=!amd||!smu||!power_ok||!pm_size(pmver);
        if(o.queries&&smu&&pm_size(pmver)&&((smuver>>16)&255)==98){
            std::cout<<"\nSMU settings (read-only getters, startup snapshot)\n";
            auto getter=[&](const char* label,const char* unit,auto fn){
                Value v;
                try{PciLock lock;v=fn();}catch(const std::exception& e){report_error(label,e);}
                print_value(label,v,unit);
                if(!v)failed=true;
            };
            getter("Max boost (SMU)","MHz",[&]{return bounded(smu->boost_limit(),1,10000);});
            getter("PBO scalar (SMU)","x",[&]{return scalar(smu->scalar_bits());});
            if(full_topology)for(unsigned i=0;i<16;++i){
                auto label="SMU core "+std::to_string(i)+" CO";
                getter(label.c_str(),"steps",[&]{return curve(smu->curve_offset(i));});
            }
            else {failed=true;std::cout<<"  CO unavailable: full dual-CCD 16-core topology required.\n";}
        }else {if(o.queries)failed=true;std::cout<<"  SMU settings queries skipped/unavailable.\n";}
        Loads loads(domains);
        bool read_clocks=false;
        if(o.clocks&&amd&&!cores.empty()){
            int regs[4]{};__cpuid(regs,0);
            if(regs[0]>=6){__cpuid(regs,6);read_clocks=(regs[2]&1)!=0;}
            if(!read_clocks){std::cerr<<"[!] CPUID does not advertise APERF/MPERF.\n";failed=true;}
            if(read_clocks)for(auto& core:cores)try{core_clock(core,*amd,power_ok,power.exp);}
                catch(const AffinityRestoreError&){throw;}
                catch(const std::exception& e){report_error("Initial APERF/MPERF",e);failed=true;}
        }else if(o.clocks){std::cerr<<"[!] Cannot sample effective clocks.\n";failed=true;}
        auto started=Clock::now();
        if(amd&&power_ok)try{power.read(*amd);}catch(const std::exception& e){report_error("Initial package energy",e);power.seeded=false;}
        for(unsigned sample=0;sample<o.samples;++sample){
            std::this_thread::sleep_for(std::chrono::milliseconds(o.interval));
            report.sample=sample+1;
            report.elapsed=std::chrono::duration<double>(Clock::now()-started).count();
            std::cout<<"\nSample "<<sample+1<<"/"<<o.samples<<"\n";
            bool collected=loads.collect();
            print_value("CPU total load",collected?loads.total():Value{},"%");
            for(size_t i=0;i<domains.size();++i)
                print_value(("L3 domain "+std::to_string(i)+" load").c_str(),collected?loads.domain(domains[i]):Value{},"%");
            if(read_clocks)for(size_t i=0;i<cores.size();++i){
                Value v;
                try{v=core_clock(cores[i],*amd,power_ok,power.exp);}
                catch(const AffinityRestoreError&){throw;}
                catch(const std::exception& e){cores[i].watts={};report_error("Effective clock",e);failed=true;}
                auto& core=cores[i];
                auto label="OS core "+std::to_string(i)+" effective";
                for(const auto& d:domains)if(d.group==core.group&&(d.mask&core.mask)==core.mask){
                    label += d.mib==96?" (X3D)":" (L3 "+std::to_string(d.mib)+"M)";
                    break;
                }
                print_value(label.c_str(),v,"MHz");
                print_value(("OS core "+std::to_string(i)+" power (MSR avg)").c_str(),core.watts,"W");
            }
            for(unsigned i=0;i<3;++i){
                Value temp;
                if(amd)try{PciLock lock;auto r=amd->temperature_register(i);temp=i==0?tctl(r):ccd(r);}
                  catch(const std::exception& e){report_error("Temperature",e);}
                if(!temp)failed=true;
                print_value(i==0?"CPU Tctl":i==1?"Physical CCD 0 temp":"Physical CCD 1 temp",temp,"C");
            }
            Value watts;
            if(amd && power_ok)try{watts=power.read(*amd);}catch(const std::exception& e){power.seeded=false;report_error("Package energy",e);}
            if(!watts)failed=true;
            print_value("CPU package power (MSR avg)",watts,"W");
            if(smu&&pm_size(pmver))try{
                std::vector<uint8_t> p;
                {PciLock lock;p=smu->snapshot(pm_size(pmver));}
                if(std::all_of(p.begin(),p.end(),[](auto b){return b==0;}))throw std::runtime_error("All-zero PM table");
                auto l=decode_limits(pmver,p);
                if(!l.ppt_limit||!l.tdc_limit||!l.edc_limit||!l.temp_limit)failed=true;
                print_pm(p,pmver,full_topology,o.dump);
            }catch(const std::exception& e){failed=true;report_error("PM table sample",e);}
            else std::cout<<"  PM table telemetry: N/A\n";
        }
        active_report=nullptr;
        if(o.summary){
            std::cout<<"\nSummary: min / max / average (valid samples only)\n";
            for(const auto& [name,st]:report.stats){
                std::cout<<"  "<<std::left<<std::setw(38)<<name<<std::right<<std::fixed<<std::setprecision(3)
                    <<st.min<<" / "<<st.max<<" / "<<st.sum/st.count<<" "<<st.unit<<" (n="<<st.count<<")\n";
            }
        }
        if(report.csv.is_open()){report.csv.flush();if(!report.csv)throw std::runtime_error("CSV flush failed");}
        std::cout<<"\n* EDC index 64, IOD hotspot and SMU core power are provisional; index 51 is not reported as current.\n"
                   "OS core numbers / L3 domains are separate from physical SMU core slots.\n";
        return failed?3:0;
    } catch(const std::exception& e){report_error("Fatal",e);return 1;}
}
