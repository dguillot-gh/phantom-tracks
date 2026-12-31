/* TinyCC for the PC first-run game build on macOS (arm64 and x86-64): tcc.h picks TCC_TARGET_ARM64 or
 * TCC_TARGET_X86_64 plus TCC_TARGET_MACHO from the host compiler macros. CONFIG_CODESIGN is left off so
 * game_compile.cpp signs via execvp (tccmacho.c uses unquoted system(), which breaks on paths with spaces). */
#define TCC_VERSION "0.9.28rc"
#define CC_NAME CC_clang
#define GCC_MAJOR 0
#define GCC_MINOR 0
#define CONFIG_NEW_MACHO 1
#define CONFIG_DWARF_VERSION 4
#ifndef CONFIG_SYSROOT
#define CONFIG_SYSROOT ""
#endif
#ifndef CONFIG_TCCDIR
#define CONFIG_TCCDIR "/usr/local/lib/tcc"
#endif
#define CONFIG_TCC_PREDEFS 0
