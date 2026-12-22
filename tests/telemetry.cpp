// SPDX-License-Identifier: GPL-3.0-only
#include "../src/tune_control.hpp"
#include "../src/presets.hpp"
#include "../src/readback.hpp"
#include "../src/ui_geometry.hpp"
#include "../src/startup.hpp"
#include "../src/startup_profile.hpp"
#include <iostream>
#include <limits>
#include <array>
int main() {
    int errors=0;
    auto expect=[&](bool ok,const char* name){if(!ok){++errors;std::cerr<<name<<" failed\n";}};
    expect(zen::tctl(400u<<21)==50,"Tctl");
    expect(zen::tctl((800u<<21)|0x80000)==51,"Tctl range");
    expect(!zen::tctl(0xffffffff),"Tctl invalid");
    expect(zen::ccd(0x800|792)==50,"CCD");
    expect(!zen::ccd(792)&&!zen::ccd(0xffffffff),"CCD invalid");
    expect(zen::pm_size(0x620205)==0x994&&zen::pm_size(0x621202)==0x994,"known PM");
    expect(!zen::pm_size(0x621201)&&!zen::pm_size(0x620105)&&!zen::pm_size(0),"unsupported PM");
    std::array<uint8_t,8> data{};
    float x=2200;std::memcpy(data.data()+4,&x,4);
    expect(zen::field(data,4,0,5000)==2200&&!zen::field(data,6,0,5000),"field bounds");
    x=std::numeric_limits<float>::quiet_NaN();std::memcpy(data.data(),&x,4);
    expect(!zen::field(data,0,0,5000),"NaN");
    expect(zen::package_watts(0,6553600,16,1)==100,"energy");
    expect(zen::package_watts(0xffff0000,0,16,1)==1,"energy wrap");
    expect(!zen::package_watts(1,1,16,1)&&!zen::package_watts(0,1,16,0),"energy invalid");
    expect(!zen::package_watts(0,1,31,1),"ambiguous energy wrap");
    std::array<uint8_t,0x994> pm{};
    auto put=[&](unsigned i,float v){std::memcpy(pm.data()+4*i,&v,4);};
    put(2,88);put(277,44);put(8,75);put(9,15);put(63,150);put(51,30);put(64,45);put(10,95);
    auto l=zen::decode_limits(0x620205,pm);
    expect(l.ppt_limit==88&&l.ppt==44&&zen::percent(l.ppt,l.ppt_limit)==50,"620205 PPT");
    expect(l.tdc_limit==75&&l.tdc==15&&zen::percent(l.tdc,l.tdc_limit)==20,"TDC");
    expect(l.edc_limit==150&&l.edc==30&&l.edc_alt==45,"EDC candidates");
    expect(l.temp_limit==95,"temp limit");
    expect(!zen::decode_limits(0x621201,pm).ppt_limit&&!zen::decode_limits(0x620205,std::span(pm).first(4)).ppt,"PM gate");
    put(0,200);put(1,100);
    auto other=zen::decode_limits(0x621202,pm);
    expect(other.ppt_limit==200&&other.ppt==100&&!other.edc_alt,"621202 PPT");
    expect(!zen::percent(10,0)&&!zen::percent({},80),"invalid percentage");
    expect(zen::curve(0xffffffec)==-20&&zen::curve(0x1070ffec)==-20&&zen::curve(25)==25,"CO signed decode");
    expect(zen::scalar(0x3f800000)==1&&!zen::scalar(0x7fc00000),"PBO scalar");
    expect(zen::cpu_load(10,20,10,90,100,30)==20,"CPU load");
    expect(zen::cpu_load(10,20,10,90,100,10)==0,"CPU idle");
    expect(!zen::cpu_load(10,20,10,9,100,30)&&!zen::cpu_load(0,0,0,1,0,0),"CPU invalid");
    using namespace zen;
    LimitValues before{88,75,150};
    LimitRequest fused{200000,160000,225000};
    expect(active_limits(l)==before,"active limit decode");
    expect(write_firmware(0x625700,0x620205)&&!write_firmware(0x625701,0x620205),"firmware gate");
    auto rejects=[&](auto fn){try{fn();return false;}catch(const std::exception&){return true;}};
    // Niezmienione pole spoza zakresu nie blokuje zmiany innego; zmieniane nadal tak.
    expect(gui_limit_plan({88,75,245},{85,75,245},{200000,160000,300000})==GuiLimitPlan{false,false},"unchanged BIOS value allowed");
    try{gui_limit_plan({88,75,245},{85,75,240},{200000,160000,300000});expect(false,"changed value stays bounded");}catch(const std::exception&){}
    expect(profile_from_combo(-1)==-1&&profile_from_combo(0)==-1,"neutral combo entry");
    expect(profile_from_combo(1)==0&&profile_from_combo(3)==2,"combo preserves own slots");
    expect(selected_preset(profile_from_combo(4))==&presets[0]&&selected_preset(profile_from_combo(7))==&presets[3],"combo selects exact presets");
    expect(custom_profile(0)&&custom_profile(2)&&!custom_profile(3)&&!custom_profile(-1),"custom slots stable");
    expect(!selected_preset(-1)&&!selected_preset(2)&&!selected_preset(7),"preset index guards");
    expect(selected_preset(3)==&presets[0]&&selected_preset(6)==&presets[3],"preset selection");
    expect(presets[0].limits==LimitValues{88,75,150}&&presets[1].limits==LimitValues{142,110,170}&&
        presets[2].limits==LimitValues{230,160,225}&&presets[3].use_fused,"exact user limits and dynamic defaults");
    for(const auto& preset:presets)if(!preset.use_fused)expect(preset.advanced==std::array<int,3>{95,5750,1},"common advanced");
    expect(validate_preset(presets[0],before,fused)==GuiLimitPlan{false,false},"ECO65 plan");
    expect(validate_preset(presets[1],before,fused)==GuiLimitPlan{false,false},"ECO105 plan");
    expect(validate_preset(presets[2],before,fused)==GuiLimitPlan{true,false},"ECO170 exact experimental plan");
    expect(validate_preset(presets[3],before,fused)==GuiLimitPlan{false,false},"Default uses ordinary limits");
    expect(preset_limits(presets[3],fused)==LimitValues{200,160,225},"Default from current fused values");
    expect(preset_limits(presets[3],LimitRequest{180000,140000,210000})==LimitValues{180,140,210},"Default dynamically follows other fused values");
    expect(rejects([&]{(void)fused_defaults(LimitRequest{200500,160000,225000});}),"Default rejects fractional fuse");
    expect(rejects([&]{(void)fused_defaults(LimitRequest{230000,160000,225000});}),"Default rejects out-of-policy fuse");
    expect(rejects([&]{validate_preset(presets[1],before,LimitRequest{141999,160000,225000});}),"ordinary preset fuse guard");
    expect(rejects([&]{validate_preset(presets[3],before,LimitRequest{});}),"Default requires fuse");
    expect(gui_limit_plan(disabled_limits,before,fused)==GuiLimitPlan{false,true},"recovery from Disabled");
    expect(gui_limit_plan(eco170_limits,before,fused)==GuiLimitPlan{false,true},"recovery from ECO170");
    expect(gui_limit_plan(LimitValues{1000,75,150},before,fused)==GuiLimitPlan{false,true},"recovery after partial write");
    expect(gui_limit_plan(disabled_limits,eco170_limits,fused)==GuiLimitPlan{true,true},"switch experimental presets");
    expect(rejects([&]{gui_limit_plan(before,LimitValues{999,1000,1000},fused);}),"deny arbitrary experimental tuple");
    expect(rejects([&]{gui_limit_plan(before,LimitValues{230,75,150},fused);}),"deny partial preset");
    expect(rejects([&]{gui_limit_plan(before,LimitValues{201,75,150},fused);}),"ordinary GUI bound");
    expect(rejects([&]{gui_limit_plan(disabled_limits,before,LimitRequest{});}),"recovery requires fused");
    expect(rejects([&]{validate_setter_value(LimitKind::PPT,230,false);}),"default setter stays guarded");
    validate_setter_value(LimitKind::PPT,230,true);
    expect(rejects([&]{validate_setter_value(LimitKind::TDC,1000,true);}),"former Disabled setter blocked");
    expect(rejects([&]{validate_gui_values(disabled_limits);}),"former Disabled target blocked");
    expect(rejects([&]{validate_setter_value(LimitKind::TDC,230,true);}),"experimental setter field gate");
    expect(rejects([&]{validate_setter_value(LimitKind::PPT,999,true);}),"experimental setter no arbitrary high value");
    std::istringstream saved(backup_text(before));
    expect(parse_backup(saved)==before,"backup roundtrip");
    std::istringstream malformed("ZCT-LIMITS-1 625700 620205 88 75 150 unexpected");
    expect(rejects([&]{parse_backup(malformed);}),"backup trailing data");
    TuneValues tune{};tune.fill(-20);tune[0]=95;tune[1]=5750;tune[2]=1;
    auto target=tune;target[3]=-19;target[18]=-18;
    validate_tune_change(tune,target,{});
    expect(curve_arg(0,-20)==0x0000ffecu&&curve_arg(15,-20)==0x1070ffecu,"CO encoding");
    expect(tune_command(0,90)==std::array<uint32_t,2>{0x59,90}&&
        tune_command(1,5700)==std::array<uint32_t,2>{0x70,5700}&&
        tune_command(2,2)==std::array<uint32_t,2>{0x5B,200}&&
        tune_command(18,-20)==std::array<uint32_t,2>{0x06,0x1070ffec},"advanced commands");
    expect(rejects([&]{curve_arg(16,-20);})&&rejects([&]{curve_arg(0,-31);}),"CO guard");
    expect(rejects([&]{validate_tune(1,5751);})&&rejects([&]{validate_tune(2,3);}),"advanced bounds");
    target[0]=90;
    expect(rejects([&]{validate_tune_change(tune,target,{});}),"missing temperature fuse");
    validate_tune_change(tune,target,95);
    expect(rejects([&]{validate_tune_change(tune,target,90);}),"restore temperature fuse");
    std::istringstream full(full_text(before,tune));
    auto p=parse_full(full);expect(p.limits==before&&p.tune==tune,"full profile");
    std::istringstream legacy(backup_text(before));auto old=parse_full(legacy);expect(old.limits==before&&!old.tune,"legacy profile");
    std::istringstream badfull(full_text(before,tune)+"x");expect(rejects([&]{parse_full(badfull);}),"full trailing data");
    expect(integral_value(95.0001)==95&&rejects([&]{integral_value(1.5);}),"integral readback");
    unsigned attempts=0,waits=0;
    retry_pm_transfer([&]{if(++attempts<3)throw Win32Failure("PM",1359);},
        [&](unsigned n){++waits;expect(n==waits,"PM retry delay order");});
    expect(attempts==3&&waits==2,"PM temporary error recovered");
    attempts=waits=0;
    expect(rejects([&]{retry_pm_transfer([&]{++attempts;throw Win32Failure("PM",1359);},[&](unsigned){++waits;});})
        &&attempts==4&&waits==3,"PM retry bounded and throws");
    attempts=waits=0;
    expect(rejects([&]{retry_pm_transfer([&]{++attempts;throw Win32Failure("PM",5);},[&](unsigned){++waits;});})
        &&attempts==1&&waits==0,"PM access denied not retried");
    WriteTarget limits_target{before,{}};
    expect(limits_target.compare({}, {})==ReadbackState::waiting,"no current PM is not success");
    expect(limits_target.compare(LimitValues{85,75,150},{})==ReadbackState::mismatch,"partial limit write");
    expect(limits_target.compare(before,{})==ReadbackState::matched,"fresh PM confirms exact target");
    WriteTarget advanced_target{before,tune};
    expect(advanced_target.compare(before,{})==ReadbackState::waiting,"missing advanced getters not success");
    expect(advanced_target.compare(before,target)==ReadbackState::mismatch,"advanced partial write");
    expect(advanced_target.compare(before,tune)==ReadbackState::matched,"all advanced values confirmed");
    RangeStats stats;stats.add({});stats.add(45);stats.add(50);stats.add(40);
    expect(stats.min==40&&stats.max==50,"min max");
    using namespace zen::ui;
    expect(pixels(540,70,144)==378&&pixels(540,0,144)==810&&pixels(495,200,96)==990,"manual and auto scale");
    expect(scale_index(70)==1&&scale_index(125)==6&&scale_index(999)==0,"scale choices");
    expect(window_width==516&&window_height==519,"compact window geometry");
    for(unsigned slot=0;slot<16;++slot){
        const auto cell=co_cell(slot);
        expect(cell.x>=70&&cell.x+cell.w<=498&&cell.y>=211&&cell.y+39<=294,"CO cell within frame");
        expect(cell.y==(slot<8?211:253),"CCD row");
        if(slot%8!=7)expect(cell.x+cell.w<co_cell(slot+1).x,"CO column separation");
        const auto arg=curve_arg(slot,-20);
        expect((arg>>28)==slot/8&&((arg>>20)&15u)==slot%8,"CO displayed CCD matches SMU encoding");
        for(int scale:scales){
            const int dpi=scale?96:144;
            if(slot%8!=7)expect(pixels(cell.x,scale,dpi)+pixels(cell.w,scale,dpi)<=pixels(co_cell(slot+1).x,scale,dpi),"scaled CO separation");
        }
    }

    Snap edge(12);edge.work({8,9,548,504},{0,0,1920,1080});expect(edge.dx==-8&&edge.dy==-9,"screen edge snap");
    Snap adjacent(12);adjacent.window({500,100,1040,595},{1048,100,1600,600});expect(adjacent.dx==8&&adjacent.dy==0,"adjacent window snap");
    Snap far(12);far.window({500,100,1040,595},{1048,900,1600,1200});expect(!far.x_set&&!far.y_set,"no snap to perpendicular distant window");
    Snap nearest(12);nearest.x(10);nearest.x(-3);expect(nearest.dx==-3,"nearest candidate");
    auto legacy_wide=parse_full_ini(L"ZCT-LIMITS-1 625700 620205 88 75 150");
    expect(legacy_wide.limits==before&&!legacy_wide.tune,"ASCII INI legacy");
    auto full_wide=parse_full_ini(L"ZCT-FULL-1 625700 620205 88 75 150 95 5750 1 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20 -20");
    expect(full_wide.limits==before&&full_wide.tune==tune,"ASCII INI full");
    expect(rejects([&]{parse_full_ini(L"ZCT-LIMITS-1 625700 620205 88 75 15\u0130");}),"Reject non-ASCII INI");
    expect(startup_command(LR"(D:\My Apps\ZenCore-GUI.exe)")==LR"("D:\My Apps\ZenCore-GUI.exe" --startup)","quoted autostart path");
    expect(rejects([&]{startup_command(L"");}),"empty autostart path");
    expect(rejects([&]{startup_command(std::wstring(260,L'x'));}),"Run command length limit");
    expect(rejects([&]{startup_command(L"a\"b");}),"reject embedded quote");
    // A fresh instance has the same presentation for both launch origins.
    expect(startup_presentation(false,true)==StartupPresentation::normal_window,"normal launch with tray enabled");
    expect(startup_presentation(false,false)==StartupPresentation::normal_window,"normal launch with tray disabled");
    expect(startup_presentation(true,true)==StartupPresentation::tray_icon,"minimized launch to tray");
    expect(startup_presentation(true,false)==StartupPresentation::minimized_window,"minimized launch to taskbar");
    expect(poll_allowed(true,true,false,true,false,false),"poll active");
    expect(poll_allowed(true,true,false,false,false,false),"poll in background");
    expect(poll_allowed(true,true,true,false,false,false),"poll minimized to taskbar");
    expect(!poll_allowed(true,false,false,true,false,false),"pause hidden/tray");
    expect(!poll_allowed(true,true,false,true,true,false),"pause modal");
    expect(!poll_allowed(true,true,false,true,false,true),"pause closing");
    expect(!poll_allowed(false,true,false,true,false,false),"pause before initialization");
    expect(!startup_profile_selectable(0)&&startup_profile_selectable(1)&&startup_profile_selectable(5)&&startup_profile_selectable(6)&&!startup_profile_selectable(7),"startup profile index gate");
    expect(rejects([&]{(void)startup_preset(presets[2]);}),"manual-only ECO170");
    expect(startup_manual_combo(5)==5&&startup_manual_combo(6)==7,"startup Default maps to manual Default not ECO170");
    auto default_boot=startup_preset(presets[3]);
    expect(default_boot.use_fused&&!default_boot.needs_tune(),"Default startup changes only limits");
    expect(startup_target(default_boot,before,fused,{},{}).limits==LimitValues{200,160,225},"startup Default from current fuses");
    auto default_alt=startup_target(default_boot,before,LimitRequest{180000,140000,210000},{},{});
    expect(default_alt.limits==LimitValues{180,140,210}&&!default_alt.tune,"startup Default rereads fuses and preserves CO");
    expect(rejects([&]{(void)startup_target(default_boot,before,LimitRequest{200000,{},225000},{},{});}),"startup Default without fuse blocked");
    expect(startup_target(default_boot,disabled_limits,fused,{},{}).limits==LimitValues{200,160,225},"Default recovery from old Disabled");
    auto auto_preset=startup_preset(presets[1]);
    auto original_tune=tune;original_tune[1]=5500;
    auto auto_target=startup_target(auto_preset,before,fused,original_tune,95.0);
    expect(auto_target.limits==presets[1].limits&&auto_target.tune&&(*auto_target.tune)[1]==5750&&(*auto_target.tune)[3]==-20,"startup preset preserves CO");
    expect(rejects([&]{(void)startup_target(auto_preset,before,LimitRequest{},original_tune,95.0);}),"startup missing fuse");
    expect(rejects([&]{(void)startup_target(auto_preset,before,fused,{},95.0);}),"startup missing advanced readback");
    expect(rejects([&]{(void)startup_target(auto_preset,before,fused,original_tune,90.0);}),"startup temperature fuse");
    auto custom_target_tune=tune;custom_target_tune[3]=-18;
    StartupProfile custom_auto{{LimitValues{88,75,150},custom_target_tune},std::nullopt};
    expect(startup_target(custom_auto,before,fused,tune,95.0).tune==custom_target_tune,"startup custom full target");
    StartupProfile limits_only{{LimitValues{88,75,150},std::nullopt},std::nullopt};
    expect(!startup_target(limits_only,eco170_limits,fused,{},{}).tune,"startup ordinary recovery and legacy profile");
    StartupProfile overlimit{{eco170_limits,std::nullopt},std::nullopt};
    expect(rejects([&]{validate_startup_record(overlimit);}),"startup custom experimental blocked");
    const WriteTarget boot_before{before,original_tune};
    WriteTarget hardware=boot_before;
    int setters=0;
    auto read_boot=[&]{return hardware;};
    auto set_boot_limit=[&](unsigned i,unsigned v){++setters;hardware.limits[i]=v;};
    auto set_boot_tune=[&](unsigned i,int v){++setters;(*hardware.tune)[i]=v;};
    execute_startup_profile(boot_before,auto_target,read_boot,set_boot_limit,set_boot_tune,[]{});
    expect(setters==4&&hardware.limits==auto_target.limits&&hardware.tune==auto_target.tune,"startup full transaction without file output");
    execute_startup_profile(auto_target,auto_target,read_boot,set_boot_limit,set_boot_tune,[]{});
    expect(setters==4,"already active startup target no write");
    hardware=boot_before;hardware.limits[0]++;setters=0;
    expect(rejects([&]{execute_startup_profile(boot_before,auto_target,read_boot,set_boot_limit,set_boot_tune,[]{});})&&setters==0,"startup stale state stops before writes");
    hardware=boot_before;
    expect(rejects([&]{execute_startup_profile(boot_before,auto_target,read_boot,
        [&](unsigned,unsigned){++setters;},set_boot_tune,[]{});})&&setters==1,"startup missing readback no setter retry");
    hardware=boot_before;setters=0;
    expect(rejects([&]{execute_startup_profile(boot_before,auto_target,read_boot,
        [&](unsigned i,unsigned v){++setters;hardware.limits[i]=v;hardware.limits[2]++;},set_boot_tune,[]{});})&&setters==1,"startup unexpected change stops transaction");
    std::cout<<(errors?"FAIL":"PASS")<<"\n";return errors?1:0;
}
