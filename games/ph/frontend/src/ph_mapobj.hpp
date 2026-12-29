// What a map object is (signs, pots, rocks, chests: everything a map file places that is not an actor).
//
// Map objects live in the object manager (*0x027E0F68: +0xC the array, +0x10 the count). Each knows its tile (+0x14,
// +0x15) and position (+0x18, Q12) but its kind only through its class. The course's map files (the ROM's
// Map/<course>/mapNN.bin: an LZ10-compressed NARC holding a BPAM file whose MPOB section lists the objects: type, tile
// x, tile z, ...) give the type, which is the same number everywhere in the game. The objects are matched to the
// entries by tile, against the map file the course's grid says Link is on (else the one that matches best).
//
// Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a): runtime/src/mapobj.c, romfs.c (lz10_decode, narc_member).
// The addresses are its (DTCM: the same in both releases).
//
// Pure: the ROM's files through a callback, the game's memory through `peek` (tests/test_mapobj.cpp). Only the types
// and tiles are kept, never the files.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace ph::mapobj {

using Peek = std::function<uint32_t(uint32_t)>;

constexpr uint32_t kMapManager = 0x027E0E60;  // -> the course: +0xC its name, +0x1C/+0x1D grid x/y, +0x20 the grid
constexpr uint32_t kObjManager = 0x027E0F68;  // -> +0xC the objects, +0x10 how many

// One object the map file places.
struct Entry {
    uint8_t type = 0, tx = 0, tz = 0;
};
// A map file's objects: `index` is the NN of mapNN.bin.
struct MapList {
    int index = 0;
    std::vector<Entry> entries;
};
// Every course's map files, by the course's name ("isle_main").
using Library = std::map<std::string, std::vector<MapList>>;

// LZ10 (the BIOS's LZ77): the data, or empty when it is not LZ10 or is broken.
std::vector<uint8_t> lz10_decode(std::span<const uint8_t> in);
// A NARC's members: how many, and one (empty when out of range or broken).
int narc_count(std::span<const uint8_t> narc);
std::span<const uint8_t> narc_member(std::span<const uint8_t> narc, int i);
// A map file (mapNN.bin, as stored): its objects. False when it has no BPAM with an MPOB section.
bool parse_map_file(std::span<const uint8_t> file, std::vector<Entry>& out);
// "Map/<course>/mapNN.bin": the course and NN; false for any other path.
bool map_file_path(const std::string& path, std::string& course, int& index);

// From the ROM's file list: each file's path and bytes, read through `read` (game thread, once at start).
using ReadFile = std::function<std::span<const uint8_t>(size_t file)>;
Library build_library(const std::vector<std::string>& paths, const ReadFile& read);

// The objects' types, kept up to date once a frame (game thread).
class Typer {
public:
    explicit Typer(const Library* lib = nullptr) : lib_(lib) {}
    void set_library(const Library* lib) { lib_ = lib, course_.clear(), sig_ = 0, typed_.clear(); }
    void frame(const Peek& peek);
    // The map file type of the object at `obj` (-1: not known, or the object is gone).
    int type(uint32_t obj, const Peek& peek) const;
    const std::string& course() const { return course_; }

private:
    struct Typed {
        uint32_t obj = 0, vt = 0;
        int type = -1;
    };
    void retype(const Peek& peek, uint32_t course_ptr);
    const Library* lib_ = nullptr;
    std::string course_;
    uint32_t sig_ = 0;
    std::vector<Typed> typed_;
};

}  // namespace ph::mapobj
