// Kernel/Prelude.hpp
#pragma once

#include "TTY/TTY.hpp"

[[noreturn]] inline void kpanic(const char* message)
{
    TTY::putString("[PANIC] ", TTY::Color::RED);
    TTY::putString(message, TTY::Color::WHITE);
    asm volatile("cli");
    for (;;) { asm volatile("hlt"); }
}