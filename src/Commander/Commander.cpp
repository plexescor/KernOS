#include "Commander/Commander.hpp"
#include "IO/Keyboard.hpp"
#include "Memory/VirtualMemoryManager.hpp"
#include "TTY/TTY.hpp"

#include "Libc/String.hpp" 

static char wordBuffer[128] = {'\0'};
static int bufferIndex = 0;

extern VirtualMemoryManager* vmm_G;
extern const char* uint64ToString(uint64_t value, char* bufferOut, int bufferSize);

void Commander::handleCommander()
{
    char current = IO::Keyboard::getChar();
    // nothing pressed, keep wordBuffer filled
    if (current == '\0') return;

    if (current == '\n')
    {
        wordBuffer[bufferIndex] = '\0';
        // TTY::putString(wordBuffer, TTY::Color::WHITE);
        TTY::putString("\n", TTY::Color::WHITE);

        // TODO execute command
        executeCommand(wordBuffer);
        bufferIndex = 0;
        wordBuffer[0] = '\0';
        return;
    }

    // TODO add backspace support

    if (bufferIndex < 127)
    {
        wordBuffer[bufferIndex++] = current;
        wordBuffer[bufferIndex] = '\0';
        char echo[2] = { current, '\0' };
        TTY::putString(echo, TTY::Color::SILVER, TTY::Color::BLACK);
    }
}

bool Commander::executeCommand(const char* command)
{
    if (Libc::String::kstrcmp(command, "test") == 0)
    {
        // TTY::putString("[COMMANDER] ", TTY::Color::CYAN);
        TTY::putString("Command 'test' tested successfully\n", TTY::Color::WHITE);
        return true;
    }
    if (Libc::String::kstrcmp(command, "fetch") == 0)
    {

    }
    TTY::putString("[COMMANDER] Running the command failed!\n", TTY::Color::WHITE);
    return false;
}