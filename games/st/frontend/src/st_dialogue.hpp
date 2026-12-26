// Spirit Tracks's text that names the player's controls (the "Button names in text" setting, as in Phantom Hourglass:
// ph_dialogue.hpp): the game's pages about the stylus, touch screen and microphone, rewritten by st_dialogue_rules.cpp's
// rules (engine bmg_text.hpp) to name the keys or controller buttons that do it with Button actions (st_actions.hpp).
//
// Spirit Tracks keeps no BMGFileInfo record to point elsewhere (Phantom Hourglass's way), but it reads each message
// through the loaded file's own INF1 table: func_ov000_02067568(record, message) returns the message's INF1 entry
// (record +0: the INF1 section, 0x20 into the file; the entry's +0: the message's offset from DAT1's data). It is hooked
// ("before": frontend/config/<code>/hooks.txt): at each lookup of a message a rule names, the message is rewritten into
// port memory (ntr/recomp.h) and the entry's offset pointed at it (an offset past the file's own text: the game adds
// it to DAT1's address as usual), or back at the game's own text (setting off, Touch controls). A rewritten message is
// kept after a prefix that holds the game's own offset, so a record pointed at one is understood again after a save
// state is loaded. The file is named by its INF1 group (+0x0C, zeldaret/st include/Message/BMG.hpp BMGGroup_), so no
// file of the ROM is read.
//
// Ported from LinkFarore's PH-PC-Recomp (runtime/src/dialogue.c: its Spirit Tracks part, st_patch and
// hle_st_bmg_entry; recomp/hle_st.txt's hook on ov000 02067548), commit 4797c2a. Differences: rewritten at the lookup
// instead of by a scan of main RAM, and files named by group instead of by the ROM's file names.
//
// The rules: st_dialogue_rules.cpp, their pages and CRCs from LinkFarore's ST-PC-Recomp (runtime/data/dialogue.txt,
// commit 3c9ab82), the wording this program's own. With --dev, every message the game looks up is logged with each
// page's CRC ("text: <group> <message> page <n> crc <crc32>: ..."), on the player's own machine, to write more from.
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "bmg_text.hpp"

struct NtrCpu;

namespace st::dialogue {

// The setting (off: the game's own text; messages already rewritten are pointed back at their next lookup).
void set_enabled(bool on);
// The controls the text names, and each token's name ("A" -> "X" on the keyboard, "B" on an Xbox pad); from the main
// thread, whenever they change.
void set_controls(ntr::bmg::Scheme scheme, const std::map<std::string, std::string>& names);
// A save state was loaded: the rewritten messages made so far are forgotten (port memory is the state's now).
void reset();
// Developer mode: each message looked up is logged with its pages' CRCs (for writing rules).
void set_page_log(bool on);

// Whether there are any rules (the setting's rows are shown only then).
bool has_rules();
// The file name rules use for an INF1 group (BMGGroup_ in zeldaret/st: "field", "train"...); nullptr if unknown.
const char* group_name(int group);

// The file select's questions that may lose a saved game: 29 copies over a file, 39 erases one. Their highlight starts
// on "No" (choice_select.hpp); the others (a new file's name and hand) start on the first answer, as everywhere.
inline bool loses_a_file(std::string_view file, int msg) { return file == "select" && (msg == 29 || msg == 39); }
// Whether the message looked up last is one of them.
bool may_lose_a_file();

// The rules (st_dialogue_rules.cpp).
extern const char* const kRules;

}  // namespace st::dialogue

extern "C" void st_bmg_entry(NtrCpu* c);  // func_ov000_02067568 (before): r0 the file's record, r1 the message
