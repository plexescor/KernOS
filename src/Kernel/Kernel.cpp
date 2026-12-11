#include "Filesystem/VirtualFilesystem.hpp"
#include "Framebuffer/Framebuffer.hpp"
#include "Libc/Memory.hpp"
#include "Type/Result.hpp"
#include "TTY/TTY.hpp"
#include "GDT/GDT.hpp"
#include "IDT/IDT.hpp"
#include "CPU/APIC.hpp"
#include "CPU/ACPI.hpp"
#include "Memory/PhysicalMemoryManager.hpp"
#include "Memory/VirtualMemoryManager.hpp"
#include "Commander/Commander.hpp"

#include "Type/KString.hpp"

#include "limine.h"

#include "Drivers/IO/NVMe.hpp"
#include "Drivers/Filesystem/KoreFS.hpp"

using ConstructorFunc = void (*)();

extern "C" ConstructorFunc __init_array_start[];
extern "C" ConstructorFunc __init_array_end[];

void callGlobalConstructors() 
{
    for (ConstructorFunc* func = __init_array_start; func < __init_array_end; ++func) 
    {
        if (*func != nullptr) 
        {
            (*func)();
        }
    }
}

extern "C" 
{
    void* __dso_handle = nullptr;

    int __cxa_atexit(void (*destructor)(void*), void* arg, void* dso) 
    { 
        (void)destructor; (void)arg; (void)dso;
        // Kernels don't exit, so we can safely ignore destructor registration
        return 0;
    }

    int __cxa_guard_acquire(uint64_t* guard) 
    {
        return !(*reinterpret_cast<char*>(guard));
    }

    void __cxa_guard_release(uint64_t* guard) 
    {
        *reinterpret_cast<char*>(guard) = 1;
    }
}

PhysicalMemoryManager* pmm_G = nullptr;
VirtualMemoryManager* vmm_G = nullptr;

static void halt()
{
	while (true)
	{
		__asm__ ("hlt");

	}
}

const char* errorToString(Error err)
{
    switch (err)
    {
        case Error::NONE: return "NONE";
        case Error::NULL_POINTER: return "NULL_POINTER";
        case Error::FILE_NOT_FOUND: return "FILE_NOT_FOUND";
        case Error::OUT_OF_MEMORY: return "OUT_OF_MEMORY";
        case Error::OUT_OF_RANGE: return "OUT_OF_RANGE";
        case Error::OBJECT_NOT_FOUND: return "OBJECT_NOT_FOUND";
        case Error::OBJECT_ALREADY_EXISTS: return "OBJECT_ALREADY_EXISTS";
        case Error::DATA_STRUCTURE_EMPTY: return "DATA_STRUCTURE_EMPTY";
        case Error::DATA_STRUCTURE_FULL: return "DATA_STRUCTURE_FULL";
        case Error::DISK_WRITE_ERROR: return "DISK_WRITE_ERROR";
        case Error::DISK_READ_ERROR: return "DISK_READ_ERROR";
        case Error::DISK_UNKNOWN_ERROR: return "DISK_UNKNOWN_ERROR";
        case Error::NO_MATCH: return "NO_MATCH";
        case Error::FOLDER_EXPECTED: return "FOLDER_EXPECTED";
        case Error::DISK_FREE_REGION_FULL: return "DISK_FREE_REGION_FULL";
        case Error::DATA_STRUCTURE_MAX_LENGTH_EXCEEDED: return "DATA_STRUCTURE_MAX_LENGTH_EXCEEDED";
        case Error::UNKNOWN_ERROR: return "UNKNOWN_ERROR";
        default: return "INVALID_ERROR_VALUE";
    }
}

void debugPrintU64(uint64_t value, TTY::Color color)
{
    char buf[21];
    int i = 20;
    buf[i] = '\0';
    if (value == 0) { buf[--i] = '0'; }
    while (value > 0) { buf[--i] = '0' + (value % 10); value /= 10; }
    TTY::putString(&buf[i], color);
}

#include <stdint.h>
// TODO; Change all acronyms to uppercase
KString uint64ToString(uint64_t value)
{
    char bufferOut[21];
    int index = 20;
    bufferOut[index] = '\0';

    if (value == 0)
    {
        bufferOut[--index] = '0';
        return KString(&bufferOut[index]);
    }

    while (value > 0)
    {
        index--;
        bufferOut[index] = '0' + (value % 10);
        value /= 10;
    }

    return KString(&bufferOut[index]);
}

KString uint64ToHex(uint64_t value)
{
    char buffer[19];
    const char* digits = "0123456789ABCDEF";

    buffer[0] = '0';
    buffer[1] = 'x';

    for (int i = 0; i < 16; i++)
        buffer[2 + i] = digits[(value >> (60 - i * 4)) & 0xF];

    buffer[18] = '\0';
    return KString(buffer);
}

extern "C" void kernelMain()
{
    // NO MATTER WHAT HAPPENS, DONT REMOVE THIS NEW LINE PRINT
    // ITS INTENTIONAL SO THE OUTPUT STARTS FROM THE 1ST LINE ON SCREEN
    TTY::putString("\n", TTY::Color::WHITE);

    // __asm__("cli");

    // Boot
    TTY::putString("[BOOT] ", TTY::Color::CYAN);
    TTY::putString("Starting KernOS...\n", TTY::Color::WHITE);

    if (!Framebuffer::checkFramebuffer())
        halt();

    // GDT
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Initializing GDT...\n", TTY::Color::WHITE);

    GDT::init();

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("GDT initialized successfully.\n", TTY::Color::WHITE);

    // IDT
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Initializing IDT...\n", TTY::Color::WHITE);

    IDT::init();

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("IDT initialized successfully.\n", TTY::Color::WHITE);

    // Physical Memory Manager
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Initializing Physical Memory Manager...\n", TTY::Color::WHITE);

    PhysicalMemoryManager pmm;

    struct limine_memmap_response* memoryMap = pmm.getMemoryMap_Limine();

    // Virtual Memory Manager
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Initializing Virtual Memory Manager...\n", TTY::Color::WHITE);

    struct limine_hhdm_response* hddmResponse = pmm.getHDDM();

    VirtualMemoryManager vmm(&pmm, memoryMap, hddmResponse);

    pmm_G = &pmm;
    vmm_G = &vmm;
    // Heap mapping
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Mapping kernel heap...\n", TTY::Color::WHITE);

    uint64_t heapPages = KERNEL_HEAP_INITIAL / 4096;

    for (uint64_t page = 0; page < heapPages; page++)
    {
        uint64_t virtualAddress = KERNEL_HEAP_START + (page * 4096);
        Result<uint64_t> physicalAddress = pmm.allocFrame();

        if (!physicalAddress && physicalAddress.error() == Error::OUT_OF_MEMORY)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("Out of physical memory while mapping heap!\n", TTY::Color::WHITE);
            halt();
        }
        else if (!physicalAddress)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("Unknown error while mapping heap!\n", TTY::Color::WHITE);
            halt();
        }

        vmm.mapPage(virtualAddress, physicalAddress.value(), PAGE_PRESENT | PAGE_WRITABLE);
    }

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Kernel heap mapped successfully.\n", TTY::Color::WHITE);

    bool heapInitResult = Libc::Memory::kmallocInit(KERNEL_HEAP_START, KERNEL_HEAP_INITIAL);
    if (!heapInitResult)
    {
        TTY::putString("[FAIL] ", TTY::Color::RED);
        TTY::putString("Kernel heap initialization failed. System halted.\n", TTY::Color::WHITE);
        halt();
    }
    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Kernel heap initialised successfully with size: ", TTY::Color::WHITE);
    TTY::putString(uint64ToString(KERNEL_HEAP_INITIAL/(1024)) + " Kilobytes\n", TTY::Color::YELLOW);

    TTY::putString("[TEST] ", TTY::Color::CYAN);
    TTY::putString("Allocating physical frame...\n", TTY::Color::WHITE);

    Result<uint64_t> memory = pmm.allocFrame();

    if (!memory && memory.error() == Error::OUT_OF_MEMORY)
    {
        TTY::putString("[FAIL] ", TTY::Color::RED);
        TTY::putString("OOM while allocating physical frame!\n", TTY::Color::WHITE);
        halt();
    }
    else if (!memory)
    {
        TTY::putString("[FAIL] ", TTY::Color::RED);
        TTY::putString("Physical frame allocation failed due to unknown error!\n", TTY::Color::WHITE);
        halt();
    }

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Physical frame allocated at: ", TTY::Color::WHITE);
    TTY::putString(uint64ToHex(memory.value()) + "\n", TTY::Color::PURPLE);

    pmm.freeFrame(memory.value());

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Physical frame freed.\n", TTY::Color::WHITE);

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Virtual Memory Manager initialized.\n", TTY::Color::WHITE);

    // ACPI
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Initializing ACPI...\n", TTY::Color::WHITE);
    if (!CPU::ACPI::ACPI_Initialise())
    {
        halt();
    }

    // LAPIC

    // TTY::putString("[INIT] ", TTY::Color::CYAN);
    // TTY::putString("Initializing Local APIC...\n", TTY::Color::WHITE);

    // if (!CPU::APIC::initialiseLAPIC())
    // {
    //     TTY::putString("[FAIL] ", TTY::Color::RED);
    //     TTY::putString("LAPIC initialization failed. System halted.\n", TTY::Color::WHITE);
    //     halt();
    // }

    // TTY::putString("[ OK ] ", TTY::Color::LIME);
    // TTY::putString("Local APIC initialized.\n", TTY::Color::WHITE);

    // Keyboard interrupts
    TTY::putString("[INIT] ", TTY::Color::CYAN);
    TTY::putString("Setting up keyboard interrupts...\n", TTY::Color::WHITE);

    CPU::APIC::IOAPICSetupKeyboard(0x21, 0);

    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Keyboard interrupt configured.\n", TTY::Color::WHITE);

    __asm__("sti");

    if (!Drivers::IO::NVMe::initialise()) halt();
    // Do a test now
    // if (!Drivers::IO::NVMe::API::zeroOutSectors(1, 4095)) halt();
    // TTY::putString("[ OK ] ", TTY::Color::LIME);
    // TTY::putString("Zeroed out the first LBA of the NVMe.\n", TTY::Color::WHITE);

    VirtualFileSystem::VirtualFileSystemManager vfs(Drivers::Filesystem::KoreFS::getVFSDriver());
    if (!(vfs.initialise()))
    {
        TTY::putString("[FAIL] ", TTY::Color::RED);
        TTY::putString("VFS with KoreFS failed to initialise!.\n", TTY::Color::WHITE);
        halt();
    }
    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("Filesystem KoreFS intialised...\n", TTY::Color::WHITE);

    TTY::init();
    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("TTY initialised...\n", TTY::Color::WHITE);
    
    // Finished
    TTY::putString("[ OK ] ", TTY::Color::LIME);
    TTY::putString("All initialization stages completed.\n", TTY::Color::WHITE);

    TTY::putString("[BOOT] ", TTY::Color::CYAN);
    TTY::putString("Welcome to KernOS! Try typing...\n", TTY::Color::WHITE);

    callGlobalConstructors(); // may need to mess with initialisation order

    {
        Result<void> result = vfs.createDirectory(KString("/"), KString("home"));
        if (!result)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("Create directory failed due to unknown reason!\n", TTY::Color::WHITE);
        }
        else
        {
            TTY::putString("[PASS] ", TTY::Color::LIME);
            TTY::putString("Create directory succeeded!\n", TTY::Color::WHITE);
        }
    }

    {
        Result<void> result = vfs.createDirectory(KString("/home/"), KString("major"));
        if (!result)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("Create directory failed: ", TTY::Color::WHITE);
            TTY::putString(errorToString(result.error()), TTY::Color::RED);
            TTY::putString("\n", TTY::Color::WHITE);
        }
        else
        {
            TTY::putString("[PASS] ", TTY::Color::LIME);
            TTY::putString("Create directory succeeded!\n", TTY::Color::WHITE);
        }
    }
    
    {
        Result<void> existsResult = vfs.directoryExists(KString("/"), KString("home"));
        if (!existsResult)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("directoryExists check failed!\n", TTY::Color::WHITE);
        }
        else
        {
            TTY::putString("[PASS] ", TTY::Color::LIME);
            TTY::putString("directoryExists confirms 'home' exists!\n", TTY::Color::WHITE);
        }
    }

    {
        Result<void> existsResult = vfs.directoryExists(KString("/home/"), KString("major"));
        if (!existsResult)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("directoryExists check failed!\n", TTY::Color::WHITE);
        }
        else
        {
            TTY::putString("[PASS] ", TTY::Color::LIME);
            TTY::putString("directoryExists confirms 'major' exists!\n", TTY::Color::WHITE);
        }
    }
    
    {
        Result<void> deleteResult = vfs.deleteDirectory(KString("/"), KString("home"));
        if (!deleteResult)
        {
            TTY::putString("[FAIL] ", TTY::Color::RED);
            TTY::putString("deleteDirectory delete failed!\n", TTY::Color::WHITE);
        }
        else
        {
            TTY::putString("[PASS] ", TTY::Color::LIME);
            TTY::putString("deleteDirectory delete passed!\n", TTY::Color::WHITE);
        }
    }
    
    while (true)
    {
        Commander::handleCommander();
        __asm__("hlt");
    }
}
