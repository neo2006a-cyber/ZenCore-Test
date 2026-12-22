// SPDX-License-Identifier: GPL-3.0-only
// Color values from the user-owned SendToNAS_Fix4_CompactTabs project.
#pragma once
#include <windows.h>
namespace zen::ui {
struct Palette { const wchar_t* name; COLORREF bg,field,button,fg,value,accent,bottom; };
inline constexpr Palette palettes[]={
{L"ASUS ROG",RGB(33,8,7),RGB(16,16,16),RGB(41,24,25),RGB(229,215,212),RGB(229,190,186),RGB(184,39,50),RGB(19,12,12)},
{L"Black",RGB(0,0,0),RGB(16,16,16),RGB(32,32,32),RGB(224,224,224),RGB(185,209,229),RGB(69,100,126),RGB(0,0,0)},
{L"Burnt Orange",RGB(38,23,30),RGB(50,37,44),RGB(68,48,57),RGB(216,184,168),RGB(212,147,131),RGB(147,91,75),RGB(38,23,30)},
{L"Dark Mint Gradient",RGB(23,27,55),RGB(25,45,62),RGB(35,58,77),RGB(218,225,238),RGB(143,205,185),RGB(48,102,105),RGB(12,33,55)},
{L"Dark Mint",RGB(31,32,41),RGB(44,45,53),RGB(53,55,65),RGB(222,222,228),RGB(143,205,185),RGB(48,102,105),RGB(31,32,41)},
{L"Dark",RGB(43,44,52),RGB(54,55,64),RGB(65,67,78),RGB(224,224,232),RGB(155,188,233),RGB(69,106,156),RGB(43,44,52)},
{L"Light",RGB(247,247,247),RGB(255,255,255),RGB(231,231,231),RGB(32,32,32),RGB(32,32,32),RGB(32,95,132),RGB(247,247,247)},
{L"Retro Wave",RGB(31,13,58),RGB(48,32,71),RGB(68,43,88),RGB(228,183,170),RGB(209,140,174),RGB(134,80,128),RGB(31,13,58)}
};
inline constexpr COLORREF palette_borders[]={RGB(96,37,37),RGB(48,48,48),RGB(89,64,73),RGB(48,72,91),RGB(59,66,73),RGB(69,72,84),RGB(204,204,204),RGB(104,69,104)};
inline COLORREF mix(COLORREF a,COLORREF b,int n,int d){return RGB((GetRValue(a)*(d-n)+GetRValue(b)*n)/d,(GetGValue(a)*(d-n)+GetGValue(b)*n)/d,(GetBValue(a)*(d-n)+GetBValue(b)*n)/d);}
}
