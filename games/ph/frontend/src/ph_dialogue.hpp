// Phantom Hourglass's text that names the player's controls (the "Button names in text" setting): the game's pages
// about the stylus, rewritten by ph_dialogue_rules.cpp's rules (engine bmg_text.hpp) to name the keys or controller
// buttons that do it with Button actions (ph_actions.hpp).
//
// The game loads a message file into its heap with BMGGroups::Load and records where its sections are in a
// BMGFileInfo of 0x1C bytes (+0 the file, +4 INF1, +8 FLW1, +C FLI1, +10 DAT1's data; +14 the heap block, left alone);
// every message it shows is first looked up through that record (BMGFileInfo::GetEntryINF1). Both are hooked
// ("before": frontend/config/<code>/hooks.txt): Load notes which file goes where; at the next lookup in it the file is
// copied to port memory (ntr/recomp.h) with its pages rewritten, and the record is pointed at the copy. The heap copy
// stays as it was, so the game frees it as usual. A change of controls (keyboard, controller, the bindings) points the
// record at another copy, or back at the game's own (Touch: the stylus's text is right for the mouse and the finger).
// Ported from LinkFarore's PH-PC-Recomp (runtime/src/dialogue.c: hle_bmg_load, hle_bmg_entry, build, point_at; its
// hooks on BMGGroups::Load and BMGFileInfo's lookup, recomp/hle.txt, and the records' layout), commit 4797c2a.
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "bmg_text.hpp"

struct NtrCpu;

namespace ph::dialogue {

// The setting (off: the game's own text, every record pointed back at it).
void set_enabled(bool on);
// The controls the text names, and each token's name ("A" -> "X" on the keyboard, "B" on an Xbox pad); from the main
// thread, whenever they change.
void set_controls(ntr::bmg::Scheme scheme, const std::map<std::string, std::string>& names);
// A save state was loaded: what was known about the loaded files is forgotten (the records in the loaded state may
// point at copies in its port memory: those are found again by their header).
void reset();

// The rules (ph_dialogue_rules.cpp).
extern const char* const kRules;       // USA and Europe's English
extern const char* const kRulesKorea;  // the Korean release

}  // namespace ph::dialogue

extern "C" void ph_bmg_load(NtrCpu* c);   // BMGGroups::Load (before): this, the file's index
extern "C" void ph_bmg_entry(NtrCpu* c);  // BMGFileInfo::GetEntryINF1 (before): this (the record), the message
