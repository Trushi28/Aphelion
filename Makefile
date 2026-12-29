CROSS_CXX := $(shell command -v x86_64-elf-g++ 2>/dev/null)
CROSS_LD  := $(shell command -v x86_64-elf-ld 2>/dev/null)

CXX := $(if $(CROSS_CXX),$(CROSS_CXX),g++)
LD  := $(if $(CROSS_LD),$(CROSS_LD),ld)
ASM := nasm

KDIR      := kernel
BUILD     := build
ISO_ROOT  := iso_root
LIMINE    := limine
DISK_IMG  := disk.img
DISK_SIZE := 64M
QEMU_FAST ?= $(if $(wildcard /dev/kvm),-accel kvm -accel tcg)
QEMU_SOUNDS = $(shell qemu-system-x86_64 -audiodev help 2>/dev/null)
SOUND_HOME  = $(or $(XDG_RUNTIME_DIR),/run/user/$(shell id -u))
sound_if    = $(if $(wildcard $(1)),$(filter $(2),$(QEMU_SOUNDS)))
AUDIO ?= $(firstword $(call sound_if,$(SOUND_HOME)/pipewire-0,pipewire) $(call sound_if,$(SOUND_HOME)/pulse/native,pa) $(call sound_if,/dev/snd/controlC*,alsa) $(filter coreaudio,$(QEMU_SOUNDS)) none)
MIC ?= 0
QEMU_AUDIO ?= -audiodev $(AUDIO),id=sound -device ich9-intel-hda -device $(if $(filter 1,$(MIC)),hda-duplex,hda-output),audiodev=sound
QEMU_SCREEN ?= $(if $(findstring "virtio-vga",$(shell qemu-system-x86_64 -device help 2>/dev/null)),-vga none -device virtio-vga)
QEMU_ROOM ?= -m 512M $(QEMU_FAST) $(QEMU_SCREEN) -device qemu-xhci -device usb-tablet $(QEMU_AUDIO)
OVMF      ?= $(firstword $(wildcard /usr/share/edk2/x64/OVMF.4m.fd /usr/share/edk2/x64/OVMF.fd /usr/share/edk2/ovmf/OVMF.fd /usr/share/OVMF/OVMF.fd /usr/share/ovmf/OVMF.fd /usr/share/edk2-ovmf/x64/OVMF.fd /usr/share/qemu/OVMF.fd))

LIMINE_REPO   := https://github.com/limine-bootloader/limine.git
LIMINE_BRANCH := v9.x-binary

OPT ?= -O2
PROCESSOR := -march=x86-64 -mtune=generic

.DELETE_ON_ERROR:

QEMU_EXIT ?=

PROFILE      ?= dev
BOOT_DEFAULT ?= shell
MENU_TIMEOUT ?= $(if $(filter usb,$(PROFILE)),5,3)

ifeq ($(filter $(PROFILE),dev usb),)
$(error PROFILE must be dev or usb)
endif
ifeq ($(filter $(BOOT_DEFAULT),shell test),)
$(error BOOT_DEFAULT must be shell or test)
endif
ifneq ($(filter-out halo desk line,$(FACE)),)
$(error FACE must be halo, desk or line)
endif

LIMINE_CONF := $(BUILD)/limine.conf
DEFAULT_INDEX := $(if $(filter shell,$(BOOT_DEFAULT)),1,2)
SHELL_STORAGE_WORD := $(if $(filter usb,$(PROFILE)),usb,auto)
TEST_STORAGE_WORD := $(if $(filter usb,$(PROFILE)),off,auto)
FACE ?= halo
SHELL_CMDLINE := mode=shell storage=$(SHELL_STORAGE_WORD) face=$(FACE)
TEST_SEED ?=
TEST_CMDLINE := mode=test storage=$(TEST_STORAGE_WORD)$(if $(TEST_SEED), sysfuzz_seed=$(TEST_SEED))

define LIMINE_CONF_TEXT
timeout: $(MENU_TIMEOUT)
default_entry: $(DEFAULT_INDEX)
interface_branding: Aphelion

/Aphelion Shell
    protocol: limine
    kernel_path: boot():/boot/kernel.elf
    cmdline: $(SHELL_CMDLINE)

/Aphelion Test
    protocol: limine
    kernel_path: boot():/boot/kernel.elf
    cmdline: $(TEST_CMDLINE)
endef

CXXFLAGS := -std=c++20 $(OPT) $(PROCESSOR) -Wall -Wextra \
            -fno-strict-aliasing -fno-tree-loop-distribute-patterns \
            -ffreestanding -fno-stack-protector -fno-stack-check \
            -fno-lto -fno-pic -fno-pie -fno-exceptions -fno-rtti \
            -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mgeneral-regs-only \
            -mcmodel=kernel -m64 -Wa,--noexecstack \
            -MMD -MP -I$(KDIR)/include -I$(LIMINE)

FPU ?= 1
ifeq ($(FPU),1)
CXXFLAGS += -DAPHELION_FPU=1
endif

FLAGS_STAMP := $(BUILD)/.cxxflags

ASMFLAGS := -f elf64 -I $(KDIR)/data/ -I $(BUILD)/ -I tools/pe-samples/bin/

LDFLAGS := -nostdlib -static -no-pie -z max-page-size=0x1000 \
           -T $(KDIR)/linker.ld

CXX_SOURCES := $(shell find $(KDIR)/src -name '*.cpp')
ASM_SOURCES := $(shell find $(KDIR)/src -name '*.asm')
OBJECTS := $(CXX_SOURCES:%.cpp=$(BUILD)/%.o) $(ASM_SOURCES:%.asm=$(BUILD)/%.o)

KERNEL_ELF := $(BUILD)/kernel.elf
ISO := $(BUILD)/aphelion.iso
TEST_ISO := $(BUILD)/aphelion-test.iso

BUILD_ASM_DEPS := $(BUILD)/$(KDIR)/src/console/fontblob.o

USER_DIR := $(BUILD)/userland
USER_PROGRAMS := hello echo pehost elfhost sysfuzz
USER_CXX ?= g++
USER_FLAGS := -std=c++20 -O2 $(PROCESSOR) -ffp-contract=off -Wall -Wextra -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-pic -fno-pie \
              -fno-threadsafe-statics -nostdlib -static -no-pie -Wl,-z,max-page-size=0x1000 -Wl,-z,norelro -Wl,--build-id=none \
              -I$(KDIR)/include -Iuserland/include
USER_TABLES := -fno-asynchronous-unwind-tables -fno-unwind-tables
USER_TABLES_pehost := -fasynchronous-unwind-tables -Wl,--eh-frame-hdr
USER_HIGH := -fpie -Wl,--defsym=APX_BASE=0x7F8000000000
USER_PLACE_pehost := $(USER_HIGH)
USER_PLACE_elfhost := $(USER_HIGH) -Wa,-I$(USER_DIR)
USER_NARROW := -std=c++20 -O2 -m32 -march=pentium4 -mfpmath=sse -malign-double -mincoming-stack-boundary=2 -ffp-contract=off -Wall -Wextra -Wno-int-to-pointer-cast -ffreestanding \
               -fno-exceptions -fno-rtti -fno-stack-protector -fno-pic -fno-pie -fno-threadsafe-statics -fno-asynchronous-unwind-tables -fno-unwind-tables -DFAR_HOST \
               -I$(KDIR)/include -Iuserland/include
USER_LD := userland/apx.ld
USER_CRT := userland/crt/start.cpp
APXPACK := $(BUILD)/tools/apxpack

$(APXPACK): tools/apxpack.cpp tools/apxpack.hpp $(KDIR)/include/cosmos/apx.hpp $(KDIR)/include/cosmos/userabi.hpp
	@mkdir -p $(dir $@)
	g++ -std=c++20 -O1 -w -I$(KDIR)/include $< -o $@

define USER_PROGRAM
$(USER_DIR)/$(1).elf: $(USER_CRT) $(wildcard userland/$(1)/*.cpp) $(wildcard userland/$(1)/*.hpp) $(wildcard userland/include/*.hpp) $(wildcard $(KDIR)/include/cosmos/*.hpp) $(USER_LD) $(KDIR)/include/cosmos/userabi.hpp
	@mkdir -p $$(dir $$@)
	$(USER_CXX) $(USER_FLAGS) $(or $(USER_TABLES_$(1)),$(USER_TABLES)) $(USER_PLACE_$(1)) -T $(USER_LD) -o $$@ $(USER_CRT) $(wildcard userland/$(1)/*.cpp)
	@sh tools/baseline.sh $$@
endef
$(foreach p,$(USER_PROGRAMS),$(eval $(call USER_PROGRAM,$(p))))

MACH_FLAGS := -std=c++20 -Os $(PROCESSOR) -ffp-contract=off -Wall -Wextra -Wno-psabi -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-threadsafe-statics \
              -fno-strict-aliasing -fasynchronous-unwind-tables -fcf-protection=none -fvisibility=hidden -fpie -I$(KDIR)/include -Iuserland
MACH_SOURCES := $(wildcard userland/machhost/*) userland/pehost/precise.hpp userland/include/outline.hpp $(wildcard $(KDIR)/include/cosmos/*.hpp)
$(USER_DIR)/machhost.elf: $(MACH_SOURCES)
	@mkdir -p $(dir $@)
	$(USER_CXX) $(MACH_FLAGS) -c userland/machhost/main.cpp -o $(USER_DIR)/machhost.o
	@sh tools/baseline.sh $(USER_DIR)/machhost.o
	$(USER_CXX) $(MACH_FLAGS) -static-pie -nostdlib -s -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-dynamic-linker -Wl,--eh-frame-hdr -o $@ $(USER_DIR)/machhost.o -lgcc
	@if readelf -SW $@ | grep -q init_array; then echo "machhost has start-up constructors, which nothing runs"; rm -f $@; exit 1; fi
$(USER_DIR)/elfhost.elf: $(USER_DIR)/machhost.elf

$(USER_DIR)/pehost32.elf: $(USER_CRT) $(wildcard userland/pehost/*) $(wildcard userland/include/*.hpp) $(wildcard $(KDIR)/include/cosmos/*.hpp) $(USER_LD)
	@mkdir -p $(dir $@)
	nasm -f elf32 userland/pehost/gate32.asm -o $(USER_DIR)/gate32.o
	$(USER_CXX) $(USER_NARROW) -nostdlib -static -no-pie -Wl,-m,elf_i386 -Wl,-z,max-page-size=0x1000 -Wl,-z,norelro -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--defsym=APX_BASE=0x7A000000 \
		-T $(USER_LD) -o $@ $(USER_DIR)/gate32.o $(USER_CRT) userland/pehost/main.cpp
	@sh tools/baseline.sh $@

$(USER_DIR)/%.apx: $(USER_DIR)/%.elf $(APXPACK)
	$(APXPACK) $< $@

ELF_FLAGS := -std=c++20 -O2 $(PROCESSOR) -Wall -Wextra -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-asynchronous-unwind-tables -nostdlib -Wl,--build-id=none
ELF_SAMPLES := $(USER_DIR)/linux.elf $(USER_DIR)/linuxpie.elf $(USER_DIR)/linux32.elf
$(USER_DIR)/linux.elf: tools/elf-samples/linux.cpp
	@mkdir -p $(dir $@)
	$(USER_CXX) $(ELF_FLAGS) -static -no-pie -fno-pie -o $@ $<
$(USER_DIR)/linux32.elf: tools/elf-samples/linux.cpp
	@mkdir -p $(dir $@)
	$(USER_CXX) $(ELF_FLAGS) -m32 -static -no-pie -fno-pie -o $@ $<
$(USER_DIR)/linuxpie.elf: tools/elf-samples/linux.cpp
	@mkdir -p $(dir $@)
	$(USER_CXX) $(ELF_FLAGS) -static-pie -fpie -o $@ $<

CARGO ?= cargo
RUST_TARGET := x86_64-unknown-linux-gnu
RUST_SOURCES := $(wildcard rust/Cargo.* rust/.cargo/config.toml rust/*/Cargo.toml rust/*/build.rs rust/aphelion/program.ld rust/*/src/*.rs rust/*/src/bin/*.rs rust/canvas/data/letters.bin)
RUST_OUT := $(BUILD)/rust/$(RUST_TARGET)/release
DESK_CORE := $(KDIR)/src/fs/nebula.cpp userland/desk/desk_sky.cpp userland/desk/desk_deeds.cpp userland/desk/desk_mind.cpp userland/desk/desk_page.cpp userland/desk/desk_face.cpp userland/desk/desk.cpp $(KDIR)/src/shell/helm_calc.cpp $(KDIR)/src/shell/helm_value.cpp $(KDIR)/src/userland/moon_table.cpp $(KDIR)/src/userland/chorus_table.cpp $(KDIR)/src/userland/comet_table.cpp userland/desk/far.cpp userland/desk/alone.cpp
DESK_PARTS := $(patsubst %.cpp,$(USER_DIR)/desk/%.o,$(notdir $(DESK_CORE)) api.cpp)
vpath %.cpp $(sort $(dir $(DESK_CORE)))
$(DESK_PARTS): $(USER_DIR)/desk/%.o: %.cpp $(wildcard $(KDIR)/include/cosmos/*.hpp) $(wildcard userland/include/*.hpp) $(wildcard userland/desk/*.hpp)
	@mkdir -p $(dir $@)
	$(USER_CXX) $(filter-out -nostdlib -static -no-pie -Wl%,$(USER_FLAGS)) $(USER_TABLES) -c $< -o $@
$(USER_DIR)/libdesk.a: $(DESK_PARTS)
	@sh tools/baseline.sh $(DESK_PARTS)
	@rm -f $@
	ar rcs $@ $(DESK_PARTS)
HELM_CORE := $(addprefix $(KDIR)/src/fs/,nebula.cpp realm_ram.cpp lens.cpp lens_ops.cpp lens_stream.cpp lens_text.cpp) $(addprefix $(KDIR)/src/shell/,helm.cpp helm_core.cpp helm_builtin.cpp helm_fs.cpp helm_text.cpp helm_rows.cpp helm_value.cpp helm_words.cpp helm_undo.cpp helm_calc.cpp helm_tour.cpp helm_show.cpp) userland/desk/far.cpp userland/helm/helm_ground.cpp userland/helm/helm_around.cpp
HELM_PARTS := $(patsubst %.cpp,$(USER_DIR)/helm/%.o,$(notdir $(HELM_CORE)))
vpath %.cpp $(sort $(dir $(HELM_CORE)))
$(HELM_PARTS): $(USER_DIR)/helm/%.o: %.cpp $(wildcard $(KDIR)/include/cosmos/*.hpp) $(wildcard userland/include/*.hpp) $(wildcard userland/desk/*.hpp) $(wildcard userland/helm/*.hpp)
	@mkdir -p $(dir $@)
	$(USER_CXX) $(filter-out -nostdlib -static -no-pie -Wl%,$(USER_FLAGS)) $(USER_TABLES) -DHELM_PROGRAMS='"apps:/"' -c $< -o $@
$(USER_DIR)/libhelm.a: $(HELM_PARTS)
	@sh tools/baseline.sh $(HELM_PARTS)
	@rm -f $@
	ar rcs $@ $(HELM_PARTS)
$(USER_DIR)/libgames.a: userland/games/games.cpp userland/games/snake.h userland/games/pacman.h
	@mkdir -p $(dir $@)
	$(USER_CXX) $(filter-out -nostdlib -static -no-pie -Wl%,$(USER_FLAGS)) $(USER_TABLES) -c $< -o $(USER_DIR)/games.o
	@sh tools/baseline.sh $(USER_DIR)/games.o
	@rm -f $@
	ar rcs $@ $(USER_DIR)/games.o
$(RUST_OUT)/moons: $(RUST_SOURCES) $(USER_DIR)/libdesk.a $(USER_DIR)/libhelm.a $(USER_DIR)/libgames.a
	cd rust && RUSTFLAGS="-C relocation-model=static" CARGO_TARGET_DIR=$(abspath $(BUILD)/rust) $(CARGO) build --offline --locked --release --target $(RUST_TARGET)
	@touch $@
RUST_APX := $(addprefix $(USER_DIR)/,moons.apx chorus.apx cornea.apx halo.apx scroll.apx visit.apx music.apx settings.apx helm.apx snake.apx pacman.apx sextant.apx hear.apx record.apx comet.apx bring.apx knock.apx offer.apx desk.apx)
$(RUST_APX): $(USER_DIR)/%.apx: $(RUST_OUT)/moons $(APXPACK)
	@mkdir -p $(dir $@)
	$(APXPACK) $(RUST_OUT)/$* $@
$(BUILD)/rust/%.apx: $(RUST_OUT)/moons $(APXPACK)
	$(APXPACK) $(RUST_OUT)/$* $@

.PHONY: rust test-rust
rust: $(RUST_APX) $(BUILD)/rust/tour.apx $(BUILD)/rust/helper.apx $(BUILD)/rust/heckler.apx $(BUILD)/rust/pest.apx $(BUILD)/rust/swatch.apx $(BUILD)/rust/moth.apx
test-rust:
	cd rust && CARGO_TARGET_DIR=$(abspath $(BUILD)/rust-test) $(CARGO) test --offline --locked --lib --workspace --exclude desk --exclude fetch --exclude games --exclude halo --exclude helm
	cd rust && CARGO_TARGET_DIR=$(abspath $(BUILD)/rust-test) $(CARGO) test --offline --locked --lib -p halo
	cd rust && CARGO_TARGET_DIR=$(abspath $(BUILD)/rust-test) $(CARGO) test --offline --locked --lib -p desk --features aphelion/hosted

USER_APX := $(USER_PROGRAMS:%=$(USER_DIR)/%.apx) $(USER_DIR)/pehost32.apx $(RUST_APX)
$(BUILD)/$(KDIR)/src/userland/apps.o: $(USER_APX) $(ELF_SAMPLES) $(wildcard tools/pe-samples/bin/*.exe) $(wildcard tools/pe-samples/bin/*.dll) $(wildcard tools/pe-samples/bin32/*) $(wildcard tools/macho-samples/bin/*)

.PHONY: run-pehost-host run-pehost-lib build-peinfo userland
userland: $(USER_APX)

.PHONY: test-iso run-test usb-image run-usb run-uefi-usb test-acpi test-mm test-sched test-hda test-hid test-touch test-console test-ttyline test-input test-lens-types test-userland test-pe test-pehost test-pehost32 test-apxpack test-elf test-elfhost test-macho test-machhost test-names test-lens test-nebula test-helm test-desk test-deskfar test-usb test-usbstor test-usbtree all iso run run-smp run-headless run-uefi run-uefi-smp run-uefi-headless run-ahci run-uefi-ahci run-nvme run-uefi-nvme run-nodisk test-stellar bench-stellar crash-fuzz stellarfs peinfo clean distclean

all: $(KERNEL_ELF)

$(LIMINE)/limine.h:
	git clone $(LIMINE_REPO) --branch=$(LIMINE_BRANCH) --depth=1 $(LIMINE)
	$(MAKE) -C $(LIMINE)

.PHONY: FORCE
FORCE:

$(FLAGS_STAMP): FORCE
	@mkdir -p $(BUILD)
	@echo '$(CXXFLAGS)' | cmp -s - $@ || echo '$(CXXFLAGS)' > $@

$(BUILD)/%.o: %.cpp $(LIMINE)/limine.h $(FLAGS_STAMP)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_ASM_DEPS): $(KDIR)/data/cornea-fonts.bin

$(BUILD)/%.o: %.asm
	@mkdir -p $(dir $@)
	$(ASM) $(ASMFLAGS) $< -o $@

-include $(OBJECTS:.o=.d)

BUILD_ID_SRC := $(BUILD)/buildid.cpp
BUILD_ID_TXT := $(BUILD)/buildid.txt
BUILD_ID_OBJ := $(BUILD)/buildid.o

$(BUILD_ID_SRC): $(OBJECTS)
	@mkdir -p $(BUILD)
	@id=$$(cat $(OBJECTS) | sha256sum | cut -c1-12 | tr a-f A-F); \
	printf '%s' "$$id" > $(BUILD_ID_TXT); \
	printf 'extern "C" const char aphelion_build_id[] = "%s";\n' "$$id" > $@.new; \
	cmp -s $@.new $@ && rm -f $@.new || mv $@.new $@

$(BUILD_ID_OBJ): $(BUILD_ID_SRC)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(KERNEL_ELF): $(OBJECTS) $(BUILD_ID_OBJ) $(KDIR)/linker.ld
	$(LD) $(LDFLAGS) $(OBJECTS) $(BUILD_ID_OBJ) -o $@

$(LIMINE_CONF): FORCE
	@mkdir -p $(BUILD)
	$(file >$@.new,$(LIMINE_CONF_TEXT))
	@cmp -s $@.new $@ && rm -f $@.new || mv $@.new $@

iso: $(KERNEL_ELF) $(LIMINE)/limine.h $(LIMINE_CONF)
	@mkdir -p $(ISO_ROOT)/boot/limine $(ISO_ROOT)/EFI/BOOT
	cp $(KERNEL_ELF) $(ISO_ROOT)/boot/kernel.elf
	cp $(LIMINE_CONF) $(ISO_ROOT)/boot/limine/limine.conf
	cp $(LIMINE)/limine-bios.sys $(LIMINE)/limine-bios-cd.bin $(LIMINE)/limine-uefi-cd.bin $(ISO_ROOT)/boot/limine/
	cp $(LIMINE)/BOOTX64.EFI $(ISO_ROOT)/EFI/BOOT/
	cp $(LIMINE)/BOOTIA32.EFI $(ISO_ROOT)/EFI/BOOT/
	xorriso -as mkisofs -R -r -J -b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		--efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		-V APH$$(cat $(BUILD_ID_TXT)) $(ISO_ROOT) -o $(ISO)
	$(LIMINE)/limine bios-install $(ISO)

test-iso:
	$(MAKE) iso BOOT_DEFAULT=test ISO=$(TEST_ISO)

$(DISK_IMG):
	qemu-img create -f raw $(DISK_IMG) $(DISK_SIZE)

.PHONY: reset-disk
reset-disk:
	rm -f $(DISK_IMG)

run: iso $(DISK_IMG)
	qemu-system-x86_64 -M q35 -cpu max $(QEMU_ROOM) -cdrom $(ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio $(QEMU_EXIT)

run-test: test-iso $(DISK_IMG)
	qemu-system-x86_64 -M q35 -cpu max -m 256M -smp $(SMP) -cdrom $(TEST_ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio -display none $(QEMU_EXIT)

run-smp: iso $(DISK_IMG)
	qemu-system-x86_64 -M q35 -cpu max $(QEMU_ROOM) -smp 4 -cdrom $(ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio $(QEMU_EXIT)

run-headless: iso $(DISK_IMG)
	qemu-system-x86_64 -M q35 -cpu max -m 256M -cdrom $(ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio -display none $(QEMU_EXIT)

run-uefi: iso $(DISK_IMG)
	@test -n "$(OVMF)" || { echo "OVMF firmware not found; pass OVMF=/path/to/OVMF.fd"; exit 1; }
	qemu-system-x86_64 -M q35 -cpu max $(QEMU_ROOM) -bios $(OVMF) -cdrom $(ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio $(QEMU_EXIT)

run-uefi-smp: iso $(DISK_IMG)
	@test -n "$(OVMF)" || { echo "OVMF firmware not found; pass OVMF=/path/to/OVMF.fd"; exit 1; }
	qemu-system-x86_64 -M q35 -cpu max $(QEMU_ROOM) -smp 4 -bios $(OVMF) -cdrom $(ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio $(QEMU_EXIT)

run-uefi-headless: iso $(DISK_IMG)
	@test -n "$(OVMF)" || { echo "OVMF firmware not found; pass OVMF=/path/to/OVMF.fd"; exit 1; }
	qemu-system-x86_64 -M q35 -cpu max -m 256M -bios $(OVMF) -cdrom $(ISO) \
		-drive file=$(DISK_IMG),if=none,id=hd0,format=raw -device virtio-blk-pci,drive=hd0 \
		-serial stdio -display none $(QEMU_EXIT)

SMP        ?= 4
QEMU_Q35    = qemu-system-x86_64 -M q35 -cpu max $(QEMU_ROOM) -smp $(SMP)
DRIVE_AHCI  = -drive file=$(DISK_IMG),if=none,id=ahd0,format=raw -device ide-hd,drive=ahd0,bus=ide.0
DRIVE_NVME  = -drive file=$(DISK_IMG),if=none,id=nvm0,format=raw -device nvme,drive=nvm0,serial=aphelion0
QEMU_TAIL   = -serial stdio $(QEMU_EXIT)

run-ahci: iso $(DISK_IMG)
	$(QEMU_Q35) -cdrom $(ISO) $(DRIVE_AHCI) $(QEMU_TAIL)

run-uefi-ahci: iso $(DISK_IMG)
	@test -n "$(OVMF)" || { echo "OVMF firmware not found; pass OVMF=/path/to/OVMF.fd"; exit 1; }
	$(QEMU_Q35) -bios $(OVMF) -cdrom $(ISO) $(DRIVE_AHCI) $(QEMU_TAIL)

run-nvme: iso $(DISK_IMG)
	$(QEMU_Q35) -cdrom $(ISO) $(DRIVE_NVME) $(QEMU_TAIL)

run-uefi-nvme: iso $(DISK_IMG)
	@test -n "$(OVMF)" || { echo "OVMF firmware not found; pass OVMF=/path/to/OVMF.fd"; exit 1; }
	$(QEMU_Q35) -bios $(OVMF) -cdrom $(ISO) $(DRIVE_NVME) $(QEMU_TAIL)

USB_IMG      := $(BUILD)/usb.img
USB_IMG_SIZE ?= 256M
DRIVE_USB     = -device qemu-xhci,id=xhci -drive if=none,id=stick,file=$(USB_IMG),format=raw -device usb-storage,bus=xhci.0,drive=stick,bootindex=0

usb-image: iso
	cp $(ISO) $(USB_IMG)
	truncate -s $(USB_IMG_SIZE) $(USB_IMG)

run-usb:
	$(MAKE) PROFILE=usb usb-image
	qemu-system-x86_64 -M q35 -cpu max -m 512M $(QEMU_FAST) $(QEMU_SCREEN) -smp 2 $(DRIVE_USB) -device usb-tablet,bus=xhci.0 $(QEMU_AUDIO) $(QEMU_TAIL)

run-uefi-usb:
	$(MAKE) PROFILE=usb usb-image
	@test -n "$(OVMF)" || { echo "OVMF firmware not found; pass OVMF=/path/to/OVMF.fd"; exit 1; }
	qemu-system-x86_64 -M q35 -cpu max -m 512M $(QEMU_FAST) $(QEMU_SCREEN) -smp 2 -bios $(OVMF) $(DRIVE_USB) -device usb-tablet,bus=xhci.0 $(QEMU_AUDIO) $(QEMU_TAIL)

run-nodisk: iso
	qemu-system-x86_64 -M q35 -cpu max $(QEMU_ROOM) -cdrom $(ISO) -serial stdio $(QEMU_EXIT)

TEST_UNITS := stellar mm sched console input hda hid touch usb usbstor usbtree ttyline lens-types lens nebula helm desk deskfar games acpi userland pe pehost pehost32 apxpack elf elfhost macho machhost names

unit_inc_stellar  := -I$(KDIR)/include
unit_src_stellar  := $(KDIR)/src/fs/stellar.cpp tools/stellar_host_test.cpp
unit_inc_mm       := -Itools/hostshim -I$(KDIR)/include
unit_src_mm       := tools/mm_host_test.cpp
unit_inc_console  := -Itools/hostshim -I$(KDIR)/include
unit_src_console  := tools/console_host_test.cpp
unit_inc_input    := -Itools/hostshim -I$(KDIR)/include
unit_src_input    := tools/input_host_test.cpp
unit_inc_hda      := -Itools/hostshim-std -I$(KDIR)/include
unit_src_hda      := tools/hda_host_test.cpp
unit_inc_hid      := -Itools/hostshim -I$(KDIR)/include
unit_src_hid      := tools/hid_host_test.cpp
unit_inc_touch    := -Itools/hostshim -I$(KDIR)/include
unit_src_touch    := tools/touch_host_test.cpp
unit_inc_usb      := -Itools/hostshim -I$(KDIR)/include
unit_src_usb      := tools/usb_host_test.cpp
unit_inc_usbstor  := -Itools/hostshim-usb -Itools/hostshim -I$(KDIR)/include
unit_src_usbstor  := tools/usbstor_host_test.cpp
unit_inc_usbtree  := -Itools/hostshim-usb -Itools/hostshim -I$(KDIR)/include
unit_src_usbtree  := tools/usbtree_host_test.cpp
unit_inc_ttyline  := -Itools/hostshim-std -I$(KDIR)/include
unit_src_ttyline  := tools/ttyline_host_test.cpp
unit_inc_sched    := -Itools/hostshim -I$(KDIR)/include
unit_src_sched    := tools/sched_host_test.cpp
unit_inc_acpi     := -I$(KDIR)/include
unit_src_acpi     := tools/acpi_host_test.cpp
unit_inc_lens-types := -I$(KDIR)/include
unit_src_lens-types := tools/lens_types_host_test.cpp
unit_inc_userland := -I$(KDIR)/include
unit_src_userland := tools/userland_host_test.cpp
unit_inc_pe       := -I$(KDIR)/include -Itools
unit_src_pe       := tools/pe_host_test.cpp
unit_inc_pehost   := -I$(KDIR)/include -Itools
PEHOST_TOWN        = tools/pehost_town.cpp $(FS_CORE_SRC) $(LENS_SRC) $(KDIR)/src/fs/lens_stream.cpp $(KDIR)/src/fs/lens_channel.cpp $(KDIR)/src/fs/lens_epoch.cpp
unit_src_pehost    = tools/pehost_host_test.cpp tools/pehost_lib_test.cpp $(PEHOST_TOWN)
unit_inc_pehost32 := -m32 -march=pentium4 -mfpmath=sse -malign-double -mincoming-stack-boundary=2 -D_FILE_OFFSET_BITS=64 -I$(KDIR)/include -Itools
unit_src_pehost32 := tools/pehost32_run.cpp
unit_inc_elfhost  := -I$(KDIR)/include -Itools
unit_src_elfhost   = $(FS_CORE_SRC) $(LENS_SRC) $(KDIR)/src/fs/lens_stream.cpp $(KDIR)/src/fs/lens_channel.cpp $(KDIR)/src/fs/lens_epoch.cpp tools/elfhost_lib_test.cpp
unit_inc_apxpack  := -I$(KDIR)/include -Itools
unit_src_apxpack  := tools/apxpack_host_test.cpp
unit_inc_elf      := -I$(KDIR)/include -Itools
unit_src_elf      := tools/elf_host_test.cpp
unit_inc_names    := -Itools/hostshim-std -I$(KDIR)/include
unit_src_names    := tools/names_host_test.cpp
unit_inc_macho    := -Itools/hostshim-std -I$(KDIR)/include
unit_src_macho    := tools/macho_host_test.cpp
unit_inc_machhost := -I$(KDIR)/include -Iuserland
unit_src_machhost := tools/machhost_lib_core.cpp

FS_CORE_SRC := $(KDIR)/src/fs/stellar.cpp $(KDIR)/src/fs/nebula.cpp $(KDIR)/src/fs/realm_ram.cpp $(KDIR)/src/fs/realm_stellar.cpp
LENS_SRC    := $(KDIR)/src/fs/lens.cpp $(KDIR)/src/fs/lens_ops.cpp

unit_inc_nebula   := -I$(KDIR)/include
unit_src_nebula   := $(FS_CORE_SRC) $(KDIR)/src/fs/nebula_selftest.cpp tools/nebula_host_test.cpp
unit_inc_lens     := -I$(KDIR)/include
unit_src_lens     := $(FS_CORE_SRC) $(LENS_SRC) $(KDIR)/src/fs/lens_epoch.cpp $(KDIR)/src/fs/lens_batch.cpp $(KDIR)/src/fs/lens_stream.cpp $(KDIR)/src/fs/lens_channel.cpp $(KDIR)/src/fs/lens_text.cpp $(KDIR)/src/fs/realm_sys.cpp tools/lens_host_test.cpp
unit_inc_helm     := -I$(KDIR)/include
unit_src_helm     := $(FS_CORE_SRC) $(LENS_SRC) $(KDIR)/src/fs/lens_text.cpp $(KDIR)/src/shell/helm_core.cpp $(KDIR)/src/shell/helm_builtin.cpp $(KDIR)/src/shell/helm_fs.cpp $(KDIR)/src/shell/helm_disk.cpp $(KDIR)/src/shell/helm_text.cpp $(KDIR)/src/shell/helm_rows.cpp $(KDIR)/src/shell/helm_value.cpp $(KDIR)/src/shell/helm_words.cpp $(KDIR)/src/shell/helm_undo.cpp $(KDIR)/src/shell/helm_calc.cpp $(KDIR)/src/shell/helm_tour.cpp $(KDIR)/src/fs/lens_stream.cpp tools/helm_host_test.cpp
unit_inc_desk     := -I$(KDIR)/include
unit_src_desk     := $(FS_CORE_SRC) $(LENS_SRC) $(KDIR)/src/fs/lens_text.cpp $(KDIR)/src/shell/helm_core.cpp $(KDIR)/src/shell/helm_builtin.cpp $(KDIR)/src/shell/helm_fs.cpp $(KDIR)/src/shell/helm_disk.cpp $(KDIR)/src/shell/helm_text.cpp $(KDIR)/src/shell/helm_rows.cpp $(KDIR)/src/shell/helm_value.cpp $(KDIR)/src/shell/helm_words.cpp $(KDIR)/src/shell/helm_undo.cpp $(KDIR)/src/shell/helm_calc.cpp $(KDIR)/src/shell/helm_tour.cpp $(KDIR)/src/fs/lens_stream.cpp $(KDIR)/src/console/cornea_font.cpp userland/desk/desk_sky.cpp userland/desk/desk_deeds.cpp userland/desk/desk_mind.cpp userland/desk/desk_page.cpp userland/desk/desk_face.cpp userland/desk/desk.cpp $(KDIR)/src/userland/moon_table.cpp $(KDIR)/src/userland/chorus_table.cpp $(KDIR)/src/userland/comet_table.cpp tools/desk_host_test.cpp
unit_inc_games    :=
unit_src_games    := tools/games_host_test.cpp
unit_inc_deskfar  := -DFAR_HOST -I$(KDIR)/include -Iuserland/include
unit_src_deskfar  := $(FS_CORE_SRC) $(LENS_SRC) $(KDIR)/src/fs/lens_epoch.cpp $(KDIR)/src/fs/lens_stream.cpp $(KDIR)/src/console/cornea_font.cpp tools/far_host.cpp
unit_far_deskfar  := $(DESK_CORE) tools/desk_host_test.cpp

.PHONY: unit-deps print-units
print-units:
	@echo $(TEST_UNITS)

unit-deps:
	@test -n "$(UNIT)" || { echo "usage: make unit-deps UNIT=<$(TEST_UNITS)>" >&2; exit 2; }
	@g++ -std=c++20 -MM $(unit_inc_$(UNIT)) $(unit_src_$(UNIT)) $(unit_far_$(UNIT)) | sed -e 's/^[^:]*: *//' -e 's/ \\$$//' | tr ' ' '\n' | sed -e '/^$$/d' -e 's,[^ /]*/\.\./,,g' | sort -u

test-stellar:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined -fno-sanitize=alignment $(unit_inc_stellar) $(unit_src_stellar) -o $(BUILD)/stellar_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/stellar_host_test

test-mm:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined $(unit_inc_mm) $(unit_src_mm) -o $(BUILD)/mm_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/mm_host_test

test-console:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_console) $(unit_src_console) -o $(BUILD)/console_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/console_host_test

test-input:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_input) $(unit_src_input) -o $(BUILD)/input_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/input_host_test

test-hda:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_hda) $(unit_src_hda) -o $(BUILD)/hda_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/hda_host_test

test-hid:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_hid) $(unit_src_hid) -o $(BUILD)/hid_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/hid_host_test $(wildcard /sys/bus/hid/devices/*/report_descriptor)

test-touch:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -Wall -Wextra -Wno-builtin-declaration-mismatch -fsanitize=address,undefined $(unit_inc_touch) $(unit_src_touch) -o $(BUILD)/touch_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/touch_host_test $(wildcard /sys/bus/hid/devices/*/report_descriptor)

test-usb:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_usb) $(unit_src_usb) -o $(BUILD)/usb_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/usb_host_test

test-usbstor:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_usbstor) $(unit_src_usbstor) -o $(BUILD)/usbstor_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/usbstor_host_test

test-usbtree:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_usbtree) $(unit_src_usbtree) -o $(BUILD)/usbtree_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/usbtree_host_test

test-sched:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined $(unit_inc_sched) $(unit_src_sched) -o $(BUILD)/sched_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/sched_host_test

test-userland:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined $(unit_inc_userland) $(unit_src_userland) -o $(BUILD)/userland_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/userland_host_test

test-pe:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_pe) $(unit_src_pe) -o $(BUILD)/pe_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/pe_host_test

run-pehost-host:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_pehost) tools/pehost_host_test.cpp $(PEHOST_TOWN) -o $(BUILD)/pehost_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/pehost_host_test

run-pehost-lib:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_pehost) tools/pehost_lib_test.cpp -o $(BUILD)/pehost_lib_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/pehost_lib_test

build-peinfo:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O2 -w -I$(KDIR)/include tools/peinfo.cpp -o $(BUILD)/peinfo

test-pehost:
	$(MAKE) --no-print-directory -j3 --output-sync=target run-pehost-host run-pehost-lib build-peinfo
	$(BUILD)/pehost_host_test --list-supported | LC_ALL=C sort > $(BUILD)/pe-supported.txt
	cmp $(BUILD)/pe-supported.txt docs/pe-supported.txt || { echo "docs/pe-supported.txt is stale: run make pe-supported"; exit 1; }
	$(BUILD)/peinfo --coverage --supported docs/pe-supported.txt $(filter-out %/gaps.exe %/stdcxx.exe,$(wildcard tools/pe-samples/bin/*.exe))
	@$(BUILD)/peinfo --coverage --supported docs/pe-supported.txt tools/pe-samples/bin/gaps.exe tools/pe-samples/bin/stdio.exe > $(BUILD)/pe-gaps.txt; test $$? -eq 1 && \
	grep -q '^ *1  msvcrt.dll!_popen$$' $(BUILD)/pe-gaps.txt && grep -q '^ *1  msvcrt.dll!_spawnl$$' $(BUILD)/pe-gaps.txt && \
	grep -q '1 can run, 1 blocked' $(BUILD)/pe-gaps.txt && \
	grep '^ *[0-9][0-9]*  ' $(BUILD)/pe-gaps.txt | sed 's/^ *[0-9]*  //' | LC_ALL=C sort > $(BUILD)/pe-gaps-peinfo.txt && \
	$(BUILD)/pehost_host_test --run tools/pe-samples/bin/gaps.exe 2>&1 | sed -n 's/^\[pehost\] missing import //p' | LC_ALL=C sort > $(BUILD)/pe-gaps-host.txt && \
	cmp $(BUILD)/pe-gaps-peinfo.txt $(BUILD)/pe-gaps-host.txt && echo "coverage report: a program needing _popen and _spawnl is reported with exactly those gaps" || { echo "the coverage report for gaps.exe is wrong"; cat $(BUILD)/pe-gaps.txt; exit 1; }
	@rm -rf $(BUILD)/pehost-work && mkdir -p $(BUILD)/pehost-work && $(BUILD)/pehost_host_test --run tools/pe-samples/bin/sysio.exe --dlls tools/pe-samples/bin --work $(BUILD)/pehost-work > $(BUILD)/pe-sysio.txt 2>&1; grep -q 'sysio done failures=0' $(BUILD)/pe-sysio.txt && grep -q 'exit status 6' $(BUILD)/pe-sysio.txt && \
	echo "sysio.exe: a program using the clock, file and search calls runs under the host harness and passes its own checks" || { echo "sysio.exe failed under the host harness"; cat $(BUILD)/pe-sysio.txt; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/argv.exe --dlls tools/pe-samples/bin 'argv.exe x "a \"q\" b" "" back\' --env 'GREETING=hi there' --env SHELL=helm --stdin 'ab' > $(BUILD)/pe-argv.txt 2>&1; \
	printf 'argc=5\nargv[0]=<argv.exe>\nargv[1]=<x>\nargv[2]=<a "q" b>\nargv[3]=<>\nargv[4]=<back\\>\ncmdline=<argv.exe x "a \\"q\\" b" "" back\\>\nmodule=<A:\\pe.exe>\nGREETING=<hi there>\nSHELL=<helm>\nstdin 2 bytes\nab[host] exit status 5 (0x5)\n' | cmp - $(BUILD)/pe-argv.txt && \
	echo "argv.exe: arguments, environment and standard input reach a program under the host harness exactly as given" || { echo "argv.exe failed under the host harness"; cat $(BUILD)/pe-argv.txt; exit 1; }
	@rm -rf $(BUILD)/pehost-work && mkdir -p $(BUILD)/pehost-work && $(BUILD)/pehost_host_test --run tools/pe-samples/bin/files.exe --dlls tools/pe-samples/bin --work $(BUILD)/pehost-work > $(BUILD)/pe-files.txt 2>&1; grep -q 'files done failures=0' $(BUILD)/pe-files.txt && grep -q 'exit status 4' $(BUILD)/pe-files.txt && test -z "$$(ls -A $(BUILD)/pehost-work)" && \
	echo "files.exe: a program that makes, writes, lists, moves, copies and deletes files in subdirectories runs under the host harness against a real directory, and leaves it empty" || { echo "files.exe failed under the host harness"; cat $(BUILD)/pe-files.txt; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/threads.exe --dlls tools/pe-samples/bin > $(BUILD)/pe-threads.txt 2>&1; grep -q 'threads done failures=0' $(BUILD)/pe-threads.txt && grep -q 'exit status 0' $(BUILD)/pe-threads.txt && \
	echo "threads.exe: a program with threads, events, mutexes, semaphores, SRW locks and thread-local storage runs under the host harness and passes its own checks" || { echo "threads.exe failed under the host harness"; cat $(BUILD)/pe-threads.txt; exit 1; }
	@mkdir -p $(BUILD)/pe-song-work && $(BUILD)/pehost_host_test --run tools/pe-samples/bin/song.exe --work $(BUILD)/pe-song-work --sound $(BUILD)/pe-song.raw > $(BUILD)/pe-song.txt 2>&1; grep -q 'song done failures=0' $(BUILD)/pe-song.txt && grep -q 'exit status 0' $(BUILD)/pe-song.txt && test -z "$$(ls -A $(BUILD)/pe-song-work)" && test "$$(head -c 115200 $(BUILD)/pe-song.raw | cksum)" = "2137153876 115200" && \
	{ $(BUILD)/pehost_host_test --run tools/pe-samples/bin/song.exe --work $(BUILD)/pe-song-work > $(BUILD)/pe-mute.txt 2>&1; grep -q 'song without a speaker failures=0' $(BUILD)/pe-mute.txt && grep -q 'exit status 3' $(BUILD)/pe-mute.txt; } && \
	echo "song.exe: a program that plays pieces, loops, files and tones hears of each of them in time, loses no sample, and copes without a speaker" || { echo "song.exe failed under the host harness"; cat $(BUILD)/pe-song.txt; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/net.exe 'net.exe home' > $(BUILD)/pe-net.txt 2>&1; grep -q 'net: home [0-9]* checks, 0 failed' $(BUILD)/pe-net.txt && grep -q 'exit status 0' $(BUILD)/pe-net.txt && \
	echo "net.exe: a program with sockets, select, polling, network events, completion ports and names passes its own checks against the kernel's own streams" || { echo "net.exe failed under the host harness"; cat $(BUILD)/pe-net.txt; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/except.exe > $(BUILD)/pe-except.txt 2>&1; grep -q 'except done failures=0' $(BUILD)/pe-except.txt && grep -q 'signal handler ran' $(BUILD)/pe-except.txt && grep -q 'exit status 12' $(BUILD)/pe-except.txt && \
	echo "except.exe: structured and C++ exceptions of the Microsoft ABI, hardware faults, longjmp and handlers pass under the host harness" || { echo "except.exe failed under the host harness"; cat $(BUILD)/pe-except.txt; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/gnucxx.exe > $(BUILD)/pe-gnucxx.txt 2>&1; grep -q 'gnucxx done failures=0' $(BUILD)/pe-gnucxx.txt && grep -q 'gnucxx filter c0000005' $(BUILD)/pe-gnucxx.txt && grep -q '0xc0000005' $(BUILD)/pe-gnucxx.txt && \
	echo "gnucxx.exe: a C++ program built by MinGW, with its own runtime inside, throws and catches under the host harness" || { echo "gnucxx.exe failed under the host harness"; cat $(BUILD)/pe-gnucxx.txt; exit 1; }
	@for sample in drawing:3 windows:4 notes:2 extras:5 boxes:6; do \
		name=$${sample%%:*}; mkdir -p $(BUILD)/pe-$$name-work; \
		$(BUILD)/pehost_host_test --run tools/pe-samples/bin/$$name.exe --work $(BUILD)/pe-$$name-work --stage tools/pe-samples/$$name.play 2>&1 | tr -d '\r' > $(BUILD)/pe-$$name.txt; \
		{ cat tools/pe-samples/$$name.txt; echo "[host] exit status $${sample##*:} (0x$${sample##*:})"; } | diff -a - $(BUILD)/pe-$$name.txt > $(BUILD)/pe-$$name.diff || { echo "$$name.exe does not say what tools/pe-samples/$$name.txt says"; cat $(BUILD)/pe-$$name.diff; exit 1; }; \
	done; \
	echo "drawing.exe, windows.exe, notes.exe, extras.exe, boxes.exe: programs with windows draw, answer keys and mouse, and say line for line what they should"
	@{ cat tools/pe-samples/windows.play; echo 'slow 25'; } > $(BUILD)/pe-slow.play; \
	$(BUILD)/pehost_host_test --run tools/pe-samples/bin/windows.exe --work $(BUILD)/pe-windows-work --stage $(BUILD)/pe-slow.play 2>&1 | tr -d '\r' | grep -av '^stage: [0-9]* orders, 0 failed' > $(BUILD)/pe-slow.txt; \
	{ grep -v '^stage: ' tools/pe-samples/windows.txt; echo "[host] exit status 4 (0x4)"; } | diff -a - $(BUILD)/pe-slow.txt && \
	echo "windows.exe: says the same when news about its windows comes late and in another order" || { echo "windows.exe says something else when news comes late"; exit 1; }
	@mkdir -p $(BUILD)/pe-memory-work && test -z "$$(ls -A $(BUILD)/pe-memory-work)" || { echo "$(BUILD)/pe-memory-work is not empty, so memory.exe cannot be judged by what it leaves there"; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/memory.exe --dlls tools/pe-samples/bin --work $(BUILD)/pe-memory-work > $(BUILD)/pe-memory.txt 2>&1; grep -q 'memory done failures=0' $(BUILD)/pe-memory.txt && grep -q 'exit status 14' $(BUILD)/pe-memory.txt && test -z "$$(ls -A $(BUILD)/pe-memory-work)" && \
	echo "memory.exe: a program that reserves memory, maps files, writes code and runs it, imports data from a DLL and delay-loads another passes under the host harness" || { echo "memory.exe failed under the host harness"; cat $(BUILD)/pe-memory.txt; exit 1; }
	@mkdir -p $(BUILD)/pe-procs-work && test -z "$$(ls -A $(BUILD)/pe-procs-work)" || { echo "$(BUILD)/pe-procs-work is not empty, so procs.exe cannot be judged by what it leaves there"; exit 1; }
	@$(BUILD)/pehost_host_test --run tools/pe-samples/bin/procs.exe procs.exe --dlls tools/pe-samples/bin --work $(BUILD)/pe-procs-work > $(BUILD)/pe-procs.txt 2>&1; grep -q 'procs done failures=0' $(BUILD)/pe-procs.txt && grep -q 'exit status 21' $(BUILD)/pe-procs.txt && test -z "$$(ls -A $(BUILD)/pe-procs-work)" && \
	echo "procs.exe: a program that starts children, talks to them through pipes and named pipes and collects their output through a completion port passes under the host harness" || { echo "procs.exe failed under the host harness"; cat $(BUILD)/pe-procs.txt; exit 1; }
	@mkdir -p $(BUILD)/pe-alone && cp tools/pe-samples/bin/dyn.exe $(BUILD)/pe-alone/ && rm -f $(BUILD)/pe-alone/*.dll; \
	$(BUILD)/peinfo --coverage --supported docs/pe-supported.txt $(BUILD)/pe-alone/dyn.exe > $(BUILD)/pe-alone.txt; test $$? -eq 1 && grep -q 'dllchain.dll!add3' $(BUILD)/pe-alone.txt && \
	echo "coverage report: a program whose DLL is not beside it is reported as missing that DLL's imports" || { echo "the coverage report for a program without its DLL is wrong"; cat $(BUILD)/pe-alone.txt; exit 1; }

PEHOST32_WANTED := argv:3 boxes:6 console:9 crt:7 drawing:3 dyn:7 except:12 extras:5 files:4 fixed:9 gnucxx:5 memory:14 notes:2 stdio:0 sysio:6 teb:0 threads:0 tlscb:0 ucrt:7 windows:4

.PHONY: build-pehost32 have-m32
have-m32:
	@mkdir -p $(BUILD)/pe32
	@printf '#include <vector>\nint main() {}\n' | g++ -m32 -x c++ - -o $(BUILD)/pe32/probe 2>/dev/null || { echo "the 32-bit C++ library is missing: install g++-multilib (Debian, Ubuntu) or lib32-gcc-libs from multilib (Arch)" >&2; exit 1; }

build-pehost32: have-m32
	g++ -std=c++20 -O1 -g -w -fno-pic -no-pie -pthread $(unit_inc_pehost32) $(unit_src_pehost32) -o $(BUILD)/pe32/run

test-pehost32:
	$(MAKE) --no-print-directory -j2 --output-sync=target build-pehost32 build-peinfo
	$(BUILD)/pe32/run --list-supported | LC_ALL=C sort > $(BUILD)/pe32/supported.txt
	cmp $(BUILD)/pe32/supported.txt docs/pe32-supported.txt || { echo "docs/pe32-supported.txt is stale: run make pe-supported"; exit 1; }
	$(BUILD)/peinfo --coverage --supported32 docs/pe32-supported.txt $(wildcard tools/pe-samples/bin32/*.exe)
	@printf '%s\n' $(PEHOST32_WANTED) | BUILD=$(BUILD) xargs -P 4 -n 1 sh tools/pehost32-sample.sh

.PHONY: pe-supported
pe-supported: build-pehost32
	$(BUILD)/pe32/run --list-supported | LC_ALL=C sort > docs/pe32-supported.txt
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -w $(unit_inc_pehost) tools/pehost_host_test.cpp $(PEHOST_TOWN) -o $(BUILD)/pehost_list
	$(BUILD)/pehost_list --list-supported | LC_ALL=C sort > docs/pe-supported.txt

test-apxpack: $(USER_DIR)/hello.elf
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_apxpack) $(unit_src_apxpack) -o $(BUILD)/apxpack_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/apxpack_host_test $(USER_DIR)/hello.elf

test-elf: $(USER_DIR)/hello.elf $(USER_DIR)/linux32.elf
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_elf) $(unit_src_elf) -o $(BUILD)/elf_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/elf_host_test $(USER_DIR)/hello.elf -$(USER_DIR)/linux32.elf

test-macho:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_macho) $(unit_src_macho) -o $(BUILD)/macho_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/macho_host_test $(wildcard tools/macho-samples/bin/*)

test-names:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize-recover=undefined $(unit_inc_names) $(unit_src_names) -lresolv -o $(BUILD)/names_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/names_host_test

test-machhost: $(USER_DIR)/machhost.elf have-m32
	@mkdir -p $(BUILD)
	@rm -rf $(BUILD)/machhost-work && mkdir $(BUILD)/machhost-work
	$(USER_CXX) $(MACH_FLAGS) -c $(unit_src_machhost) -o $(BUILD)/machhost_lib_core.o
	g++ -std=c++20 -O1 -g -w tools/machhost_lib_test.cpp $(BUILD)/machhost_lib_core.o -o $(BUILD)/machhost_lib_test
	$(BUILD)/machhost_lib_test $(CURDIR)/$(BUILD)/machhost-work
	g++ -m32 -std=c++20 -O1 -g -w -D_FILE_OFFSET_BITS=64 $(unit_inc_machhost) tools/machhost_stage.cpp -o $(BUILD)/machhost_stage
	sh tools/machhost-samples.sh $(USER_DIR)/machhost.elf $(BUILD)/machhost_stage

test-elfhost: $(USER_DIR)/machhost.elf
	@mkdir -p $(BUILD)
	@rm -rf $(BUILD)/elfhost-work && mkdir $(BUILD)/elfhost-work
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-sanitize=alignment $(unit_inc_elfhost) $(unit_src_elfhost) -o $(BUILD)/elfhost_lib_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/elfhost_lib_test $(CURDIR)/$(BUILD)/elfhost-work

test-ttyline:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_ttyline) $(unit_src_ttyline) -o $(BUILD)/ttyline_host_test
	$(BUILD)/ttyline_host_test

test-acpi:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_inc_acpi) $(unit_src_acpi) -o $(BUILD)/acpi_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/acpi_host_test

test-lens-types:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined $(unit_inc_lens-types) $(unit_src_lens-types) -o $(BUILD)/lens_types_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/lens_types_host_test

test-lens:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=address,undefined -fno-sanitize=alignment $(unit_inc_lens) $(unit_src_lens) -o $(BUILD)/lens_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/lens_host_test

test-nebula:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize=alignment $(unit_inc_nebula) $(unit_src_nebula) -o $(BUILD)/nebula_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/nebula_host_test

test-helm:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize=alignment $(unit_inc_helm) $(unit_src_helm) -o $(BUILD)/helm_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/helm_host_test

test-desk:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize=alignment $(unit_inc_desk) $(unit_src_desk) -o $(BUILD)/desk_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/desk_host_test

test-games:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined $(unit_src_games) -o $(BUILD)/games_host_test
	$(BUILD)/games_host_test

test-deskfar:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize=alignment -r -nostdlib -Dnebula=ring3 $(unit_inc_deskfar) $(unit_far_deskfar) -o $(BUILD)/desk_far.o
	g++ -std=c++20 -O1 -g -w -fsanitize=address,undefined -fno-sanitize=alignment $(unit_inc_deskfar) $(unit_src_deskfar) $(BUILD)/desk_far.o -o $(BUILD)/desk_far_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/desk_far_test

test-stellar-thread:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O1 -g -w -pthread -fsanitize=thread -fno-sanitize=alignment -I$(KDIR)/include $(KDIR)/src/fs/stellar.cpp tools/stellar_host_test.cpp -o $(BUILD)/stellar_host_test
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/stellar_host_test

FUZZ_KIND   ?= nvme
FUZZ_CORES  ?= 4
FUZZ_ROUNDS ?= 30
FUZZ_SEED   ?= 1

crash-fuzz: test-iso stellarfs
	tools/crash-fuzz.sh $(FUZZ_KIND) $(FUZZ_CORES) $(FUZZ_ROUNDS) $(FUZZ_SEED)

bench-stellar:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O2 -w -I$(KDIR)/include $(KDIR)/src/fs/stellar.cpp tools/stellar_bench.cpp -o $(BUILD)/stellar_bench
	$(BUILD)/stellar_bench

peinfo:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O2 -w -I$(KDIR)/include tools/peinfo.cpp -o $(BUILD)/peinfo

stellarfs:
	@mkdir -p $(BUILD)
	g++ -std=c++20 -O2 -w -I$(KDIR)/include $(KDIR)/src/fs/stellar.cpp tools/stellarfs.cpp -o $(BUILD)/stellarfs

clean:
	rm -rf $(BUILD) $(ISO_ROOT)/boot/kernel.elf

distclean: clean
	rm -rf $(LIMINE) $(ISO_ROOT)
