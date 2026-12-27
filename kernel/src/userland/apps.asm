default rel

section .rodata
align 16

%macro embed 2
global %1_start
global %1_end
%1_start:
    incbin %2
%1_end:
%endmacro

embed apx_hello, "userland/hello.apx"
embed apx_echo, "userland/echo.apx"
embed apx_pehost, "userland/pehost.apx"
embed apx_elfhost, "userland/elfhost.apx"
embed apx_sysfuzz, "userland/sysfuzz.apx"
embed apx_moons, "userland/moons.apx"
embed apx_chorus, "userland/chorus.apx"
embed apx_hear, "userland/hear.apx"
embed apx_record, "userland/record.apx"
embed apx_comet, "userland/comet.apx"
embed apx_cornea, "userland/cornea.apx"
embed apx_halo, "userland/halo.apx"
embed apx_scroll, "userland/scroll.apx"
embed apx_visit, "userland/visit.apx"
embed apx_music, "userland/music.apx"
embed apx_helm, "userland/helm.apx"
embed apx_snake, "userland/snake.apx"
embed apx_pacman, "userland/pacman.apx"
embed apx_settings, "userland/settings.apx"
embed apx_desk, "userland/desk.apx"
embed apx_sextant, "userland/sextant.apx"
embed apx_bring, "userland/bring.apx"
embed apx_knock, "userland/knock.apx"
embed apx_offer, "userland/offer.apx"
embed elf_linux, "userland/linux.elf"
embed elf_linuxpie, "userland/linuxpie.elf"
embed mac_suite, "tools/macho-samples/bin/suite"
embed mac_base, "tools/macho-samples/bin/libbase.dylib"
embed mac_extra, "tools/macho-samples/bin/libextra.dylib"
embed mac_plugin, "tools/macho-samples/bin/plugin.dylib"
embed pe_console, "console.exe"
embed pe_k32, "k32.exe"
embed pe_teb, "teb.exe"
embed pe_tlscb, "tlscb.exe"
embed pe_stdio, "stdio.exe"
embed pe_crt, "crt.exe"
embed pe_ucrt, "ucrt.exe"
embed pe_dllmath, "dllmath.dll"
embed pe_dllchain, "dllchain.dll"
embed pe_dllplug, "dllplug.dll"
embed pe_dllfail, "dllfail.dll"
embed pe_dyn, "dyn.exe"
embed pe_sysio, "sysio.exe"
embed pe_argv, "argv.exe"
embed pe_files, "files.exe"
embed pe_threads, "threads.exe"
embed pe_thrdll, "thrdll.dll"
embed pe_except, "except.exe"
embed pe_gnucxx, "gnucxx.exe"
embed pe_memory, "memory.exe"
embed pe_procs, "procs.exe"
embed pe_typing, "typing.exe"
embed pe_snake, "snake.exe"
embed pe_pacman, "pacman.exe"
embed pe_dlldata, "dlldata.dll"
embed pe_dlllate, "dlllate.dll"

section .note.GNU-stack noalloc noexec nowrite
