// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "startup.hpp"
#include "pawn.hpp"
#include <filesystem>
#include <shellapi.h>

namespace zen::ui {
inline constexpr wchar_t startup_key[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t startup_name[]=L"ZenCore-Test";
inline std::filesystem::path executable_path() {
    std::wstring path(32768,L'\0');
    DWORD n=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if(!n||n>=path.size())throw std::runtime_error("Cannot resolve executable path");
    path.resize(n);
    return std::filesystem::path(path);
}
inline bool launched_at_logon() {
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return false;
    bool from_startup=false;
    for(int i=1;i<argc;++i)if(std::wstring_view(argv[i])==L"--startup")from_startup=true;
    LocalFree(argv);
    return from_startup;
}
inline bool startup_registered(const std::filesystem::path& executable) {
    std::wstring expected;
    try{expected=startup_command(executable.native());}catch(...){return false;}
    wchar_t current[512]{};
    DWORD size=sizeof(current);
    const auto rc=RegGetValueW(HKEY_CURRENT_USER,startup_key,startup_name,RRF_RT_REG_SZ,
        nullptr,current,&size);
    if(rc==ERROR_FILE_NOT_FOUND||rc==ERROR_PATH_NOT_FOUND||rc==ERROR_MORE_DATA||
       rc==ERROR_UNSUPPORTED_TYPE)return false;
    if(rc!=ERROR_SUCCESS)winfail("Read startup registration",static_cast<DWORD>(rc));
    return _wcsicmp(current,expected.c_str())==0;
}
inline void set_startup_registration(const std::filesystem::path& executable,bool enabled) {
    LSTATUS result=ERROR_SUCCESS;
    if(enabled){
        const auto cmd=startup_command(executable.native());
        result=RegSetKeyValueW(HKEY_CURRENT_USER,startup_key,startup_name,REG_SZ,
            cmd.c_str(),static_cast<DWORD>((cmd.size()+1)*sizeof(wchar_t)));
    }else{
        // Do not remove a registration for another copy of ZenCore.
        if(!startup_registered(executable))return;
        result=RegDeleteKeyValueW(HKEY_CURRENT_USER,startup_key,startup_name);
        if(result==ERROR_FILE_NOT_FOUND||result==ERROR_PATH_NOT_FOUND)return;
    }
    if(result!=ERROR_SUCCESS)winfail("Set startup registration",static_cast<DWORD>(result));
}
// Never overwrite a configuration already present beside the executable.
inline bool prepare_portable_ini(const std::filesystem::path& ini,const std::filesystem::path& old_ini) {
    if(!std::filesystem::exists(ini)&&!old_ini.empty()&&old_ini!=ini&&std::filesystem::is_regular_file(old_ini)){
        if(!CopyFileW(old_ini.c_str(),ini.c_str(),TRUE)){
            const auto code=GetLastError();
            if(code!=ERROR_FILE_EXISTS&&code!=ERROR_ALREADY_EXISTS)winfail("Migrate INI",code);
        }
    }
    bool existed=std::filesystem::exists(ini);
    Handle file(CreateFileW(ini.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(!file.valid())winfail("Open portable INI");
    return !existed;
}
}
