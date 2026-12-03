# Toolchain
CXX     := g++
AS      := nasm
LD      := ld
OBJCOPY := objcopy

# Flags (-MMD -MP auto-generates .d files so editing any .hpp triggers recompilation)
CXXFLAGS := \
	-ffreestanding -fno-stack-protector -fno-stack-check \
	-fno-lto -fno-PIC -fno-PIE \
	-fno-exceptions -fno-rtti \
	-m64 -mno-80387 -mno-mmx -mno-sse -mno-sse2 -mno-red-zone -mcmodel=kernel \
	-std=c++23 -Wall -Wextra -O2 \
	-Iinclude -Ilimine -Iinclude_Drivers -include include/Kernel/Prelude.hpp \
	-MMD -MP

ASFLAGS := -f elf64

LDFLAGS := \
	-nostdlib -static -m elf_x86_64 \
	-z max-page-size=0x1000 \
	-no-pie \
	-T linker.ld

# Auto-discover all .cpp and .asm files recursively
SRCS_CXX_SRC     := $(shell find src -name '*.cpp')
SRCS_CXX_DRIVERS := $(shell find drivers -name '*.cpp')
SRCS_ASM_SRC     := $(shell find src -name '*.asm')
SRCS_ASM_DRIVERS := $(shell find drivers -name '*.asm')

# Map sources -> build/*.o
OBJS := \
	$(patsubst src/%.cpp,build/%.o,$(SRCS_CXX_SRC)) \
	$(patsubst drivers/%.cpp,build/drivers/%.o,$(SRCS_CXX_DRIVERS)) \
	$(patsubst src/%.asm,build/%.asm.o,$(SRCS_ASM_SRC)) \
	$(patsubst drivers/%.asm,build/drivers/%.asm.o,$(SRCS_ASM_DRIVERS)) \
	Fonts/Font.o

# Generated header dependency files
DEPS := $(OBJS:.o=.d)

# Targets
.PHONY: all iso run clean

all: build/Kernel.elf

# Link
build/Kernel.elf: $(OBJS) linker.ld
	$(LD) $(LDFLAGS) $(OBJS) -o $@

# Compile C++ (src/ and drivers/)
build/%.o: src/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/drivers/%.o: drivers/%.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Assemble NASM (src/ and drivers/)
build/%.asm.o: src/%.asm
	mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

build/drivers/%.asm.o: drivers/%.asm
	mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

# Embed PSF font
Fonts/Font.o: Fonts/Font.psf
	$(OBJCOPY) -I binary -O elf64-x86-64 -B i386:x86-64 $< $@

# Include auto-generated header dependencies
-include $(DEPS)

# ISO
iso: build/Kernel.elf
	mkdir -p isoRoot/boot/limine
	mkdir -p isoRoot/EFI/BOOT
	cp build/Kernel.elf             isoRoot/boot/Kernel.elf
	cp limine.conf                  isoRoot/boot/limine/limine.conf
	cp limine/limine-bios.sys       isoRoot/boot/limine/
	cp limine/limine-bios-cd.bin    isoRoot/boot/limine/
	cp limine/limine-uefi-cd.bin    isoRoot/boot/limine/
	cp limine/BOOTX64.EFI           isoRoot/EFI/BOOT/BOOTX64.EFI
	cp limine/BOOTIA32.EFI          isoRoot/EFI/BOOT/BOOTIA32.EFI
	xorriso -as mkisofs \
		-b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		--efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		isoRoot -o KernOS.iso
	./limine/limine bios-install KernOS.iso
	
run: iso
	cp /usr/share/edk2/x64/OVMF_VARS.4m.fd ./MY_VARS.fd
	qemu-system-x86_64 \
		-machine q35 \
		-cpu host \
		-enable-kvm \
		-drive if=pflash,format=raw,readonly=on,file=/usr/share/edk2/x64/OVMF_CODE.4m.fd \
		-drive if=pflash,format=raw,file=./MY_VARS.fd \
		-cdrom KernOS.iso \
		-drive file=nvme_disk.img,if=none,id=nvme0 \
		-device nvme,drive=nvme0,serial=kernos0 \
		-m 2G \
		-monitor stdio \
		-display gtk,grab-on-hover=on

clean:
	rm -rf build isoRoot KernOS.iso Fonts/Font.o