#include "Commander/Commander.hpp"
#include "IO/Keyboard.hpp"
#include "Memory/PhysicalMemoryManager.hpp"
#include "Memory/VirtualMemoryManager.hpp"
#include "TTY/TTY.hpp"

#include "Libc/String.hpp" 
#include "Libc/Memory.hpp"

#include <cpuid.h> // dw fine, gcc ftg
#include <cstddef>

#include "limine.h"

static volatile limine_bootloader_info_request bootloader_info_request = 
{
    .id = LIMINE_BOOTLOADER_INFO_REQUEST,
    .revision = 0,
    .response = nullptr
};

static char wordBuffer[128] = {'\0'};
static int bufferIndex = 0;

extern PhysicalMemoryManager* pmm_G;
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

static void getCPUBrand(char out[49])
{
    uint32_t* ptr = reinterpret_cast<uint32_t*>(out);
    uint32_t maxLeaf = 0, unused = 0;

    __get_cpuid(0x80000000, &maxLeaf, &unused, &unused, &unused);
    if (maxLeaf < 0x80000004) {
        out[0] = 'x'; out[1] = '8'; out[2] = '6'; out[3] = '\0';
        return;
    }

    __get_cpuid(0x80000002, &ptr[0], &ptr[1], &ptr[2],  &ptr[3]);
    __get_cpuid(0x80000003, &ptr[4], &ptr[5], &ptr[6],  &ptr[7]);
    __get_cpuid(0x80000004, &ptr[8], &ptr[9], &ptr[10], &ptr[11]);
    out[48] = '\0';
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
        printFetch();
        return true;
    }

    if (Libc::String::kstrcmp(command, "mem") == 0)
    {
        printMemory();
        return true;
    }

    TTY::putString("[COMMANDER] Running the command failed!\n", TTY::Color::WHITE);
    return false;
}

void Commander::printFetch()
{
    char cpuName[49];
    getCPUBrand(cpuName);

    // Convert bytes & 4KB pages to MiB
    uint64_t totalMB = pmm_G ? (pmm_G->totalUsable / (1024 * 1024)) : 0;
    uint64_t usedMB  = pmm_G ? ((pmm_G->usedPages * 4096) / (1024 * 1024)) : 0;

    char usedBuf[21];
    char totalBuf[21];
    const char* usedStr  = uint64ToString(usedMB, usedBuf, 21);
    const char* totalStr = uint64ToString(totalMB, totalBuf, 21);

    TTY::putString("\n", TTY::Color::WHITE);

    TTY::putString("   _  __                 ___  ____  \n", TTY::Color::CYAN);
    TTY::putString("  | |/ /___ _ __ _ __   / _ \\/ ___|   ", TTY::Color::CYAN);
    TTY::putString("OS:     ", TTY::Color::YELLOW);
    TTY::putString("KernOS x86_64\n", TTY::Color::WHITE);

    TTY::putString("  | ' // _ \\ '__| '_ \\ | | | \\___ \\   ", TTY::Color::CYAN);
    TTY::putString("CPU:    ", TTY::Color::YELLOW);
    TTY::putString(cpuName, TTY::Color::WHITE);
    TTY::putString("\n", TTY::Color::WHITE);

    TTY::putString("  | . \\  __/ |  | | | || |_| |___) |  ", TTY::Color::CYAN);
    TTY::putString("Memory: ", TTY::Color::YELLOW);
    TTY::putString(usedStr, TTY::Color::WHITE);
    TTY::putString(" MiB / ", TTY::Color::WHITE);
    TTY::putString(totalStr, TTY::Color::WHITE);
    TTY::putString(" MiB\n", TTY::Color::WHITE);

    TTY::putString("  |_|\\_\\___|_|  |_| |_| \\___/|____/   ", TTY::Color::CYAN);
    TTY::putString("Disk:   ", TTY::Color::YELLOW);
    TTY::putString("NVMe / KoreFS\n", TTY::Color::WHITE);

    const char* bootloaderName = "Limine";
    const char* bootloaderVer  = "";

    if (bootloader_info_request.response) 
    {
        bootloaderName = bootloader_info_request.response->name;
        bootloaderVer  = bootloader_info_request.response->version;
    }

    TTY::putString("                                      ", TTY::Color::CYAN);
    TTY::putString("Boot:   ", TTY::Color::YELLOW);
    TTY::putString(bootloaderName, TTY::Color::WHITE);
    TTY::putString(" ", TTY::Color::WHITE);
    TTY::putString(bootloaderVer, TTY::Color::WHITE);
    TTY::putString("\n", TTY::Color::WHITE);
    TTY::putString("                                      ", TTY::Color::CYAN);
    TTY::putString("Build:  ", TTY::Color::YELLOW);
    TTY::putString(__DATE__ " " __TIME__ "\n", TTY::Color::WHITE);

    TTY::putString("\n", TTY::Color::WHITE);
}

void Commander::printMemory()
{
    if (!pmm_G) return;

    char buf[21];

    // Used
    TTY::putString("Used:  ", TTY::Color::CYAN);
    TTY::putString(uint64ToString(pmm_G->usedPages, buf, 21), TTY::Color::WHITE);
    TTY::putString(" pages (", TTY::Color::SILVER);
    TTY::putString(uint64ToString(pmm_G->usedPages / 256, buf, 21), TTY::Color::YELLOW);
    TTY::putString(" MiB)\n", TTY::Color::SILVER);

    // Free
    TTY::putString("Free:  ", TTY::Color::CYAN);
    TTY::putString(uint64ToString(pmm_G->freePages, buf, 21), TTY::Color::WHITE);
    TTY::putString(" pages (", TTY::Color::SILVER);
    TTY::putString(uint64ToString(pmm_G->freePages / 256, buf, 21), TTY::Color::YELLOW);
    TTY::putString(" MiB)\n", TTY::Color::SILVER);

    // Total
    TTY::putString("Total: ", TTY::Color::CYAN);
    TTY::putString(uint64ToString(pmm_G->totalPages, buf, 21), TTY::Color::WHITE);
    TTY::putString(" pages (", TTY::Color::SILVER);
    TTY::putString(uint64ToString(pmm_G->totalPages / 256, buf, 21), TTY::Color::YELLOW);
    TTY::putString(" MiB)\n", TTY::Color::SILVER);
}