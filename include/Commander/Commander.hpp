#pragma once
#include "IO/Keyboard.hpp"

namespace Commander 
{
    void handleCommander();
    bool executeCommand(const char* command);
    void printMemory();
    void printFetch();
}