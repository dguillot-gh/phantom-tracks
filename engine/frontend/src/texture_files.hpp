// The texture pack's folders in the data folder (ntr/texture_pack.hpp), its PNGs read and written with SDL:
//   textures/pack/   pictures that replace the game's 3D textures, or .zip files of them (Graphics: Texture pack)
//   textures/dump/   the game's own, written as they are drawn (--dump-textures)
#pragma once

#include <filesystem>

#include "ntr/texture_source.h"

namespace ntr::texture_files {

// PC only for now. Once, before source(). Makes the pack's folder, so players find where the files go.
void set_up(const std::filesystem::path& data_dir, bool dump);
// What VideoSettings::texture_source gets: null when there is nothing to replace or write. Turning the pack on reads its
// folder again. Any thread; what it returns lives as long as the program.
TextureSource* source(bool pack_on);

}  // namespace ntr::texture_files
