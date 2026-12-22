// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <string>
#include <stdexcept>
#include <string_view>

namespace zen::ui {
inline std::wstring startup_command(std::wstring_view executable) {
    if(executable.empty()||executable.find(L'"')!=std::wstring_view::npos||
       executable.find(L'\0')!=std::wstring_view::npos)
        throw std::runtime_error("Invalid startup executable path");
    std::wstring cmd=L"\""+std::wstring(executable)+L"\" --startup";
    if(cmd.size()>260)throw std::runtime_error("Startup command exceeds the Windows Run limit");
    return cmd;
}
enum class StartupPresentation { normal_window, minimized_window, tray_icon };
inline constexpr StartupPresentation startup_presentation(bool minimize_on_start,bool use_tray) {
    if(!minimize_on_start)return StartupPresentation::normal_window;
    return use_tray?StartupPresentation::tray_icon:StartupPresentation::minimized_window;
}
}
