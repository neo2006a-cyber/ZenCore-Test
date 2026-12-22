// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "tune_control.hpp"
#include <cstdint>
#include <stdexcept>
#include <string>

namespace zen {
class Win32Failure : public std::runtime_error {
public:
    const uint32_t code;
    Win32Failure(const char* operation,uint32_t number)
        : std::runtime_error(std::string(operation)+" (Win32 "+std::to_string(number)+")"),code(number) {}
};
// Scope this helper exclusively to PM-table transfer requests, never to
// setters, getters with side effects, or the whole write transaction.
template<class Transfer,class Delay>
void retry_pm_transfer(Transfer transfer,Delay delay) {
    constexpr unsigned max_attempts=4;
    for(unsigned attempt=1;;++attempt) {
        try{transfer();return;}
        catch(const Win32Failure& e) {
            // ERROR_INTERNAL_ERROR (the reported error), ERROR_BUSY,
            // ERROR_RETRY. No retry for access denied or bad arguments.
            if(attempt>=max_attempts||(e.code!=1359&&e.code!=170&&e.code!=1237))throw;
            delay(attempt);
        }
    }
}

enum class ReadbackState { waiting, mismatch, matched };
struct WriteTarget {
    LimitValues limits{};
    std::optional<TuneValues> tune;
    ReadbackState compare(const std::optional<LimitValues>& actual_limits,
                          const std::optional<TuneValues>& actual_tune)const {
        if(!actual_limits)return ReadbackState::waiting;
        if(*actual_limits!=limits)return ReadbackState::mismatch;
        if(tune){
            if(!actual_tune)return ReadbackState::waiting;
            if(*actual_tune!=*tune)return ReadbackState::mismatch;
        }
        return ReadbackState::matched;
    }
};
}
