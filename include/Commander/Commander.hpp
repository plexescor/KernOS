#pragma once
#include "IO/Keyboard.hpp"
#include "Libc/String.hpp"

using namespace Libc::String;
namespace Commander 
{
    void handleCommander();
    bool executeCommand(const KString& command);
    void printMemory();
    void printFetch();
}