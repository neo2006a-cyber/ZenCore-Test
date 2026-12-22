// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <algorithm>
#include <cstdlib>
namespace zen::ui {
inline constexpr int window_width=516, window_height=519;
struct CoCell {int x,y,w;};
// Slot/8 selects CCD in SMU commands; slot%8 is the core within it.
// The global SMU slot number is preserved in the visible label.
inline constexpr CoCell co_cell(unsigned slot){
    return {70+53*int(slot%8),211+42*int(slot/8),49};
}

inline constexpr std::array<int,10> scales{0,70,75,80,90,100,125,150,175,200};
inline int scale_index(int value){for(unsigned i=0;i<scales.size();++i)if(scales[i]==value)return int(i);return 0;}
inline int pixels(int n,int scale,int dpi){
    auto factor=scale?scale:dpi;auto denominator=scale?100:96;
    return (n*factor+denominator/2)/denominator;
}
// Polling stops only when the window is hidden (tray) or a dialog is open.
inline constexpr bool poll_allowed(bool ready,bool visible,bool minimized,bool foreground,bool modal,bool closing){
    (void)minimized;(void)foreground;
    return ready&&visible&&!modal&&!closing;
}
struct Rect {long l,t,r,b;};
struct Snap {
    long dx{},dy{},threshold;
    bool x_set=false,y_set=false;
    explicit Snap(long t):threshold(t){}
    void x(long delta){if(std::abs(delta)<=threshold&&(!x_set||std::abs(delta)<std::abs(dx))){dx=delta;x_set=true;}}
    void y(long delta){if(std::abs(delta)<=threshold&&(!y_set||std::abs(delta)<std::abs(dy))){dy=delta;y_set=true;}}
    void work(const Rect& a,const Rect& b){
        x(b.l-a.l);x(b.r-a.r);y(b.t-a.t);y(b.b-a.b);
    }
    void window(const Rect& a,const Rect& b){
        // Only snap to neighbors that overlap along the perpendicular axis.
        if(a.t<b.b+threshold&&a.b>b.t-threshold){
            x(b.l-a.r);x(b.r-a.l);x(b.l-a.l);x(b.r-a.r);
        }
        if(a.l<b.r+threshold&&a.r>b.l-threshold){
            y(b.t-a.b);y(b.b-a.t);y(b.t-a.t);y(b.b-a.b);
        }
    }
};
}
