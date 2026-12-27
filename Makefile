# ---------------------------------------------------------------------------
#  ApexOS build
#
#    make          builds build/ApexOS-M<n>.iso and build/ApexOffice.iso
#    make clean
#
#  Outputs (in build/):
#    APXLDR.BIN      boot manager (El Torito no-emulation boot image; Setup also
#                    copies it to the hard disk)
#    APXMBR.BIN      hard disk master boot record code (written by Setup)
#    APEXKRNL.EXE    kernel + HAL + boot drivers + ApexWin, a PE32 "native" image
#    ApexOS-M9.iso   bootable install/live CD image
# ---------------------------------------------------------------------------

CC      := gcc
NASM    := nasm
LD      := ld
OBJCOPY := objcopy
PY      := python3

# ARCH=x86 (default) builds build/, ARCH=x86-64 builds build64/ (Milestone 20's 64-bit ApexOS)
ARCH    ?= x86
ifeq ($(ARCH),x86-64)
B       := build64
ARCHC   := -m64 -march=x86-64 -mcmodel=kernel -mno-red-zone
PROGC   := -m64 -march=x86-64 -mno-red-zone
ELFEMU  := elf_x86_64
PEEMU   := i386pep
NASMOBJ := elf64
KBASE   := 0xFFFFFFFF80100000
# 64-bit Windows programs keep values in XMM6-XMM15 across calls (the Microsoft x64 convention
# makes them callee-saved); the kernel's own floating-point code leaves them alone
XMMFIX  := $(foreach r,6 7 8 9 10 11 12 13 14 15,-ffixed-xmm$(r))
X87     := -msse2 -mfpmath=sse $(XMMFIX)
ASMDIR  := amd64
VOLARCH := X64
else
B       := build
ARCHC   := -m32 -march=i686
PROGC   := -m32 -march=i686
ELFEMU  := elf_i386
PEEMU   := i386pe
NASMOBJ := elf32
KBASE   := 0x80100000
X87     := -mfpmath=387 -mno-sse
ASMDIR  := i386
VOLARCH := X86
endif

BUILD_NUMBER := $(shell cat buildnum 2>/dev/null || echo 1)
MILESTONE := 38

COMMON_CFLAGS := $(ARCHC) -std=gnu11 -ffreestanding -fno-builtin -nostdlib \
    -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
    -fno-unwind-tables -fno-ident -mgeneral-regs-only -fshort-wchar \
    -fno-tree-loop-distribute-patterns -Wall -Wextra -Wno-unused-parameter \
    -Wno-missing-field-initializers -Wno-multichar

KCFLAGS   := $(COMMON_CFLAGS) -O2 -fno-omit-frame-pointer -I$(B)/gen -DAPEX_BUILD_NUMBER=$(BUILD_NUMBER) -DAPEX_MILESTONE=$(MILESTONE)
LDRCFLAGS := $(subst $(ARCHC),-m32 -march=i686,$(COMMON_CFLAGS)) -Os

W32_C      := $(wildcard apexwin/w32/*.c)
ACPICA_C   := $(filter-out ext/acpica/components/resources/rsdump.c,$(wildcard ext/acpica/components/*/*.c))
# Narrator's voice (Milestone 37): Flite, its US English and the kal diphone voice (the _raw, _huff_table
# and _num_bytes files are pieces cmu_lex.c includes)
FLITE_C    := $(filter-out %_raw.c %_huff_table.c %_num_bytes.c,$(wildcard ext/flite/src/*/*.c) $(wildcard ext/flite/lang/*/*.c)) \
              apexwin/narrator/flitefile.c apexwin/narrator/nfsynth.c
KERNEL_C   := $(ACPICA_C) apexwin/narrator/narrator.c $(wildcard kernel/*/*.c) $(wildcard drivers/*/*.c) $(wildcard fs/*/*.c) $(wildcard apexwin/*.c) $(wildcard apexwin/gl/*.c) $(wildcard apexwin/qjs/*.c) $(W32_C)
W32_ASM    := $(if $(filter x86-64,$(ARCH)),$(wildcard apexwin/w32/amd64/*.asm),$(wildcard apexwin/w32/*.asm))
KERNEL_ASM := kernel/ke/$(ASMDIR)/trap.asm $(if $(filter x86-64,$(ARCH)),kernel/px/amd64/pxentry.asm kernel/px64/amd64/px64entry.asm apexwin/amd64/wow64.asm,kernel/px/pxentry.asm) $(W32_ASM)
SCP_CPP    := $(wildcard apexwin/spacecadet/*.cpp) $(wildcard apexwin/spacecadet/port/*.cpp)
SCP_HDR    := $(wildcard apexwin/spacecadet/*.h) $(wildcard apexwin/spacecadet/port/*.h)
KERNEL_OBJ := $(patsubst %.c,$(B)/obj/%.o,$(KERNEL_C)) $(patsubst %.asm,$(B)/obj/%.o,$(KERNEL_ASM)) \
              $(patsubst %.cpp,$(B)/obj/%.o,$(SCP_CPP))
KERNEL_HDR := $(wildcard kernel/inc/*.h) kernel/ke/ki.h kernel/px64/px64.h boot/inc/arc.h apexwin/apxwin.h drivers/input/inpclass.h drivers/usb/usb.h fs/fsrtl.h fs/upcase.h $(wildcard apexwin/*.h) apexwin/w32/w32.h

BOOTFILES := APEX/SYSTEM32/APEXKRNL.EXE,APEX/FONTS/APXUI.FNT,APEX/FONTS/APXUIB.FNT,APEX/FONTS/APXDISP.FNT,APEX/FONTS/APXSMALL.FNT,APEX/FONTS/APXMONO.FNT,APEX/CURSORS/ARROW.AIM,APEX/SYSTEM32/ORB.AIM,APEX/SYSTEM32/ORBHOT.AIM,APEX/SYSTEM32/ORBBIG.AIM,APEX/SYSTEM32/LOGO.AIM,APEX/SYSTEM32/LOGOBLK.AIM,APEX/WEB/AURORA.BMP,APEX/MEDIA/STARTUP.WAV,APEX/MEDIA/CLICK.WAV

.PHONY: all clean office games ga testiso bochs
EDITIONS  := Home Professional Workstation Server MediaCenter Ultimate Starter Enterprise Business Embedded Student Educator
X86_ISOS  := $(foreach e,$(EDITIONS),$(B)/ApexOS-$(e)-$(ARCH).iso)
all: $(B)/ApexOS-Full-$(ARCH).iso $(X86_ISOS) $(B)/ApexOffice.iso $(B)/ApexGames.iso $(B)/ApexGuestAdditions.iso $(B)/ApexPlus.iso $(B)/ApexLive.iso
editions: $(X86_ISOS)
office: $(B)/ApexOffice.iso
ga: $(B)/ApexGuestAdditions.iso
server: $(B)/ApexOS-Server-$(ARCH).iso

# ------------------------------------------------------------------ generated
$(B)/gen/bootfont.h: tools/mkbootfont.py
	@mkdir -p $(dir $@)
	$(PY) tools/mkbootfont.py $@

$(B)/assets.stamp: tools/iconsets.py tools/w2kicons.py tools/xpicons.py tools/mkassets.py tools/mklogo.py tools/userpics2003.py tools/mkedwall.py tools/mksounds.py tools/mkschemes.py tools/mkwalls.py tools/mkmusic.py tools/oobemusic.py tools/assets/PIXEL.MP3 $(wildcard assets/wallpapers/*.jpg) $(wildcard assets/userpics/*.jpg) $(wildcard assets/pinball/*) $(wildcard assets/videos/*)
	@mkdir -p $(B)/iso
	rm -rf $(B)/iso/APEX/MEDIA/CALM $(B)/iso/APEX/MEDIA/RETRO
	$(PY) tools/mkassets.py $(B)/iso
	$(PY) tools/mkedwall.py Full $(B)/iso/APEX/WEB
	@# every edition's wallpaper on the Full disc, for Setup to install the one the key is for
	@mkdir -p $(B)/iso/APEX/WEB/EDITIONS $(B)/edwall
	for e in Home:HOME Professional:PRO Workstation:WORKSTN Server:SERVER "Media Center:MEDIACTR" Ultimate:ULTIMATE Starter:STARTER \
	         Enterprise:ENTERPR Business:BUSINESS Embedded:EMBEDDED Student:STUDENT Educator:EDUCATOR; do \
	  $(PY) tools/mkedwall.py "$${e%%:*}" $(B)/edwall && cp $(B)/edwall/EDITION.JPG "$(B)/iso/APEX/WEB/EDITIONS/$${e##*:}.JPG" && \
	  cp $(B)/edwall/EDTHUMB.AIM "$(B)/iso/APEX/WEB/EDITIONS/$${e##*:}.AIM" || exit 1; done
	@mkdir -p $(B)/iso/APEX/PINBALL && cp assets/pinball/* $(B)/iso/APEX/PINBALL/
	@mkdir -p $(B)/iso/APEX/MEDIA/VIDEOS && cp assets/videos/* $(B)/iso/APEX/MEDIA/VIDEOS/
	@mkdir -p $(B)/iso/APEX/SPEECH && cp assets/speech/* $(B)/iso/APEX/SPEECH/
	@touch $@

# ------------------------------------------------------------------ boot manager
$(B)/obj/boot/stub.o: boot/apxldr/stub.asm
	@mkdir -p $(dir $@)
	$(NASM) -f elf32 -DMILESTONE=$(MILESTONE) $< -o $@

$(B)/obj/boot/osloader.o: boot/apxldr/osloader.c boot/inc/arc.h
	@mkdir -p $(dir $@)
	$(CC) $(LDRCFLAGS) -c $< -o $@

$(B)/APXLDR.BIN: $(B)/obj/boot/stub.o $(B)/obj/boot/osloader.o boot/apxldr/apxldr.ld
	$(LD) -m elf_i386 -z noexecstack --no-warn-rwx-segments -T boot/apxldr/apxldr.ld -o $(B)/apxldr.elf $(B)/obj/boot/stub.o $(B)/obj/boot/osloader.o
	$(OBJCOPY) -O binary $(B)/apxldr.elf $@
	@echo "APXLDR.BIN: $$(stat -c %s $@) bytes"

# the other processors' start-up code (Milestone 27), assembled flat and kept in the kernel as bytes
$(B)/gen/mptramp.h: kernel/ke/$(ASMDIR)/mptramp.asm
	@mkdir -p $(dir $@)
	$(NASM) -f bin $< -o $(B)/gen/mptramp.bin
	$(PY) -c "d=open('$(B)/gen/mptramp.bin','rb').read(); assert len(d) <= 4096; print('static const unsigned char mptramp_bin[%d] = {' % len(d) + ','.join(map(str, d)) + '};')" > $@
$(B)/obj/kernel/ke/mp.o: $(B)/gen/mptramp.h

$(B)/APXMBR.BIN: boot/mbr/mbr.asm
	$(NASM) -f bin $< -o $@

# the same MBR for the first sector of the ISO, so it also starts from a USB drive (Rufus, DD mode)
$(B)/APXHYB.BIN: boot/mbr/mbr.asm
	$(NASM) -f bin -DHYBRID $< -o $@

# ------------------------------------------------------------------ kernel
# ACPICA (ext/acpica, Milestone 35) and its OS layer (kernel/acpi): ACPICA's headers, not ApexOS's
FLCFLAGS := $(filter-out -mgeneral-regs-only -Wall -Wextra,$(KCFLAGS)) $(X87) -w -nostdinc \
    -isystem $(shell $(CC) $(ARCHC) -print-file-name=include) -Iapexwin/narrator/libc -Iapexwin/qjs/libc -Iext/flite/include \
    -Iext/flite/lang/usenglish -Iext/flite/lang/cmulex -include apexwin/narrator/flite_apex.h -D__APEXOS__ -DCST_NO_SOCKETS \
    -U__linux__ -U__linux -Ulinux -U__unix__ -U__unix -Uunix -U__gnu_linux__
$(B)/obj/ext/flite/%.o: ext/flite/%.c apexwin/narrator/flite_apex.h
	@mkdir -p $(dir $@)
	$(CC) $(FLCFLAGS) -c $< -o $@
$(B)/obj/apexwin/narrator/flitefile.o $(B)/obj/apexwin/narrator/nfsynth.o: $(B)/obj/apexwin/narrator/%.o: apexwin/narrator/%.c apexwin/narrator/flite_apex.h
	@mkdir -p $(dir $@)
	$(CC) $(FLCFLAGS) -c $< -o $@

ACPICA_FLAGS := -D__APEXOS__ -DACPI_USE_BUILTIN_STDARG -Iext/acpica/include -w -Dsnprintf=AcpiApxSnprintf -Dsprintf=AcpiApxSprintf -Dvsnprintf=AcpiApxVsnprintf -Dtoupper=AcpiApxToupper -Dtolower=AcpiApxTolower -Dstrtoul=AcpiApxStrtoul
$(B)/obj/ext/acpica/%.o: ext/acpica/%.c $(wildcard ext/acpica/include/*.h) ext/acpica/include/platform/acapex.h
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) $(ACPICA_FLAGS) -c $< -o $@
$(B)/obj/kernel/acpi/%.o: kernel/acpi/%.c kernel/acpi/apxacpi.h $(wildcard ext/acpica/include/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) $(ACPICA_FLAGS) -c $< -o $@

$(B)/obj/%.o: %.c $(KERNEL_HDR) $(B)/gen/bootfont.h
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) -c $< -o $@

# the bundled codecs use the x87 FPU (only the Desktop thread runs them) and small libc shims
FPCFLAGS := $(filter-out -mgeneral-regs-only -Wall -Wextra,$(KCFLAGS)) $(X87) -Iapexwin/ext/libc -w
# Apex GL draws with SSE (each thread's FPU/SSE state is saved, so the kernel may use it here)
GLCFLAGS := $(filter-out -mgeneral-regs-only,$(KCFLAGS)) -O3 -msse2 -mfpmath=sse -ffast-math -fno-math-errno $(XMMFIX)
$(B)/obj/apexwin/gl/%.o: apexwin/gl/%.c apexwin/gl/glp.h apexwin/gl/apexgl.h $(KERNEL_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(GLCFLAGS) -c $< -o $@

# the Win32 subsystem's printf and maths use the FPU too (on the program's own threads, whose state is saved)
$(B)/obj/apexwin/w32/fp_%.o: apexwin/w32/fp_%.c $(KERNEL_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -w,$(FPCFLAGS)) -Wno-unused-parameter -c $< -o $@

# Apex Thundershock's JavaScript (QuickJS, Milestone 31): doubles everywhere (x87 on x86, SSE on x86-64),
# its own small libc shims (apexwin/qjs/libc), no host platform and no Atomics
QJSCFLAGS := $(filter-out -mgeneral-regs-only -Wall -Wextra,$(KCFLAGS)) $(X87) -w -nostdinc \
    -isystem $(shell $(CC) $(ARCHC) -print-file-name=include) -Iapexwin/qjs/libc -D__APEXOS__ -DCONFIG_VERSION=\"2026-06-04\" \
    -U__linux__ -U__linux -Ulinux -U__unix__ -U__unix -Uunix -U__gnu_linux__
# fetch and XMLHttpRequest's script side (Milestone 33)
apexwin/qjs/webnet.h: apexwin/qjs/webnet.js tools/mkwebnet.py
	$(PY) tools/mkwebnet.py
$(B)/obj/apexwin/qjs/webjs.o: apexwin/qjs/webnet.h
$(B)/obj/apexwin/qjs/%.o: apexwin/qjs/%.c $(wildcard apexwin/qjs/*.h) $(wildcard apexwin/qjs/libc/*.h) apexwin/web.h $(KERNEL_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(QJSCFLAGS) -c $< -o $@

$(B)/obj/apexwin/fp_%.o: apexwin/fp_%.c apexwin/fp_codec.h $(wildcard apexwin/ext/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(FPCFLAGS) -c $< -o $@

# Space Cadet Pinball (C++): libstdc++'s headers for 32-bit with our own runtime (port/cxxrt.cpp)
# and C library (port/apexport.cpp); x87 FPU like the codecs. ld's PE script only collects .ctors,
# so the constructor tables are renamed.
SCPCXXFLAGS := $(ARCHC) -Os -std=gnu++17 -fno-builtin -fno-exceptions -frtti -fno-pic -fno-pie \
    -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables $(X87) \
    -fno-threadsafe-statics -fno-ident -fshort-wchar -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -DAPEXOS -DNDEBUG \
    -Iapexwin/spacecadet/port -Itools/cxx32 -I/usr/include/x86_64-linux-gnu/c++/13 \
    -idirafter /usr/include/x86_64-linux-gnu -w
$(B)/obj/%.o: %.cpp $(SCP_HDR)
	@mkdir -p $(dir $@)
	g++ $(SCPCXXFLAGS) -c $< -o $@
	$(OBJCOPY) --rename-section .init_array=.ctors $@

$(B)/obj/%.o: %.asm
	@mkdir -p $(dir $@)
	$(NASM) -f $(NASMOBJ) $< -o $@

# the TLS glue includes BearSSL's headers, which want <string.h>
$(B)/obj/kernel/net/tls.o $(B)/obj/kernel/net/tls13.o $(B)/obj/kernel/net/wlan.o: KCFLAGS += -Iext/bearssl/libc

# BearSSL (ext/bearssl, MIT): an archive, so only the parts TLS uses get linked
BR_C     := $(wildcard ext/bearssl/*.c)
BR_OBJ   := $(patsubst %.c,$(B)/obj/%.o,$(BR_C))
BRFLAGS  := $(ARCHC) -O2 -ffreestanding -fno-builtin -nostdinc -isystem $(shell $(CC) $(ARCHC) -print-file-name=include) \
    -Iext/bearssl/libc -Iext/bearssl -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
    -fno-unwind-tables -fno-ident -mgeneral-regs-only -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_RAND=0 \
    -DBR_USE_WIN32_TIME=0 -DBR_RDRAND=0 -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_POWER8=0 -DBR_INT128=0 -DBR_UMUL128=0 -w
$(B)/obj/ext/bearssl/%.o: ext/bearssl/%.c $(wildcard ext/bearssl/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(BRFLAGS) -c $< -o $@
$(B)/bearssl.a: $(BR_OBJ)
	rm -f $@
	ar rcs $@ $(BR_OBJ)

# the root certificates TLS trusts (EXTRA_CA=file.pem adds one, for testing)
EXTRA_CA ?=
$(B)/gen/trustanchors.c: tools/mkcerts.py tools/assets/cacert.pem $(EXTRA_CA)
	@mkdir -p $(dir $@)
	$(PY) tools/mkcerts.py tools/assets/cacert.pem $@ $(EXTRA_CA)
$(B)/obj/gen/trustanchors.o: $(B)/gen/trustanchors.c
	@mkdir -p $(dir $@)
	$(CC) $(BRFLAGS) -c $< -o $@

# the PE linker can't search an ELF archive, so an ELF partial link picks the members TLS needs
# (TLS 1.3 and Wi-Fi's WPA2 use BearSSL too)
TLS_OBJ := $(B)/obj/kernel/net/tls.o $(B)/obj/kernel/net/tls13.o $(B)/obj/kernel/net/wlan.o
$(B)/obj/tlsfull.o: $(TLS_OBJ) $(B)/obj/gen/trustanchors.o $(B)/bearssl.a
	$(LD) -m $(ELFEMU) -r -o $@ $(TLS_OBJ) $(B)/obj/gen/trustanchors.o $(B)/bearssl.a

# the program interface: what Apex programs import from "apexos.dll" (tools/mkexports.py)
EXPORT_HDRS := kernel/inc/px.h kernel/inc/ex.h kernel/inc/ke.h kernel/inc/io.h kernel/inc/net.h apexwin/apxwin.h apexwin/shell.h apexwin/http.h apexwin/fp_codec.h apexwin/gl/apexgl.h
$(B)/gen/exports.c $(B)/sdk/apexos.def $(B)/sdk/apexos_stub.c $(B)/sdk/apexdata.h &: tools/mkexports.py $(EXPORT_HDRS)
	$(PY) tools/mkexports.py $(B)/gen $(B)/sdk
$(B)/obj/gen/exports.o: $(B)/gen/exports.c $(KERNEL_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) -c $< -o $@

# the Win32 subsystem's exports (tools/mkw32.py): every dll_Function in apexwin/w32
$(B)/gen/w32exports.c: tools/mkw32.py $(W32_C) $(W32_ASM)
	@mkdir -p $(dir $@)
	$(PY) tools/mkw32.py $(if $(filter x86-64,$(ARCH)),--x86-64) $(B)/gen $(W32_C) $(W32_ASM)
$(B)/obj/gen/w32exports.o: $(B)/gen/w32exports.c
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) -w -c $< -o $@

# ------------------------------------------------------------------ WoW64 (x86-64 only)
# 32-bit Windows programs run on 64-bit ApexOS with the same Win32 subsystem built for x86
# (W32WOW.DLL, in compatibility mode); its calls into the kernel go through thunks (wow64.c,
# the table tools/mkwow.py makes from apexwin/wow64.spec).
ifeq ($(ARCH),x86-64)
WOW_C      := $(W32_C) kernel/rtl/string.c kernel/rtl/sprintf.c apexwin/fp_math.c $(wildcard apexwin/wow/*.c)
WOW_ASM    := $(wildcard apexwin/w32/*.asm)
WOW_OBJ    := $(patsubst %.c,$(B)/wobj/%.o,$(WOW_C)) $(patsubst %.asm,$(B)/wobj/%.o,$(WOW_ASM)) $(B)/wobj/gen/w32exports.o
WOWCFLAGS  := -m32 -march=i686 $(filter-out $(ARCHC),$(COMMON_CFLAGS)) -O2 -fno-omit-frame-pointer -I$(B)/gen \
              -DAPEX_BUILD_NUMBER=$(BUILD_NUMBER) -DAPEX_MILESTONE=$(MILESTONE) -DAPEX_WOW64 -include apexwin/wow/wowside.h
WOWFPFLAGS := $(filter-out -mgeneral-regs-only -Wall -Wextra,$(WOWCFLAGS)) -mfpmath=387 -mno-sse -Iapexwin/ext/libc -w
$(B)/wobj/%.o: %.c $(KERNEL_HDR) apexwin/wow/wowside.h
	@mkdir -p $(dir $@)
	$(CC) $(WOWCFLAGS) -c $< -o $@
$(B)/wobj/apexwin/w32/fp_%.o: apexwin/w32/fp_%.c $(KERNEL_HDR) apexwin/wow/wowside.h
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -w,$(WOWFPFLAGS)) -Wno-unused-parameter -c $< -o $@
$(B)/wobj/apexwin/fp_%.o: apexwin/fp_%.c apexwin/wow/wowside.h
	@mkdir -p $(dir $@)
	$(CC) $(WOWFPFLAGS) -c $< -o $@
$(B)/wobj/%.o: %.asm
	@mkdir -p $(dir $@)
	$(NASM) -f elf32 $< -o $@
$(B)/gen/wow/w32exports.c: tools/mkw32.py $(W32_C) $(WOW_ASM)
	@mkdir -p $(dir $@)
	$(PY) tools/mkw32.py $(B)/gen/wow $(W32_C) $(WOW_ASM)
$(B)/wobj/gen/w32exports.o: $(B)/gen/wow/w32exports.c
	@mkdir -p $(dir $@)
	$(CC) $(WOWCFLAGS) -w -c $< -o $@
# the thunks: what the 32-bit side imports from the kernel ("apexwow.dll")
$(B)/gen/wowthunks.c $(B)/gen/wow/apexwow_stub.c $(B)/gen/wow/apexwow.def &: tools/mkwow.py apexwin/wow64.spec $(WOW_OBJ)
	$(PY) tools/mkwow.py apexwin/wow64.spec $(B)/gen $(WOW_OBJ)
# 32-bit POSIX programs' imports from apexos.dll, as 64-bit calls (kernel/px/pxwow.c)
$(B)/gen/pxwowexports.c: tools/mkpxwow.py sdk/px/exports.txt sdk/px/apexpx.h sdk/px/GL/gl.h
	@mkdir -p $(dir $@)
	$(PY) tools/mkpxwow.py $@ sdk/px/exports.txt sdk/px/apexpx.h sdk/px/GL/gl.h
$(B)/obj/gen/pxwowexports.o: $(B)/gen/pxwowexports.c
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) -w -c $< -o $@
$(B)/obj/gen/wowthunks.o: $(B)/gen/wowthunks.c $(KERNEL_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(KCFLAGS) -Iapexwin -Iapexwin/w32 -w -c $< -o $@
$(B)/wow/APEXWOW.DLL: $(B)/gen/wow/apexwow_stub.c $(B)/gen/wow/apexwow.def
	@mkdir -p $(dir $@)
	$(CC) -m32 -ffreestanding -fno-pic -fno-ident -w -c $(B)/gen/wow/apexwow_stub.c -o $(B)/wow/apexwow_stub.o
	$(LD) -m i386pe --no-leading-underscore --dll -e 0 -nostdlib -o $@ $(B)/wow/apexwow_stub.o $(B)/gen/wow/apexwow.def
$(B)/wow/W32WOW.DLL: $(WOW_OBJ) $(B)/wow/APEXWOW.DLL
	$(LD) -m i386pe --no-leading-underscore --dll --subsystem native -e WowEntry --image-base 0x10000000 \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -Map $(B)/wow/w32wow.map -o $(B)/wow/w32wow.dbg $(WOW_OBJ) $(B)/wow/APEXWOW.DLL
	nm -n $(B)/wow/w32wow.dbg > $(B)/wow/w32wow.sym
	$(OBJCOPY) --strip-all $(B)/wow/w32wow.dbg $@
	@echo "W32WOW.DLL: $$(stat -c %s $@) bytes"
WOW_KOBJ := $(if $(wildcard apexwin/wow64.c),$(B)/obj/gen/wowthunks.o) $(B)/obj/gen/pxwowexports.o
else
WOW_KOBJ :=
endif

KERNEL_LINK := $(filter-out $(TLS_OBJ),$(KERNEL_OBJ)) $(B)/obj/tlsfull.o $(B)/obj/gen/exports.o $(B)/obj/gen/w32exports.o $(WOW_KOBJ)
$(B)/APEXKRNL.EXE: $(KERNEL_LINK) tools/kmerge.ld
	$(LD) -m $(PEEMU) --subsystem native --image-base $(KBASE) \
	    --section-alignment 0x1000 --file-alignment 0x200 \
	    -e KiSystemStartup -nostdlib -T tools/kmerge.ld -Map $(B)/apexkrnl.map -o $(B)/apexkrnl.dbg $(KERNEL_LINK)
	nm -n $(B)/apexkrnl.dbg > $(B)/apexkrnl.sym
	$(OBJCOPY) --strip-all $(B)/apexkrnl.dbg $@
	@echo "APEXKRNL.EXE: $$(stat -c %s $@) bytes"
	@# the loaded image (with its zeroed data) must end below the boot files at 16 MB (boot/inc/arc.h)
	@$(PY) -c "import struct,sys; d=open('$@','rb').read(); pe=struct.unpack_from('<I',d,0x3c)[0]; n=struct.unpack_from('<I',d,pe+80)[0]; room=0xF00000-n; print('APEXKRNL.EXE: %u KB loaded, %d KB to spare below the boot files' % (n//1024, room//1024)); sys.exit(0 if room > 0 else 'APEXKRNL.EXE is too big to load: it would reach the boot files at 16 MB')"

# ------------------------------------------------------------------ the UEFI boot manager (Milestone 28)
# boot/efi/efildr.c twice: GRUBX64.EFI (x86-64 firmware, started by shim and signed with ApexOS's key
# for Secure Boot, Milestone 32) and BOOTIA32.EFI (32-bit firmware); the same pair on both discs.
EFI_CFLAGS := -ffreestanding -fno-builtin -fno-stack-protector -fshort-wchar -mno-red-zone -mgeneral-regs-only \
    -O2 -Wall -Wno-unused-function -I$(B)/efi -Iboot/inc
$(B)/efi/tramp.h: boot/efi/tramp.asm
	@mkdir -p $(dir $@)
	nasm -f bin -o $(B)/efi/tramp.bin $<
	$(PY) -c "import sys; d=open('$(B)/efi/tramp.bin','rb').read(); open('$@','w').write('/* boot/efi/tramp.asm, assembled */\nstatic const unsigned char TrampBin[] = {' + ','.join(str(b) for b in d) + '};\n')"
EFI_SRC := boot/efi/efildr.c boot/efi/efi.h boot/inc/arc.h boot/inc/apxlz.h boot/efi/efi.ld $(B)/efi/tramp.h
$(B)/efi/grubx64.unsigned: $(EFI_SRC)
	gcc -m64 -fpie $(EFI_CFLAGS) -c boot/efi/efildr.c -o $(B)/efi/efildr64.o
	ld -m i386pep --subsystem 10 -e efi_main --image-base 0x10000000 --dynamicbase --nxcompat \
	    --file-alignment 0x200 --section-alignment 0x1000 -nostdlib -T boot/efi/efi.ld -o $@ $(B)/efi/efildr64.o
$(B)/efi/grubx64.efi: $(B)/efi/grubx64.unsigned tools/pesign.py secureboot/apexos-sb.key secureboot/APEXOS_SECUREBOOT.cer
	$(PY) tools/pesign.py secureboot/apexos-sb.key secureboot/APEXOS_SECUREBOOT.cer $< $@
	@echo "grubx64.efi: $$(stat -c %s $@) bytes, signed"
$(B)/efi/BOOTIA32.EFI: $(EFI_SRC)
	gcc -m32 -fno-pic $(EFI_CFLAGS) -c boot/efi/efildr.c -o $(B)/efi/efildr32.o
	ld -m i386pe --subsystem 10 -e efi_main --image-base 0x400000 --dynamicbase --nxcompat \
	    --file-alignment 0x200 --section-alignment 0x1000 -nostdlib -T boot/efi/efi.ld -o $@ $(B)/efi/efildr32.o
	@echo "BOOTIA32.EFI: $$(stat -c %s $@) bytes"
# the disc's UEFI El Torito image, which is also a USB drive's EFI System Partition
EFI_FILES := EFI/BOOT/BOOTX64.EFI=ext/shim/shimx64.efi EFI/BOOT/grubx64.efi=$(B)/efi/grubx64.efi \
    EFI/BOOT/mmx64.efi=ext/shim/mmx64.efi EFI/BOOT/BOOTIA32.EFI=$(B)/efi/BOOTIA32.EFI \
    ENROLL_APEXOS_KEY.cer=secureboot/APEXOS_SECUREBOOT.cer
$(B)/efi/EFIBOOT.IMG: $(B)/efi/grubx64.efi $(B)/efi/BOOTIA32.EFI tools/mkefiimg.py
	$(PY) tools/mkefiimg.py $@ 4 $(EFI_FILES)
# the USB loader for Rufus's ISO Image mode (Milestone 23)
$(B)/MTLD_F32: boot/usbfat/mtldf32.asm
	nasm -f bin -o $@ $<
# what a disc carries for UEFI and Rufus, next to the BIOS boot (in $(1), the staging folder)
define DISC_BOOT_EXTRAS
	mkdir -p $(1)/EFI/BOOT $(1)/HD_Load/USB_Boot
	cp ext/shim/shimx64.efi $(1)/EFI/BOOT/BOOTX64.EFI
	cp $(B)/efi/grubx64.efi $(1)/EFI/BOOT/grubx64.efi
	cp ext/shim/mmx64.efi $(1)/EFI/BOOT/mmx64.efi
	cp $(B)/efi/BOOTIA32.EFI $(1)/EFI/BOOT/BOOTIA32.EFI
	cp secureboot/APEXOS_SECUREBOOT.cer $(1)/ENROLL_APEXOS_KEY.cer
	cp $(B)/efi/EFIBOOT.IMG $(1)/BOOT/EFIBOOT.IMG
	cp $(B)/MTLD_F32 $(1)/HD_Load/USB_Boot/MTLD_F32
	printf 'This file tells Rufus that the ApexOS disc can be written in "ISO Image mode": Rufus then\r\ninstalls the boot record that starts MTLD_F32 (the ApexOS USB loader, from HD_Load\\USB_Boot) from the drive.\r\n' > $(1)/kolibri.img
endef

# ------------------------------------------------------------------ Setup from Windows and Linux (Milestone 32)
# SETUP-WINDOWS.EXE (x64, built with clang for Windows and lld, against import libraries made from
# hostsetup/win/*.def) and Setup-Linux (static); both draw with the disc's fonts and logo.
$(B)/hostsetup/assets.h: $(B)/assets.stamp tools/mkhostassets.py
	@mkdir -p $(dir $@)
	$(PY) tools/mkhostassets.py $(B)/iso $@
HOSTWIN_DLLS := kernel32 user32 gdi32 comdlg32
$(B)/hostsetup/SETUP-WINDOWS.EXE: hostsetup/win/setupwin.c hostsetup/win/win.h hostsetup/core.h boot/inc/apxlz.h $(B)/hostsetup/assets.h $(patsubst %,hostsetup/win/%.def,$(HOSTWIN_DLLS))
	for d in $(HOSTWIN_DLLS); do llvm-dlltool -m i386:x86-64 -d hostsetup/win/$$d.def -l $(B)/hostsetup/$$d.lib || exit 1; done
	clang --target=x86_64-pc-windows-msvc -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe -O2 -w \
	    -I$(B)/hostsetup -c hostsetup/win/setupwin.c -o $(B)/hostsetup/setupwin.obj
	lld-link /nologo /subsystem:windows /entry:Start /nodefaultlib /dynamicbase /nxcompat /out:$@ $(B)/hostsetup/setupwin.obj \
	    $(patsubst %,$(B)/hostsetup/%.lib,$(HOSTWIN_DLLS))
	@echo "SETUP-WINDOWS.EXE: $$(stat -c %s $@) bytes"
$(B)/hostsetup/Setup-Linux: hostsetup/linux/setuplinux.c hostsetup/core.h boot/inc/apxlz.h $(B)/hostsetup/assets.h
	gcc -O2 -static -w -I$(B)/hostsetup -o $@ hostsetup/linux/setuplinux.c
	strip $@
	@echo "Setup-Linux: $$(stat -c %s $@) bytes"
HOSTSETUP := $(B)/hostsetup/SETUP-WINDOWS.EXE $(B)/hostsetup/Setup-Linux

# ------------------------------------------------------------------ CD image
WOW_DLL := $(if $(WOW_KOBJ),$(B)/wow/W32WOW.DLL)
# the kernel's function names, for the stop screen and crash reports (Milestone 35)
$(B)/APEXKRNL.SYM: $(B)/APEXKRNL.EXE tools/mksym.py
	$(PY) tools/mksym.py $(B)/apexkrnl.sym $(B)/APEXKRNL.EXE $@

# px64's runtime (Milestone 39): musl's dynamic linker, which is its libc, as /lib/ld-musl-x86_64.so.1
# (\SystemRoot\PX64\lib) for 64-bit Linux programs such as Wine's Unix side
PX64_RT := $(if $(filter x86-64,$(ARCH)),$(B)/px64/sysroot/lib/libc.so)
$(B)/px64/sysroot/lib/libc.so: tools/mkpx64rt.sh
	sh tools/mkpx64rt.sh $(B)
# and FreeType, which Wine's win32u draws all text with
PX64_FT := $(if $(filter x86-64,$(ARCH)),$(B)/px64/sysroot/lib/libfreetype.so.6)
$(B)/px64/sysroot/lib/libfreetype.so.6: tools/mkfreetype.sh $(B)/px64/sysroot/lib/libc.so
	sh tools/mkfreetype.sh $(B)

$(B)/ApexOS-Full-$(ARCH).iso: $(PX64_RT) $(PX64_FT) $(HOSTSETUP) $(B)/upgrade/SETUP.EXE $(B)/SPEECH.DLL $(B)/SAMHOST.EXE $(B)/APEXKRNL.SYM $(B)/efi/EFIBOOT.IMG $(B)/MTLD_F32 $(B)/APXLDR.BIN $(B)/APXMBR.BIN $(B)/APXHYB.BIN $(B)/APEXKRNL.EXE $(WOW_DLL) $(B)/assets.stamp tools/mkiso.py
	@mkdir -p $(B)/iso/BOOT $(B)/iso/APEX/SYSTEM32
	cp $(B)/APXLDR.BIN $(B)/iso/BOOT/APXLDR.BIN
	cp $(B)/APXMBR.BIN $(B)/iso/BOOT/APXMBR.BIN
	cp $(B)/APEXKRNL.EXE $(B)/iso/APEX/SYSTEM32/APEXKRNL.EXE
	cp $(B)/APEXKRNL.SYM $(B)/iso/APEX/SYSTEM32/APEXKRNL.SYM
	$(if $(WOW_DLL),cp $(WOW_DLL) $(B)/iso/APEX/SYSTEM32/W32WOW.DLL)
	cp $(B)/SPEECH.DLL $(B)/iso/APEX/SYSTEM32/SPEECH.DLL
	cp $(B)/SAMHOST.EXE $(B)/iso/APEX/SYSTEM32/SAMHOST.EXE
	cp $(B)/upgrade/SETUP.EXE $(B)/iso/SETUP.EXE
	$(PY) tools/mkautorun.py $(B)/iso "ApexOS 2003"
	cp $(B)/hostsetup/SETUP-WINDOWS.EXE $(B)/iso/SETUP-WINDOWS.EXE
	cp $(B)/hostsetup/Setup-Linux $(B)/iso/Setup-Linux
	printf 'ApexOS installation disc\r\nStart the computer from this disc to try ApexOS or to install it on the hard disk.\r\nTo upgrade the ApexOS already on a computer, open this disc in Computer and double-click SETUP.EXE.\r\nFrom Windows: open this disc (or the .iso) and run SETUP-WINDOWS.EXE; it restarts the PC into ApexOS Setup.\r\nFrom Linux: open this disc (or the .iso) and run Setup-Linux; it restarts the PC into ApexOS Setup.\r\n' > $(B)/iso/README.TXT
	$(call DISC_BOOT_EXTRAS,$(B)/iso)
	$(if $(PX64_RT),mkdir -p $(B)/iso/APEX/PX64/lib && cp $(PX64_RT) $(B)/iso/APEX/PX64/lib/ld-musl-x86_64.so.1 && cp $(PX64_FT) $(B)/iso/APEX/PX64/lib/libfreetype.so.6)
	$(PY) tools/chkbootarea.py $(B)/iso
	APEX_VOLID=APEXOS_M$(MILESTONE)_$(VOLARCH) $(PY) tools/mkiso.py $(B)/iso BOOT/APXLDR.BIN $@ --bootfiles $(BOOTFILES) --mbr $(B)/APXHYB.BIN --efi BOOT/EFIBOOT.IMG

# ApexOS 2003 (the one disc): the system above, marked as ApexOS 2003 - one product, which the code underneath
# calls Professional on x86. Setup takes ApexOS 2003 keys only (docs/ProductKeys.txt).
$(B)/ApexOS2003.iso: $(B)/ApexOS-Full-$(ARCH).iso tools/mkotf.py $(wildcard assets/plus99/*.JPG)
	rm -rf $(B)/iso-2003 && cp -r $(B)/iso $(B)/iso-2003
	$(PY) tools/mkotf.py $(B)/iso-2003/APEX/FONTS
	cp assets/plus99/*.JPG $(B)/iso-2003/APEX/WEB/
	printf '[Edition]\r\nEdition=Professional\r\nArch=x86\r\nProduct=ApexOS 2003\r\n' > $(B)/iso-2003/APEX/EDITION.INI
	rm -rf $(B)/iso-2003/APEX/WEB/EDITIONS $(B)/iso-2003/SETUP-WINDOWS.EXE $(B)/iso-2003/Setup-Linux
	printf 'ApexSoft ApexOS 2003 installation disc\r\nStart the computer from this disc to install ApexOS 2003 on the hard disk.\r\nTo upgrade Apex97 or Apex99, run SETUP.EXE on this disc from its desktop.\r\n' > $(B)/iso-2003/README.TXT
	APEX_VOLID=APEX2003 $(PY) tools/mkiso.py $(B)/iso-2003 BOOT/APXLDR.BIN $@ --bootfiles $(BOOTFILES) --mbr $(B)/APXHYB.BIN --efi BOOT/EFIBOOT.IMG
	rm -rf $(B)/iso-2003
apex2003: $(B)/ApexOS2003.iso
apex99: apex2003
.PHONY: apex99

# The edition discs (Milestone 20): the same system, marked by \APEX\EDITION.INI, so Setup takes
# only that edition's keys and the installed system is that edition. Ultimate also carries the
# Apex Office and Apex Games discs in \APEX\EXTRAS, installed at First Boot.
edname = $(if $(filter MediaCenter,$(1)),Media Center,$(1))
$(B)/ApexOS-%-$(ARCH).iso: $(B)/ApexOS-Full-$(ARCH).iso $(B)/ApexOffice.iso $(B)/ApexGames.iso $(B)/ApexLive.iso
	rm -rf $(B)/iso-$* && cp -r $(B)/iso $(B)/iso-$*
	printf '[Edition]\r\nEdition=%s\r\nArch=$(ARCH)\r\nMilestone=$(MILESTONE)\r\n' "$(call edname,$*)" > $(B)/iso-$*/APEX/EDITION.INI
	rm -rf $(B)/iso-$*/APEX/WEB/EDITIONS
	@# Apex Internal PC (Bochs) only on the editions that have it: Professional, Workstation, Ultimate, Enterprise, Business
	case "$*" in Professional|Workstation|Ultimate|Enterprise|Business) ;; *) rm -rf $(B)/iso-$*/APEX/IPC ;; esac
	@# Embedded (Milestone 38): the lean disc - no sample media, voices, Pinball, theme pictures or other sound schemes
	if [ "$*" = Embedded ]; then \
	  rm -rf $(B)/iso-$*/APEX/SPEECH $(B)/iso-$*/APEX/PINBALL $(addprefix $(B)/iso-$*/APEX/MEDIA/,AERO FIELD FLUENT METRO MUSIC PICTURES SEA SPACE VIDEOS) && \
	  find $(B)/iso-$*/APEX/WEB -maxdepth 1 -type f \( -name '*.JPG' -o -name 'THUMB*.AIM' \) ! -name LOGON.JPG -delete && \
	  mkdir -p $(B)/iso-$*/APEX/STARTUP && printf '[Shortcut]\r\nTarget=theaterpos.exe\r\nName=Theater POS\r\n' > $(B)/iso-$*/APEX/STARTUP/POS.LNK; fi
	@# Student and Educator (Milestone 39): lean too, keeping Fluent's sounds
	case "$*" in Student|Educator) \
	  rm -rf $(B)/iso-$*/APEX/SPEECH $(B)/iso-$*/APEX/PINBALL $(addprefix $(B)/iso-$*/APEX/MEDIA/,AERO FIELD METRO MUSIC PICTURES SEA SPACE VIDEOS) && \
	  find $(B)/iso-$*/APEX/WEB -maxdepth 1 -type f \( -name '*.JPG' -o -name 'THUMB*.AIM' \) ! -name LOGON.JPG -delete ;; esac
	$(PY) tools/mkedwall.py "$(call edname,$*)" $(B)/iso-$*/APEX/WEB
	printf 'ApexOS %s ($(ARCH)) installation disc\r\nStart the computer from this disc to try ApexOS or to install it on the hard disk.\r\nSetup asks for an ApexOS %s ($(ARCH)) product key.\r\nTo upgrade the ApexOS already on a computer, open this disc in Computer and double-click SETUP.EXE.\r\nFrom Windows: open this disc (or the .iso) and run SETUP-WINDOWS.EXE; it restarts the PC into ApexOS Setup.\r\nFrom Linux: open this disc (or the .iso) and run Setup-Linux; it restarts the PC into ApexOS Setup.\r\n' "$(call edname,$*)" "$(call edname,$*)" > $(B)/iso-$*/README.TXT
	if [ "$*" = Ultimate ]; then mkdir -p $(B)/iso-$*/APEX/EXTRAS && cp -r $(B)/office/disc $(B)/iso-$*/APEX/EXTRAS/OFFICE && printf 'Edition=Complete\r\nBundled=1\r\n' > $(B)/iso-$*/APEX/EXTRAS/OFFICE/EDITION.INI && cp -r $(B)/games/disc $(B)/iso-$*/APEX/EXTRAS/GAMES && cp -r $(B)/live/disc $(B)/iso-$*/APEX/EXTRAS/LIVE; fi
	@# Business (Milestone 38): Apex Office built in, like Ultimate's
	if [ "$*" = Business ]; then mkdir -p $(B)/iso-$*/APEX/EXTRAS && cp -r $(B)/office/disc $(B)/iso-$*/APEX/EXTRAS/OFFICE && printf 'Edition=Complete\r\nBundled=1\r\n' > $(B)/iso-$*/APEX/EXTRAS/OFFICE/EDITION.INI; fi
	APEX_VOLID=$$(echo "APEX_$*_$(VOLARCH)" | tr a-z A-Z | cut -c1-32) $(PY) tools/mkiso.py $(B)/iso-$* BOOT/APXLDR.BIN $@ --bootfiles $(BOOTFILES) --mbr $(B)/APXHYB.BIN --efi BOOT/EFIBOOT.IMG
	rm -rf $(B)/iso-$*

# ------------------------------------------------------------------ Apex programs (the SDK)
# Programs are PE DLL-style images that import from apexos.dll. They link against a stub DLL
# with the same export names, so ld writes the import tables; the kernel's loader fills them.
$(B)/sdk/APEXOS.DLL: $(B)/sdk/apexos_stub.c $(B)/sdk/apexos.def
	$(CC) $(PROGC) -ffreestanding -fno-pic -fno-ident -w -c $(B)/sdk/apexos_stub.c -o $(B)/sdk/apexos_stub.o
	$(LD) -m $(PEEMU) --no-leading-underscore --dll -e 0 -nostdlib -o $@ $(B)/sdk/apexos_stub.o $(B)/sdk/apexos.def

OFC_YEAR ?= 2003
PCFLAGS := $(KCFLAGS) -DAPEX_PROGRAM -include $(B)/sdk/apexdata.h -Isdk -Ioffice/common -DOFC_YEAR=$(OFC_YEAR)
PROG_HDR := $(KERNEL_HDR) $(B)/sdk/apexdata.h $(wildcard sdk/*.h) $(wildcard office/common/*.h) $(wildcard ga/service/*.h)
$(B)/pobj/%.o: %.c $(PROG_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(PCFLAGS) -c $< -o $@
# the spreadsheet does its arithmetic in the FPU (programs run on the desktop thread, which may)
PFPFLAGS := $(filter-out -mgeneral-regs-only,$(PCFLAGS)) $(X87)
$(B)/pobj/office/sheets/%.o: office/sheets/%.c $(PROG_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(PFPFLAGS) -c $< -o $@

define PROGRAM
$(B)/office/disc/$(1): $(patsubst %.c,$(B)/pobj/%.o,$(2)) $(B)/sdk/APEXOS.DLL
	@mkdir -p $$(dir $$@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $$@ $$(filter %.o,$$^) $(B)/sdk/APEXOS.DLL
	@echo "$(1): $$$$(stat -c %s $$@) bytes"
endef

# SAMHOST.EXE: the Microsoft voices from the user's msttsl.exe (apexwin/samhost; a 32-bit Windows
# program on both architectures, with libmspack for msttsl.exe's cabinet)
SAMHOST_SRC := apexwin/samhost/samhost.c $(addprefix ext/libmspack/,cabd.c lzxd.c mszipd.c qtmd.c system.c)
SAMHOST_CF   = --target=i686-pc-windows-msvc -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe -O2 \
               -nostdinc -isystem $(PX_SYSROOT)/include -isystem $(shell clang -print-resource-dir)/include -Iext/libmspack -w -D_WIN32
$(B)/SAMHOST.EXE: $(SAMHOST_SRC) $(wildcard ext/libmspack/*.h) apexwin/samhost/mspackio.h $(wildcard apexwin/samhost/*.def) $(PX_LIBC)
	@mkdir -p $(B)/samhost
	for d in kernel32 user32 ole32 advapi32 msvcrt; do llvm-dlltool -m i386 -k -d apexwin/samhost/$$d.def -l $(B)/samhost/$$d.lib || exit 1; done
	for f in $(SAMHOST_SRC); do clang $(SAMHOST_CF) $$(case $$f in ext/*) echo -include apexwin/samhost/mspackio.h;; esac) \
	    -c $$f -o $(B)/samhost/$$(basename $$f .c).obj || exit 1; done
	lld-link /nologo /subsystem:windows /entry:Start /nodefaultlib /machine:x86 /out:$@ $(B)/samhost/*.obj $(B)/samhost/*.lib

# the voices (Milestone 38): Flite, its English and Kal, out of the kernel into SYSTEM32\SPEECH.DLL
# (apexwin/narrator/speechdll.c), which the speech service loads when something first speaks
FLITE_OBJ := $(patsubst %.c,$(B)/obj/%.o,$(FLITE_C))
$(B)/pobj/apexwin/narrator/speechdll.o: apexwin/narrator/speechdll.c apexwin/narrator/speechdll.h $(PROG_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(PFPFLAGS) -c $< -o $@
$(B)/SPEECH.DLL: $(FLITE_OBJ) $(B)/pobj/apexwin/narrator/speechdll.o $(B)/sdk/APEXOS.DLL
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e SpeechMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $@ $(filter %.o,$^) $(B)/sdk/APEXOS.DLL
	@echo "SPEECH.DLL: $$(stat -c %s $@) bytes"

OFFICE_COMMON := $(wildcard office/common/*.c)
$(eval $(call PROGRAM,SETUP.EXE,$(wildcard office/setup/*.c) $(OFFICE_COMMON)))
# each architecture's programs have their own folder: OFFICE (x86), OFFICE64 (x86-64)
OFFDIR := $(if $(filter x86-64,$(ARCH)),OFFICE64,OFFICE)
$(eval $(call PROGRAM,$(OFFDIR)/WRITE.EXE,$(wildcard office/write/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/SHEETS.EXE,$(wildcard office/sheets/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/SHOW.EXE,$(wildcard office/show/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/PUBLISH.EXE,$(wildcard office/publish/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/NOTEBOOK.EXE,$(wildcard office/notebook/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/BASE.EXE,$(wildcard office/base/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/MAIL.EXE,$(wildcard office/mail/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/FORMS.EXE,office/forms/designer.c office/forms/formcore.c $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/FILLER.EXE,office/forms/filler.c office/forms/formcore.c $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/WORKSPACE.EXE,$(wildcard office/workspace/*.c) $(OFFICE_COMMON)))
$(eval $(call PROGRAM,$(OFFDIR)/PAGES.EXE,$(wildcard office/pages/*.c) $(OFFICE_COMMON)))

OFFICE_FILES := $(B)/office/disc/SETUP.EXE $(B)/office/disc/$(OFFDIR)/WRITE.EXE $(B)/office/disc/$(OFFDIR)/SHEETS.EXE $(B)/office/disc/$(OFFDIR)/SHOW.EXE $(B)/office/disc/$(OFFDIR)/PUBLISH.EXE $(B)/office/disc/$(OFFDIR)/NOTEBOOK.EXE $(B)/office/disc/$(OFFDIR)/BASE.EXE $(B)/office/disc/$(OFFDIR)/MAIL.EXE $(B)/office/disc/$(OFFDIR)/FORMS.EXE $(B)/office/disc/$(OFFDIR)/FILLER.EXE $(B)/office/disc/$(OFFDIR)/WORKSPACE.EXE $(B)/office/disc/$(OFFDIR)/PAGES.EXE
# Apex Office's fonts (tools/mkofficefonts.py): the same for both architectures, so made once
OFONTS := build/officefonts
build/officefonts.stamp: tools/mkofficefonts.py $(wildcard assets/fonts/office/*.ttf assets/fonts/office/licenses/*)
	rm -rf $(OFONTS)
	$(PY) tools/mkofficefonts.py $(OFONTS)
	touch $@
$(B)/office.stamp: tools/iconsets.py tools/mkoffice.py build/officefonts.stamp
	@mkdir -p $(B)/office/disc
	$(PY) tools/mkoffice.py $(B)/office/disc $(OFFDIR)
	rm -rf $(B)/office/disc/FONTS
	cp -r $(OFONTS) $(B)/office/disc/FONTS
	@touch $@
$(B)/ApexOffice.iso: $(OFFICE_FILES) $(B)/office.stamp tools/mkiso.py
	$(PY) tools/mkautorun.py $(B)/office/disc "Apex Office $(OFC_YEAR)"
	APEX_VOLID=APEX_OFFICE $(PY) tools/mkiso.py $(B)/office/disc - $@

# ------------------------------------------------------------------ the upgrade (Milestone 29)
# SETUP.EXE in the root of each ApexOS disc: run from a running ApexOS, it upgrades it in place
$(B)/upgrade/SETUP.EXE: $(B)/pobj/upgrade/upgrade.o $(B)/sdk/APEXOS.DLL
	@mkdir -p $(dir $@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $@ $< $(B)/sdk/APEXOS.DLL
	nasm -f bin -o $(B)/upgrade/dosstub.bin upgrade/dosstub.asm
	$(PY) tools/dosstub.py $(B)/upgrade/dosstub.bin $@
$(B)/upgrade/SETUP.EXE: upgrade/dosstub.asm tools/dosstub.py
$(B)/pobj/upgrade/upgrade.o: boot/inc/apxlz.h

# ------------------------------------------------------------------ the Apex Guest Additions disc
define GAPROGRAM
$(B)/ga/disc/$(1): $(patsubst %.c,$(B)/pobj/%.o,$(2)) $(B)/sdk/APEXOS.DLL
	@mkdir -p $$(dir $$@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $$@ $$(filter %.o,$$^) $(B)/sdk/APEXOS.DLL
	@echo "$(1): $$$$(stat -c %s $$@) bytes"
endef
$(B)/pobj/ga/%.o: PCFLAGS += -Iga/service
$(eval $(call GAPROGRAM,SETUP.EXE,$(wildcard ga/setup/*.c)))
GADIR := $(if $(filter x86-64,$(ARCH)),GA64,GA)
$(eval $(call GAPROGRAM,$(GADIR)/GUESTADD.EXE,$(wildcard ga/service/*.c)))
GA_FILES := $(B)/ga/disc/SETUP.EXE $(B)/ga/disc/$(GADIR)/GUESTADD.EXE
$(B)/ga.stamp: tools/mkga.py tools/mkassets.py
	@mkdir -p $(B)/ga/disc
	$(PY) tools/mkga.py $(B)/ga/disc $(GADIR)
	@touch $@
$(B)/ApexGuestAdditions.iso: $(GA_FILES) $(B)/ga.stamp tools/mkiso.py
	APEX_VOLID=APEX_GUESTADD $(PY) tools/mkiso.py $(B)/ga/disc - $@

clean:
	rm -rf $(B)

# ------------------------------------------------------------------ POSIX programs (kernel/px)
# Built with clang for i386 Linux against musl (ext/musl), linked into PE images like any Apex
# program; tools/mkpxrt.sh builds musl and compiler-rt's builtins into build/px/sysroot.
PX_SYSROOT := $(B)/px/sysroot
PXCC       := clang --target=i686-linux-musl -march=pentium4
PXCFLAGS   := -O2 -fPIE -fno-stack-protector -fno-asynchronous-unwind-tables -nostdinc \
              -isystem $(PX_SYSROOT)/include -isystem $(shell clang -print-resource-dir)/include -Isdk/px -D__APEXOS__ \
              -Wno-everything
PX_LIBC    := $(PX_SYSROOT)/lib/libc.a
PX_RT      := $(PX_SYSROOT)/lib/libcompiler_rt.a

$(PX_LIBC) $(PX_RT) &: tools/mkpxrt.sh
	tools/mkpxrt.sh $(B)

# what POSIX programs link against for ApexOS's own functions (sdk/px/exports.txt)
$(B)/sdk/px/libapexos.so: sdk/px/exports.txt
	@mkdir -p $(dir $@)
	grep -v '^#' sdk/px/exports.txt | awk 'NF { print "void " $$1 "(void) {}" }' > $(B)/sdk/px/stub.c
	$(PXCC) -shared -nostdlib -fPIC -o $@ $(B)/sdk/px/stub.c

$(B)/pxobj/%.o: %.c $(PX_LIBC) $(wildcard sdk/px/*.h)
	@mkdir -p $(dir $@)
	$(PXCC) $(PXCFLAGS) $(PXEXTRA) -c $< -o $@

# POSIX programs are static-PIE ELF images; the loader relocates them and binds their apexos.dll imports
PXLDFLAGS := -m elf_i386 -pie --no-dynamic-linker -z notext -z noexecstack -z norelro --hash-style=sysv -e _start_apex -s
# $(call PXPROGRAM,output,objects,libraries)
define PXPROGRAM
$(1): $(B)/pxobj/sdk/px/crt0.o $(2) $(PX_LIBC) $(PX_RT) $(B)/sdk/px/libapexos.so
	@mkdir -p $$(dir $$@)
	$(LD) $(PXLDFLAGS) -o $$@ $(B)/pxobj/sdk/px/crt0.o $(2) $(3) $(PX_LIBC) $(PX_RT) $(B)/sdk/px/libapexos.so
endef

$(eval $(call PXPROGRAM,$(B)/games/PXTEST.EXE,$(B)/pxobj/games/pxtest/pxtest.o,))
$(eval $(call PXPROGRAM,$(B)/games/GLTEST.EXE,$(B)/pxobj/games/gltest/gltest.o,))
$(eval $(call PXPROGRAM,$(B)/games/AUDTEST.EXE,$(B)/pxobj/games/audtest/audtest.o,))
$(eval $(call PXPROGRAM,$(B)/games/THRTEST.EXE,$(B)/pxobj/tests/px/thrtest.o,))

# Apex Internal PC's engine (Milestone 34): Bochs (ext/bochs, LGPL) with the ApexOS display
# (ports/bochs), configured with tools/pxexe.sh; on the disc in \APEX\IPC (C:\ApexOS\IPC installed)
$(B)/ipc.stamp: tools/mkbochs.sh tools/pxexe.sh ports/bochs/apexgui.cc $(B)/pxobj/sdk/px/crt0.o $(B)/pxobj/sdk/px/cxa_thread.o $(PX_LIBC) $(PX_RT) $(PX_SYSROOT)/lib/libc++.a $(B)/sdk/px/libapexos.so $(B)/assets.stamp
	tools/mkbochs.sh $(B) $(B)/iso/APEX/IPC
	@touch $@
bochs: $(B)/ipc.stamp

# ClassiCube (ext/classicube, BSD-3) with ApexOS window/audio backends (games/classicube)
CC_SRC  := $(wildcard ext/classicube/src/*.c) $(wildcard games/classicube/*.c) $(wildcard ext/classicube/third_party/bearssl/*.c)
CC_OBJ  := $(patsubst %.c,$(B)/pxobj/%.o,$(CC_SRC))
$(CC_OBJ): PXEXTRA := -Iext/classicube/src -mfpmath=sse -msse2 -O2
$(CC_OBJ): $(wildcard ext/classicube/src/*.h)
$(eval $(call PXPROGRAM,$(B)/games/CLASSICUBE.EXE,$(CC_OBJ),))

# a test disc: the ApexOS disc with the ported programs in GAMES (not shipped)
testiso: $(B)/ApexOS-Full-$(ARCH).iso $(B)/games/CLASSICUBE.EXE $(B)/games/GLTEST.EXE
	rm -rf $(B)/isotest && cp -r $(B)/iso $(B)/isotest && mkdir -p $(B)/isotest/GAMES/FONTS
	cp $(B)/games/CLASSICUBE.EXE $(B)/isotest/GAMES/CCUBE.EXE
	cp $(B)/games/GLTEST.EXE $(B)/isotest/GAMES/GLTEST.EXE
	cp /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf $(B)/isotest/GAMES/FONTS/DEJAVU.TTF
	if [ -f /tmp/claude-0/ccdefault.zip ]; then mkdir -p $(B)/isotest/GAMES/TEXPACKS && cp /tmp/claude-0/ccdefault.zip $(B)/isotest/GAMES/TEXPACKS/DEFAULT.ZIP; fi
	if [ -f $(B)/games/RETROARCH.EXE ]; then mkdir -p $(B)/isotest/GAMES/RA/CORES && cp $(B)/games/RETROARCH.EXE $(B)/isotest/GAMES/RA/RA.EXE; fi
	for c in $(B)/games/cores/*.so; do [ -f $$c ] && cp $$c $(B)/isotest/GAMES/RA/CORES/$$(basename $$c | tr a-z A-Z); done; true
	if [ -d /tmp/claude-0/roms ]; then cp /tmp/claude-0/roms/* $(B)/isotest/GAMES/RA/; fi
	APEX_VOLID=APEXOS_TEST $(PY) tools/mkiso.py $(B)/isotest BOOT/APXLDR.BIN $(B)/ApexOS-test.iso --bootfiles $(BOOTFILES) --mbr $(B)/APXHYB.BIN

# ------------------------------------------------------------------ the Apex Games disc
define GPROGRAM
$(B)/games/disc/$(1): $(patsubst %.c,$(B)/pobj/%.o,$(2)) $(B)/sdk/APEXOS.DLL
	@mkdir -p $$(dir $$@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $$@ $$(filter %.o,$$^) $(B)/sdk/APEXOS.DLL
endef
$(eval $(call GPROGRAM,SETUP.EXE,$(wildcard games/setup/*.c) $(OFFICE_COMMON)))

RA_CORES    := FCEUMM SNES9X GPGX MGBA PCSX
GAMES_FILES := $(B)/games/disc/SETUP.EXE $(B)/games/disc/CCUBE/CCUBE.EXE $(B)/games/disc/RETROARC/RETROARC.EXE \
               $(B)/games/disc/DOSBOX/DOSBOX.EXE \
               $(B)/games/cores.stamp $(B)/games/uzdoom.stamp
$(B)/games/disc/RETROARC/RETROARC.EXE: $(B)/games/RETROARCH.EXE
	@mkdir -p $(dir $@)
	cp $< $@
# DOSBox: RetroArch again, under a name that has it start the DOSBox Pure core
$(B)/games/disc/DOSBOX/DOSBOX.EXE: $(B)/games/RETROARCH.EXE
	@mkdir -p $(dir $@)
	cp $< $@
# the emulator cores (ext/cores), built by mkcores.sh, go in RETROARC\CORES
$(B)/games/cores.stamp: tools/mkcores.sh tools/pxcc.sh $(PX_LIBC) $(PX_RT) $(PX_SYSROOT)/lib/libc++.a $(shell find ext/cores -type f -not -path "ext/cores/info/*")
	tools/mkcores.sh $(B)
	@mkdir -p $(B)/games/disc/RETROARC/CORES
	for c in $(RA_CORES); do cp $(B)/games/cores/$$c.so $(B)/games/disc/RETROARC/CORES/$$c.SO; done
	@mkdir -p $(B)/games/disc/DOSBOX/CORES
	cp $(B)/games/cores/DOSBOX.so $(B)/games/disc/DOSBOX/CORES/DOSBOX.SO
	@touch $@
$(B)/games/disc/CCUBE/CCUBE.EXE: $(B)/games/CLASSICUBE.EXE
	@mkdir -p $(dir $@)
	cp $< $@
# UZDoom (GPLv3; UZ_DIR) with its ApexOS platform layer (games/uzdoom/port), built by CMake
UZ_DIR   ?= ext/uzdoom
$(PX_SYSROOT)/lib/libc++.a: tools/mkcxxrt.sh $(PX_LIBC)
	tools/mkcxxrt.sh $(B)
$(B)/games/uzdoom.stamp: $(PX_SYSROOT)/lib/libc++.a $(B)/pxobj/sdk/px/crt0.o $(B)/pxobj/sdk/px/cxa_thread.o $(B)/sdk/px/libapexos.so FORCE
	tools/mkuzdoom.sh $(B) $(abspath $(UZ_DIR))
	@mkdir -p $(B)/games/disc/UZDOOM
	@ch=0; for f in uzdoom:UZDOOM.EXE uzdoom.pk3:UZDOOM.PK3 game_support.pk3:GAMESUPP.PK3 game_widescreen_gfx.pk3:WIDEGFX.PK3; do \
	    s=$(B)/uzdoom/target/$${f%%:*}; d=$(B)/games/disc/UZDOOM/$${f##*:}; \
	    cmp -s $$s $$d || { cp $$s $$d; ch=1; }; done; \
	    [ $$ch = 0 ] && [ -f $@ ] || touch $@
$(B)/games.stamp: tools/mkgames.py $(wildcard ext/cores/info/*)
	@mkdir -p $(B)/games/disc
	UZ_DIR=$(abspath $(UZ_DIR)) $(PY) tools/mkgames.py $(B)/games/disc
	@touch $@
$(B)/ApexGames.iso: $(GAMES_FILES) $(B)/games.stamp tools/mkiso.py
	$(PY) tools/mkautorun.py $(B)/games/disc "Apex Games"
	APEX_VOLID=APEX_GAMES $(PY) tools/mkiso.py $(B)/games/disc - $@
games: $(B)/ApexGames.iso

# ------------------------------------------------------------------ the Apex Plus disc (Milestone 28)
# Like Microsoft Plus!: themes, games, and Theme Creator and Apex Media Center for the editions
# without them. SETUP.EXE and the games are Apex programs, so each architecture has its own
# folder of games (PLUS, PLUS64); icons and the themes' pictures are shared.
define PLUSPROGRAM
$(B)/plus/disc/$(1): $(patsubst %.c,$(B)/pobj/%.o,$(2)) $(B)/sdk/APEXOS.DLL
	@mkdir -p $$(dir $$@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $$@ $$(filter %.o,$$^) $(B)/sdk/APEXOS.DLL
	@echo "$(1): $$$$(stat -c %s $$@) bytes"
endef
$(B)/pobj/plus/%.o: PCFLAGS += -Iplus/common
$(B)/pobj/plus/%.o: plus/common/pg.h
PLUSDIR     := $(if $(filter x86-64,$(ARCH)),PLUS64,PLUS)
PLUS_COMMON := plus/common/pg.c
PLUS_GAMES  := WAR REVERSI FREECELL HEARTS
$(eval $(call PLUSPROGRAM,SETUP.EXE,$(wildcard plus/setup/*.c)))
$(foreach g,$(PLUS_GAMES),$(eval $(call PLUSPROGRAM,$(PLUSDIR)/$(g).EXE,plus/$(shell echo $(g) | tr A-Z a-z)/$(shell echo $(g) | tr A-Z a-z).c $(PLUS_COMMON))))
PLUS_FILES  := $(B)/plus/disc/SETUP.EXE $(foreach g,$(PLUS_GAMES),$(B)/plus/disc/$(PLUSDIR)/$(g).EXE)
$(B)/plus.stamp: tools/iconsets.py tools/mkplus.py tools/mkassets.py tools/mkschemes.py $(wildcard assets/plus/*)
	@mkdir -p $(B)/plus/disc
	$(PY) tools/mkplus.py $(B)/plus/disc
	@touch $@
$(B)/ApexPlus.iso: $(PLUS_FILES) $(B)/plus.stamp tools/mkiso.py
	$(PY) tools/mkautorun.py $(B)/plus/disc "Apex Plus"
	APEX_VOLID=APEX_PLUS $(PY) tools/mkiso.py $(B)/plus/disc - $@
plus: $(B)/ApexPlus.iso

# ------------------------------------------------------------------ ApexOS 2003's packs (the XP era's own programs)
# Apex Messenger, Desktop Cleanup Wizard and Apex PowerToys (floppies), ApexOS 2003 Multimedia, Apex Pinball
# Tables and Apex Board Games (CDs). Each program is an Apex program of its own; packs/setup is the Setup of
# them all, told what to install by the SETUP.INF tools/mkpacks.py writes beside it.
define PACKPROGRAM
$(B)/packs/bin/$(1): $(patsubst %.c,$(B)/pobj/%.o,$(2)) $(B)/sdk/APEXOS.DLL
	@mkdir -p $$(dir $$@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $$@ $$(filter %.o,$$^) $(B)/sdk/APEXOS.DLL
	@echo "$(1): $$$$(stat -c %s $$@) bytes"
endef
$(B)/pobj/packs/%.o: PCFLAGS += -Ipacks/common
$(B)/pobj/packs/%.o: packs/common/pk.h
PK_COMMON := packs/common/pk.c packs/common/pkrt.c
PACK_PROGS := SETUP:setup CLEANUP:cleanup MESSENGR:messengr TWEAKUI:tweakui IMGRESIZ:imgresiz POWERCAL:powercal SLIDESHW:slideshw SYNCTOY:synctoy BACKGAMN:backgamn CHECKR3D:checkr3d MOVIEMK:moviemk PHOTOSTY:photosty MUSICMIX:musicmix CDBURNER:cdburner PINTABLE:pintable
$(foreach p,$(PACK_PROGS),$(eval $(call PACKPROGRAM,$(firstword $(subst :, ,$(p))).EXE,$(wildcard packs/$(lastword $(subst :, ,$(p)))/*.c) $(PK_COMMON))))
PACK_FILES := $(foreach p,$(PACK_PROGS),$(B)/packs/bin/$(firstword $(subst :, ,$(p))).EXE)
$(B)/packs.stamp: $(PACK_FILES) tools/mkpacks.py tools/w2kicons.py
	$(PY) tools/mkpacks.py $(B)/packs
	@touch $@
packs: $(B)/packs.stamp
.PHONY: packs

# ------------------------------------------------------------------ the Apex Live disc (Milestone 32)
# Like Windows Live Essentials: Setup lets you pick the programs. They're Apex programs built on
# Apex Office's Ribbon (office/common), so each architecture has its own folder (LIVE, LIVE64).
# Apex Live Toolbar lives in Thundershock (apexwin/browser.c); Setup turns it on (LIVE.INI).
define LIVEPROGRAM
$(B)/live/disc/$(1): $(patsubst %.c,$(B)/pobj/%.o,$(2)) $(B)/sdk/APEXOS.DLL
	@mkdir -p $$(dir $$@)
	$(LD) -m $(PEEMU) --no-leading-underscore --dll --subsystem windows -e ProgramMain --image-base 0x10000000 -s \
	    --section-alignment 0x1000 --file-alignment 0x200 -nostdlib -o $$@ $$(filter %.o,$$^) $(B)/sdk/APEXOS.DLL
	@echo "$(1): $$$$(stat -c %s $$@) bytes"
endef
$(B)/pobj/live/%.o: PCFLAGS += -Ilive/common
$(B)/pobj/live/%.o: $(wildcard live/common/*.h) $(wildcard live/*/*.h)
LIVEDIR     := $(if $(filter x86-64,$(ARCH)),LIVE64,LIVE)
LIVE_COMMON := $(wildcard live/common/*.c) $(OFFICE_COMMON)
LIVE_PROGS  := $(filter-out common setup,$(notdir $(wildcard live/*)))
$(eval $(call LIVEPROGRAM,SETUP.EXE,$(wildcard live/setup/*.c) $(LIVE_COMMON)))
$(foreach g,$(LIVE_PROGS),$(eval $(call LIVEPROGRAM,$(LIVEDIR)/$(shell echo $(g) | tr a-z A-Z).EXE,$(wildcard live/$(g)/*.c) $(LIVE_COMMON))))
LIVE_FILES  := $(B)/live/disc/SETUP.EXE $(foreach g,$(LIVE_PROGS),$(B)/live/disc/$(LIVEDIR)/$(shell echo $(g) | tr a-z A-Z).EXE)
$(B)/live.stamp: tools/mklive.py tools/mkassets.py tools/iconsets.py
	@mkdir -p $(B)/live/disc
	$(PY) tools/mklive.py $(B)/live/disc
	@touch $@
$(B)/ApexLive.iso: $(LIVE_FILES) $(B)/live.stamp tools/mkiso.py
	$(PY) tools/mkautorun.py $(B)/live/disc "Apex Live"
	APEX_VOLID=APEX_LIVE $(PY) tools/mkiso.py $(B)/live/disc - $@
live: $(B)/ApexLive.iso

# RetroArch (GPLv3; RA_DIR) with ApexOS drivers (games/retroarch), loading libretro cores with sdk/px/dl.c
RA_DIR   ?= ext/retroarch
RA_OBJ   := $(B)/raobj
PXCFLAGS_RA := -O2 -fPIE -fno-stack-protector -mfpmath=sse -msse2 -nostdinc -isystem $(abspath $(PX_SYSROOT))/include \
               -isystem $(shell clang -print-resource-dir)/include -I$(CURDIR)/sdk/px -Wno-everything
$(RA_OBJ)/objects.txt: $(wildcard games/retroarch/*.c games/retroarch/*.h) $(PX_LIBC) FORCE
	$(MAKE) -C $(RA_DIR) -f $(CURDIR)/games/retroarch/Makefile.apexos APEXPORT=$(CURDIR)/games/retroarch \
	    OBJDIR=$(abspath $(RA_OBJ)) CC="$(PXCC)" CFLAGS="$(PXCFLAGS_RA)" --no-print-directory -s
$(B)/games/RETROARCH.EXE: $(RA_OBJ)/objects.txt $(B)/pxobj/sdk/px/crt0.o $(B)/pxobj/sdk/px/dl.o $(PX_LIBC) $(PX_RT) $(B)/sdk/px/libapexos.so
	$(LD) -m elf_i386 -pie --no-dynamic-linker -z noexecstack -z norelro --hash-style=sysv -e _start_apex -E -s \
	    --allow-multiple-definition -o $@ $(B)/pxobj/sdk/px/crt0.o $(B)/pxobj/sdk/px/dl.o $$(cat $(RA_OBJ)/objects.txt) \
	    --whole-archive $(PX_LIBC) --no-whole-archive $(PX_RT) $(B)/sdk/px/libapexos.so 2>&1 | grep -v "read-only section\|DT_TEXTREL" || true
FORCE:

# ------------------------------------------------------------------ the release (Milestone 20): both architectures
# Six edition discs for each architecture, and one Guest Additions, Office and Games disc for
# both (Setup-x86.exe and Setup-x86-64.exe side by side). Needs both builds: make release.
REL := release
release:
	$(MAKE) ARCH=x86 all
	$(MAKE) ARCH=x86-64 all
	rm -rf $(REL) && mkdir -p $(REL)/discs
	cp $(foreach e,Full $(EDITIONS),build/ApexOS-$(e)-x86.iso build64/ApexOS-$(e)-x86-64.iso) $(REL)/
	for d in ga office games plus live; do $(PY) tools/mkdual.py build/$$d/disc build64/$$d/disc $(REL)/discs/$$d || exit 1; done
	$(PY) tools/mkautorun.py $(REL)/discs/office "Apex Office"
	$(PY) tools/mkautorun.py $(REL)/discs/games "Apex Games"
	$(PY) tools/mkautorun.py $(REL)/discs/plus "Apex Plus"
	$(PY) tools/mkautorun.py $(REL)/discs/live "Apex Live"
	APEX_VOLID=APEX_GUESTADD $(PY) tools/mkiso.py $(REL)/discs/ga - $(REL)/ApexGuestAdditions.iso
	for e in Personal Professional Web Complete; do printf 'Edition=%s\r\n' $$e > $(REL)/discs/office/EDITION.INI; APEX_VOLID=APEX_OFFICE $(PY) tools/mkiso.py $(REL)/discs/office - $(REL)/ApexOffice-$$e.iso || exit 1; done
	rm -f $(REL)/discs/office/EDITION.INI
	APEX_VOLID=APEX_GAMES $(PY) tools/mkiso.py $(REL)/discs/games - $(REL)/ApexGames.iso
	APEX_VOLID=APEX_PLUS $(PY) tools/mkiso.py $(REL)/discs/plus - $(REL)/ApexPlus.iso
	APEX_VOLID=APEX_LIVE $(PY) tools/mkiso.py $(REL)/discs/live - $(REL)/ApexLive.iso
	cp docs/ProductKeys.txt $(REL)/
	rm -rf $(REL)/discs
	$(PY) tools/mkzips.py $(REL) release-zip
.PHONY: release

# ------------------------------------------------------------------ the automated test run (Milestone 27)
# Boots both Full discs in QEMU (BIOS, one and two processors; UEFI too when OVMF64 is set) and
# runs SELFTEST in each. See tools/runtests.py.
test:
	$(MAKE) ARCH=x86 build/ApexOS-Full-x86.iso
	$(MAKE) ARCH=x86-64 build64/ApexOS-Full-x86-64.iso
	$(PY) tools/runtests.py build/ApexOS-Full-x86.iso build64/ApexOS-Full-x86-64.iso
.PHONY: test
