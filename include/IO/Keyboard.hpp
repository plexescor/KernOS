#pragma once

#include <cstdint>
namespace IO
{
    namespace Keyboard
    {
        char translateScanCode(uint8_t code);
        uint8_t getScanCode();
        char getChar();
        void handleKeyboardInterrupt();
    }
}
