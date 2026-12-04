#pragma once
#include "IO/Keyboard.hpp"
#include "Type/KString.hpp"

namespace Commander 
{
    void handleCommander();
    bool executeCommand(const KString& command);
    void printMemory();
    void printFetch();
}