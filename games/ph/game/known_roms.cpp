// The ROM dumps this game knows (ntr::KnownRom, common/include/ntr/rom.hpp). The engine (common/) does the
// lookups; the table is the game's.
#include "ntr/rom.hpp"

namespace ntr {

// Where the BIOS calls are in the secure area (ntr::SecureAreaCalls), from the configs' functions.txt.
static const SecureAreaCalls kAzeeCalls = {{0x788, 0x0E4, 0x2C6, 0x330, 0x46A, 0x1BA, 0x40E, 0x216, 0x14C,
                                            0x4D4, 0x534, 0x076, 0x6A2, 0x3A4, 0x62A, 0x25C, 0x5AC, 0x70C}};
static const SecureAreaCalls kAzepCalls = {{0x684, 0x22A, 0x0D8, 0x54C, 0x4DE, 0x5AE, 0x066, 0x74C, 0x316,
                                            0x2AC, 0x610, 0x38C, 0x6F0, 0x402, 0x1B6, 0x79E, 0x146, 0x472}};

// For USA and Europe, each region's clean and patched dumps share one config
// (frontend/config/azee for USA, frontend/config/azep for Europe, from zeldaret/ph): the patches change code
// inside the game's functions and append their own helpers without moving existing function starts.
static const KnownRom kKnownRoms[] = {
    {"4c8f52dd719918bbcd46e73a8bae8628139c1b85", "", 0, "AZEE", "USA",
     "The Legend of Zelda - Phantom Hourglass (USA) (En,Fr,Es)", true, 0, &kAzeeCalls},
    {"106ea240a9247d36dda67336439667898abbb98e", "ffcbc12c", 0, "AZEE", "USA (PT-BR)",
     "The Legend of Zelda - Phantom Hourglass (USA) (PT-BR)", true, 0, &kAzeeCalls},
    {"7e0d26d143992f1eee182b24f1abb9e7f038eacf", "404e6312", 0, "AZEE", "USA (D-pad patch)",
     "The Legend of Zelda - Phantom Hourglass (USA) (D-pad patch)", true, 0, &kAzeeCalls},
    {"2e61c66d449c64e4d79a4b8694712803f45878c1", "b47fcfc9", 0, "AZEE", "USA (D-pad patch PT-BR)",
     "The Legend of Zelda - Phantom Hourglass (USA) (D-pad patch PT-BR)", true, 0, &kAzeeCalls},
    {"8915d99da2dd99bd2c05bc7a79fd2660a5e8ce5e", "5b02447a", 0, "AZEE", "USA (Button controls patch)",
     "The Legend of Zelda - Phantom Hourglass (USA) (Button controls patch)", true, 0, &kAzeeCalls},
    {"02be55db55cf254bd064d2b3eb368b92a5b4156d", "", 0, "AZEP", "Europe",
     "The Legend of Zelda - Phantom Hourglass (Europe) (En,Fr,De,Es,It)", true, 0, &kAzepCalls},
    {"54741ac9ee867ec5022196d09e21d1ead8ccdadb", "", 0, "AZEP", "Europe (Wii U)",
     "The Legend of Zelda - Phantom Hourglass (Europe) (Wii U Virtual Console)", true, 0, &kAzepCalls},
    {"8e3bbda6056c47f06fecf1a06d9f144a19283d88", "fbb3c296", 0, "AZEP", "Europe (D-pad patch)",
     "The Legend of Zelda - Phantom Hourglass (Europe) (D-pad patch)", true, 0, &kAzepCalls},
    // Only this decrypted Korean revision 0 dump is supported, by exact SHA-1.
    {"e8d88965078b1984ff1d4245639648a8d617b933", "", 0, "AZEK", "Korea",
     "The Legend of Zelda - Phantom Hourglass (Korea)", true, 0, nullptr},
};

namespace ph {
std::span<const KnownRom> known_roms() { return kKnownRoms; }
}  // namespace ph

#ifndef NTR_SUITE_BUILD
std::span<const KnownRom> known_roms() { return ph::known_roms(); }
#endif

}  // namespace ntr
