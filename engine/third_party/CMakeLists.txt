# Third-party code built from pinned git submodules.

# Configure-time text patches of third-party sources: `var` holds a file's text, and each call replaces `from` with
# `to` in it, failing the configure if `from` is gone (the file changed upstream). The patched copy is written to the
# build directory and compiled instead of the original. (The strings contain semicolons, so they are passed quoted and
# never as CMake lists.)
function(ffcc_patch var file from to)
  string(FIND "${${var}}" "${from}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file} changed upstream: cannot apply our patch (looking for: ${from})")
  endif()
  string(REPLACE "${from}" "${to}" patched "${${var}}")
  set(${var} "${patched}" PARENT_SCOPE)
endfunction()

function(ffcc_write_patched var path)
  file(WRITE ${path}.tmp "${${var}}")
  configure_file(${path}.tmp ${path} COPYONLY)  # (rewritten only when it changes)
endfunction()

# ---- melonDS core (GPL-3.0-or-later) ----
# Built from our own source list rather than melonDS's CMake: we need the emulation core and its renderers only
# (no frontend, JIT or GDB stub), and the recompiled ARM9 replaces melonDS's ARM9 interpreter at run time.
# Nix (and other out-of-tree builds) can point at an unpacked copy of the same pinned commit.
set(MELONDS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/melonDS" CACHE PATH "Path to the melonDS source tree (default: the git submodule)")
if(NOT EXISTS ${MELONDS_DIR}/src/NDS.cpp)
  message(FATAL_ERROR "melonDS is missing at ${MELONDS_DIR}: run `git submodule update --init --recursive` or set -DMELONDS_DIR=<path>")
endif()
set(MS ${MELONDS_DIR}/src)

# GPU3D.cpp: hooks that see every GX command the geometry engine executes and every VBlank (for frame interpolation,
# which records each scene's command stream and swaps in a blended polygon list), and a replay mode in which the
# engine can be fed commands without raising GX FIFO interrupts or DMA requests on the console. The runtime declares
# these in runtime/src/gx_hook.hpp.
file(READ ${MS}/GPU3D.cpp gpu3d_src)
string(REPLACE "\r\n" "\n" gpu3d_src "${gpu3d_src}")
ffcc_patch(gpu3d_src GPU3D.cpp "using Platform::LogLevel;\n"
  "using Platform::LogLevel;\n\n// ffcc patch\nint FfccWideExtra = 0;\nint FfccHudEdges = 0, FfccHudScale = 100;\nextern \"C\" int ffcc_wide_scene = 0; // set by the game while a scene uses the widened projection, counts down per VBlank\nextern \"C\" int ffcc_wide_block = 0;  // frames left in which the scene stays 4:3 (only orthographic geometry: the title)\nstatic int ffcc_ortho_verts = 0, ffcc_persp_verts = 0;\n#define FFCC_WIDE_ACTIVE (ffcc_wide_scene > 0 && ffcc_wide_block == 0)\nvoid (*FfccGxCommandHook)(void* context, u8 command, u32 param) = nullptr;\nvoid (*FfccGxVBlankHook)(void* context, bool flushed) = nullptr;\nvoid* FfccGxCommandHookContext = nullptr;\nbool FfccGxReplaying = false;\n")
ffcc_patch(gpu3d_src GPU3D.cpp "CmdFIFOEntry entry = CmdFIFORead();\n"
  "CmdFIFOEntry entry = CmdFIFORead();\n    if (FfccGxCommandHook && !FfccGxReplaying) FfccGxCommandHook(FfccGxCommandHookContext, entry.Command, entry.Param); // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::CheckFIFOIRQ() noexcept\n{\n"
  "void GPU3D::CheckFIFOIRQ() noexcept\n{\n    if (FfccGxReplaying) return; // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::CheckFIFODMA() noexcept\n{\n"
  "void GPU3D::CheckFIFODMA() noexcept\n{\n    if (FfccGxReplaying) return; // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::VBlank() noexcept\n{\n"
  "void GPU3D::VBlank() noexcept\n{\n    const bool ffcc_flushed = GeometryEnabled && RenderingEnabled && FlushRequest; // ffcc patch\n    if (!FfccGxReplaying) // ffcc patch: a replayed scene (interpolation, runtime/src/gx_stream.cpp) is not a new scene\n    {\n    if (ffcc_wide_scene > 0 && ffcc_flushed) ffcc_wide_scene--; // ffcc patch: counts scenes, not VBlanks, so a stall (a load) does not end it\n    if (ffcc_ortho_verts > 16 && ffcc_persp_verts == 0) ffcc_wide_block = 30; else if (ffcc_wide_block > 0) ffcc_wide_block--;\n    ffcc_ortho_verts = ffcc_persp_verts = 0;\n    }\n    if (ffcc_seam_k >= 0) ffcc_seam_vp_tail = 2; else if (ffcc_seam_vp_tail > 0) ffcc_seam_vp_tail--; // ffcc patch: the seam camera's viewport (FFCC_WIDE_VIEW), and back after it\n    if ((FfccWideFollowScene || ffcc_seam_vp_tail > 0) && Viewport[1] == 191 && Viewport[3] == 0 && Viewport[2] - Viewport[0] == 255) // ffcc patch: (at any x, and with widescreen off too: it may be left from another layout or width, at 213 with both screens) a full-screen viewport set once per scene (Spirit Tracks) or restored by a save state follows the scene, each frame (FfccWideFollowScene: the game asks for it)\n    {\n        if (FFCC_WIDE_VIEW) { Viewport[0] = 0; Viewport[2] = 255; Viewport[4] = 256 + 2 * FfccWideExtra; }\n        else { Viewport[0] = FfccWideExtra; Viewport[2] = 255 + FfccWideExtra; Viewport[4] = 256; }\n    }\n")
ffcc_patch(gpu3d_src GPU3D.cpp "            FlushRequest = 0;\n        }\n    }\n}\n"
  "            if (ffcc_flushed) // ph patch: door-closing iris circle bounds\n            {\n                const bool ph_iris = ph_iris_now[0] < ph_iris_now[1] && (ph_iris_fill || (ph_iris_now[0] <= 0 && ph_iris_now[1] >= 256));\n                const bool ph_shut = ph_iris_now[0] > ph_iris_now[1] && ph_iris_fill == 31; // the circle has closed: no circle, all black\n                FfccIris[0] = ph_iris ? ph_iris_now[0] : 0; FfccIris[1] = ph_iris ? ph_iris_now[1] : ph_shut ? 256 : 0;\n                ph_iris_now[0] = 1; ph_iris_now[1] = 0; ph_iris_fill = 0;\n            }\n            FlushRequest = 0;\n        }\n    }\n    if (FfccGxVBlankHook && !FfccGxReplaying) FfccGxVBlankHook(FfccGxCommandHookContext, ffcc_flushed); // ffcc patch\n}\n")
ffcc_patch(gpu3d_src GPU3D.cpp "            Viewport[4] = (Viewport[2] - Viewport[0] + 1) & 0x1FF;          // width\n"
  "            Viewport[4] = (Viewport[2] - Viewport[0] + 1) & 0x1FF;          // width\n            if (FfccWideExtra && Viewport[2] >= Viewport[0]) // ffcc patch: a widened scene fills the wide texture, any other (the title or an inset viewport) sits in its middle\n            {\n                if (FFCC_WIDE_VIEW && Viewport[0] <= 16 && Viewport[2] >= 240)\n                {\n                    Viewport[0] = 0; Viewport[2] = 255; Viewport[4] = 256 + 2 * FfccWideExtra;\n                }\n                else\n                {\n                    Viewport[0] += FfccWideExtra; Viewport[2] += FfccWideExtra;\n                }\n            }\n")
# Widescreen: the projection stays 4:3 in game RAM and the geometry engine squeezes X by 256 / (256 + 2 * FfccWideExtra)
# into the wide viewport (ph_squeeze), so touch-to-world picking and actor math stay exact. BoxTest is squeezed to
# match. A frame with flat geometry and no perspective at all (the title) stays 4:3 for a while (ffcc_wide_block).
# Flat sheets over the whole screen are not squeezed: corners on the screen's edges (fades), or beyond both by the same
# small amount, in the middle (Spirit Tracks's blizzard: a sheet of 1.1 screens, w = 0x100).
# For the door-closing circle (w = 0x80), FfccIris records its horizontal bounds in DS pixels so the compositor can
# fill black outside it on the widescreen sides. Once it has closed there is no circle, only one black quad over the 256
# columns: black at the sides too, though that quad alone counts as a flat scene (ffcc_wide_block). What is behind the
# scene showed there, a light band at each side for a frame or two.
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\nint FfccIrisShown[2] = {0, 0}; // ph patch: FfccIris of the 3D picture the compositor has\nint FfccIris[2] = {0, 0}; // ph patch: where the picture of a door's closing circle is, left and right, in DS pixels (none: equal)\nint FfccIrisNow[3] = {1, 0, 0}; // that of the scene being built (none yet), and whether the game fills in black beside it\nstatic int (&ph_iris_now)[3] = FfccIrisNow, &ph_iris_fill = FfccIrisNow[2];\nstatic s32 ph_squeeze(s32 x) // ph patch: to the nearest\n{\n    const s64 d = 256 + 2 * FfccWideExtra, n = (s64)x * 256;\n    return (s32)((n + (n < 0 ? -d : d) / 2) / d);\n}\n")
ffcc_patch(gpu3d_src GPU3D.cpp "    vertextrans->Position[3] = (vertex[0]*ClipMatrix[3] + vertex[1]*ClipMatrix[7] + vertex[2]*ClipMatrix[11] + vertex[3]*ClipMatrix[15]) >> 12;\n"
  "    vertextrans->Position[3] = (vertex[0]*ClipMatrix[3] + vertex[1]*ClipMatrix[7] + vertex[2]*ClipMatrix[11] + vertex[3]*ClipMatrix[15]) >> 12;\n    if (FfccWideExtra) // ffcc patch, ph patch\n    {\n        const bool flat = ProjMatrix[3] == 0 && ProjMatrix[7] == 0 && ProjMatrix[11] == 0 && ProjMatrix[15] > 0;\n        if (!FfccGxReplaying) (flat ? ffcc_ortho_verts : ffcc_persp_verts)++;\n        const s32 ffcc_x = std::abs(vertextrans->Position[0]), ffcc_y = std::abs(vertextrans->Position[1]);\n        const bool ffcc_over = ProjMatrix[15] != 0x80 && ClipMatrix[12] == 0 && ClipMatrix[13] == 0 && ffcc_x > vertextrans->Position[3] && ffcc_x <= vertextrans->Position[3] + vertextrans->Position[3] / 8 && std::abs(ffcc_x - ffcc_y) <= 1; // (a corner of a sheet in the middle, a little larger than the screen)\n        if (FFCC_WIDE_ACTIVE && (!flat || ProjMatrix[15] == 0x1000 || ffcc_seam_k >= 0 || (!ffcc_over && (ffcc_x != vertextrans->Position[3] || (ProjMatrix[15] != 0x80 && ffcc_y != vertextrans->Position[3])))))\n            vertextrans->Position[0] = ph_squeeze(vertextrans->Position[0]);\n        if (flat && ProjMatrix[15] == 0x80 && (TexParam >> 26 & 7) == 0) // (in a scene kept 4:3 too: that quad alone makes one)\n        {\n            // (bits 1-4: a corner of the 256x192 picture, in opaque black; bit 5: anything else)\n            const s32 w = vertextrans->Position[3], x = vertextrans->Position[0], y = vertextrans->Position[1];\n            const bool corner = std::abs(x) == w && std::abs(y) == w && !(VertexColor[0] | VertexColor[1] | VertexColor[2]) && (CurPolygonAttr >> 16 & 31) == 31;\n            ph_iris_fill |= 1 | (corner ? 2 << ((x > 0 ? 1 : 0) + (y > 0 ? 2 : 0)) : 32);\n        }\n        if (FFCC_WIDE_ACTIVE && flat && ProjMatrix[15] == 0x80 && (TexParam >> 26 & 7) != 0 && (TexParam & 0x000F0000) == 0x000F0000 && vertextrans->Position[3] > 0)\n        {\n            const int at = (int)((s64)vertextrans->Position[0] * (128 + FfccWideExtra) / vertextrans->Position[3]) + 128; // in DS pixels\n            if (ph_iris_now[0] > ph_iris_now[1]) ph_iris_now[0] = ph_iris_now[1] = at;\n            ph_iris_now[0] = std::min(ph_iris_now[0], at);\n            ph_iris_now[1] = std::max(ph_iris_now[1], at);\n        }\n    }\n")
ffcc_patch(gpu3d_src GPU3D.cpp "        cube[i].Position[0] = ((s64)x*ClipMatrix[0] + (s64)y*ClipMatrix[4] + (s64)z*ClipMatrix[8] + (s64)0x1000*ClipMatrix[12]) >> 12;\n"
  "        cube[i].Position[0] = ((s64)x*ClipMatrix[0] + (s64)y*ClipMatrix[4] + (s64)z*ClipMatrix[8] + (s64)0x1000*ClipMatrix[12]) >> 12;\n        if (FfccWideExtra && FFCC_WIDE_ACTIVE) cube[i].Position[0] = ph_squeeze(cube[i].Position[0]); // ph patch\n")
# The vertices' X positions wrap at 9 bits (13 for the hi-res ones): a picture wider than 511 pixels needs more.
ffcc_patch(gpu3d_src GPU3D.cpp "vtx->FinalPosition[0] = posX & 0x1FF;"
  "vtx->FinalPosition[0] = posX & (FfccWideExtra ? 0x7FF : 0x1FF); // ffcc patch")
ffcc_patch(gpu3d_src GPU3D.cpp "vtx->HiresPosition[0] = posX & 0x1FFF;"
  "vtx->HiresPosition[0] = posX & (FfccWideExtra ? 0x7FFF : 0x1FFF); // ffcc patch")
# Stable texture mapping: quads whose texture coordinates no perspective transform can fit are cut into a grid (the code
# is in ffcc_stable_uv.inc, which is spliced into the start of SubmitPolygon).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_stable_uv.inc)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_stable_uv.inc ffcc_stable_uv_body)
string(REPLACE "\r\n" "\n" ffcc_stable_uv_body "${ffcc_stable_uv_body}")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::SubmitPolygon() noexcept\n{\n"
  "void GPU3D::SubmitPolygon() noexcept\n{\n${ffcc_stable_uv_body}")
ffcc_patch(gpu3d_src GPU3D.cpp "#include <algorithm>\n"
  "#include <algorithm>\n#include <cmath>\n")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\nint FfccStableUV = 0; // ffcc patch\nint FfccTexFilter = 0; // ffcc patch: the texture filter (third_party/texfilter: 0 off, 1 smooth, 2-4 xBR, 5-7 HQx)\nint FfccLinkCostume = 0; // ffcc patch: Link's clothes (0 original, 1 red, 2 blue, 3 purple)\nvoid (*FfccLinkCostumeSwap)(u32*, u32, u32, u32, int) = nullptr; // ffcc patch\nstatic bool ffcc_subdividing = false;\nstatic int ffcc_added_p = 0, ffcc_added_v = 0, ffcc_replay_added_p = 0, ffcc_replay_added_v = 0, ffcc_base_p = 0, ffcc_base_v = 0, ffcc_last_p = 0, ffcc_last_v = 0, ffcc_before_p = 0, ffcc_before_v = 0;\n#define FFCC_UV_GRID 4\n")
# Two-screen 3D shown joined (the frontend sets ffcc_join_screens: Spirit Tracks): the game splits one tall view between
# the screens, the top one's projection shifted up by 2.19 screen heights (_21 = 8960) for the DS's gap between them.
# Shown one above the other that gap was a seam; shifted by exactly 2 (8192) the two halves meet.
ffcc_patch(gpu3d_src GPU3D.cpp "                        MatrixLoad4x4(ProjMatrix, (s32*)ExecParams);\n"
  "                        MatrixLoad4x4(ProjMatrix, (s32*)ExecParams);\n                        if (ffcc_join_screens && ProjMatrix[9] > 8192 && ProjMatrix[9] < 12288) ProjMatrix[9] = 8192; // ffcc patch (ffcc_join_screens)\n                        else if (ffcc_join_screens && ProjMatrix[9] < -8192 && ProjMatrix[9] > -12288) ProjMatrix[9] = -8192;\n")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\nextern \"C\" int ffcc_join_screens = 0; // the two screens are shown joined (frontend: Spirit Tracks)\nint FfccWideFollowScene = 0; // the full-screen viewport follows the scene each frame (VBlank; the game sets it: Spirit Tracks)\n")
# The seam camera (runtime/include/ntr/seam_camera.h; the Single layout's one picture of a two-screen scene, after
# LinkFarore's PH-PC-Recomp gpu3d.c update_clip): while the game thread sets ffcc_seam_k, the clip matrix is moved to
# the one wide view. Rebuilt when the view changes too, not only the matrices. Vertices, BoxTest, PosTest and the
# matrix read back by the game all see it, as on his, so the game's own culling follows the wider view.
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::UpdateClipMatrix() noexcept\n{\n    if (!ClipMatrixDirty) return;\n    ClipMatrixDirty = false;\n\n    memcpy(ClipMatrix, ProjMatrix, 16*4);\n    MatrixMult4x4(ClipMatrix, PosMatrix);\n}\n"
  "void GPU3D::UpdateClipMatrix() noexcept\n{\n    // ffcc patch: the seam camera's view the matrix was made for (with the union, each list's own screen's: ffcc_seam_half)\n    const int ffcc_half = ffcc_seam_half(ffcc_seam_k, ffcc_seam_union, ffcc_seam_build_half);\n    // (and, when the game did not widen its projection, the wide texture's extra columns: x narrowed to 256 of them)\n    const int ffcc_wx = ffcc_seam_k >= 0 && FfccWideExtra > 0 && !FFCC_WIDE_ACTIVE ? FfccWideExtra : 0;\n    static int ffcc_seam_was[5] = {-1, 0x1000, 0, -1, 0};\n    const bool ffcc_seam_moved = ffcc_seam_was[0] != ffcc_seam_k || ffcc_seam_was[1] != ffcc_seam_s || ffcc_seam_was[2] != ffcc_seam_cy || ffcc_seam_was[3] != ffcc_half || ffcc_seam_was[4] != ffcc_wx;\n    if (!ClipMatrixDirty && !ffcc_seam_moved) return;\n    ClipMatrixDirty = false;\n    ffcc_seam_was[0] = ffcc_seam_k; ffcc_seam_was[1] = ffcc_seam_s; ffcc_seam_was[2] = ffcc_seam_cy; ffcc_seam_was[3] = ffcc_half; ffcc_seam_was[4] = ffcc_wx;\n\n    memcpy(ClipMatrix, ProjMatrix, 16*4);\n    MatrixMult4x4(ClipMatrix, PosMatrix);\n    if (ffcc_seam_k >= 0) ffcc_seam_clip(ClipMatrix, ffcc_seam_s, ffcc_seam_cy, ffcc_half); // ffcc patch\n    if (ffcc_wx) ffcc_seam_narrow_x(ClipMatrix, ffcc_wx); // ffcc patch\n}\n")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\n}\n#include \"ntr/seam_camera.h\" // ffcc patch: the seam camera\n#include \"ntr/seam_union.h\" // ffcc patch: the union (Phantom Hourglass)\nextern \"C\" { int ffcc_seam_k = -1; int32_t ffcc_seam_s = 0x1000, ffcc_seam_cy = 0; int ffcc_seam_raw_read = 0, ffcc_seam_build_half = -1, ffcc_seam_union = 0, ffcc_union_good = -1, ffcc_union_bad = 0;\n    int ffcc_union_matched = 0, ffcc_union_inliers = 0, ffcc_union_keep = 0, ffcc_union_have_good = 0, ffcc_union_probe = 0, ffcc_union_model = 0, ffcc_union_added = 0; float ffcc_union_ytop = 3.0f;\n    uint64_t ffcc_poly_key[4096]; unsigned char ffcc_poly_clipped[4096]; } // (each polygon RAM entry's key, and whether the view cut it)\n// The seam camera's picture is as wide as the wide texture whether or not the game widened its projection (a boss\n// fight's camera may not be the one the widescreen hook widens): the viewport fills it, and UpdateClipMatrix widens x.\n#define FFCC_WIDE_VIEW (FFCC_WIDE_ACTIVE || ffcc_seam_k >= 0)\nstatic int ffcc_seam_vp_tail = 0; // VBlanks the full-screen viewport still follows the scene after the seam camera\nnamespace melonDS\n{\n")
# The game reading its own clip matrix back gets it without the seam camera's change when ffcc_seam_raw_read is set (the one
# camera; LinkFarore's gpu3d.c gx_read): NNS's billboards (smoke, sparkles, bombs) read it and load it back as the
# projection, which would apply the change twice.
ffcc_patch(gpu3d_src GPU3D.cpp "        UpdateClipMatrix();\n        return ClipMatrix[(addr & 0x3C) >> 2];\n"
  "        UpdateClipMatrix();\n        if (ffcc_seam_k >= 0 && ffcc_seam_raw_read) // ffcc patch\n        {\n            s32 raw[16];\n            memcpy(raw, ProjMatrix, 16*4);\n            MatrixMult4x4(raw, PosMatrix);\n            return raw[(addr & 0x3C) >> 2];\n        }\n        return ClipMatrix[(addr & 0x3C) >> 2];\n")
# The union (runtime/include/ntr/seam_union.h; Phantom Hourglass): each polygon's key (attributes, texture, palette and
# its vertices' texture coordinates, before the view cuts it) and whether the view cut it, kept by its place in polygon
# RAM (GPU.cpp matches the two screens' lists by it); the list being filled is the other screen's after each swap.
ffcc_patch(gpu3d_src GPU3D.cpp "    nverts = ClipPolygon<true>(*this, clippedvertices, nverts, clipstart);\n"
  "    uint64_t ffcc_key = ffcc_union_key_begin(CurPolygonAttr, TexParam, TexPalette, nverts); // ffcc patch: the union's key\n    for (int i = 0; i < nverts; i++) ffcc_key = ffcc_union_key_mix(ffcc_key, (u32)(u16)TempVertexBuffer[i].TexCoords[0] | ((u32)(u16)TempVertexBuffer[i].TexCoords[1] << 16));\n    ffcc_key = ffcc_union_key_end(ffcc_key);\n    const int ffcc_n0 = nverts;\n    nverts = ClipPolygon<true>(*this, clippedvertices, nverts, clipstart);\n")
ffcc_patch(gpu3d_src GPU3D.cpp "    Polygon* poly = &CurPolygonRAM[NumPolygons++];\n"
  "    Polygon* poly = &CurPolygonRAM[NumPolygons++];\n    {   // ffcc patch: the union's key\n        const ptrdiff_t ffcc_at = poly - &PolygonRAM[0];\n        bool ffcc_cut = nverts != ffcc_n0;\n        for (int i = 0; i < nverts; i++) ffcc_cut = ffcc_cut || clippedvertices[i].Clipped;\n        if (ffcc_at >= 0 && ffcc_at < 4096) ffcc_poly_key[ffcc_at] = ffcc_key, ffcc_poly_clipped[ffcc_at] = ffcc_cut ? 1 : 0;\n    }\n")
ffcc_patch(gpu3d_src GPU3D.cpp "        if (FlushRequest)\n        {\n            CurRAMBank = CurRAMBank?0:1;\n"
  "        if (FlushRequest)\n        {\n            if (ffcc_seam_build_half >= 0) ffcc_seam_build_half ^= 1; // ffcc patch: the union (the other screen's list next)\n            CurRAMBank = CurRAMBank?0:1;\n")
# A second geometry engine (runtime/src/gx_ahead.hpp) replays scenes on another thread while the console's own (FfccGxLive)
# runs: what the patches above keep outside the engine is the console's alone, and the other one has its own or does
# without (it is not used with the seam camera).
string(REPLACE "FfccGxReplaying" "FFCC_REPLAY" gpu3d_src "${gpu3d_src}")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FFCC_REPLAY = false;\n"
  "bool FfccGxReplaying = false;\nGPU3D* FfccGxLive = nullptr;\nbool FfccOtherWide = false;\nint FfccOtherBase[2] = {0, 0}, FfccSceneBase[2] = {0, 0}, FfccOtherIris[2] = {0, 0};\nstatic int ffcc_other_iris_now[3] = {1, 0, 0};\n#define FFCC_OTHER (FfccGxLive && this != FfccGxLive)\n#define FFCC_REPLAY (FFCC_OTHER || FfccGxReplaying)\n")
ffcc_patch(gpu3d_src GPU3D.cpp "#define FFCC_WIDE_ACTIVE (ffcc_wide_scene > 0 && ffcc_wide_block == 0)\n"
  "#define FFCC_WIDE_ACTIVE (FFCC_OTHER ? FfccOtherWide : (ffcc_wide_scene > 0 && ffcc_wide_block == 0))\n")
ffcc_patch(gpu3d_src GPU3D.cpp "static bool ffcc_subdividing = false;\n"
  "static bool ffcc_subdividing_of[2] = {false, false};\n#define ffcc_subdividing ffcc_subdividing_of[FFCC_OTHER ? 1 : 0]\n")
ffcc_patch(gpu3d_src GPU3D.cpp "ffcc_base_p = 0, ffcc_base_v = 0, " "")
ffcc_patch(gpu3d_src GPU3D.cpp "added_p + 16 + ffcc_base_p + ffcc_base_p / 8 + 128 <= 2048"
  "added_p + 16 + ffcc_base[0] + ffcc_base[0] / 8 + 128 <= 2048")
ffcc_patch(gpu3d_src GPU3D.cpp "added_v + 54 + ffcc_base_v + ffcc_base_v / 8 + 384 <= 6144"
  "added_v + 54 + ffcc_base[1] + ffcc_base[1] / 8 + 384 <= 6144")
ffcc_patch(gpu3d_src GPU3D.cpp "ffcc_base_p = std::max(own_p, ffcc_before_p);" "FfccSceneBase[0] = std::max(own_p, ffcc_before_p);")
ffcc_patch(gpu3d_src GPU3D.cpp "ffcc_base_v = std::max(own_v, ffcc_before_v);" "FfccSceneBase[1] = std::max(own_v, ffcc_before_v);")
ffcc_patch(gpu3d_src GPU3D.cpp "    int& added_p = FFCC_REPLAY ?"
  "    const int* ffcc_base = FFCC_OTHER ? FfccOtherBase : FfccSceneBase;\n    int& added_p = FFCC_REPLAY ?")
ffcc_patch(gpu3d_src GPU3D.cpp "static int (&ph_iris_now)[3] = FfccIrisNow, &ph_iris_fill = FfccIrisNow[2];\n"
  "#define ph_iris_now (FFCC_OTHER ? ffcc_other_iris_now : FfccIrisNow)\n#define ph_iris_fill ph_iris_now[2]\n")
ffcc_patch(gpu3d_src GPU3D.cpp "FfccIris[0] = ph_iris ? ph_iris_now[0] : 0; FfccIris[1] = ph_iris ? ph_iris_now[1] : ph_shut ? 256 : 0;"
  "int* const iris = FFCC_OTHER ? FfccOtherIris : FfccIris;\n                iris[0] = ph_iris ? ph_iris_now[0] : 0; iris[1] = ph_iris ? ph_iris_now[1] : ph_shut ? 256 : 0;")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::UpdateClipMatrix() noexcept\n{\n"
  "void GPU3D::UpdateClipMatrix() noexcept\n{\n    if (FFCC_OTHER)\n    {\n        if (!ClipMatrixDirty) return;\n        ClipMatrixDirty = false;\n        memcpy(ClipMatrix, ProjMatrix, 16*4);\n        MatrixMult4x4(ClipMatrix, PosMatrix);\n        return;\n    }\n")
ffcc_patch(gpu3d_src GPU3D.cpp "    if (ffcc_seam_k >= 0) ffcc_seam_vp_tail = 2; else if"
  "    if (FFCC_OTHER) {} else if (ffcc_seam_k >= 0) ffcc_seam_vp_tail = 2; else if")
ffcc_patch(gpu3d_src GPU3D.cpp "if (ffcc_seam_build_half >= 0) ffcc_seam_build_half ^= 1;"
  "if (!FFCC_OTHER && ffcc_seam_build_half >= 0) ffcc_seam_build_half ^= 1;")
ffcc_patch(gpu3d_src GPU3D.cpp "    {   // ffcc patch: the union's key\n"
  "    if (!FFCC_OTHER) {   // ffcc patch: the union's key\n")
# Real-time lighting (runtime/include/ntr/light_capture.h): the scene's polygons before culling and clipping, its camera
# and its projection, kept while FfccLightCapture is set (ffcc_light_capture.inc); each stored polygon says whose it is.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_light_capture.inc)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_light_capture.inc ffcc_light_capture_body)
string(REPLACE "\r\n" "\n" ffcc_light_capture_body "${ffcc_light_capture_body}")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\n${ffcc_light_capture_body}")
ffcc_patch(gpu3d_src GPU3D.cpp "#include <algorithm>\n"
  "#include <algorithm>\n#include \"ntr/light_capture.h\"\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::SubmitPolygon() noexcept\n{\n"
  "void GPU3D::SubmitPolygon() noexcept\n{\n    if (FfccLightCapture && !FFCC_OTHER && !ffcc_subdividing) ffcc_light_poly(TempVertexBuffer, PolygonMode & 0x1 ? 4 : 3, ProjMatrix, Viewport, FFCC_WIDE_ACTIVE ? FfccWideExtra : 0, CurPolygonAttr, TexParam, TexPalette); // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "    poly->Attr = CurPolygonAttr;\n"
  "    poly->Attr = (CurPolygonAttr & ~kLightAttrMask) | (FFCC_OTHER ? 0 : ffcc_light_tag()); // ffcc patch\n")
foreach(n 4x4 4x3)
  ffcc_patch(gpu3d_src GPU3D.cpp "MatrixLoad${n}(PosMatrix, (s32*)ExecParams);\n"
    "MatrixLoad${n}(PosMatrix, (s32*)ExecParams);\n                        if (FfccLightCapture && !FFCC_OTHER) ffcc_light_camera(PosMatrix); // ffcc patch\n")
endforeach()
ffcc_patch(gpu3d_src GPU3D.cpp "        if (FlushRequest)\n        {\n            if (!FFCC_OTHER && ffcc_seam_build_half >= 0)"
  "        if (FlushRequest)\n        {\n            if (!FFCC_OTHER) ffcc_light_flush(); // ffcc patch\n            if (!FFCC_OTHER && ffcc_seam_build_half >= 0)")
ffcc_write_patched(gpu3d_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D.cpp)

# GPU3D_OpenGL.cpp: with FfccWideExtra set, the 3D texture is (256 + 2 * extra) pixels wide (a widescreen picture; the
# geometry engine's viewport and the game's projection are widened to match, a game hook sets them).
file(READ ${MS}/GPU3D_OpenGL.cpp gpu3d_gl_src)
string(REPLACE "\r\n" "\n" gpu3d_gl_src "${gpu3d_gl_src}")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    if (betterpolygons == BetterPolygons && scale == ScaleFactor)\n        return;\n"
  "    if (betterpolygons == BetterPolygons && scale == ScaleFactor && ScreenW == (256 + 2 * FfccWideExtra) * scale) // ffcc patch\n        return;\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    ScreenW = 256 * scale;\n"
  "    ScreenW = (256 + 2 * FfccWideExtra) * scale; // ffcc patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "namespace melonDS
{
" "namespace melonDS
{
extern int FfccWideExtra; // ffcc patch
")
# Texture filters: the texture cache (GPU3D_Texcache.h, patched below) says whether a texture is drawn smoothed (Smooth,
# or a texture the enlarging filters left at its size); the polygon's texture layer word carries it to 3DRenderVS in bit
# 14 (layers are < 64; 0xFFFF stays "no texture").
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "                    Texcache.GetTexture(texparam, texpal, curtexid, curtexlayer, halp);
                    curtexlayer |= 0xFFFF0000;
"
"                    u8 ffccsmooth = 0; // ffcc patch: texture filters
                    Texcache.GetTexture(texparam, texpal, curtexid, curtexlayer, halp, &ffccsmooth);
                    ffccseams = (ffccsmooth & 1) ? ffccsmooth >> 1 : 0;
                    curtexlayer |= 0xFFFF0000 | ((ffccsmooth & 1) ? 0x4000 : 0);
")
# GPU3D_OpenGL.cpp: several scenes are drawn a frame (the pictures in between). Writing into a buffer the GPU still reads
# for the one before made the game thread wait for it: each gets new storage instead.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    void* unibuf = glMapBuffer(GL_UNIFORM_BUFFER, GL_WRITE_ONLY);\n    if (unibuf) memcpy(unibuf, &ShaderConfig, sizeof(ShaderConfig));\n    glUnmapBuffer(GL_UNIFORM_BUFFER);\n"
  "    glBufferData(GL_UNIFORM_BUFFER, sizeof(ShaderConfig), &ShaderConfig, GL_STREAM_DRAW); // ffcc patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        glBufferSubData(GL_ARRAY_BUFFER, 0, NumVertices*7*4, VertexBuffer);\n"
  "        glBufferData(GL_ARRAY_BUFFER, NumVertices*7*4, VertexBuffer, GL_STREAM_DRAW); // ffcc patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, NumIndices * 2, IndexBuffer);\n"
  "        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(IndexBuffer), nullptr, GL_STREAM_DRAW); // ffcc patch\n        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, NumIndices * 2, IndexBuffer);\n")

# Smoothed textures whose opposite edges do not meet (TexCacheEntry::FfccSmooth, bits 1 and 2) on a polygon that shows one
# copy of them: bits 13 (across) and 12 (down) of the layer word tell the shader not to blend the far edge in. The DS
# repeats textures by default, so the smoothing drew a thin line of the far edge's colours along such a polygon's side
# (the middle of a stair, floor tiles laid mirrored, the top of a bush). The copy shown is moved to 0 for the shader's sake.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    u32 curtexlayer = (u32)-1;

    for (int i = 0; i < npolys; i++)
" "    u32 curtexlayer = (u32)-1;
    u32 ffccseams = 0; // ffcc patch: the current texture's edges that do not meet (1 across, 2 down)

    for (int i = 0; i < npolys; i++)
")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        rp->EdgeIndicesOffset = eidx;
        rp->NumEdgeIndices = 0;
" "        if (ffccseams && (curtexlayer >> 16) == 0xFFFF && curtexlayer != (u32)-1) // ffcc patch
        {
            u32* const ffccv = &VertexBuffer[0] + vidx_first * 7;
            for (int axis = 0; axis < 2; axis++)
            {
                // (repeated, not mirrored nor clamped)
                if (!(ffccseams & (1 << axis)) || !(rp->TexRepeat & (1 << axis)) || (rp->TexRepeat & (4 << axis))) continue;
                const int size = (axis ? TextureHeight(texparam) : TextureWidth(texparam)) * 16;
                int lo = 0x7FFFFFFF, hi = -0x7FFFFFFF;
                for (u32 v = 0; v < vidx - vidx_first; v++)
                {
                    const int c = (s16)(ffccv[v * 7 + 3] >> (axis * 16));
                    lo = std::min(lo, c), hi = std::max(hi, c);
                }
                const int copy = (lo + hi) >= 0 ? (lo + hi) / 2 / size : -((-(lo + hi) / 2 + size - 1) / size);
                if (lo < copy * size - 8 || hi > (copy + 1) * size + 8) continue; // (half a texel over is still one copy)
                for (u32 v = 0; v < vidx - vidx_first; v++)
                {
                    u32& c = ffccv[v * 7 + 3];
                    const u32 moved = (u16)((s16)(c >> (axis * 16)) - copy * size);
                    c = axis ? (c & 0xFFFF) | (moved << 16) : (c & 0xFFFF0000) | moved;
                    ffccv[v * 7 + 5] |= axis ? 0x1000 : 0x2000;
                }
            }
        }

        rp->EdgeIndicesOffset = eidx;
        rp->NumEdgeIndices = 0;
")
# The seams fix (better polygons) gives a polygon a centre vertex, whose texture coordinates are floats and often negative
# (a texture that repeats). melonDS converts them straight to u16, which C++ leaves undefined below 0: x86 builds keep the
# low 16 bits, but clang for ARM leaves out the cut to 16 bits, and a negative S then fills T with ones: streaked skies
# and bent rails on phones. Through s16 it is the same everywhere.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "                *vptr++ = (u16)cS | ((u16)cT << 16);\n"
  "                *vptr++ = (u16)(s16)cS | ((u16)(s16)cT << 16); // ffcc patch: may be negative\n")
# The 3D textures' wrap modes through sampler objects (ph patch: smeared textures on a phone's GPU, see the code).
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "void GLRenderer3D::SetupPolygonTexture(const RendererPolygon* poly) const\n{\n"
  "// ph patch: the 3D's textures repeat, mirror or clamp through a sampler object per mode, bound for each draw, instead\n// of changing the texture's own wrap state between draws: a phone's GPU driver (Mali, which draws a frame's draws later\n// in one go) applied a later wrap state to earlier draws, and textures that repeat smeared as if clamped.\nstatic GLuint ph_wrap_samplers[18] = {};\nstatic void ph_bind_wrap_sampler(GLuint unit, GLint s, GLint t, bool linear)\n{\n    if (!ph_wrap_samplers[0])\n    {\n        const GLint modes[3] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};\n        glGenSamplers(18, ph_wrap_samplers); // (nearest, then linear: a texture drawn smoothed)\n        for (int k = 0; k < 18; k++)\n        {\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_WRAP_S, modes[k % 9 / 3]);\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_WRAP_T, modes[k % 3]);\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_MIN_FILTER, k < 9 ? GL_NEAREST : GL_LINEAR);\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_MAG_FILTER, k < 9 ? GL_NEAREST : GL_LINEAR);\n        }\n    }\n    const int si = s == GL_CLAMP_TO_EDGE ? 0 : s == GL_REPEAT ? 1 : 2;\n    const int ti = t == GL_CLAMP_TO_EDGE ? 0 : t == GL_REPEAT ? 1 : 2;\n    glBindSampler(unit, ph_wrap_samplers[(linear ? 9 : 0) + si * 3 + ti]);\n}\n// After the draw: the other passes read these texture units with their textures' own state.\nstatic void ph_unbind_wrap_samplers()\n{\n    for (GLuint unit = 0; unit < 3; unit++) glBindSampler(unit, 0);\n}\n\nvoid GLRenderer3D::SetupPolygonTexture(const RendererPolygon* poly) const\n{\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, repeatS);\n    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, repeatT);\n}\n"
  "    ph_bind_wrap_sampler(iscap ? (poly->TexID == (GLuint)-1 ? 1 : 2) : 0, repeatS, repeatT, (poly->TexRepeat & 0x10) != 0); // ph patch\n}\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        rp->TexRepeat = (poly->TexParam >> 16) & 0xF;\n"
  "        rp->TexRepeat = (poly->TexParam >> 16) & 0xF;\n        if ((curtexlayer >> 14) == 0x3FFFD) rp->TexRepeat |= 0x10; // ffcc patch: drawn smoothed, a linear sampler\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glDrawElements(rp->PrimType, rp->NumIndices, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(rp->IndicesOffset * 2));\n"
  "    glDrawElements(rp->PrimType, rp->NumIndices, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(rp->IndicesOffset * 2));\n    ph_unbind_wrap_samplers(); // ph patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glDrawElements(primtype, numindices, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(rp->IndicesOffset * 2));\n"
  "    glDrawElements(primtype, numindices, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(rp->IndicesOffset * 2));\n    ph_unbind_wrap_samplers(); // ph patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glDrawElements(GL_LINES, numindices, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(rp->EdgeIndicesOffset * 2));\n"
  "    glDrawElements(GL_LINES, numindices, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(rp->EdgeIndicesOffset * 2));\n    ph_unbind_wrap_samplers(); // ph patch\n")
# The seam camera: a frame whose 3D render GPU.cpp skips keeps the last picture (FfccSeamSkip3D, patched there).
# Post-3D hook for cinema bars and depth of field (engine/runtime/src/gl_cinema.cpp): runs before engine A composites 3D
# with 2D, so dialogue text and the HUD stay sharp on top.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "void GLRenderer3D::RenderFrame()\n{\n"
  "extern bool FfccSeamSkip3D; // ffcc patch\nextern bool FfccLightCapture; // ffcc patch\nbool (*FfccLightTexture)(void* renderer, u32 texparam, u32 texpal, unsigned* texture, u32* layer) = nullptr; // ffcc patch (runtime/include/ntr/light_capture.h)\nvoid* FfccLightRenderer = nullptr;\nbool FfccMaySkip3D = false, FfccOwed3D = false, FfccShown3D = false; // ffcc patch\nunsigned FfccLightAttrTex = 0; // ffcc patch: AttrBufferTex (alpha = exact stencil-tested shadow volume alpha)\nvoid (*FfccPost3DHook)(void*, unsigned, unsigned, int, int, int) = nullptr; // ffcc patch\nvoid* FfccPost3DContext = nullptr; // ffcc patch\nvoid GLRenderer3D::RenderFrame()\n{\n    if (FfccSeamSkip3D) return; // ffcc patch: the seam camera shows the other screen's view\n    if (FfccMaySkip3D && !FfccShown3D && (FfccOwed3D || !GPU3D.RenderFrameIdentical)) { FfccOwed3D = true; return; } // ffcc patch: the pictures between frames show it\n    if (FfccOwed3D && !FfccShown3D) { GPU3D.RenderFrameIdentical = false; FfccOwed3D = false; }\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        RenderSceneChunk(0, 192);\n    }\n}\n"
  "        RenderSceneChunk(0, 192);\n    }\n    FfccLightRenderer = this; FfccLightAttrTex = AttrBufferTex; FfccLightTexture = [](void* r, u32 param, u32 pal, unsigned* tex, u32* layer) { GLuint id = 0; u32* last = nullptr; static_cast<GLRenderer3D*>(r)->Texcache.GetTexture(param, pal, id, *layer, last); *tex = id; return id != 0; }; // ffcc patch\n    FfccDofBackTex = DepthBufferTex, FfccDofAlphaTex = FfccDofDepthFresh ? FfccDofAlphaTexOwn : 0; // ffcc patch\n    if (FfccPost3DHook) FfccPost3DHook(FfccPost3DContext, ColorBufferTex, FfccDofDepthFresh ? FfccDofDepthTex : DepthBufferTex, ScreenW, ScreenH, ScaleFactor); // ffcc patch\n    FfccDofDepthFresh = false; // ffcc patch\n}\n")
# When real-time lighting is on, record the exact stencil- and depth-tested alpha of dark DS shadow volumes into the unused
# alpha channel of AttrBufferTex so gl_lighting.cpp can lift only the exact pixels the game darkened.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glBindTexture(GL_TEXTURE_2D, AttrBufferTex);\n    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, ScreenW, ScreenH, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);\n"
  "    glBindTexture(GL_TEXTURE_2D, AttrBufferTex);\n    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ScreenW, ScreenH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL); // ffcc patch: keep .a for shadow volume mask\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "                    glColorMaski(1, GL_FALSE, GL_FALSE, transfog, GL_FALSE);\n\n                    // render where bit7 is set (ie. shadow mask)\n"
  "                    glColorMaski(1, GL_FALSE, GL_FALSE, transfog, FfccLightCapture ? GL_TRUE : GL_FALSE); // ffcc patch\n                    glDisablei(GL_BLEND, 1); // ffcc patch: .a is no opacity here, and must not weigh the fog flag (.b)\n\n                    // render where bit7 is set (ie. shadow mask)\n")
# Translucent depth pass for DOF (enabled by FfccTranslucentDepth, set by gl_cinema.cpp): records the frontmost
# translucent polygon's depth and alpha (skipping shadow masks/shadows, faint alpha < 2/31, and screen-wide veils > 25%)
# so smoke/steam blurs by alpha between its own depth and what is behind it. Uses GLES 3.0-safe calls.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "GLRenderer3D::~GLRenderer3D()\n{\n"
  "extern bool FfccLightCapture; // ffcc patch\nint FfccTranslucentDepth = 0; // ffcc patch: the depth of field wants the translucent polygons' depth\nstatic GLuint FfccDofDepthTex = 0, FfccDofDepthFB = 0; // ffcc patch\nstatic int FfccDofDepthW = 0, FfccDofDepthH = 0;\nstatic bool FfccDofDepthFresh = false;\nstatic GLuint FfccDofAlphaTexOwn = 0; // ffcc patch: the frontmost translucent polygon's alpha, where one is\nunsigned FfccDofBackTex = 0, FfccDofAlphaTex = 0; // ffcc patch: opaque depth and that alpha (0: none this frame)\n\nGLRenderer3D::~GLRenderer3D()\n{\n    if (FfccDofDepthTex) { glDeleteTextures(1, &FfccDofDepthTex); glDeleteTextures(1, &FfccDofAlphaTexOwn); glDeleteFramebuffers(1, &FfccDofDepthFB); } // ffcc patch\n    FfccDofDepthTex = FfccDofDepthFB = FfccDofAlphaTexOwn = 0, FfccDofDepthW = FfccDofDepthH = 0, FfccDofDepthFresh = false;\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "            glDrawArrays(GL_TRIANGLES, 0, 2*3);\n        }\n    }\n}\n"
  "            glDrawArrays(GL_TRIANGLES, 0, 2*3);\n        }\n    }\n    if (FfccTranslucentDepth) // ffcc patch\n    {\n        if (!FfccDofDepthTex || FfccDofDepthW != ScreenW || FfccDofDepthH != ScreenH)\n        {\n            if (!FfccDofDepthTex) { glGenTextures(1, &FfccDofDepthTex); glGenTextures(1, &FfccDofAlphaTexOwn); glGenFramebuffers(1, &FfccDofDepthFB); }\n            glBindTexture(GL_TEXTURE_2D, FfccDofAlphaTexOwn);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);\n            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ScreenW, ScreenH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);\n            glBindTexture(GL_TEXTURE_2D, FfccDofDepthTex);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);\n            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);\n            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, ScreenW, ScreenH, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);\n            glBindFramebuffer(GL_FRAMEBUFFER, FfccDofDepthFB);\n            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, FfccDofDepthTex, 0);\n            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, FfccDofAlphaTexOwn, 0);\n            const GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_NONE};\n            glDrawBuffers(2, bufs);\n            glReadBuffer(GL_NONE);\n            FfccDofDepthW = ScreenW, FfccDofDepthH = ScreenH;\n        }\n        glBindFramebuffer(GL_READ_FRAMEBUFFER, MainFramebuffer);\n        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, FfccDofDepthFB);\n        glBlitFramebuffer(0, 0, ScreenW, ScreenH, 0, 0, ScreenW, ScreenH, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);\n        glBindFramebuffer(GL_FRAMEBUFFER, FfccDofDepthFB);\n        { const GLfloat zero[4] = {0, 0, 0, 0}; glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glClearBufferfv(GL_COLOR, 0, zero); }\n        CurShaderID = -1; // (edge marking and fog passes just used their own programs: UseRenderShader would skip)\n        UseRenderShader(flags);\n        glUniform1i(RenderModeULoc, RenderMode_Translucent);\n        glBindVertexArray(VertexArrayID);\n        glDisable(GL_BLEND);\n        glDisable(GL_STENCIL_TEST);\n        glDepthMask(GL_TRUE);\n        for (int i = 0; i < NumFinalPolys; i++)\n        {\n            const RendererPolygon* rp = &PolygonList[i];\n            if (!rp->PolyData->Translucent || rp->PolyData->IsShadowMask || rp->PolyData->IsShadow) continue;\n            if (((rp->PolyData->Attr >> 16) & 0x1F) < 2) continue;\n            { // (a veil over the picture, fog or a shadow: more than a quarter of the screen, left out)\n                s32 x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);\n                for (u32 j = 0; j < rp->PolyData->NumVertices; j++)\n                {\n                    const s32* f = rp->PolyData->Vertices[j]->FinalPosition;\n                    x0 = std::min(x0, f[0]), x1 = std::max(x1, f[0]), y0 = std::min(y0, f[1]), y1 = std::max(y1, f[1]);\n                }\n                if (s64(std::min(x1, 256) - std::max(x0, 0)) * (std::min(y1, 192) - std::max(y0, 0)) > 256 * 192 / 4) continue;\n            }\n            glDepthFunc((rp->PolyData->Attr & (1<<14)) ? GL_LEQUAL : GL_LESS);\n            RenderSinglePolygon(i);\n        }\n        glEnable(GL_STENCIL_TEST);\n        glEnable(GL_BLEND);\n        glBindFramebuffer(GL_FRAMEBUFFER, MainFramebuffer);\n        FfccDofDepthFresh = true;\n    }\n}\n")
# The edge and fog passes read the depth and attribute textures: into a framebuffer of the colour alone. melonDS leaves them
# attached to the one it draws to, which OpenGL leaves undefined. PCs take it; a phone's tiled GPU (Adreno 710) reads what was
# there before the frame: with 3D on both screens the other screen's, so the fog had the shapes of that one and its own was gone.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "GLRenderer3D::~GLRenderer3D()\n{\n"
  "static GLuint ph_final_fb = 0; // ph patch: the colour buffer alone, for the edge and fog passes\n\nGLRenderer3D::~GLRenderer3D()\n{\n    if (ph_final_fb) { glDeleteFramebuffers(1, &ph_final_fb); ph_final_fb = 0; } // ph patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    if (GPU3D.RenderDispCnt & 0x00A0) // fog/edge enabled\n    {\n"
  "    if (GPU3D.RenderDispCnt & 0x00A0) // fog/edge enabled\n    {\n        if (!ph_final_fb) glGenFramebuffers(1, &ph_final_fb); // ph patch\n        glBindFramebuffer(GL_FRAMEBUFFER, ph_final_fb);\n        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ColorBufferTex, 0);\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    }\n    if (FfccTranslucentDepth) // ffcc patch\n"
  "        glBindFramebuffer(GL_FRAMEBUFFER, MainFramebuffer); // ph patch\n    }\n    if (FfccTranslucentDepth) // ffcc patch\n")
# A renderer that goes away (another one chosen, another width) frees everything it made: melonDS left four programs and the
# index buffer behind.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glDeleteBuffers(1, &ShaderConfigUBO);\n"
  "    glDeleteBuffers(1, &ShaderConfigUBO);\n    glDeleteBuffers(1, &IndexBufferID); // ph patch: these were left behind\n    for (GLuint program : {ClearShaderPlain, ClearShaderBitmap, FinalPassEdgeShader, FinalPassFogShader}) glDeleteProgram(program);\n")
# The 3D is sent to the GPU as soon as it is drawn (glFlush), at the DS's line 215, not with the rest of the frame at the
# swap: the GPU works while the game's next frame is computed, instead of the swap waiting for it. On a Galaxy S10+ slowed
# down by heat the swap took 0.7 ms instead of 3.6 (Spirit Tracks' train, Single: 57.3 to 59.4 fps).
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    FfccDofDepthFresh = false; // ffcc patch\n}\n"
  "    FfccDofDepthFresh = false; // ffcc patch\n    glFlush(); // ffcc patch\n}\n")
# A phone's tiled GPU reads what a framebuffer held back into its tile memory before it draws there, and writes everything
# out after: at 4x and 120 pictures a second, gigabytes a second of nothing. The clear quad covers all of it, so what was there
# is not needed; nor are the depth and the attributes after, when no edge or fog pass, no depth of field and no real-time
# lighting reads them.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    // clear buffers\n    // TODO: check whether"
  "    if (glInvalidateFramebuffer) // ph patch\n    {\n        const GLenum gone[3] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_DEPTH_STENCIL_ATTACHMENT};\n        glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 3, gone);\n    }\n    // clear buffers\n    // TODO: check whether")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    FfccDofBackTex = DepthBufferTex, FfccDofAlphaTex ="
  "    if (glInvalidateFramebuffer && !(GPU3D.RenderDispCnt & 0x00A0) && !FfccTranslucentDepth && !FfccLightCapture) // ph patch\n    {\n        const GLenum gone[2] = {GL_COLOR_ATTACHMENT1, GL_DEPTH_STENCIL_ATTACHMENT};\n        glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 2, gone);\n    }\n    FfccDofBackTex = DepthBufferTex, FfccDofAlphaTex =")
ffcc_write_patched(gpu3d_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_OpenGL.cpp)

# GPU_OpenGL.cpp: with FfccWideExtra set, the final output (both screens' layers) is (256 + 2 * extra) pixels wide: engine
# A's picture fills it, and engine B's and the display modes' 256-wide pictures sit in the middle (FinalPassFS.glsl).
file(READ ${MS}/GPU_OpenGL.cpp gpu_gl_src)
string(REPLACE "\r\n" "\n" gpu_gl_src "${gpu_gl_src}")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "void GLRenderer::SetScaleFactor(int scale)\n{\n    if (scale == ScaleFactor)\n        return;\n"
  "void GLRenderer::SetScaleFactor(int scale)\n{\n    if (scale == ScaleFactor && ScreenW == (256 + 2 * FfccWideExtra) * scale) // ffcc patch\n        return;\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    ScaleFactor = scale;\n    ScreenW = 256 * scale;\n    ScreenH = 192 * scale;\n\n    const GLenum fbassign2[]"
  "    ScaleFactor = scale;\n    ScreenW = (256 + 2 * FfccWideExtra) * scale; // ffcc patch\n    ScreenH = 192 * scale;\n\n    const GLenum fbassign2[]")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "        glUseProgram(FPShader);\n\n        FinalPassConfig.uScaleFactor = ScaleFactor;\n"
  "        glUseProgram(FPShader);\n        glUniform1i(glGetUniformLocation(FPShader, \"uExtra\"), FfccWideExtra); // ffcc patch\n\n        FinalPassConfig.uScaleFactor = ScaleFactor;\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    glUseProgram(CaptureShader);\n\n    GLuint inputA;\n"
  "    glUseProgram(CaptureShader);\n    glUniform1i(glGetUniformLocation(CaptureShader, \"uExtra\"), FfccWideExtra); // ffcc patch\n    glUniform1i(glGetUniformLocation(CaptureShader, \"uInputAWidth\"), (srcA && FfccComputeOutputWidth > 0) ? FfccComputeOutputWidth : (256 + 2 * FfccWideExtra)); // ph patch\n\n    GLuint inputA;\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\nextern int FfccWideExtra; // ffcc patch\n")
# The screens the frame was drawn with (POWCNT1 bit 15 at its last line), for the runtime: a game that moves engine A
# between the screens every frame (Spirit Tracks' two-screen 3D) changes it again in its VBlank handler, before the
# frame is handed over, so GPU.ScreenSwap then is the next frame's.
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "        glBindBuffer(GL_ARRAY_BUFFER, FPVertexBufferID);\n        glBindVertexArray(FPVertexArrayID);\n        glDrawArrays(GL_TRIANGLES, 0, 2*3);\n    }\n\n    glDisable(GL_SCISSOR_TEST);\n"
  "        glBindBuffer(GL_ARRAY_BUFFER, FPVertexBufferID);\n        glBindVertexArray(FPVertexArrayID);\n        if (!FfccOwed3D || FfccShown3D) glDrawArrays(GL_TRIANGLES, 0, 2*3); // ffcc patch: nobody sees it\n    }\n\n    glDisable(GL_SCISSOR_TEST);\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "void GLRenderer::RenderScreen(int ystart, int yend)\n"
  "extern bool FfccOwed3D, FfccShown3D; // ffcc patch\nvoid GLRenderer::RenderScreen(int ystart, int yend)\n")
# A frame whose 3D render was left out (FfccMaySkip3D, gx_hook.hpp): drawn after all when the game captures the screen.
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "void GLRenderer::PostSavestate()\n{\n    Reset();\n"
  "extern bool FfccStateSaving; // ffcc patch (GPU.cpp)\nvoid GLRenderer::PostSavestate()\n{\n    if (FfccStateSaving) return; // ffcc patch\n    Reset();\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "void GLRenderer::DrawScanline(u32 line)\n{\n"
  "extern bool FfccMaySkip3D, FfccOwed3D; // ffcc patch\nvoid GLRenderer::DrawScanline(u32 line)\n{\n    if (line == 0 && FfccOwed3D && (GPU.CaptureCnt & (1u << 31))) // ffcc patch\n    {\n        const bool ffcc_may = FfccMaySkip3D;\n        FfccMaySkip3D = false;\n        Rend3D->RenderFrame();\n        FfccMaySkip3D = ffcc_may;\n    }\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    FinalPassConfig.uScreenSwap[line] = GPU.ScreenSwap;\n"
  "    FinalPassConfig.uScreenSwap[line] = GPU.ScreenSwap;\n    if (line == 191) FfccDrawnScreenSwap = GPU.ScreenSwap; // ffcc patch\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "extern int FfccWideExtra; // ffcc patch\n"
  "extern int FfccWideExtra; // ffcc patch\nextern int FfccComputeOutputWidth; // ph patch\nint FfccDrawnScreenSwap = -1; // ffcc patch: GPU.ScreenSwap at the frame's last line (-1: none yet)\n")
# (a new width alone leaves the captures, the DS's 256 pixels: in two-screen 3D they hold the other screen's picture)
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "        return;\n\n    ScaleFactor = scale;\n    ScreenW = (256"
  "        return;\n\n    const bool ffcc_rescale = scale != ScaleFactor; // ffcc patch\n    ScaleFactor = scale;\n    ScreenW = (256")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "GL_COLOR_ATTACHMENT1};\n\n    glBindTexture(GL_TEXTURE_2D_ARRAY, CaptureOutput256Tex);\n    glTexImage3D("
  "GL_COLOR_ATTACHMENT1};\n\n    if (ffcc_rescale) // ffcc patch\n    {\n    glBindTexture(GL_TEXTURE_2D_ARRAY, CaptureOutput256Tex);\n    glTexImage3D(")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "CaptureVRAMTex, 0, 0);\n    glReadBuffer(GL_COLOR_ATTACHMENT0);\n    glDrawBuffer(GL_COLOR_ATTACHMENT0);\n\n    for (int i = 0; i < 2; i++)"
  "CaptureVRAMTex, 0, 0);\n    glReadBuffer(GL_COLOR_ATTACHMENT0);\n    glDrawBuffer(GL_COLOR_ATTACHMENT0);\n    }\n\n    for (int i = 0; i < 2; i++)")
ffcc_write_patched(gpu_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU_OpenGL.cpp)

# GPU2D_OpenGL.cpp: the compositor reads the 3D layer's middle 256 pixels when that texture is wider.
file(READ ${MS}/GPU2D_OpenGL.cpp gpu2d_gl_src)
string(REPLACE "\r\n" "\n" gpu2d_gl_src "${gpu2d_gl_src}")
# melonDS bug (still in its master): CheckRange takes a bit count, not an end bit. With extended palette slot 32 or
# more it read past the 64-bit bgExtPalDirty, so on the llvm-mingw build (where that memory is not zero) every
# scanline re-rendered the layer: the GPU renderers ran about 2.4x slower (Phantom Hourglass Recomp issue #27, found
# and measured by Vizpok; output unchanged).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            if (bgExtPalDirty.CheckRange(pal, pal + 16))\n"
  "            if (bgExtPalDirty.CheckRange(pal, 16)) // ffcc patch: a bit count (issue #27)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        cfg.BGOffset[0][0] = xpos - ((xpos & 0x100) << 1);\n"
  "        cfg.BGOffset[0][0] = xpos - ((xpos & 0x100) << 1) + FfccWideExtra; // ffcc patch\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            cfg.Size[0] = 256; cfg.Size[1] = 192;\n            cfg.Type = 6;\n"
  "            cfg.Size[0] = FfccComputeOutputWidth > 0 ? FfccComputeOutputWidth : 256 + 2 * FfccWideExtra; cfg.Size[1] = 192; // ph patch: sample the padded Compute texture at its real width\n            cfg.Type = 6;\n")
# Engine A's 2D (its sprite layer, composite and output) is (256 + 2 * extra) pixels wide: the DS's 256 are in the
# middle, backgrounds stay there, sprites can reach the sides, and the 3D layer fills it (see the shaders below).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\nextern int FfccWideExtra, FfccHudEdges, FfccHudScale; // ffcc patch\nextern int FfccComputeOutputWidth; // ph patch\n// The HUD's pickup text (a line of the engine A background layer 2 beside the HUD's item icon) follows the HUD: the\n// rectangle (x0, y0, x1, y1) of DS pixels is moved like the HUD cluster is (anchor.xy, x offset, scale), 0 if none.\nstatic float ffcc_text_hud[4] = {0, 192, 0, 1}, ffcc_text_rect[4] = {0, 0, 0, 0}, ffcc_text_none[4] = {0, 0, 0, 0};\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "void GLRenderer2D::SetScaleFactor(int scale)\n{\n    if (scale == ScaleFactor)\n        return;\n\n    ScaleFactor = scale;\n    ScreenW = 256 * scale;\n"
  "void GLRenderer2D::SetScaleFactor(int scale)\n{\n    const int extra = (GPU2D.Num == 0) ? FfccWideExtra : 0; // ffcc patch\n    if (scale == ScaleFactor && ScreenW == (256 + 2 * extra) * scale)\n        return;\n\n    ScaleFactor = scale;\n    ScreenW = (256 + 2 * extra) * scale;\n    LayerConfigDirty = true; // ph patch: its 3D layer's width (uBGConfig[0].Size) is this one's; else only a changed layer writes it again\n")
# (engine B shares engine A's compositor and sprite programs, so the extra width is set per draw, from this renderer's)
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glUseProgram(SpriteShader);\n\n    glDisable(GL_DEPTH_TEST);\n"
  "    glUseProgram(SpriteShader);\n    glUniform1i(glGetUniformLocation(SpriteShader, \"uExtra\"), (ScreenW / ScaleFactor - 256) / 2); // ffcc patch\n\n    glDisable(GL_DEPTH_TEST);\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glUseProgram(CompositorShader);\n\n    glBindBufferBase(GL_UNIFORM_BUFFER, 20, LayerConfigUBO);\n"
  "    glUseProgram(CompositorShader);\n    glUniform1i(glGetUniformLocation(CompositorShader, \"uExtra\"), (ScreenW / ScaleFactor - 256) / 2); // ffcc patch\n    glUniform1i(glGetUniformLocation(CompositorShader, \"uVeil\"), GPU2D.Num == 0 && FfccWideExtra && ph_veil); // ph patch\n    glUniform1i(glGetUniformLocation(CompositorShader, \"uVeilEven\"), GPU2D.Num == 0 && FfccVeilEven && ph_veil); // ph patch\n    glUniform1i(glGetUniformLocation(CompositorShader, \"uWideScene\"), GPU2D.Num == 0 && FfccWideExtra && ffcc_seam_k < 0 && ((ffcc_wide_scene > 0 && ffcc_wide_block == 0) || (FfccIrisShown[0] == 0 && FfccIrisShown[1] == 256 && (GPU2D.DispCnt & (1<<3))))); // ph patch (or a closed circle)\n    glUniform2i(glGetUniformLocation(CompositorShader, \"uIris\"), GPU2D.Num == 0 ? FfccIrisShown[0] : 0, GPU2D.Num == 0 ? FfccIrisShown[1] : 0); // ph patch\n    glUniform4fv(glGetUniformLocation(CompositorShader, \"uTextHud\"), 1, ffcc_text_hud);\n    glUniform4fv(glGetUniformLocation(CompositorShader, \"uTextRect\"), 1, GPU2D.Num == 0 ? ffcc_text_rect : ffcc_text_none);\n\n    glBindBufferBase(GL_UNIFORM_BUFFER, 20, LayerConfigUBO);\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "u16* vtxbuf = SpriteVtxData;\n    int vtxnum = 0;\n"
  "u16* vtxbuf = SpriteVtxData;\n    int vtxnum = 0;\n    // ffcc patch: the HUD of engine A. A cluster of touching sprites at the left or right edge of the screen is scaled\n    // (FfccHudScale %) about the screen's corner, and with FfccHudEdges moved out to the edge of the wide picture.\n    {\n        float hud[128][4];\n        for (int i = 0; i < 128; i++) { hud[i][0] = hud[i][1] = hud[i][2] = 0; hud[i][3] = 1; }\n        if (GPU2D.Num == 0 && !window) ffcc_text_rect[0] = ffcc_text_rect[2] = 0;\n        if (GPU2D.Num == 0 && !window && (FfccHudEdges || FfccHudScale != 100))\n        {\n            const int n = NumSprites;\n            int x0[128], y0[128], x1[128], y1[128], par[128];\n            bool ok[128];\n            for (int i = 0; i < n; i++)\n            {\n                auto& sp = SpriteConfig.uOAM[i];\n                par[i] = i;\n                x0[i] = sp.Position[0]; y0[i] = sp.Position[1] & 0xFF;  // (melonDS keeps the wrapped copy: -92 is 164)\n                if (y0[i] >= 224) y0[i] -= 256;\n                x1[i] = x0[i] + sp.BoundSize[0]; y1[i] = y0[i] + sp.BoundSize[1];\n                ok[i] = sp.OBJMode != 2 && x1[i] > 0 && x0[i] < 256 && y1[i] > 0 && y0[i] < 192;\n            }\n            auto find = [&](int a) { while (par[a] != a) a = par[a] = par[par[a]]; return a; };\n            for (int i = 0; i < n; i++)\n                for (int j = i + 1; j < n; j++)\n                    if (ok[i] && ok[j] && x0[i] <= x1[j] + 1 && x0[j] <= x1[i] + 1 && y0[i] <= y1[j] + 1 && y0[j] <= y1[i] + 1)\n                        par[find(j)] = find(i);\n            int cx0[128], cy0[128], cx1[128], cy1[128];\n            for (int i = 0; i < n; i++) { cx0[i] = cy0[i] = 1 << 20; cx1[i] = cy1[i] = -(1 << 20); }\n            for (int i = 0; i < n; i++)\n            {\n                if (!ok[i]) continue;\n                const int r = find(i);\n                cx0[r] = std::min(cx0[r], x0[i]); cy0[r] = std::min(cy0[r], y0[i]);\n                cx1[r] = std::max(cx1[r], x1[i]); cy1[r] = std::max(cy1[r], y1[i]);\n            }\n            const float scale = FfccHudScale / 100.0f;\n            for (int i = 0; i < n; i++)\n            {\n                if (!ok[i]) continue;\n                const int r = find(i);\n                if (cx1[r] - cx0[r] > 150 || cy1[r] - cy0[r] > 110) continue;\n                const bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n                if (left == right) continue;\n                const bool top = cy0[r] <= 24, bottom = !top && cy1[r] >= 168;\n                hud[i][0] = left ? 0.0f : 256.0f;\n                hud[i][1] = top ? 0.0f : bottom ? 192.0f : (cy0[r] + cy1[r]) * 0.5f;\n                hud[i][2] = FfccHudEdges ? (left ? (float)(ffcc_column_in(cy0[r], cx1[r]) - FfccWideExtra) : (float)FfccWideExtra) : 0.0f;\n                hud[i][3] = scale;\n                // The item icon is up: the pickup text is beside it. (The HUD cluster is 145 pixels wide, a dialog's speaker\n                // portrait, also at the bottom left, only 64: its text must stay where the dialog put it.)\n                if (left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100)\n                {\n                    ffcc_text_hud[0] = 0; ffcc_text_hud[1] = 192; ffcc_text_hud[2] = hud[i][2]; ffcc_text_hud[3] = scale;\n                    ffcc_text_rect[0] = 0; ffcc_text_rect[1] = (float)cy0[r]; ffcc_text_rect[2] = 200; ffcc_text_rect[3] = 162;\n                }\n            }\n        }\n        glUniform4fv(glGetUniformLocation(SpriteShader, \"uHud\"), 128, &hud[0][0]);\n    }\n")
# The HUD clusters moved out to the wide picture's edges this frame (engine A), so the frontend can map a touch on one
# back to the DS pixel the game sees: FfccHudMoved = x0, y0, x1, y1 (DS pixels, before the move), x offset.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "extern int FfccWideExtra, FfccHudEdges, FfccHudScale; // ffcc patch\n"
  "extern int FfccWideExtra, FfccHudEdges, FfccHudScale; // ffcc patch\nextern int FfccIrisShown[2]; // ph patch\nextern \"C\" int ffcc_seam_k, ffcc_wide_scene, ffcc_wide_block; // ph patch\nstatic bool ph_veil = false; // ph patch: engine A covered by one 64x64 sprite twelve times (pause veil)\nint FfccHudMoved[32][5]; int FfccHudMovedCount = 0; // ph patch\nint FfccHudSides = 0; // ph patch\nint FfccHudProfile = 0; // the game's HUD (gx_hook.hpp: 1 menu bar at the right, 2 hanging clusters, 4 hearts at the top left)\nint FfccHudEdgeMid = 0; // a vehicle's controls at a side edge, mid-height (gx_hook.hpp: the ship's lever)\nint FfccHudSeen = 1000; // frames since the game's HUD was last on engine A's screen\n")
# FfccHudSides: in the HUD's bands (the top 56 rows, the bottom 42) a cluster goes to the side of the screen it is on
# even when it does not touch the edge (the rupee count beside its icon), and the menu bar that slides out at the bottom
# (as wide as the screen) stays with the Menu button. FfccHudProfile says where the game has things (the runtime's
# HudProfile): bit 1, the Menu button is at the right (Spirit Tracks; else at the left, Phantom Hourglass); bit 2, a
# cluster hanging from the top edge counts too, whatever its length (Spirit Tracks' train horn cord, which swings and is
# pulled); bit 4, the hearts at the top left show that the HUD is up (Phantom Hourglass, FfccHudSeen). FfccHudEdgeMid
# (ntr::set_hud_edge_controls): a cluster at a side edge in the middle band goes to its edge too - a vehicle's
# controls, set by the game while it runs (Phantom Hourglass's Go / Stop lever), never on foot (torches stay put).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            const float scale = FfccHudScale / 100.0f;\n"
  "            const float scale = FfccHudScale / 100.0f;\n            bool ph_bot_left = false, ph_bot_right = false; // ph patch: bottom-band non-edge sprites only follow a real bottom-edge HUD anchor\n            for (int r = 0; r < n; r++)\n            {\n                if (!ok[r] || par[r] != r) continue;\n                const int cw = cx1[r] - cx0[r], ch = cy1[r] - cy0[r];\n                if (cw >= 32 && cw <= 150 && (cx0[r] <= 4 || cx1[r] >= 252) && (cy1[r] <= 56 || cy0[r] >= 150)) { ph_seen = true; FfccHudSeen = 0; }\n                const bool mbar = FfccHudSides && cy0[r] >= 150 && ch <= 48;\n                if ((cw <= 150 || mbar) && ch <= 110 && cy0[r] >= 150)\n                {\n                    bool bl = cx0[r] <= 4, br = cx1[r] >= 252;\n                    if (mbar && bl && br) { if (FfccHudProfile & 1) bl = false; else br = false; }\n                    if (bl) ph_bot_left = true;\n                    if (br) ph_bot_right = true;\n                }\n            }\n            for (int i = 0; i < n; i++) // the rabbit catch's rounded corners: the HUD is up, whatever sprites touch them (the stars of a catch)\n                if (ok[i] && x1[i] - x0[i] == 64 && y1[i] - y0[i] == 64 && (x0[i] == -2 || x1[i] == 258) && (y0[i] == -2 || y1[i] == 194)) { ph_seen = true; FfccHudSeen = 0; }\n            const bool ph_hud_active = !FfccHudSides || ph_seen;\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                if (cx1[r] - cx0[r] > 150 || cy1[r] - cy0[r] > 110) continue;\n                const bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n"
  "                if (!ph_hud_active) continue; // ph patch: keep sprites in place outside active HUD (e.g. Shop Buy/Quit)\n                const bool menu_bar = FfccHudSides && cy0[r] >= 150 && cy1[r] - cy0[r] <= 48; // ffcc patch (FfccHudSides, FfccHudProfile)\n                const bool hanging = FfccHudSides && (FfccHudProfile & 2) && cy0[r] <= 2; // from the top edge (the horn cord: pulled down it is long and joins the train lever at the right edge, 52 wide)\n                if ((cx1[r] - cx0[r] > 150 && !menu_bar) || (cy1[r] - cy0[r] > 110 && !(hanging && cx1[r] - cx0[r] <= 64))) continue;\n                const bool edge_mid = FfccHudEdgeMid && (cx0[r] <= 4 || cx1[r] >= 252) && cx1[r] - cx0[r] <= 64; // (a vehicle's controls at the edge: the ship's lever)\n                if (FfccHudSides && cy0[r] > 56 && cy1[r] < 150 && !hanging && !edge_mid) continue; // ph patch: keep mid-screen sprites in place (e.g. torch flames)\n                bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n                if (FfccHudSides && !left && !right)\n                {\n                    if (cy1[r] <= 56 || hanging) { left = cx1[r] <= 128; right = cx0[r] >= 128; }\n                    else if (cy0[r] >= 150) { left = ph_bot_left && cx1[r] <= 128; right = ph_bot_right && cx0[r] >= 128; }\n                }\n                if (menu_bar && left && right) { if (FfccHudProfile & 1) left = false; else right = false; } // (with the Menu button)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                if (left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100)\n"
  "                if (!FfccHudSides && left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100) // (ph patch: FFCC's pickup text)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        if (GPU2D.Num == 0 && !window) ffcc_text_rect[0] = ffcc_text_rect[2] = 0;\n"
  "        if (GPU2D.Num == 0 && !window) ffcc_text_rect[0] = ffcc_text_rect[2] = 0;\n        if (GPU2D.Num == 0 && !window) FfccHudMovedCount = 0; // ph patch\n        bool ph_recorded[128] = {};\n        if (GPU2D.Num == 0 && !window) // ph patch: see ph_veil\n        {\n            unsigned cells = 0;\n            int tile = -1;\n            for (int i = 0; i < NumSprites; i++)\n            {\n                auto& sp = SpriteConfig.uOAM[i];\n                const int sx = sp.Position[0], sy = sp.Position[1] & 0xFF;\n                if (sp.OBJMode == 2 || sp.BoundSize[0] != 64 || sp.BoundSize[1] != 64 || sx < 0 || sx > 192 || sy > 128 || (sx & 63) || (sy & 63)) continue;\n                if (tile >= 0 && tile != (int)sp.TileOffset) { cells = 0; break; }\n                tile = (int)sp.TileOffset;\n                cells |= 1u << (sy / 64 * 4 + sx / 64);\n            }\n            ph_veil = cells == 0xFFF;\n        }\n        bool ph_seen = false;\n        if (GPU2D.Num == 0 && !window) // the HUD is up: a sprite at a side edge in the top or bottom band (Menu, Items, the train timer), or the hearts\n        {\n            for (int i = 0; i < NumSprites && !ph_seen; i++)\n            {\n                auto& sp = SpriteConfig.uOAM[i];\n                int sx0 = sp.Position[0], sy0 = sp.Position[1] & 0xFF;\n                if (sy0 >= 224) sy0 -= 256;\n                const int sx1 = sx0 + sp.BoundSize[0], sy1 = sy0 + sp.BoundSize[1];\n                if (sp.OBJMode == 2 || sx1 <= 0 || sx0 >= 256 || sy1 <= 0 || sy0 >= 192) continue;\n                if (sp.BoundSize[0] >= 32 && (sx0 <= 4 || sx1 >= 252) && (sy1 <= 56 || sy0 >= 150)) ph_seen = true; // (32 wide: not a dialogue's 16-pixel next arrow; they slide away while Link walks)\n                if ((FfccHudProfile & 4) && sx0 <= 16 && sy0 >= -4 && sy0 <= 10 && sy1 <= 28) ph_seen = true; // the hearts, top left (always up in play; they sit at y -1)\n            }\n            FfccHudSeen = ph_seen ? 0 : std::min(FfccHudSeen + 1, 1000);\n        }\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                hud[i][3] = scale;\n"
  "                hud[i][3] = scale;\n                if (FfccHudEdges && !window && !ph_recorded[r] && FfccHudMovedCount < 32) // ph patch\n                {\n                    ph_recorded[r] = true;\n                    int* m = FfccHudMoved[FfccHudMovedCount++];\n                    m[0] = cx0[r]; m[1] = cy0[r]; m[2] = cx1[r]; m[3] = cy1[r]; m[4] = (int)hud[i][2];\n                }\n")
# FfccHudSides: a sprite moved last frame that is still in the same place with the same picture keeps its move, even
# when it now touches something too big to move (the Menu button under a dialogue box).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                }\n            }\n        }\n        glUniform4fv(glGetUniformLocation(SpriteShader, \"uHud\"), 128, &hud[0][0]);\n"
  "                }\n            }\n            if (FfccHudSides) // ph patch\n            {\n                static int ph_prev_n = 0;\n                static int ph_prev[128][5];  // tile, palette, x, y, offset\n                if (!ph_hud_active) ph_prev_n = 0;\n                else\n                {\n                    for (int i = 0; i < n; i++)\n                    {\n                        if (!ok[i] || hud[i][2] != 0.0f) continue;\n                        const auto& sp = SpriteConfig.uOAM[i];\n                        for (int k = 0; k < ph_prev_n; k++)\n                        {\n                            if (ph_prev[k][0] != (int)sp.TileOffset || ph_prev[k][1] != (int)sp.PalOffset || ph_prev[k][2] != x0[i] || ph_prev[k][3] != y0[i]) continue;\n                            hud[i][0] = 0; hud[i][1] = 0; hud[i][2] = (float)ph_prev[k][4]; hud[i][3] = scale;\n                            if (FfccHudMovedCount < 32)\n                            {\n                                int* m = FfccHudMoved[FfccHudMovedCount++];\n                                m[0] = x0[i]; m[1] = y0[i]; m[2] = x1[i]; m[3] = y1[i]; m[4] = ph_prev[k][4];\n                            }\n                            break;\n                        }\n                    }\n                    ph_prev_n = 0;\n                    for (int i = 0; i < n; i++)\n                    {\n                        if (!ok[i] || hud[i][2] == 0.0f) continue;\n                        const auto& sp = SpriteConfig.uOAM[i];\n                        int* q = ph_prev[ph_prev_n++];\n                        q[0] = (int)sp.TileOffset; q[1] = (int)sp.PalOffset; q[2] = x0[i]; q[3] = y0[i]; q[4] = (int)hud[i][2];\n                    }\n                }\n            }\n        }\n        glUniform4fv(glGetUniformLocation(SpriteShader, \"uHud\"), 128, &hud[0][0]);\n")
# Spirit Tracks' cargo: the "x 20" stands 3 pixels beside its wagon, not touching it, and starts below the top band, so in
# widescreen the wagon went to the edge and left it behind. The wagon (one 8x8 sprite and its mirror image side by side)
# and an "x" (8x8) a little higher at its right are one cluster, digits and all. Nothing else in the game looks like that.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            int cx0[128], cy0[128], cx1[128], cy1[128];\n" [=[
            if (FfccHudSides && FfccHudEdges && (FfccHudProfile & 1)) // ph patch: the wagon's count
            {
                auto small = [&](int i) { return ok[i] && x1[i] - x0[i] == 8 && y1[i] - y0[i] == 8; };
                for (int i = 0; i < n; i++)
                    for (int j = 0; j < n && small(i) && x0[i] <= 4; j++)
                        if (small(j) && x0[j] == x0[i] + 8 && y0[j] == y0[i] && SpriteConfig.uOAM[j].TileOffset == SpriteConfig.uOAM[i].TileOffset)
                            for (int k = 0; k < n; k++)
                                if (small(k) && x0[k] > x0[j] + 8 && x0[k] <= x0[j] + 24 && y0[k] < y0[i] && y0[k] >= y0[i] - 4) par[find(k)] = find(i);
            }
            int cx0[128], cy0[128], cx1[128], cy1[128];
]=])
# FfccHudEdgeMid 2 (ntr::set_hud_edge_controls, columns 1): the sprites in the left 48 columns are one HUD group of
# their own, however tall, hearts or not (Phantom Hourglass's fishing: the strain gauge, "Danger!", the back arrow).
# 3: those in the right 48 columns too, to the right edge (the gauge in a left-handed save; the back arrow stays left).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                    if (ok[i] && ok[j] && x0[i] <= x1[j] + 1"
  "                    if (ok[i] && ok[j] && ffcc_column(x0[i], x1[i]) == ffcc_column(x0[j], x1[j]) && x0[i] <= x1[j] + 1")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                if (!ph_hud_active) continue; // ph patch: keep"
  "                const int column = ffcc_column(cx0[r], cx1[r]); // ph patch: the left or right column (gx_hook.hpp)\n                if (!ph_hud_active && !column) continue; // ph patch: keep")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "(cy1[r] - cy0[r] > 110 && !(hanging && cx1[r] - cx0[r] <= 64))) continue;"
  "(cy1[r] - cy0[r] > 110 && !column && !(hanging && cx1[r] - cx0[r] <= 64))) continue;")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "cy1[r] < 150 && !hanging && !edge_mid) continue;"
  "cy1[r] < 150 && !hanging && !edge_mid && !column) continue;")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n                if (FfccHudSides"
  "                bool left = cx0[r] <= 4 || column == 1, right = cx1[r] >= 252 || column == 2;\n                if (FfccHudSides")
# The 2018 Adreno 5xx driver (LG V30, Snapdragon 835: OpenGL ES 3.2 V@251.0) crashes inside its own buffer checks
# (EsxContext::ValidateBufferBindings / BufferObjectDisableReorderCheck, a null pointer) on the compositor's second draw of
# a frame, with the GPU and Compute renderers alike. Sending the queued work first (glFlush) avoids it; only on Adreno 5xx,
# where it was found (nds-recomp-manager tools/phone-survey, 2026-10-29). Other GPUs draw as before.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBindBuffer(GL_ARRAY_BUFFER, Parent.RectVtxBuffer);\n    glBindVertexArray(Parent.RectVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, 2*3);\n\n    glDisable(GL_SCISSOR_TEST);\n}"
  "    // ph patch: Adreno 5xx drivers crash on this draw unless the queued work is sent first (third_party/CMakeLists.txt)\n    static const bool ph_adreno5 = [] { const char* r = (const char*)glGetString(GL_RENDERER); return r && std::string(r).find(\"Adreno (TM) 5\") != std::string::npos; }();\n    if (ph_adreno5) glFlush();\n    glBindBuffer(GL_ARRAY_BUFFER, Parent.RectVtxBuffer);\n    glBindVertexArray(Parent.RectVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, 2*3);\n\n    glDisable(GL_SCISSOR_TEST);\n}")
# Widescreen, the game's letterbox: a cutscene (both games) shows its 3D through window 0, a rectangle almost as wide
# as the DS's screen (7..249) with bars above and below. Its x range is in DS pixels, so the wide picture's sides fell
# outside it and stayed black: the scene looked 4:3. A window spanning nearly the whole width now spans the wide picture
# too (the compositor's x runs from -extra to 256 + extra); narrower windows (a spotlight) keep their place.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        if (x0 <= x1)\n        {\n            cfg.WinPos[0] = x0;\n            cfg.WinPos[1] = x1;\n"
  "        if (x0 <= x1)\n        {\n            cfg.WinPos[0] = x0;\n            cfg.WinPos[1] = x1;\n            if (FfccWideExtra && x0 <= 16 && x1 >= 240) { cfg.WinPos[0] = -FfccWideExtra; cfg.WinPos[1] = 256 + FfccWideExtra; } // ffcc patch: a letterbox spans the wide picture\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        if (x0 <= x1)\n        {\n            cfg.WinPos[2] = x0;\n            cfg.WinPos[3] = x1;\n"
  "        if (x0 <= x1)\n        {\n            cfg.WinPos[2] = x0;\n            cfg.WinPos[3] = x1;\n            if (FfccWideExtra && x0 <= 16 && x1 >= 240) { cfg.WinPos[2] = -FfccWideExtra; cfg.WinPos[3] = 256 + FfccWideExtra; } // ffcc patch\n")
# FfccNoBars (ntr::set_no_letterbox): that letterbox window counts as open on every row, so the scene shows where the
# bars above and below were (Phantom Hourglass's fishing as one picture).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    if ((GPU2D.DispCnt & (1<<13)) && (GPU2D.Win0Active & 0x1))\n"
  "    if ((GPU2D.DispCnt & (1<<13)) && ((GPU2D.Win0Active & 0x1) || (FfccNoBars && GPU2D.Win0Coords[0] <= 16 && GPU2D.Win0Coords[1] >= 240))) // ph patch\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "static bool ph_veil = false;" "int FfccVeilEven = 0; // ph patch: ntr::set_even_veil\nstatic bool ph_veil = false;")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "int FfccHudEdgeMid = 0;" "int FfccNoBars = 0; // ph patch: a letterbox window is open on every row (gx_hook.hpp)\nint FfccHudColumnIn = 0; // ph patch: the left column's gauge this far in from the edge (gx_hook.hpp)\nint FfccHudEdgeMid = 0;\nstatic int ffcc_column(int x0, int x1) { return FfccHudEdgeMid >= 2 && x1 <= 48 ? 1 : FfccHudEdgeMid == 3 && x0 >= 208 ? 2 : 0; }\nstatic int ffcc_column_in(int y0, int x1) { return FfccHudEdgeMid == 0 || (FfccHudEdgeMid == 2 && x1 <= 48 && y0 < 150) ? FfccHudColumnIn : 0; }")
# FfccFullBars (ntr::set_full_bars, the Single layout): a bar as wide as the DS screen (Phantom Hourglass's Items and
# Menu bars) is cut once and widened to the wide picture (runtime/include/ntr/wide_bar.hpp, after LinkFarore's), instead
# of going to one side. Its copies are the same sprites drawn again further along.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "int FfccVeilEven = 0;" "int FfccFullBars = 0; // ph patch: ntr::set_full_bars\nint FfccVeilEven = 0;")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "namespace melonDS\n{\n" "#include \"ntr/wide_bar.hpp\" // ph patch\nnamespace melonDS\n{\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "u16* vtxbuf = SpriteVtxData;\n    int vtxnum = 0;\n" [=[
u16* vtxbuf = SpriteVtxData;
    int vtxnum = 0;
    struct { int sprite, x0, y0, x1, y1; } ph_copy[64]; // ph patch: a widened bar's copies (FfccFullBars)
    int ph_copies = 0;
]=])
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                if (menu_bar && left && right) { if (FfccHudProfile & 1)" [=[
                static ntr::BarTab ph_tab[2]; // ph patch: the closed bars' tabs, left and right
                if (FfccFullBars && !window && menu_bar && left != right && cx1[r] - cx0[r] <= 96)
                {
                    ntr::BarPiece piece[16];
                    int np = 0;
                    for (int j = 0; j < n && np < 16; j++)
                        if (ok[j] && find(j) == r) piece[np++] = {x0[j], y0[j], x1[j], y1[j], 0, (int)SpriteConfig.uOAM[j].TileOffset};
                    ph_tab[right].see(piece, np);
                }
                if (FfccFullBars && FfccHudEdges && menu_bar && left && right && scale == 1.0f && FfccWideExtra > 0) // ph patch: the whole width
                {
                    ntr::BarPiece piece[128];
                    int at[128], np = 0, cut = 128;
                    for (int j = 0; j < n; j++)
                        if (ok[j] && find(j) == r)
                        {
                            const auto& sp = SpriteConfig.uOAM[j];
                            at[np] = j;
                            piece[np++] = {x0[j], y0[j], x1[j], y1[j], (int)(sp.PalOffset > 16 ? sp.PalOffset >> 4 : sp.PalOffset), (int)sp.TileOffset};
                        }
                    const int slide = ntr::bar_sliding(piece, np, ph_tab[1]) ? 1 : ntr::bar_sliding(piece, np, ph_tab[0]) ? -1 : 0;
                    if (slide)
                    {
                        for (int k = 0; k < np; k++)
                        {
                            float* q = hud[at[k]];
                            q[0] = q[1] = 0; q[2] = (float)(slide * FfccWideExtra); q[3] = 1;
                            ph_bar[at[k]] = true;
                        }
                        if (!window && FfccHudMovedCount < 32)
                        {
                            int* m = FfccHudMoved[FfccHudMovedCount++];
                            m[0] = cx0[r]; m[1] = cy0[r]; m[2] = cx1[r]; m[3] = cy1[r]; m[4] = slide * FfccWideExtra;
                        }
                        continue;
                    }
                    ntr::BarCopy copy[64];
                    const int nc = ntr::widen_bar(piece, np, FfccWideExtra, copy, 64 - ph_copies, &cut);
                    for (int k = 0; k < np; k++)
                    {
                        float* q = hud[at[k]];
                        q[0] = q[1] = 0; q[2] = (float)piece[k].dx; q[3] = 1;
                        ph_bar[at[k]] = true;
                    }
                    for (int k = 0; k < nc; k++)
                    {
                        const auto& q = piece[copy[k].piece];
                        const int x = copy[k].x - q.dx;  // (the sprite's own move is added again when it is drawn)
                        ph_copy[ph_copies++] = {at[copy[k].piece], x, q.y0, x + q.x1 - q.x0, q.y1};
                    }
                    for (int side = 0; side < 2 && !window && FfccHudMovedCount < 32; side++)
                    {
                        int* m = FfccHudMoved[FfccHudMovedCount++];
                        m[0] = side ? cut : cx0[r]; m[1] = cy0[r]; m[2] = side ? cx1[r] : cut; m[3] = cy1[r]; m[4] = side ? FfccWideExtra : -FfccWideExtra;
                    }
                    continue;
                }
                if (menu_bar && left && right) { if (FfccHudProfile & 1)]=])
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            const bool ph_hud_active = !FfccHudSides || ph_seen;\n            for (int i = 0; i < n; i++)\n            {\n                if (!ok[i]) continue;\n"
  "            const bool ph_hud_active = !FfccHudSides || ph_seen;\n            bool ph_bar[128] = {};\n            for (int i = 0; i < n; i++)\n            {\n                if (!ok[i] || ph_bar[i]) continue;\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                const bool menu_bar = FfccHudSides" [=[
                if (FfccFullBars && FfccHudEdges && (FfccHudProfile & 1) && scale == 1.0f && FfccWideExtra > 0 && cx0[r] <= 0 && cx1[r] >= 256 && cy0[r] >= 80 && cy1[r] >= 191) // ph patch: Spirit Tracks' menu dock
                {
                    ntr::BarPiece piece[128], tab;
                    int at[128], np = 0;
                    for (int j = 0; j < n; j++)
                        if (ok[j] && find(j) == r)
                        {
                            at[np] = j;
                            piece[np++] = {x0[j], y0[j], x1[j], y1[j], 0, (int)SpriteConfig.uOAM[j].TileOffset};
                        }
                    ntr::BarCopy copy[64];
                    const int nc = ntr::widen_dock(piece, np, FfccWideExtra, copy, 64 - ph_copies, &tab);
                    for (int k = 0; k < np; k++)
                    {
                        float* q = hud[at[k]];
                        q[0] = q[1] = 0; q[2] = (float)piece[k].dx; q[3] = 1;
                        ph_bar[at[k]] = true;
                    }
                    for (int k = 0; k < nc; k++)
                    {
                        const auto& q = piece[copy[k].piece];
                        const int x = copy[k].x - q.dx;  // (the sprite's own move is added again when it is drawn)
                        ph_copy[ph_copies++] = {at[copy[k].piece], x, q.y0, x + q.x1 - q.x0, q.y1};
                    }
                    if (!window && tab.x0 < tab.x1 && FfccHudMovedCount < 32)
                    {
                        int* m = FfccHudMoved[FfccHudMovedCount++];
                        m[0] = tab.x0; m[1] = tab.y0; m[2] = tab.x1; m[3] = tab.y1; m[4] = FfccWideExtra;
                    }
                    continue;
                }
                const bool menu_bar = FfccHudSides]=])
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    if (vtxnum == 0) return;\n\n    glBindBuffer(GL_ARRAY_BUFFER, SpriteVtxBuffer);\n" [=[
    for (int k = 0; k < ph_copies && !window && vtxnum + 6 <= 256 * 6; k++) // ph patch: a widened bar's copies
    {
        const auto& c = ph_copy[k];
        if (c.y1 <= ystart || c.y0 >= yend) continue;
        const int q[6][4] = {{c.x0, c.y1, 0, 1}, {c.x1, c.y0, 1, 0}, {c.x1, c.y1, 1, 1}, {c.x0, c.y1, 0, 1}, {c.x0, c.y0, 0, 0}, {c.x1, c.y0, 1, 0}};
        for (const auto& v : q)
        {
            for (int j = 0; j < 4; j++) *vtxbuf++ = (u16)v[j];
            *vtxbuf++ = c.sprite;
        }
        vtxnum += 6;
    }

    if (vtxnum == 0) return;

    glBindBuffer(GL_ARRAY_BUFFER, SpriteVtxBuffer);
]=])
# Layer jobs, for the Single screen layout (the design is LinkFarore's, PH-PC-Recomp runtime/src/gpu2d.c and
# include/layers.h, GPL-2.0-or-later): pictures of chosen layers of one engine (BG0-3, the sprites; the backdrop kept
# or see-through), made with the frame. The runtime sets them between frames (FfccLayerJob*, gx_hook.hpp); each time
# an engine's compositor draws a section of its screen, it draws that section again for each of its jobs, into the
# job's own texture (a one-layer array texture, as wide as the engine's picture), with the compositor shader's uJob
# mask (2DCompositorFS below). FfccLayerJobDone is set once a job's last line is drawn.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "int FfccHudSeen = 1000; // frames since the game's HUD was last on engine A's screen\n" [=[
int FfccHudSeen = 1000; // frames since the game's HUD was last on engine A's screen
int FfccLayerJobCount = 0; // ffcc patch: layer jobs
int FfccLayerJobEngine[16] = {}, FfccLayerJobMask[16] = {}, FfccLayerJobDone[16] = {};
unsigned FfccLayerJobTex[16] = {};
int FfccLayerJobW[16] = {}, FfccLayerJobH[16] = {};
static GLuint ffcc_job_fb[16] = {};
// The job's texture and framebuffer, (re)made at this size; returns the framebuffer.
static GLuint ffcc_job_target(int k, int w, int h)
{
    if (!FfccLayerJobTex[k] || !ffcc_job_fb[k])
    {
        GLuint t = 0;
        glGenTextures(1, &t);
        glGenFramebuffers(1, &ffcc_job_fb[k]);
        FfccLayerJobTex[k] = t;
        FfccLayerJobW[k] = FfccLayerJobH[k] = 0;
    }
    if (FfccLayerJobW[k] != w || FfccLayerJobH[k] != h)
    {
        glActiveTexture(GL_TEXTURE7); // (the mosaic table's unit: a 2D texture, its array binding is free)
        glBindTexture(GL_TEXTURE_2D_ARRAY, FfccLayerJobTex[k]);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, w, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ffcc_job_fb[k]);
        glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, FfccLayerJobTex[k], 0, 0);
        const GLenum att = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &att);
        FfccLayerJobW[k] = w;
        FfccLayerJobH[k] = h;
    }
    return ffcc_job_fb[k];
}
// A new renderer (or none, the GL context lost): the jobs' textures deleted (`names_valid`) or forgotten.
void FfccLayerJobsReset(bool names_valid)
{
    for (int k = 0; k < 16; k++)
    {
        if (names_valid && FfccLayerJobTex[k]) { GLuint t = FfccLayerJobTex[k]; glDeleteTextures(1, &t); }
        if (names_valid && ffcc_job_fb[k]) glDeleteFramebuffers(1, &ffcc_job_fb[k]);
        FfccLayerJobTex[k] = 0; ffcc_job_fb[k] = 0;
        FfccLayerJobW[k] = FfccLayerJobH[k] = FfccLayerJobDone[k] = 0;
    }
    FfccLayerJobCount = 0;
}
]=])
# (a blank screen: the jobs are blank too, see-through without the backdrop)
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        glClear(GL_COLOR_BUFFER_BIT);\n\n        glDisable(GL_SCISSOR_TEST);\n        return;\n" [=[
        glClear(GL_COLOR_BUFFER_BIT);
        if (FfccLayerJobCount > 0) // ffcc patch: layer jobs
        {
            GLfloat cc[4];
            glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
            for (int k = 0; k < FfccLayerJobCount && k < 16; k++)
            {
                if (FfccLayerJobEngine[k] != (int)GPU2D.Num) continue;
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ffcc_job_target(k, ScreenW, ScreenH));
                if (FfccLayerJobMask[k] & 0x20) glClearColor(cc[0], cc[1], cc[2], cc[3]);
                else glClearColor(0, 0, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT);
                if (yend >= 192) FfccLayerJobDone[k] = 1;
            }
            glClearColor(cc[0], cc[1], cc[2], cc[3]);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, OutputFB);
        }

        glDisable(GL_SCISSOR_TEST);
        return;
]=])
# A frame whose 3D was left out (FfccOwed3D, gx_hook.hpp) is not seen, so neither is engine A's screen nor the final pass
# drawn for it: Runtime::render_between() draws both with the 3D it shows. (Engine B's screen and the layer jobs are.)
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    if (ph_adreno5) glFlush();\n    glBindBuffer(GL_ARRAY_BUFFER, Parent.RectVtxBuffer);\n    glBindVertexArray(Parent.RectVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, 2*3);\n"
  "    const bool ph_unseen = GPU2D.Num == 0 && FfccOwed3D && !FfccShown3D; // ffcc patch\n    if (ph_adreno5) glFlush();\n    glBindBuffer(GL_ARRAY_BUFFER, Parent.RectVtxBuffer);\n    glBindVertexArray(Parent.RectVtxArray);\n    if (!ph_unseen) glDrawArrays(GL_TRIANGLES, 0, 2*3);\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "void GLRenderer2D::RenderScreen(int ystart, int yend)\n"
  "extern bool FfccOwed3D, FfccShown3D; // ffcc patch\nvoid GLRenderer2D::RenderScreen(int ystart, int yend)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glDisable(GL_SCISSOR_TEST);\n}\n\nvoid GLRenderer2D::DrawSprites(u32 line)\n" [=[
    if (FfccLayerJobCount > 0) // ffcc patch: layer jobs, this section again with only their layers
    {
        const GLint job = glGetUniformLocation(CompositorShader, "uJob");
        for (int k = 0; k < FfccLayerJobCount && k < 16; k++)
        {
            if (FfccLayerJobEngine[k] != (int)GPU2D.Num) continue;
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ffcc_job_target(k, ScreenW, ScreenH));
            glUniform1i(job, (FfccLayerJobMask[k] & 0x7F) | 0x80);
            if (ph_adreno5) glFlush();
            glDrawArrays(GL_TRIANGLES, 0, 2*3);
            if (yend >= 192) FfccLayerJobDone[k] = 1;
        }
        glUniform1i(job, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, OutputFB);
    }

    glDisable(GL_SCISSOR_TEST);
}

void GLRenderer2D::DrawSprites(u32 line)
]=])
# HD pictures (FfccHdSprites): the 2D sprites as our own drawings (ffcc_hd_sprites.inc), read by 2DSpriteFS below.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_hd_sprites.inc)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_hd_sprites.inc ffcc_hd_sprites_body)
string(REPLACE "\r\n" "\n" ffcc_hd_sprites_body "${ffcc_hd_sprites_body}")
# (finer maps: the rule the C++ side has too, into the backgrounds' shader)
set(ffcc_mmpx_rules_file ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/include/ntr/mmpx_rules.inc)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ffcc_mmpx_rules_file})
file(READ ${ffcc_mmpx_rules_file} ffcc_mmpx_rules)
string(REPLACE "\r\n" "\n" ffcc_mmpx_rules "${ffcc_mmpx_rules}")
string(REPLACE "@MMPX_RULES@" "${ffcc_mmpx_rules}" ffcc_hd_sprites_body "${ffcc_hd_sprites_body}")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "#include \"GPU3D.h\"\n" "#include \"GPU3D.h\"\n#include <algorithm>\n#include <cstdlib>\n#include <vector>\n#include \"xxhash/xxhash.h\"\n#include \"ntr/fine_pixels.hpp\"\n#include \"ntr/hd_art.hpp\"\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "GLRenderer2D::GLRenderer2D(melonDS::GPU2D& gpu2D, GLRenderer& parent)\n"
  "${ffcc_hd_sprites_body}\nGLRenderer2D::GLRenderer2D(melonDS::GPU2D& gpu2D, GLRenderer& parent)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "GLRenderer2D::~GLRenderer2D()\n{\n"
  "GLRenderer2D::~GLRenderer2D()\n{\n    ffcc_hd::forget(true); // ffcc patch: HD pictures\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBindVertexArray(SpritePreVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, vtxnum);\n" [=[
    glBindVertexArray(SpritePreVtxArray);
    glDrawArrays(GL_TRIANGLES, 0, vtxnum);
    if (FfccHdSprites) // ffcc patch: HD pictures
    {
        u8* vram; u32 mask;
        GPU2D.GetOBJVRAM(vram, mask);
        ffcc_hd::look(GPU2D.Num, GPU2D.DispCnt, GPU2D.LayerEnable, GPU2D.BGCnt);
        ffcc_hd::sprites(GPU2D.Num, SpriteConfig.uOAM, NumSprites, vram, mask, TempPalBuffer,
                         GPU2D.OBJMosaicSize[0] > 0 || GPU2D.OBJMosaicSize[1] > 0);
    }
]=])
# (finer maps: a background is made again when the DS changed it, before the screen it is on is put together)
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "void GLRenderer2D::PrerenderLayer(int layer)\n{\n"
  "void GLRenderer2D::PrerenderLayer(int layer)\n{\n    ffcc_hd::layer_changed(GPU2D.Num, layer); // ffcc patch: HD pictures\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "void GLRenderer2D::RenderScreen(int ystart, int yend)\n{\n" [=[
void GLRenderer2D::RenderScreen(int ystart, int yend)
{
    ffcc_hd::look(GPU2D.Num, DispCnt, LayerEnable, BGCnt); // ffcc patch: HD pictures
    for (int i = 0; i < 4; i++)
    {
        const auto& cfg = LayerConfig.uBGConfig[i];
        ffcc_hd::fine_layer(GPU2D.Num, i, BGLayerTex[i], cfg.Size[0], cfg.Size[1], cfg.Clamp != 0,
                            UnitEnabled && !ForcedBlank && cfg.Type < 6 && (LayerEnable & (1<<i)));
    }
]=])
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            glBindTexture(GL_TEXTURE_2D, BGLayerTex[i]);\n"
  "            glBindTexture(GL_TEXTURE_2D, ffcc_hd::layer_shown(GPU2D.Num, i, BGLayerTex[i])); // ffcc patch: HD pictures\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "void GLRenderer2D::VBlank()\n{\n"
  "void GLRenderer2D::VBlank()\n{\n    if (ffcc_hd::next_frame(GPU2D.Num)) SpriteDirty = true; // ffcc patch: HD pictures\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glUseProgram(SpriteShader);\n    glUniform1i(glGetUniformLocation(SpriteShader, \"uExtra\")"
  "    glUseProgram(SpriteShader);\n    ffcc_hd::use(SpriteShader, GPU2D.Num); // ffcc patch: HD pictures\n    glUniform1i(glGetUniformLocation(SpriteShader, \"uExtra\")")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBindVertexArray(SpriteVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, vtxnum);\n"
  "    glBindVertexArray(SpriteVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, vtxnum);\n    if (!window) ffcc_hd::vertices = vtxnum; // ffcc patch: HD pictures\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glColorMaski(1, GL_TRUE, GL_TRUE, GL_FALSE, GL_TRUE);\n\n    RenderSprites(false, ystart, yend);\n\n    glDisable(GL_SCISSOR_TEST);\n"
  "    glColorMaski(1, GL_TRUE, GL_TRUE, GL_FALSE, GL_TRUE);\n\n    ffcc_hd::vertices = 0; // ffcc patch: HD pictures\n    RenderSprites(false, ystart, yend);\n    ffcc_hd::soft_edges(SpriteShader, GPU2D.Num);\n\n    glDisable(GL_SCISSOR_TEST);\n")
# Link's clothes on the sprites that show him (ffcc_link_sprites.inc), put in front of the HD pictures, which use it.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_link_sprites.inc)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_link_sprites.inc ffcc_link_sprites_body)
string(REPLACE "\r\n" "\n" ffcc_link_sprites_body "${ffcc_link_sprites_body}")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "#include \"ntr/hd_art.hpp\"\n" "#include \"ntr/hd_art.hpp\"\n#include \"ntr/link_sprites.hpp\"\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "int FfccHdSprites = 0; // ntr::VideoSettings::hd_sprites\n"
  "${ffcc_link_sprites_body}\nint FfccHdSprites = 0; // ntr::VideoSettings::hd_sprites\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    if (FfccHdSprites) // ffcc patch: HD pictures\n" [=[
    if (ffcc_link::choice()) // ffcc patch: Link's clothes
    {
        u8* vram; u32 mask;
        GPU2D.GetOBJVRAM(vram, mask);
        ffcc_link::sprites(SpriteConfig.uOAM, NumSprites, vram, mask, TempPalBuffer, SpriteTex);
    }
    if (FfccHdSprites) // ffcc patch: HD pictures
]=])
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    if (ffcc_hd::next_frame(GPU2D.Num)) SpriteDirty = true; // ffcc patch: HD pictures\n"
  "    if (ffcc_link::switched(GPU2D.Num)) SpriteDirty = true; // ffcc patch: Link's clothes\n    if (ffcc_hd::next_frame(GPU2D.Num)) SpriteDirty = true; // ffcc patch: HD pictures\n")
ffcc_write_patched(gpu2d_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU2D_OpenGL.cpp)

# NDSCart.cpp: fast cartridge transfers. The game reads the card with the CPU waiting on every word, at the card's
# speed (about 26 KB a frame with its gap settings), so loading an effect in combat stalls the game for frames. With
# FfccFastCart set, a transfer has no gaps and a word takes 4 cycles. Declared in runtime/src/gx_hook.hpp.
file(READ ${MS}/NDSCart.cpp ndscart_src)
string(REPLACE "\r\n" "\n" ndscart_src "${ndscart_src}")
ffcc_patch(ndscart_src NDSCart.cpp "using Platform::LogLevel;\n"
  "using Platform::LogLevel;\n\n// ffcc patch\nbool FfccFastCart = false;\n")
ffcc_patch(ndscart_src NDSCart.cpp "    if (datasize) cmddelay += ((ROMCnt >> 16) & 0x3F);\n"
  "    if (datasize) cmddelay += ((ROMCnt >> 16) & 0x3F);\n    if (FfccFastCart) { xfercycle = 1; cmddelay = 8; } // ffcc patch\n")
ffcc_patch(ndscart_src NDSCart.cpp "        delay += ((ROMCnt >> 16) & 0x3F);\n\n    Parent.NDS.ScheduleEvent(ROMTransferEvent, false, xfercycle * delay, ROMTransfer_ReceiveData, 0);\n"
  "        delay += ((ROMCnt >> 16) & 0x3F);\n    if (FfccFastCart) { xfercycle = 1; delay = 4; } // ffcc patch\n\n    Parent.NDS.ScheduleEvent(ROMTransferEvent, false, xfercycle * delay, ROMTransfer_ReceiveData, 0);\n")
ffcc_write_patched(ndscart_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDSCart.cpp)

# NDS.cpp: the CPU sync interval and mic_fast, composed on one read of the pristine source (a second
# block reading and writing the same generated file would overwrite the first block's output).
# The sync interval: NextTarget caps every scheduler iteration at kMaxIterationCycles (64 system
# cycles), so with nothing else pending the two CPUs hand over every 64 cycles. FfccMaxIterationCycles makes
# the cap a runtime option (sync_cycles, default 64 = melonDS's value); events still fire exactly on time,
# since NextTarget takes the earlier of the cap and the next event.
file(READ ${MS}/NDS.h nds_h_src)
string(REPLACE "\r\n" "\n" nds_h_src "${nds_h_src}")
# Opt-in scheduler shadow/native tap (zero state added to NDS; ODR-safe).
ffcc_patch(nds_h_src NDS.h "    u32 Param;\n};\n"
  "    u32 Param;\n};\n\nstruct NtrSchedTap\n{\n    void* ctx = nullptr;\n    void (*schedule)(void* ctx, u32 id, bool periodic, s32 delay, u32 funcid, u32 param,\n                     u32 curcpu, u64 arm9ts, u64 arm7ts, u64 deadline) = nullptr;\n    void (*schedule_dropped)(void* ctx, u32 id, bool periodic, s32 delay, u32 funcid, u32 param,\n                             u32 curcpu, u64 arm9ts, u64 arm7ts) = nullptr;\n    void (*cancel)(void* ctx, u32 id) = nullptr;\n    void (*dispatch)(void* ctx, u32 id, u64 timestamp, u64 deadline, u32 funcid, u32 param) = nullptr;\n    void (*pass_begin)(void* ctx, u64 timestamp, u32 mask) = nullptr;\n    void (*pass_end)(void* ctx, u32 mask) = nullptr;\n    void (*target)(void* ctx, u64 sys_timestamp, u64 result) = nullptr;\n    void (*sleep_pass_begin)(void* ctx, u64 sys_timestamp, u64 timestamp, u32 mask) = nullptr; // (then dispatch and pass_end)\n    void (*sleep_target)(void* ctx, u64 result) = nullptr;\n\n    void* own_ctx = nullptr;\n    bool (*own_schedule)(void* ctx, u32 id, bool periodic, s32 delay, u32 funcid, u32 param,\n                         u32 curcpu, u64 arm9ts, u64 arm7ts, u64* deadline, u32* pull_cpu) = nullptr;\n    void (*own_cancel)(void* ctx, u32 id) = nullptr;\n    u64 (*own_next_target)(void* ctx, u64 sys_timestamp) = nullptr;\n    void (*own_run_system)(void* ctx, u64 timestamp) = nullptr;\n    u64 (*own_next_target_sleep)(void* ctx) = nullptr;\n    void (*own_run_system_sleep)(void* ctx, u64 sys_timestamp, u64 timestamp) = nullptr;\n    void (*own_reset)(void* ctx) = nullptr;\n    void (*own_register_funcs)(void* ctx, u32 id, void* that, const EventFunc* funcs, u32 count) = nullptr;\n    void (*own_unregister_funcs)(void* ctx, u32 id) = nullptr;\n};\nextern NtrSchedTap NtrSched; // ffcc patch (ntr::sched hooks)\n")
ffcc_patch(nds_h_src NDS.h "    void CancelEvent(u32 id);\n"
  "    void CancelEvent(u32 id);\n    void RescheduleFor(u64 target) { Reschedule(target); } // ffcc patch (sched_native)\n")
ffcc_write_patched(nds_h_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDS.h)

file(READ ${MS}/NDS.cpp nds_src)
string(REPLACE "\r\n" "\n" nds_src "${nds_src}")
ffcc_patch(nds_src NDS.cpp "const s32 kMaxIterationCycles = 64;\n"
  "const s32 kMaxIterationCycles = 64;\ns32 FfccMaxIterationCycles = kMaxIterationCycles; // ffcc patch (sync interval)\nNtrSchedTap NtrSched; // ffcc patch (ntr::sched hooks)\n")
ffcc_patch(nds_src NDS.cpp "    u64 max = SysTimestamp + kMaxIterationCycles;\n"
  "    u64 max = SysTimestamp + FfccMaxIterationCycles; // ffcc patch (sync interval)\n")
# mic_fast: the runtime (runtime.cpp) samples PH's silent microphone natively once a frame and sets
# this; the ARM7 timer-3 IRQ (the SDK mic auto-sampler, 8 kHz) is then never raised. Option mic_fast.
ffcc_patch(nds_src NDS.cpp "void NDS::SetIRQ(u32 cpu, u32 irq)\n{\n"
  "bool FfccMicIrqOff = false; // ffcc patch (mic_fast)\n\nvoid NDS::SetIRQ(u32 cpu, u32 irq)\n{\n    if (FfccMicIrqOff && cpu == 1 && irq == IRQ_Timer3) return; // ffcc patch (mic_fast)\n")
ffcc_patch(nds_src NDS.cpp "    SchedListMask = 0;\n"
  "    SchedListMask = 0;\n    if (NtrSched.own_reset) NtrSched.own_reset(NtrSched.own_ctx); // ffcc patch (sched_native)\n")
ffcc_patch(nds_src NDS.cpp "u64 NDS::NextTarget()\n{\n    u64 minEvent = UINT64_MAX;\n"
  "u64 NDS::NextTarget()\n{\n    if (NtrSched.own_next_target) return NtrSched.own_next_target(NtrSched.own_ctx, SysTimestamp); // ffcc patch (sched_native)\n\n    u64 minEvent = UINT64_MAX;\n")
ffcc_patch(nds_src NDS.cpp "    if (minEvent < max + kIterationCycleMargin)\n        return minEvent;\n\n    return max;\n"
  "    u64 result = (minEvent < max + kIterationCycleMargin) ? minEvent : max; // ffcc patch (sched_compare)\n    if (NtrSched.target) NtrSched.target(NtrSched.ctx, SysTimestamp, result);\n    return result;\n")
ffcc_patch(nds_src NDS.cpp "void NDS::RunSystem(u64 timestamp)\n{\n    SysTimestamp = timestamp;\n\n    u32 mask = SchedListMask;\n"
  "void NDS::RunSystem(u64 timestamp)\n{\n    SysTimestamp = timestamp;\n\n    if (NtrSched.own_run_system) // ffcc patch (sched_native)\n    {\n        NtrSched.own_run_system(NtrSched.own_ctx, timestamp);\n        return;\n    }\n\n    if (NtrSched.pass_begin) NtrSched.pass_begin(NtrSched.ctx, timestamp, SchedListMask); // ffcc patch (sched_compare)\n\n    u32 mask = SchedListMask;\n")
ffcc_patch(nds_src NDS.cpp "                EventFunc func = evt.Funcs[evt.FuncID];\n                func(evt.That, evt.Param);\n            }\n        }\n\n        mask >>= 1;\n    }\n}\n\nu64 NDS::NextTargetSleep()"
  "                if (NtrSched.dispatch) NtrSched.dispatch(NtrSched.ctx, (u32)i, SysTimestamp, evt.Timestamp, evt.FuncID, evt.Param); // ffcc patch (sched_compare)\n\n                EventFunc func = evt.Funcs[evt.FuncID];\n                func(evt.That, evt.Param);\n            }\n        }\n\n        mask >>= 1;\n    }\n\n    if (NtrSched.pass_end) NtrSched.pass_end(NtrSched.ctx, SchedListMask); // ffcc patch (sched_compare)\n}\n\nu64 NDS::NextTargetSleep()")
# Asleep (lid closed): the same choice, or the RTC would re-arm in one list and be looked for in the other.
ffcc_patch(nds_src NDS.cpp "u64 NDS::NextTargetSleep()\n{\n    u64 minEvent = UINT64_MAX;\n"
  "u64 NDS::NextTargetSleep()\n{\n    if (NtrSched.own_next_target_sleep) return NtrSched.own_next_target_sleep(NtrSched.own_ctx); // ffcc patch (sched_native)\n\n    u64 minEvent = UINT64_MAX;\n")
ffcc_patch(nds_src NDS.cpp "    return minEvent;\n}\n\nvoid NDS::RunSystemSleep(u64 timestamp)\n{\n    u64 offset = timestamp - SysTimestamp;\n    SysTimestamp = timestamp;\n\n"
  "    if (NtrSched.sleep_target) NtrSched.sleep_target(NtrSched.ctx, minEvent); // ffcc patch (sched_compare)\n    return minEvent;\n}\n\nvoid NDS::RunSystemSleep(u64 timestamp)\n{\n    u64 offset = timestamp - SysTimestamp;\n    SysTimestamp = timestamp;\n\n    if (NtrSched.own_run_system_sleep) // ffcc patch (sched_native)\n    {\n        NtrSched.own_run_system_sleep(NtrSched.own_ctx, timestamp - offset, timestamp);\n        return;\n    }\n\n    if (NtrSched.sleep_pass_begin) NtrSched.sleep_pass_begin(NtrSched.ctx, timestamp - offset, timestamp, SchedListMask); // ffcc patch (sched_compare)\n\n")
ffcc_patch(nds_src NDS.cpp "                    SchedListMask &= ~(1<<i);\n\n                    EventFunc func = evt.Funcs[evt.FuncID];\n"
  "                    SchedListMask &= ~(1<<i);\n                    if (NtrSched.dispatch) NtrSched.dispatch(NtrSched.ctx, (u32)i, SysTimestamp, evt.Timestamp, evt.FuncID, evt.Param); // ffcc patch (sched_compare)\n\n                    EventFunc func = evt.Funcs[evt.FuncID];\n")
ffcc_patch(nds_src NDS.cpp "                SchedList[i].Timestamp += offset;\n            }\n        }\n\n        mask >>= 1;\n    }\n}\n"
  "                SchedList[i].Timestamp += offset;\n            }\n        }\n\n        mask >>= 1;\n    }\n\n    if (NtrSched.pass_end) NtrSched.pass_end(NtrSched.ctx, SchedListMask); // ffcc patch (sched_compare)\n}\n")
ffcc_patch(nds_src NDS.cpp "    }\n}\n\nvoid NDS::UnregisterEventFuncs(u32 id)\n"
  "    }\n    if (NtrSched.own_register_funcs) NtrSched.own_register_funcs(NtrSched.own_ctx, id, that, evt.Funcs.data(), (u32)funcs.size()); // ffcc patch (sched_native)\n}\n\nvoid NDS::UnregisterEventFuncs(u32 id)\n")
ffcc_patch(nds_src NDS.cpp "    for (int i = 0; i < MaxEventFunctions; i++)\n        evt.Funcs[i] = nullptr;\n}\n"
  "    for (int i = 0; i < MaxEventFunctions; i++)\n        evt.Funcs[i] = nullptr;\n    if (NtrSched.own_unregister_funcs) NtrSched.own_unregister_funcs(NtrSched.own_ctx, id); // ffcc patch (sched_native)\n}\n")
ffcc_patch(nds_src NDS.cpp "void NDS::ScheduleEvent(u32 id, bool periodic, s32 delay, u32 funcid, u32 param)\n{\n    if (SchedListMask & (1<<id))\n    {\n        Log(LogLevel::Debug, \"!! EVENT %d ALREADY SCHEDULED\\n\", id);\n"
  "void NDS::ScheduleEvent(u32 id, bool periodic, s32 delay, u32 funcid, u32 param)\n{\n    if (NtrSched.own_schedule) // ffcc patch (sched_native)\n    {\n        u64 deadline = 0;\n        u32 pull_cpu = 0;\n        if (NtrSched.own_schedule(NtrSched.own_ctx, id, periodic, delay, funcid, param,\n                                  CurCPU, ARM9Timestamp >> ARM9ClockShift, ARM7Timestamp,\n                                  &deadline, &pull_cpu))\n            Reschedule(deadline);\n        return;\n    }\n\n    if (SchedListMask & (1<<id))\n    {\n        if (NtrSched.schedule_dropped) NtrSched.schedule_dropped(NtrSched.ctx, id, periodic, delay, funcid, param, CurCPU, ARM9Timestamp >> ARM9ClockShift, ARM7Timestamp); // ffcc patch (sched_compare)\n        Log(LogLevel::Debug, \"!! EVENT %d ALREADY SCHEDULED\\n\", id);\n")
ffcc_patch(nds_src NDS.cpp "    SchedListMask |= (1<<id);\n\n    Reschedule(evt.Timestamp);\n"
  "    SchedListMask |= (1<<id);\n\n    if (NtrSched.schedule) NtrSched.schedule(NtrSched.ctx, id, periodic, delay, funcid, param, CurCPU, ARM9Timestamp >> ARM9ClockShift, ARM7Timestamp, evt.Timestamp); // ffcc patch (sched_compare)\n\n    Reschedule(evt.Timestamp);\n")
ffcc_patch(nds_src NDS.cpp "void NDS::CancelEvent(u32 id)\n{\n    SchedListMask &= ~(1<<id);\n}\n"
  "void NDS::CancelEvent(u32 id)\n{\n    if (NtrSched.own_cancel) // ffcc patch (sched_native)\n    {\n        NtrSched.own_cancel(NtrSched.own_ctx, id);\n        return;\n    }\n\n    SchedListMask &= ~(1<<id);\n    if (NtrSched.cancel) NtrSched.cancel(NtrSched.ctx, id); // ffcc patch (sched_compare)\n}\n")
ffcc_write_patched(nds_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDS.cpp)
# RTC.cpp / SPU.cpp: event batching (options rtc_batch, spu_batch). ~548 RTC + ~547 SPU events a frame each cut
# the ARM7 into another slice. Batching N ticks/samples per event runs the same code in the same order, at most
# N-1 ticks late; RTC ticks only batch while no RTC interrupt mode is on (StatusReg2 INT1/INT2 off).
# 1 = melonDS's behaviour.
file(READ ${MS}/RTC.cpp rtc_src)
string(REPLACE "\r\n" "\n" rtc_src "${rtc_src}")
ffcc_patch(rtc_src RTC.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\n\nint FfccRtcBatch = 1; // ffcc patch (rtc_batch)\n")
ffcc_patch(rtc_src RTC.cpp "    s32 sysclock = 33513982 + TimerError;\n    s32 delay = sysclock >> 15;\n    TimerError = sysclock & 0x7FFF;\n\n    NDS.ScheduleEvent(Event_RTC, !first, delay, 0, 0);\n"
  "    // ffcc patch (rtc_batch): N ticks per event while no RTC interrupt mode is on\n    const u32 ffcc_n = (FfccRtcBatch > 1 && !(State.StatusReg2 & 0x4F)) ? u32(FfccRtcBatch) : 1;\n    s32 delay = 0;\n    for (u32 ffcc_i = 0; ffcc_i < ffcc_n; ffcc_i++)\n    {\n        s32 sysclock = 33513982 + TimerError;\n        delay += sysclock >> 15;\n        TimerError = sysclock & 0x7FFF;\n    }\n\n    NDS.ScheduleEvent(Event_RTC, !first, delay, 0, ffcc_n);\n")
ffcc_patch(rtc_src RTC.cpp "void RTC::ClockTimer(u32 param)\n{\n    ClockCount++;\n"
  "void RTC::ClockTimer(u32 param)\n{\n    for (u32 ffcc_i = 1; ffcc_i < param; ffcc_i++) // ffcc patch (rtc_batch): the batch's earlier ticks\n    {\n        ClockCount++;\n        if (!(ClockCount & 0x7FFF)) CountSecond();\n        else if ((ClockCount & 0x7FFF) == 4) State.IRQFlag &= ~0x01;\n        ProcessIRQ(1);\n    }\n    ClockCount++;\n")
ffcc_write_patched(rtc_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/RTC.cpp)
file(READ ${MS}/SPU.cpp spu_src)
string(REPLACE "\r\n" "\n" spu_src "${spu_src}")
# SPU.cpp: host-only master and per-channel gain scaling (audio_gain.hpp) plus event batching (spu_batch).
# Guest mixer left/right (and SPU Capture) are never modified so guest state stays exact.
ffcc_patch(spu_src SPU.cpp "namespace melonDS\n{\n" "#include \"ntr/recorded_mix.hpp\" // ffcc patch (audio_gain)\n\nnamespace melonDS\n{\n")
# What the console records of its own mix, a second time with the volumes in it (ntr/recorded_mix.hpp).
foreach(side 0 1)
  if(side EQUAL 0)
    set(ffcc_heard ffcc_hleft)
  else()
    set(ffcc_heard ffcc_hright)
  endif()
  ffcc_patch(spu_src SPU.cpp "            Capture[${side}].Run(spucycles, val);\n"
    "            const s32 ffcc_at = Capture[${side}].Pos; // ffcc patch (audio_gain)\n            const u32 ffcc_was = Capture[${side}].Timer;\n            Capture[${side}].Run(spucycles, val);\n            if (ffcc_per_ch && !(Capture[${side}].Cnt & 0x08) && ((ffcc_was + spucycles) >> 16))\n                ntr::recorded_mix.record(${side}, Capture[${side}].DstAddr, Capture[${side}].Length >> 1, u32(ffcc_at) >> 1, val, ${ffcc_heard} >> 8);\n")
endforeach()
ffcc_patch(spu_src SPU.cpp "void SPU::Mix(u32 spucycles)\n{\n" [=[
int FfccSpuBatch = 1; // ffcc patch (spu_batch)
static bool FfccSpuInner = false;
bool FfccAudioPerChannel = false; // ffcc patch (audio_gain)
u32 FfccAudioMasterGainQ16 = 65536u;
u32 FfccAudioChannelGainQ16[16] = {
    65536u, 65536u, 65536u, 65536u, 65536u, 65536u, 65536u, 65536u,
    65536u, 65536u, 65536u, 65536u, 65536u, 65536u, 65536u, 65536u
};
u32 FfccAudioSilenced = 0; // (own music) channels left out of everything, one bit each; they run on
void* FfccAudioContext = nullptr;
void (*FfccAudioTickHook)(void*) = nullptr;
void (*FfccAudioKeyOnHook)(void*, int ch, u32 src_addr) = nullptr;
static inline s32 FfccScaleAudio(s32 sample, u32 gain_q16)
{
    return gain_q16 == 65536u ? sample : (s32)(((s64)sample * gain_q16) / 65536);
}

void SPU::Mix(u32 spucycles)
{
    if (FfccSpuBatch > 1 && !FfccSpuInner) // ffcc patch (spu_batch): N samples per event
    {
        FfccSpuInner = true;
        const int ffcc_n = FfccSpuBatch;
        for (int ffcc_i = 0; ffcc_i < ffcc_n; ffcc_i++) Mix(spucycles);
        FfccSpuInner = false;
        NDS.ScheduleEvent(Event_SPU, true, MixInterval * ffcc_n, 0, MixInterval >> 1);
        return;
    }
    if (FfccAudioTickHook) FfccAudioTickHook(FfccAudioContext); // ffcc patch (audio_gain)
]=])
ffcc_patch(spu_src SPU.cpp [=[
    if (Cnt & (1<<15))
    {
        s32 ch0 = Channels[0].DoRun(spucycles);
        s32 ch1 = Channels[1].DoRun(spucycles);
        s32 ch2 = Channels[2].DoRun(spucycles);
        s32 ch3 = Channels[3].DoRun(spucycles);

        // TODO: addition from capture registers
        Channels[0].PanOutput(ch0, left, right);
        Channels[2].PanOutput(ch2, left, right);

        if (!(Cnt & (1<<12))) Channels[1].PanOutput(ch1, left, right);
        if (!(Cnt & (1<<13))) Channels[3].PanOutput(ch3, left, right);

        for (int i = 4; i < 16; i++)
        {
            SPUChannel* chan = &Channels[i];

            s32 channel = chan->DoRun(spucycles);
            chan->PanOutput(channel, left, right);
        }
]=] [=[
    s32 ffcc_hleft = 0, ffcc_hright = 0; // ffcc patch (audio_gain)
    const bool ffcc_per_ch = ntr::recorded_mix.wanted(FfccAudioPerChannel);
    if (ffcc_per_ch && !FfccAudioPerChannel)
        for (u32& ffcc_gain : FfccAudioChannelGainQ16) ffcc_gain = 65536u;
    if (Cnt & (1<<15))
    {
        if (FfccAudioKeyOnHook)
            for (int ffcc_i = 0; ffcc_i < 16; ffcc_i++)
                if (Channels[ffcc_i].KeyOn) FfccAudioKeyOnHook(FfccAudioContext, ffcc_i, Channels[ffcc_i].SrcAddr);
        s32 ch0 = Channels[0].DoRun(spucycles);
        s32 ch1 = Channels[1].DoRun(spucycles);
        s32 ch2 = Channels[2].DoRun(spucycles);
        s32 ch3 = Channels[3].DoRun(spucycles);
        const u32 ffcc_silenced = FfccAudioSilenced;
        if (ffcc_silenced & 0xF)
        {
            if (ffcc_silenced & 1) ch0 = 0;
            if (ffcc_silenced & 2) ch1 = 0;
            if (ffcc_silenced & 4) ch2 = 0;
            if (ffcc_silenced & 8) ch3 = 0;
        }
        // A channel that plays what the console records has every sound in it; any other has its own volume.
        const auto ffcc_heard = [&](int side, s32 sample)
        {
            const SPUChannel& chan = Channels[1 + side * 2];
            const SPUCaptureUnit& rec = Capture[side];
            if (!ffcc_per_ch) return sample;
            if (!(rec.Cnt & 0x80) || (rec.Cnt & 0x08) || !(chan.Cnt & (1<<31)) || ((chan.Cnt >> 29) & 3) != 1 || chan.SrcAddr != rec.DstAddr)
                return FfccScaleAudio(sample, FfccAudioChannelGainQ16[1 + side * 2]);
            if (chan.Pos < 0) return sample;
            return sample + (ntr::recorded_mix.correction(side, chan.SrcAddr, u32(chan.Pos), chan.CurSample, (Cnt & (side ? 0x0C00 : 0x0300)) != 0) << chan.VolumeShift) * s32(chan.Volume);
        };
        s32 ffcc_ch1 = ffcc_heard(0, ch1);
        s32 ffcc_ch3 = ffcc_heard(1, ch3);

        // TODO: addition from capture registers
        Channels[0].PanOutput(ch0, left, right);
        Channels[2].PanOutput(ch2, left, right);
        if (ffcc_per_ch)
        {
            Channels[0].PanOutput(FfccScaleAudio(ch0, FfccAudioChannelGainQ16[0]), ffcc_hleft, ffcc_hright);
            Channels[2].PanOutput(FfccScaleAudio(ch2, FfccAudioChannelGainQ16[2]), ffcc_hleft, ffcc_hright);
        }

        if (!(Cnt & (1<<12)))
        {
            Channels[1].PanOutput(ch1, left, right);
            if (ffcc_per_ch) Channels[1].PanOutput(ffcc_ch1, ffcc_hleft, ffcc_hright);
        }
        if (!(Cnt & (1<<13)))
        {
            Channels[3].PanOutput(ch3, left, right);
            if (ffcc_per_ch) Channels[3].PanOutput(ffcc_ch3, ffcc_hleft, ffcc_hright);
        }

        for (int i = 4; i < 16; i++)
        {
            SPUChannel* chan = &Channels[i];

            s32 channel = chan->DoRun(spucycles);
            if (ffcc_silenced >> i & 1) continue;
            chan->PanOutput(channel, left, right);
            if (ffcc_per_ch) chan->PanOutput(FfccScaleAudio(channel, FfccAudioChannelGainQ16[i]), ffcc_hleft, ffcc_hright);
        }
]=])
ffcc_patch(spu_src SPU.cpp [=[
        switch (Cnt & 0x0300)
        {
        case 0x0000: // left mixer
            leftoutput = left;
            break;
        case 0x0100: // channel 1
            {
                s32 pan = 128 - Channels[1].Pan;
                leftoutput = ((s64)ch1 * pan) >> 10;
            }
            break;
        case 0x0200: // channel 3
            {
                s32 pan = 128 - Channels[3].Pan;
                leftoutput = ((s64)ch3 * pan) >> 10;
            }
            break;
        case 0x0300: // channel 1+3
            {
                s32 pan1 = 128 - Channels[1].Pan;
                s32 pan3 = 128 - Channels[3].Pan;
                leftoutput = (((s64)ch1 * pan1) >> 10) + (((s64)ch3 * pan3) >> 10);
            }
            break;
        }

        switch (Cnt & 0x0C00)
        {
        case 0x0000: // right mixer
            rightoutput = right;
            break;
        case 0x0400: // channel 1
            {
                s32 pan = Channels[1].Pan;
                rightoutput = ((s64)ch1 * pan) >> 10;
            }
            break;
        case 0x0800: // channel 3
            {
                s32 pan = Channels[3].Pan;
                rightoutput = ((s64)ch3 * pan) >> 10;
            }
            break;
        case 0x0C00: // channel 1+3
            {
                s32 pan1 = Channels[1].Pan;
                s32 pan3 = Channels[3].Pan;
                rightoutput = (((s64)ch1 * pan1) >> 10) + (((s64)ch3 * pan3) >> 10);
            }
            break;
        }
]=] [=[
        switch (Cnt & 0x0300)
        {
        case 0x0000: // left mixer
            leftoutput = ffcc_per_ch ? ffcc_hleft : left;
            break;
        case 0x0100: // channel 1
            {
                s32 pan = 128 - Channels[1].Pan;
                leftoutput = ((s64)ffcc_ch1 * pan) >> 10;
            }
            break;
        case 0x0200: // channel 3
            {
                s32 pan = 128 - Channels[3].Pan;
                leftoutput = ((s64)ffcc_ch3 * pan) >> 10;
            }
            break;
        case 0x0300: // channel 1+3
            {
                s32 pan1 = 128 - Channels[1].Pan;
                s32 pan3 = 128 - Channels[3].Pan;
                leftoutput = (((s64)ffcc_ch1 * pan1) >> 10) + (((s64)ffcc_ch3 * pan3) >> 10);
            }
            break;
        }

        switch (Cnt & 0x0C00)
        {
        case 0x0000: // right mixer
            rightoutput = ffcc_per_ch ? ffcc_hright : right;
            break;
        case 0x0400: // channel 1
            {
                s32 pan = Channels[1].Pan;
                rightoutput = ((s64)ffcc_ch1 * pan) >> 10;
            }
            break;
        case 0x0800: // channel 3
            {
                s32 pan = Channels[3].Pan;
                rightoutput = ((s64)ffcc_ch3 * pan) >> 10;
            }
            break;
        case 0x0C00: // channel 1+3
            {
                s32 pan1 = Channels[1].Pan;
                s32 pan3 = Channels[3].Pan;
                rightoutput = (((s64)ffcc_ch1 * pan1) >> 10) + (((s64)ffcc_ch3 * pan3) >> 10);
            }
            break;
        }
]=])
ffcc_patch(spu_src SPU.cpp "    leftoutput = ((s64)leftoutput * MasterVolume) >> 7;\n    rightoutput = ((s64)rightoutput * MasterVolume) >> 7;\n"
  "    if (FfccAudioMasterGainQ16 != 65536u) // ffcc patch (audio_gain)\n    {\n        leftoutput = FfccScaleAudio(leftoutput, FfccAudioMasterGainQ16);\n        rightoutput = FfccScaleAudio(rightoutput, FfccAudioMasterGainQ16);\n    }\n    leftoutput = ((s64)leftoutput * MasterVolume) >> 7;\n    rightoutput = ((s64)rightoutput * MasterVolume) >> 7;\n")
ffcc_patch(spu_src SPU.cpp "    NDS.ScheduleEvent(Event_SPU, true, MixInterval, 0, MixInterval >> 1);\n}\n"
  "    if (!FfccSpuInner) NDS.ScheduleEvent(Event_SPU, true, MixInterval, 0, MixInterval >> 1);\n}\n")
# Enhanced audio's tap (engine/runtime/src/remaster_tap.cpp): sees every register write before the SPU does, and the
# channels after each output sample. It changes nothing; with no tap set, both are one test of a null pointer.
ffcc_patch(spu_src SPU.cpp "int FfccSpuBatch = 1; // ffcc patch (spu_batch)\n"
  "struct FfccSpuTapHooks // ffcc patch (enhanced audio)\n{\n    void* ctx;\n    void (*write)(void* ctx, u32 addr, u32 val, u32 bytes);\n    void (*sample)(void* ctx, const SPUChannel* channels, u16 cnt, bool mute);\n};\nFfccSpuTapHooks FfccSpuTap = {};\nint FfccSpuBatch = 1; // ffcc patch (spu_batch)\n")
ffcc_patch(spu_src SPU.cpp "    BlipTimer += spucycles;\n"
  "    if (FfccSpuTap.sample) FfccSpuTap.sample(FfccSpuTap.ctx, Channels.data(), Cnt, Mute); // ffcc patch (enhanced audio)\n    BlipTimer += spucycles;\n")
ffcc_patch(spu_src SPU.cpp "void SPU::Write8(u32 addr, u8 val)\n{\n"
  "void SPU::Write8(u32 addr, u8 val)\n{\n    if (FfccSpuTap.write) FfccSpuTap.write(FfccSpuTap.ctx, addr, val, 1); // ffcc patch (enhanced audio)\n")
ffcc_patch(spu_src SPU.cpp "void SPU::Write16(u32 addr, u16 val)\n{\n"
  "void SPU::Write16(u32 addr, u16 val)\n{\n    if (FfccSpuTap.write) FfccSpuTap.write(FfccSpuTap.ctx, addr, val, 2); // ffcc patch (enhanced audio)\n")
ffcc_patch(spu_src SPU.cpp "void SPU::Write32(u32 addr, u32 val)\n{\n"
  "void SPU::Write32(u32 addr, u32 val)\n{\n    if (FfccSpuTap.write) FfccSpuTap.write(FfccSpuTap.ctx, addr, val, 4); // ffcc patch (enhanced audio)\n")
ffcc_write_patched(spu_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPU.cpp)
# SPI.cpp: instant transfers to the touchscreen controller (device 2: touch and the mic). PH runs the SDK's
# 8 kHz mic auto-sampler all game (~400 SPI bytes a frame, each a 128-cycle Event_SPITransfer the ARM7
# busy-polls). The device answers inside Write, so finishing the transfer there changes no data the ARM7
# reads. Option spi_instant.
# DSi_SPI_TSC.h / SPI.h / SPI.cpp: instant touchscreen/mic transfers and opt-in ntr::spi compare/native hooks.
file(READ ${MS}/DSi_SPI_TSC.h dsi_tsc_h_src)
string(REPLACE "\r\n" "\n" dsi_tsc_h_src "${dsi_tsc_h_src}")
ffcc_patch(dsi_tsc_h_src DSi_SPI_TSC.h "class DSi_TSC : public TSC\n{\npublic:\n"
  "class DSi_TSC : public TSC\n{\n    friend class SPIHost; // ffcc patch (ntr::spi hooks)\npublic:\n")
ffcc_write_patched(dsi_tsc_h_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/DSi_SPI_TSC.h)

file(READ ${MS}/SPI.h spi_h_src)
string(REPLACE "\r\n" "\n" spi_h_src "${spi_h_src}")
ffcc_patch(spi_h_src SPI.h "class SPIDevice\n{\npublic:\n"
  "class SPIDevice\n{\n    friend class SPIHost; // ffcc patch (ntr::spi hooks)\npublic:\n")
ffcc_patch(spi_h_src SPI.h "class FirmwareMem : public SPIDevice\n{\npublic:\n"
  "class FirmwareMem : public SPIDevice\n{\n    friend class SPIHost; // ffcc patch (ntr::spi hooks)\npublic:\n")
ffcc_patch(spi_h_src SPI.h "class PowerMan : public SPIDevice\n{\npublic:\n"
  "class PowerMan : public SPIDevice\n{\n    friend class SPIHost; // ffcc patch (ntr::spi hooks)\npublic:\n")
ffcc_patch(spi_h_src SPI.h "class TSC : public SPIDevice\n{\npublic:\n"
  "class TSC : public SPIDevice\n{\n    friend class SPIHost; // ffcc patch (ntr::spi hooks)\npublic:\n")
ffcc_patch(spi_h_src SPI.h "    u16 ReadCnt() const { return Cnt; }\n"
  "    u16 ReadCnt() const; // ffcc patch (ntr::spi hooks)\n")
ffcc_patch(spi_h_src SPI.h "    SPIDevice* Devices[3];\n};\n\n}\n"
  "    SPIDevice* Devices[3];\n\npublic:\n    void FillNtrState(struct NtrSpiState& out) const;\n    void NtrStoreNativeState(const struct NtrSpiFullState& in);\n    void NtrLoadNativeState(struct NtrSpiFullState& out) const;\n};\n\nstruct NtrSpiState\n{\n    u16 cnt;\n    u8 selected_dev;\n    bool busy;\n    bool enabled;\n    bool irq_enabled;\n    bool hold_cs;\n    u8 dev_data;\n    bool dev_hold;\n    u32 dev_data_pos;\n    u8 fw_cur_cmd;\n    u8 fw_status_reg;\n    u32 fw_addr;\n    u8 pm_index;\n    u8 pm_regs[8];\n    u8 pm_masks[8];\n    u8 tsc_control_byte;\n    u16 tsc_conv_result;\n    u16 tsc_touch_x;\n    u16 tsc_touch_y;\n    s16 tsc_mic_sample;\n};\n\nstruct NtrSpiFullState\n{\n    u16 cnt;\n    bool fw_hold;\n    u8 fw_cur_cmd;\n    u32 fw_data_pos;\n    u8 fw_data;\n    u8 fw_status_reg;\n    u32 fw_addr;\n    bool pm_hold;\n    u32 pm_data_pos;\n    u8 pm_index;\n    u8 pm_data;\n    u8 pm_regs[8];\n    u8 pm_masks[8];\n    bool tsc_hold;\n    u32 tsc_data_pos;\n    u8 tsc_data;\n    u8 tsc_control_byte;\n    u16 tsc_conv_result;\n    u8 tsc_mode;\n    u8 tsc_bank;\n    u8 tsc_index;\n    u8 tsc_bank3_regs[0x80];\n};\n\nstruct NtrSpiTap\n{\n    void* ctx = nullptr;\n    void (*read_cnt)(void* ctx, u16 val) = nullptr;\n    void (*write_cnt)(void* ctx, u16 val, const NtrSpiState* state) = nullptr;\n    void (*read_data)(void* ctx, u8 result, const NtrSpiState* state) = nullptr;\n    void (*write_data)(void* ctx, u8 val, bool started, u32 delay_cycles, u64 timestamp, const NtrSpiState* state) = nullptr;\n    void (*transfer_done)(void* ctx, u64 timestamp, bool irq_raised, const NtrSpiState* state) = nullptr;\n\n    bool native = false;\n    void (*native_write_cnt)(void* ctx, u16 val) = nullptr;\n    void (*native_write_data)(void* ctx, u8 val, u64 timestamp) = nullptr;\n    u8 (*native_read_data)(void* ctx) = nullptr;\n    void (*native_transfer_done)(void* ctx, u64 timestamp) = nullptr;\n    void (*native_reset)(void* ctx) = nullptr;\n\n    u64 melonds_write_cnt_calls = 0;\n    u64 melonds_write_data_calls = 0;\n    u64 melonds_read_data_calls = 0;\n    u64 melonds_transfer_done_calls = 0;\n};\nextern NtrSpiTap NtrSpi; // ffcc patch (ntr::spi hooks)\n\n}\n")
ffcc_write_patched(spi_h_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPI.h)

file(READ ${MS}/SPI.cpp spi_src)
string(REPLACE "\r\n" "\n" spi_src "${spi_src}")
ffcc_patch(spi_src SPI.cpp "    StatusReg = 0x00;\n}\n"
  "    StatusReg = 0x00;\n    Addr = 0; // ffcc patch (ntr::spi reset determinism)\n}\n")
ffcc_patch(spi_src SPI.cpp "                u16 sample = (u16)NDS.Mic.ReadSample();\n"
  "                s16 raw = NDS.Mic.ReadSample();\n                extern s16 NtrSpiLastMicSample;\n                NtrSpiLastMicSample = raw;\n                u16 sample = (u16)raw;\n")
ffcc_patch(spi_src SPI.cpp "void SPIHost::Reset()\n{\n    Cnt = 0;\n\n    for (int i = 0; i < SPIDevice_MAX; i++)\n    {\n        Devices[i]->Reset();\n    }\n}\n"
  "NtrSpiTap NtrSpi; // ffcc patch (ntr::spi hooks)\ns16 NtrSpiLastMicSample = 0;\n\nvoid SPIHost::Reset()\n{\n    Cnt = 0;\n\n    for (int i = 0; i < SPIDevice_MAX; i++)\n    {\n        Devices[i]->Reset();\n    }\n    if (NtrSpi.native && NtrSpi.native_reset) NtrSpi.native_reset(NtrSpi.ctx);\n}\n\nvoid SPIHost::FillNtrState(NtrSpiState& out) const\n{\n    out.cnt = Cnt;\n    out.selected_dev = (Cnt >> 8) & 0x3;\n    out.busy = (Cnt & (1 << 7)) != 0;\n    out.enabled = (Cnt & (1 << 15)) != 0;\n    out.irq_enabled = (Cnt & (1 << 14)) != 0;\n    out.hold_cs = (Cnt & (1 << 11)) != 0;\n    const int dev = out.selected_dev;\n    if (dev < SPIDevice_MAX)\n    {\n        out.dev_data = Devices[dev]->Data;\n        out.dev_hold = Devices[dev]->Hold;\n        out.dev_data_pos = Devices[dev]->DataPos;\n    }\n    else\n    {\n        out.dev_data = 0;\n        out.dev_hold = false;\n        out.dev_data_pos = 0;\n    }\n    const auto* fw = GetFirmwareMem();\n    out.fw_cur_cmd = fw->CurCmd;\n    out.fw_status_reg = fw->StatusReg;\n    out.fw_addr = fw->Addr;\n    const auto* pm = GetPowerMan();\n    out.pm_index = pm->Index;\n    memcpy(out.pm_regs, pm->Registers, 8);\n    memcpy(out.pm_masks, pm->RegMasks, 8);\n    const auto* tsc = GetTSC();\n    out.tsc_control_byte = tsc->ControlByte;\n    out.tsc_conv_result = tsc->ConvResult;\n    out.tsc_touch_x = tsc->TouchX;\n    out.tsc_touch_y = tsc->TouchY;\n    out.tsc_mic_sample = NtrSpiLastMicSample;\n}\n\nvoid SPIHost::NtrStoreNativeState(const NtrSpiFullState& in)\n{\n    Cnt = in.cnt;\n    auto* fw = GetFirmwareMem();\n    fw->Hold = in.fw_hold;\n    fw->CurCmd = in.fw_cur_cmd;\n    fw->DataPos = in.fw_data_pos;\n    fw->Data = in.fw_data;\n    fw->StatusReg = in.fw_status_reg;\n    fw->Addr = in.fw_addr;\n    auto* pm = GetPowerMan();\n    pm->Hold = in.pm_hold;\n    pm->DataPos = in.pm_data_pos;\n    pm->Index = in.pm_index;\n    pm->Data = in.pm_data;\n    memcpy(pm->Registers, in.pm_regs, 8);\n    memcpy(pm->RegMasks, in.pm_masks, 8);\n    auto* tsc = GetTSC();\n    tsc->Hold = in.tsc_hold;\n    tsc->DataPos = in.tsc_data_pos;\n    tsc->Data = in.tsc_data;\n    tsc->ControlByte = in.tsc_control_byte;\n    tsc->ConvResult = in.tsc_conv_result;\n    if (NDS.ConsoleType != 0)\n    {\n        auto* dtsc = static_cast<DSi_TSC*>(tsc);\n        dtsc->TSCMode = in.tsc_mode;\n        dtsc->Bank = in.tsc_bank;\n        dtsc->Index = in.tsc_index;\n        memcpy(dtsc->Bank3Regs, in.tsc_bank3_regs, sizeof(dtsc->Bank3Regs));\n    }\n}\n\nvoid SPIHost::NtrLoadNativeState(NtrSpiFullState& out) const\n{\n    out.cnt = Cnt;\n    const auto* fw = GetFirmwareMem();\n    out.fw_hold = fw->Hold;\n    out.fw_cur_cmd = fw->CurCmd;\n    out.fw_data_pos = fw->DataPos;\n    out.fw_data = fw->Data;\n    out.fw_status_reg = fw->StatusReg;\n    out.fw_addr = fw->Addr;\n    const auto* pm = GetPowerMan();\n    out.pm_hold = pm->Hold;\n    out.pm_data_pos = pm->DataPos;\n    out.pm_index = pm->Index;\n    out.pm_data = pm->Data;\n    memcpy(out.pm_regs, pm->Registers, 8);\n    memcpy(out.pm_masks, pm->RegMasks, 8);\n    const auto* tsc = GetTSC();\n    out.tsc_hold = tsc->Hold;\n    out.tsc_data_pos = tsc->DataPos;\n    out.tsc_data = tsc->Data;\n    out.tsc_control_byte = tsc->ControlByte;\n    out.tsc_conv_result = tsc->ConvResult;\n    if (NDS.ConsoleType != 0)\n    {\n        const auto* dtsc = static_cast<const DSi_TSC*>(tsc);\n        out.tsc_mode = dtsc->TSCMode;\n        out.tsc_bank = dtsc->Bank;\n        out.tsc_index = dtsc->Index;\n        memcpy(out.tsc_bank3_regs, dtsc->Bank3Regs, sizeof(out.tsc_bank3_regs));\n    }\n    else\n    {\n        out.tsc_mode = 0;\n        out.tsc_bank = 0;\n        out.tsc_index = 0;\n        memset(out.tsc_bank3_regs, 0, sizeof(out.tsc_bank3_regs));\n    }\n}\n\nu16 SPIHost::ReadCnt() const\n{\n    if (NtrSpi.read_cnt) NtrSpi.read_cnt(NtrSpi.ctx, Cnt);\n    return Cnt;\n}\n")
ffcc_patch(spi_src SPI.cpp "void SPIHost::WriteCnt(u16 val)\n{\n"
  "void SPIHost::WriteCnt(u16 val)\n{\n    if (NtrSpi.native && NtrSpi.native_write_cnt)\n    {\n        NtrSpi.native_write_cnt(NtrSpi.ctx, val);\n        return;\n    }\n    NtrSpi.melonds_write_cnt_calls++;\n")
ffcc_patch(spi_src SPI.cpp "    if (Cnt & (1<<7)) Log(LogLevel::Warn, \"!! CHANGING SPICNT DURING TRANSFER: %04X\\n\", val);\n}\n"
  "    if (Cnt & (1<<7)) Log(LogLevel::Warn, \"!! CHANGING SPICNT DURING TRANSFER: %04X\\n\", val);\n    if (NtrSpi.write_cnt)\n    {\n        NtrSpiState s;\n        FillNtrState(s);\n        NtrSpi.write_cnt(NtrSpi.ctx, val, &s);\n    }\n}\n")
ffcc_patch(spi_src SPI.cpp "void SPIHost::TransferDone(u32 param)\n{\n    Cnt &= ~(1<<7);\n\n    if (Cnt & (1<<14))\n        NDS.SetIRQ(1, IRQ_SPI);\n}\n"
  "void SPIHost::TransferDone(u32 param)\n{\n    if (NtrSpi.native && NtrSpi.native_transfer_done)\n    {\n        NtrSpi.native_transfer_done(NtrSpi.ctx, NDS.ARM7Timestamp);\n        return;\n    }\n    NtrSpi.melonds_transfer_done_calls++;\n\n    Cnt &= ~(1<<7);\n\n    bool irq = (Cnt & (1<<14)) != 0;\n    if (irq)\n        NDS.SetIRQ(1, IRQ_SPI);\n\n    if (NtrSpi.transfer_done)\n    {\n        NtrSpiState s;\n        FillNtrState(s);\n        NtrSpi.transfer_done(NtrSpi.ctx, NDS.ARM7Timestamp, irq, &s);\n    }\n}\n")
ffcc_patch(spi_src SPI.cpp "u8 SPIHost::ReadData() const\n{\n"
  "u8 SPIHost::ReadData() const\n{\n    if (NtrSpi.native && NtrSpi.native_read_data)\n    {\n        return NtrSpi.native_read_data(NtrSpi.ctx);\n    }\n    NtrSpi.melonds_read_data_calls++;\n")
ffcc_patch(spi_src SPI.cpp "    if (!(Cnt & (1<<15))) return 0;\n    if (Cnt & (1<<7)) return 0; // checkme\n\n    int dev = (Cnt >> 8) & 0x3;\n    if (dev < SPIDevice_MAX)\n    {\n        return Devices[dev]->Read();\n    }\n\n    return 0;\n}\n"
  "    u8 res = 0;\n    if ((Cnt & (1<<15)) && !(Cnt & (1<<7)))\n    {\n        int dev = (Cnt >> 8) & 0x3;\n        if (dev < SPIDevice_MAX)\n            res = Devices[dev]->Read();\n    }\n    if (NtrSpi.read_data)\n    {\n        NtrSpiState s;\n        FillNtrState(s);\n        NtrSpi.read_data(NtrSpi.ctx, res, &s);\n    }\n    return res;\n}\n")
ffcc_patch(spi_src SPI.cpp "void SPIHost::WriteData(u8 val)\n{\n    if (!(Cnt & (1<<15))) return;\n    if (Cnt & (1<<7)) return;\n"
  "bool FfccSpiInstant = false; // ffcc patch (spi_instant)\n\nvoid SPIHost::WriteData(u8 val)\n{\n    if (NtrSpi.native && NtrSpi.native_write_data)\n    {\n        NtrSpi.native_write_data(NtrSpi.ctx, val, NDS.ARM7Timestamp);\n        return;\n    }\n    NtrSpi.melonds_write_data_calls++;\n\n    if (!(Cnt & (1<<15)) || (Cnt & (1<<7)))\n    {\n        if (NtrSpi.write_data)\n        {\n            NtrSpiState s;\n            FillNtrState(s);\n            NtrSpi.write_data(NtrSpi.ctx, val, false, 0, NDS.ARM7Timestamp, &s);\n        }\n        return;\n    }\n")
ffcc_patch(spi_src SPI.cpp "    // SPI transfers one bit per cycle -> 8 cycles per byte\n    u32 delay = 8 * (8 << (Cnt & 0x3));\n    NDS.ScheduleEvent(Event_SPITransfer, false, delay, 0, 0);\n"
  "    if (FfccSpiInstant && dev == SPIDevice_TSC) // ffcc patch (spi_instant): done at once\n    {\n        if (NtrSpi.write_data)\n        {\n            NtrSpiState s;\n            FillNtrState(s);\n            NtrSpi.write_data(NtrSpi.ctx, val, true, 0, NDS.ARM7Timestamp, &s);\n        }\n        TransferDone(0);\n        return;\n    }\n\n    // SPI transfers one bit per cycle -> 8 cycles per byte\n    u32 delay = 8 * (8 << (Cnt & 0x3));\n    if (NtrSpi.write_data)\n    {\n        NtrSpiState s;\n        FillNtrState(s);\n        NtrSpi.write_data(NtrSpi.ctx, val, true, delay, NDS.ARM7Timestamp, &s);\n    }\n    NDS.ScheduleEvent(Event_SPITransfer, false, delay, 0, 0);\n")
ffcc_write_patched(spi_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPI.cpp)

# The compute renderer, also on the phone (ph patch): OpenGL ES 3.2 shaders in GPU3D_Compute.cpp, and its shader header
# made GLSL ES by gles_compute_fixes.cmake (written beside it, so its #include "GPU3D_Compute_shaders.h" finds that).
# tools/check_gles_compute.py checks them.
file(READ ${MS}/GPU3D_Compute.cpp gpu3d_compute_src)
string(REPLACE "\r\n" "\n" gpu3d_compute_src "${gpu3d_compute_src}")
# The compute renderer's programs go with it (melonDS deletes them only when its settings change; see GPU3D_OpenGL.cpp above).
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "ComputeRenderer3D::~ComputeRenderer3D()\n{\n    Texcache.Reset();\n"
  "ComputeRenderer3D::~ComputeRenderer3D()\n{\n    DeleteShaders(); // ph patch\n    Texcache.Reset();\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "namespace melonDS\n{\n\nComputeRenderer3D::ComputeRenderer3D"
  "namespace melonDS\n{\n\nextern int FfccWideExtra; // ph patch\nint FfccComputeOutputWidth = 0; // ph patch: padded width in DS pixels for the 2D compositor's texture coordinates\n\nComputeRenderer3D::ComputeRenderer3D")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    shaderSource += \"#version 430 core\\n\";\n"
  "#ifdef __ANDROID__\n    // ph patch: OpenGL ES 3.2 on the phone (its shaders made GLSL ES by third_party/gles_compute_fixes.cmake).\n    // Every sampler and image type needs a precision.\n    shaderSource += \"#version 320 es\\n\"\n                    \"precision highp float;\\nprecision highp int;\\nprecision highp usampler2D;\\n\"\n                    \"precision highp usampler2DArray;\\nprecision highp sampler2DArray;\\n\"\n                    \"precision highp uimageBuffer;\\nprecision highp image2D;\\n\";\n#else\n    shaderSource += \"#version 430 core\\n\";\n#endif\n")
# (The final pass writes the 3D picture as an image; the 2D compositor then samples it as a texture, which needs the
# texture-fetch barrier too. Desktop drivers forgive its absence; a phone GPU's deferred work need not.)
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);\n"
  "    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT); // ph patch\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    ScaleFactor = scale;\n    ScreenWidth = 256 * ScaleFactor;\n    ScreenHeight = 192 * ScaleFactor;\n"
  "    ScaleFactor = scale;\n    ScreenWidth = (256 + 2 * FfccWideExtra) * ScaleFactor; // ph patch: keep the compute target aligned with the widened 3D viewport\n    ScreenHeight = 192 * ScaleFactor;\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    CoarseTileW = CoarseTileCountX * TileSize;\n    CoarseTileH = CoarseTileCountY * TileSize;\n"
  "    CoarseTileW = CoarseTileCountX * TileSize;\n    CoarseTileH = CoarseTileCountY * TileSize;\n    ScreenWidth = ((ScreenWidth + CoarseTileW - 1) / CoarseTileW) * CoarseTileW; // ph patch: pad the hidden edge for whole compute tiles\n    FfccComputeOutputWidth = ScreenWidth / ScaleFactor; // ph patch\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glDispatchCompute(TilesPerLine*TileLines/ClearCoarseBinMaskLocalSize, 1, 1);\n"
  "    glDispatchCompute((TilesPerLine*TileLines + ClearCoarseBinMaskLocalSize - 1)/ClearCoarseBinMaskLocalSize, 1, 1); // ph patch: clear the padded tile range\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    if (ylen == 0)\n    {\n        span->Increment = 0;\n    }\n    else if (ylen == xlen)\n"
  "    if (ylen <= 0) // ph patch: guard against inverted sub-pixel spans\n    {\n        span->Increment = 0;\n    }\n    else if (ylen == xlen)\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    u32 numVariants = 0, prevVariant, prevTexLayer;\n    Variant variants[MaxVariants];\n    u32 capLastVariant[16] = {0};\n\n    bool enableTextureMaps = GPU3D.RenderDispCnt & (1<<0);\n\n    for (int i = 0; i < GPU3D.RenderNumPolygons; i++)\n    {\n        Polygon* polygon = GPU3D.RenderPolygonRAM[i];\n\n        u32 nverts = polygon->NumVertices;\n        u32 vtop = polygon->VTop, vbot = polygon->VBottom;\n\n        u32 curVL = vtop, curVR = vtop;\n        u32 nextVL, nextVR;\n\n        RenderPolygons[i].FirstXSpan = numSetupIndices;\n        RenderPolygons[i].Attr = polygon->Attr;\n\n        bool foundVariant = false;\n        if (i > 0)\n        {\n            // if the whole texture attribute matches\n            // the texture layer will also match\n            Polygon* prevPolygon = GPU3D.RenderPolygonRAM[i - 1];\n"
  "    u32 numVariants = 0, prevVariant = 0, prevTexLayer = 0;\n    bool hasPrevVariant = false;\n    Polygon* prevVariantPoly = nullptr;\n    Variant variants[MaxVariants];\n    u32 capLastVariant[16] = {0};\n\n    bool enableTextureMaps = GPU3D.RenderDispCnt & (1<<0);\n\n    for (int i = 0; i < GPU3D.RenderNumPolygons; i++)\n    {\n        Polygon* polygon = GPU3D.RenderPolygonRAM[i];\n\n        u32 nverts = polygon->NumVertices;\n        if (polygon->Degenerate || nverts < 3) // ph patch: skip degenerate/w==0 polygons as Soft and OpenGL renderers do\n        {\n            RenderPolygons[i].FirstXSpan = numSetupIndices;\n            RenderPolygons[i].Attr = polygon->Attr;\n            RenderPolygons[i].Variant = 0;\n            RenderPolygons[i].TextureLayer = 0.0f;\n            RenderPolygons[i].YTop = ScreenHeight;\n            RenderPolygons[i].YBot = 0;\n            RenderPolygons[i].XMin = ScreenWidth;\n            RenderPolygons[i].XMax = 0;\n            RenderPolygons[i].XMinY = ScreenHeight;\n            RenderPolygons[i].XMaxY = 0;\n            continue;\n        }\n\n        u32 vtop = 0, vbot = 0;\n        u32 curVL = 0, curVR = 0;\n        u32 nextVL = 0, nextVR = 0;\n\n        RenderPolygons[i].FirstXSpan = numSetupIndices;\n        RenderPolygons[i].Attr = polygon->Attr;\n\n        bool foundVariant = false;\n        if (hasPrevVariant)\n        {\n            // if the whole texture attribute matches\n            // the texture layer will also match\n            Polygon* prevPolygon = prevVariantPoly;\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "        RenderPolygons[i].Variant = prevVariant;\n        RenderPolygons[i].TextureLayer = (float)prevTexLayer;\n\n        if (polygon->FacingView)\n        {\n            nextVL = curVL + 1;\n            if (nextVL >= nverts) nextVL = 0;\n            nextVR = curVR - 1;\n            if ((s32)nextVR < 0) nextVR = nverts - 1;\n        }\n        else\n        {\n            nextVL = curVL - 1;\n            if ((s32)nextVL < 0) nextVL = nverts - 1;\n            nextVR = curVR + 1;\n            if (nextVR >= nverts) nextVR = 0;\n        }\n\n        s32 scaledPositions[10][2];\n        s32 ytop = ScreenHeight, ybot = 0;\n        for (int i = 0; i < polygon->NumVertices; i++)\n        {\n            if (HiresCoordinates)\n            {\n                scaledPositions[i][0] = (polygon->Vertices[i]->HiresPosition[0] * ScaleFactor) >> 4;\n                scaledPositions[i][1] = (polygon->Vertices[i]->HiresPosition[1] * ScaleFactor) >> 4;\n            }\n            else\n            {\n                scaledPositions[i][0] = polygon->Vertices[i]->FinalPosition[0] * ScaleFactor;\n                scaledPositions[i][1] = polygon->Vertices[i]->FinalPosition[1] * ScaleFactor;\n            }\n            ytop = std::min(scaledPositions[i][1], ytop);\n            ybot = std::max(scaledPositions[i][1], ybot);\n        }\n        RenderPolygons[i].YTop = ytop;\n        RenderPolygons[i].YBot = ybot;\n        RenderPolygons[i].XMin = ScreenWidth;\n        RenderPolygons[i].XMax = 0;\n\n        if (ybot == ytop)\n        {\n            vtop = 0; vbot = 0;\n\n            RenderPolygons[i].YBot++;\n\n            int j = 1;\n            if (scaledPositions[j][0] < scaledPositions[vtop][0]) vtop = j;\n            if (scaledPositions[j][0] > scaledPositions[vbot][0]) vbot = j;\n\n            j = nverts - 1;\n            if (scaledPositions[j][0] < scaledPositions[vtop][0]) vtop = j;\n            if (scaledPositions[j][0] > scaledPositions[vbot][0]) vbot = j;\n"
  "        RenderPolygons[i].Variant = prevVariant;\n        RenderPolygons[i].TextureLayer = (float)prevTexLayer;\n        hasPrevVariant = true;\n        prevVariantPoly = polygon;\n\n        // ph patch: compute vtop/vbot from scaledPositions (HiresCoordinates can reorder vertices tied in 1x FinalPosition)\n        s32 scaledPositions[10][2];\n        s32 ytop = ScreenHeight, ybot = 0, xtop = ScreenWidth, xbot = 0;\n        for (u32 k = 0; k < nverts; k++)\n        {\n            if (HiresCoordinates)\n            {\n                scaledPositions[k][0] = (polygon->Vertices[k]->HiresPosition[0] * ScaleFactor) >> 4;\n                scaledPositions[k][1] = (polygon->Vertices[k]->HiresPosition[1] * ScaleFactor) >> 4;\n            }\n            else\n            {\n                scaledPositions[k][0] = polygon->Vertices[k]->FinalPosition[0] * ScaleFactor;\n                scaledPositions[k][1] = polygon->Vertices[k]->FinalPosition[1] * ScaleFactor;\n            }\n            if (k == 0 || scaledPositions[k][1] < ytop)\n            {\n                xtop = scaledPositions[k][0];\n                ytop = scaledPositions[k][1];\n                vtop = k;\n            }\n            if (k == 0 || scaledPositions[k][1] > ybot ||\n                (scaledPositions[k][1] == ybot && scaledPositions[k][0] > xbot))\n            {\n                xbot = scaledPositions[k][0];\n                ybot = scaledPositions[k][1];\n                vbot = k;\n            }\n        }\n        curVL = vtop; curVR = vtop;\n        if (polygon->FacingView)\n        {\n            nextVL = curVL + 1;\n            if (nextVL >= nverts) nextVL = 0;\n            nextVR = curVR - 1;\n            if ((s32)nextVR < 0) nextVR = nverts - 1;\n        }\n        else\n        {\n            nextVL = curVL - 1;\n            if ((s32)nextVL < 0) nextVL = nverts - 1;\n            nextVR = curVR + 1;\n            if (nextVR >= nverts) nextVR = 0;\n        }\n        RenderPolygons[i].YTop = ytop;\n        RenderPolygons[i].YBot = ybot;\n        RenderPolygons[i].XMin = ScreenWidth;\n        RenderPolygons[i].XMax = 0;\n\n        if (ytop >= ScreenHeight || ybot < 0)\n        {\n            RenderPolygons[i].YTop = ScreenHeight;\n            RenderPolygons[i].YBot = 0;\n            continue;\n        }\n\n        if (ybot == ytop)\n        {\n            vtop = 0; vbot = 0;\n\n            RenderPolygons[i].YBot++;\n\n            for (u32 j = 1; j < nverts; j++)\n            {\n                if (scaledPositions[j][0] < scaledPositions[vtop][0]) vtop = j;\n                if (scaledPositions[j][0] > scaledPositions[vbot][0]) vbot = j;\n            }\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "            for (u32 y = ytop; y < ybot; y++)\n            {\n                if (y >= scaledPositions[nextVL][1] && curVL != polygon->VBottom)\n                {\n                    while (y >= scaledPositions[nextVL][1] && curVL != polygon->VBottom)\n"
  "            for (u32 y = ytop; y < ybot; y++)\n            {\n                if (y >= scaledPositions[nextVL][1] && curVL != vbot)\n                {\n                    while (y >= scaledPositions[nextVL][1] && curVL != vbot)\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "                if (y >= scaledPositions[nextVR][1] && curVR != polygon->VBottom)\n                {\n                    while (y >= scaledPositions[nextVR][1] && curVR != polygon->VBottom)\n"
  "                if (y >= scaledPositions[nextVR][1] && curVR != vbot)\n                {\n                    while (y >= scaledPositions[nextVR][1] && curVR != vbot)\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "            GLuint prevShader = 0;\n            s32 prevTexture = 0, prevSampler = 0;\n            for (int i = 0; i < numVariants; i++)\n            {\n                GLuint shader = 0;\n                if (variants[i].Texture == 0)\n                {\n                    shader = shadersNoTexture[variants[i].BlendMode];\n                }\n                else\n                {\n                    shader = shadersUseTexture[variants[i].BlendMode];\n\n                    GLuint texunit = 0;\n                    bool unitchange = false;\n                    if (variants[i].Texture != prevTexture)\n                    {\n                        bool iscap = (variants[i].Texture == (GLuint)-1 || variants[i].Texture == (GLuint)-2);\n                        bool previscap = (prevTexture == (GLuint)-1 || prevTexture == (GLuint)-2);\n                        if (iscap)\n                        {\n                            unitchange = true;\n                            if (variants[i].Texture == (GLuint)-1)\n                                texunit = 1;\n                            else\n                                texunit = 2;\n                        }\n                        else if (previscap)\n                            unitchange = true;\n\n                        if (texunit == 0)\n                            glBindTexture(GL_TEXTURE_2D_ARRAY, variants[i].Texture);\n                        prevTexture = variants[i].Texture;\n                    }\n                    if ((variants[i].Sampler != prevSampler) || unitchange)\n                    {\n                        glBindSampler(texunit, variants[i].Sampler);\n                        prevSampler = variants[i].Sampler;\n                    }\n                }\n"
  "            GLuint prevShader = 0;\n            GLuint prevTexture = 0;\n            GLuint prevSamplers[3] = {0, 0, 0};\n            for (int i = 0; i < numVariants; i++)\n            {\n                GLuint shader = 0;\n                if (variants[i].Texture == 0)\n                {\n                    shader = shadersNoTexture[variants[i].BlendMode];\n                }\n                else\n                {\n                    shader = shadersUseTexture[variants[i].BlendMode];\n\n                    // ph patch: track sampler per texture unit and compute texunit unconditionally for repeated capture variants\n                    GLuint texunit = (variants[i].Texture == (GLuint)-1) ? 1 : (variants[i].Texture == (GLuint)-2) ? 2 : 0;\n                    if (variants[i].Texture != prevTexture)\n                    {\n                        if (texunit == 0)\n                            glBindTexture(GL_TEXTURE_2D_ARRAY, variants[i].Texture);\n                        prevTexture = variants[i].Texture;\n                    }\n                    if (variants[i].Sampler != prevSamplers[texunit])\n                    {\n                        glBindSampler(texunit, variants[i].Sampler);\n                        prevSamplers[texunit] = variants[i].Sampler;\n                    }\n                }\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glBindSampler(0, 0);\n    glBindSampler(1, 0);\n"
  "    glBindSampler(0, 0);\n    glBindSampler(1, 0);\n    glBindSampler(2, 0); // ph patch\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glBindSampler(2, 0);\n\n    /*u64 starttime"
  "    glBindSampler(2, 0);\n    if (FfccPost3DHook) FfccPost3DHook(FfccPost3DContext, Framebuffer, 0, ScreenWidth, ScreenHeight, ScaleFactor); // ffcc patch\n\n    /*u64 starttime")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "void ComputeRenderer3D::RenderFrame()\n{\n"
  "extern bool FfccSeamSkip3D; // ffcc patch\nextern void (*FfccPost3DHook)(void*, unsigned, unsigned, int, int, int); // ffcc patch\nextern void* FfccPost3DContext; // ffcc patch\nvoid ComputeRenderer3D::RenderFrame()\n{\n    if (FfccSeamSkip3D) return; // ffcc patch: the seam camera (GPU.cpp)\n")
ffcc_write_patched(gpu3d_compute_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Compute.cpp)
file(READ ${MS}/GPU3D_Compute_shaders.h gpu3d_compute_sh)
string(REPLACE "\r\n" "\n" gpu3d_compute_sh "${gpu3d_compute_sh}")
ffcc_patch(gpu3d_compute_sh GPU3D_Compute_shaders.h "const std::string ClearCoarseBinMask =\n    BinningBuffer + R\"(\nlayout (local_size_x = ClearCoarseBinMaskLocalSize) in;\n\nvoid main()\n{\n    BinningMaskAndOffset[BinningCoarseMaskStart + gl_GlobalInvocationID.x*CoarseBinStride+0]"
  "const std::string ClearCoarseBinMask =\n    BinningBuffer + R\"(\nlayout (local_size_x = ClearCoarseBinMaskLocalSize) in;\n\nvoid main()\n{\n    if (gl_GlobalInvocationID.x >= uint(TilesPerLine*TileLines)) return; // ph patch: rounded dispatch\n    BinningMaskAndOffset[BinningCoarseMaskStart + gl_GlobalInvocationID.x*CoarseBinStride+0]")
include(${CMAKE_CURRENT_SOURCE_DIR}/gles_compute_fixes.cmake)  # (the GLSL ES fixes, for the phone)
ffcc_write_patched(gpu3d_compute_sh ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Compute_shaders.h)

# GPU.cpp: the constructor's SetRenderer() syncs VRAM captures for the *old* renderer before any is set, and
# VRAMCaptureBlockFlags is not cleared until Reset(). Leftover heap bytes in it made that call go through a null Rend:
# SIGSEGV at start on some launches (seen in PH on the LG V30, tombstone 2026-11-03). No renderer = nothing to sync.
file(READ ${MS}/GPU.cpp gpu_src)
string(REPLACE "\r\n" "\n" gpu_src "${gpu_src}")
# GPU.cpp, GPU_OpenGL.cpp: a state written leaves the renderer as it is. melonDS starts the GL renderer over after a
# state is loaded or saved; saving comes in the middle of a frame, whose lines drawn so far were lost (a white band).
ffcc_patch(gpu_src GPU.cpp "    Rend->PreSavestate();\n\n    if (file->Saving)\n    {\n        SyncAllVRAMCaptures();\n    }\n"
  "    Rend->PreSavestate();\n\n    FfccStateSaving = file->Saving; // ffcc patch\n    decltype(VRAMCaptureBlockFlags) ffcckept;\n    memcpy(ffcckept, VRAMCaptureBlockFlags, sizeof(ffcckept));\n    if (file->Saving)\n    {\n        SyncAllVRAMCaptures();\n    }\n")
ffcc_patch(gpu_src GPU.cpp "    Rend->PostSavestate();\n}\n"
  "    if (file->Saving) memcpy(VRAMCaptureBlockFlags, ffcckept, sizeof(ffcckept)); // ffcc patch\n    Rend->PostSavestate();\n}\n")
ffcc_patch(gpu_src GPU.cpp "void GPU::DoSavestate(Savestate* file) noexcept\n"
  "bool FfccStateSaving = false; // ffcc patch\n\nvoid GPU::DoSavestate(Savestate* file) noexcept\n")
ffcc_patch(gpu_src GPU.cpp "void GPU::SyncAllVRAMCaptures()\n{\n"
  "void GPU::SyncAllVRAMCaptures()\n{\n    if (!Rend) return; // ffcc patch: called from the constructor before a renderer exists\n")
# The frame timing log (frontend/src/perf_log.hpp): the CPU time melonDS spends in its renderers (3D and 2D) each
# frame, measured only while FfccRenderTiming is set (the Performance log); the runtime hands it on (Frame::render_ms).
ffcc_patch(gpu_src GPU.cpp "#include <string.h>\n" "#include <string.h>\n#include <chrono> // ffcc patch\n")
ffcc_patch(gpu_src GPU.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\nextern int FfccIris[2], FfccIrisShown[2]; // ph patch\nlong long FfccRenderNs = 0; // ffcc patch: renderer CPU time (ns) since the runtime last took it\nint FfccRenderTiming = 0;\nstruct FfccRenderTimer\n{\n    long long t0 = FfccRenderTiming ? (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() : 0;\n    ~FfccRenderTimer() { if (t0) FfccRenderNs += (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() - t0; }\n};\n")
ffcc_patch(gpu_src GPU.cpp "            Rend->DrawScanline(line);\n" "            { FfccRenderTimer ffcc_t; Rend->DrawScanline(line); }\n")
ffcc_patch(gpu_src GPU.cpp "            Rend->DrawSprites(line+1);\n" "            { FfccRenderTimer ffcc_t; Rend->DrawSprites(line+1); }\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->Start3DRendering();\n" "        { FfccRenderTimer ffcc_t; Rend->Start3DRendering(); }\n        FfccIrisShown[0] = FfccIris[0]; FfccIrisShown[1] = FfccIris[1]; // ph patch\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->DrawSprites(0);\n" "        { FfccRenderTimer ffcc_t; Rend->DrawSprites(0); }\n")
ffcc_patch(gpu_src GPU.cpp "    Rend->SwapBuffers();\n" "    { FfccRenderTimer ffcc_t; Rend->SwapBuffers(); }\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->Finish3DRendering();\n" "        { FfccRenderTimer ffcc_t; Rend->Finish3DRendering(); }\n")
# The seam camera (runtime/include/ntr/seam_camera.h): only the chosen screen's 3D is drawn, the other screen's renders
# are skipped (his g_3d_skip_parity), so engine A's 3D keeps the one view whichever screen engine A is on. The GL and
# Compute renderers leave their last picture when told to skip (FfccSeamSkip3D); the software one, whose render thread
# must be started for each frame it waits on, always renders (the Single layout has no layer renders there and does not
# ask for the seam camera).
ffcc_patch(gpu_src GPU.cpp "        { FfccRenderTimer ffcc_t; Rend->Start3DRendering(); }\n"
  "        static FfccSeamSkip ffcc_seam_st = {0, -1, 0}; // ffcc patch: the seam camera\n        int ffcc_screen = -1;\n        if (ffcc_seam_k >= 0 || ffcc_union_probe) ffcc_screen = ffcc_seam_screen(&ffcc_seam_st, ScreenSwap ? 1 : 0, ffcc_seam_drawn_swap);\n        else ffcc_seam_reset(&ffcc_seam_st);\n        FfccSeamSkip3D = ffcc_seam_k >= 0 && ffcc_screen >= 0 && ffcc_screen != ffcc_seam_k;\n        // (the union: the list filled next is the other screen's; the top's is kept, the touch screen's gets its share)\n        ffcc_seam_build_half = ffcc_seam_union && ffcc_screen >= 0 ? 1 - ffcc_screen : -1;\n        ffcc_union_before(GPU3D, ffcc_union, (ffcc_seam_union || ffcc_union_probe) ? ffcc_screen : -1, ffcc_seam_union ? 0 : 1);\n        { FfccRenderTimer ffcc_t; Rend->Start3DRendering(); }\n        ffcc_union_after(GPU3D, ffcc_union);\n")
ffcc_patch(gpu_src GPU.cpp "        if (line < 191)\n            { FfccRenderTimer ffcc_t; Rend->DrawSprites(line+1); }\n"
  "        if (line < 191)\n            { FfccRenderTimer ffcc_t; Rend->DrawSprites(line+1); }\n        if (line == 191) ffcc_seam_drawn_swap = ScreenSwap ? 1 : 0; // ffcc patch: the seam camera\n")
ffcc_patch(gpu_src GPU.cpp "#include <chrono> // ffcc patch\n"
  "#include <chrono> // ffcc patch\n#include <algorithm>\n#include <array>\n#include <cstdlib>\n#include <memory>\n#include \"ntr/seam_camera.h\" // ffcc patch: the seam camera\n#include \"ntr/seam_union.h\" // ffcc patch: the union (Phantom Hourglass)\n")
ffcc_patch(gpu_src GPU.cpp "int FfccRenderTiming = 0;\n"
  "int FfccRenderTiming = 0;\nbool FfccSeamSkip3D = false; // ffcc patch: the seam camera skips this frame's 3D render (GL and Compute renderers)\nstatic int ffcc_seam_drawn_swap = 0;\n#include \"ntr/seam_union_melonds.hpp\" // ffcc patch: the union (in namespace melonDS)\nstatic FfccUnion* ffcc_union = nullptr;\n")
# Textures outlive their memory: a slot of texture memory whose bank is taken away reads as the bank was then, not as
# zeros. Phantom Hourglass's fights with 3D on both screens leave the textures two of the four slots. Through a door the
# game packs them into those two; a file that starts in such an arena has loaded its shared ones (Link's eyes, the bombs)
# with all four, and their upper half went away: a black bar over his eyes, bombs without a body.
ffcc_patch(gpu_src GPU.cpp "int FfccRenderTiming = 0;\n"
  "int FfccRenderTiming = 0;\nalignas(8) u8 FfccTexKept[4][128 * 1024]; // ffcc patch: what a texture slot last held\nbool FfccTexKeptOn[4] = {};\nstatic void ffcc_keep_texture(u32 slot, u32 mapped, u32 bankmask, const u8* bank)\n{\n    if (mapped != bankmask) return; // (another bank is still there)\n    memcpy(FfccTexKept[slot], bank, sizeof FfccTexKept[slot]);\n    FfccTexKeptOn[slot] = true;\n}\n")
ffcc_patch(gpu_src GPU.cpp "            VRAMMap_Texture[oldofs] &= ~bankmask;\n"
  "            ffcc_keep_texture(oldofs & 3, VRAMMap_Texture[oldofs & 3], bankmask, VRAM[bank]); // ffcc patch\n            VRAMMap_Texture[oldofs] &= ~bankmask;\n")
ffcc_patch(gpu_src GPU.cpp "    memset(VRAMMap_Texture, 0, sizeof(VRAMMap_Texture));\n"
  "    memset(VRAMMap_Texture, 0, sizeof(VRAMMap_Texture));\n    memset(FfccTexKeptOn, 0, sizeof(FfccTexKeptOn)); // ffcc patch\n")
ffcc_patch(gpu_src GPU.cpp "    return CopyLinearVRAM<128*1024>(VRAMFlat_Texture, VRAMMap_Texture, dirty, &GPU::ReadVRAM_Texture<u64>);\n"
  "    const bool ffcc_change = CopyLinearVRAM<128*1024>(VRAMFlat_Texture, VRAMMap_Texture, dirty, &GPU::ReadVRAM_Texture<u64>); // ffcc patch\n    for (u32 i = 0; i < 4 && ffcc_change; i++) // (a slot is dirty as its mapping changes)\n        if (!VRAMMap_Texture[i] && FfccTexKeptOn[i] && dirty.CheckRange(i * (128*1024 / VRAMDirtyGranularity), 128*1024 / VRAMDirtyGranularity))\n            memcpy(&VRAMFlat_Texture[i * 128*1024], FfccTexKept[i], sizeof FfccTexKept[i]);\n    return ffcc_change;\n")
ffcc_write_patched(gpu_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU.cpp)

set(melonDS_HOMEPAGE_URL "https://melonds.kuribo64.net")
# ---- Texture filters (third_party/texfilter, from LinkFarore's PH-PC-Recomp): the OpenGL renderer's texture cache ----
# FfccTexFilter (GPU3D.cpp): 0 off, 1 smooth, 2-4 xBR 2x-4x, 5-7 HQ2x-4x. With an enlarging filter a texture is enlarged
# on the CPU once, when it is decoded, and kept enlarged in the cache; the 3D shader then reads it as it is. Textures the
# filter leaves at their size (ones that keep changing, soft see-through ones, too large ones) are drawn smoothed, as
# with Smooth. The Compute renderer shares this cache code: its loader answers filter 0, so it is unchanged.
#
# The cache's class gains members, so every file that sees the class must see the patched header: GPU3D_Texcache.h and
# the headers that include it (TexcacheOpenGL, GPU3D_OpenGL, GPU3D_Compute, GPU_OpenGL; copies) go to melonds_patched,
# which comes before melonDS's src in the include path, and the two melonDS files that include them from src are
# compiled from copies there too (a file's own folder is searched first).
file(READ ${MS}/GPU3D_Texcache.h texcache_h)
string(REPLACE "\r\n" "\n" texcache_h "${texcache_h}")
ffcc_patch(texcache_h GPU3D_Texcache.h "#include \"xxhash/xxhash.h\"\n"
  "#include <cstdlib>\n#include \"xxhash/xxhash.h\"\n#include \"texfilter.h\" // ffcc patch: texture filters\n")
ffcc_patch(texcache_h GPU3D_Texcache.h "namespace melonDS\n{\n"
  "namespace melonDS\n{\nextern void (*FfccLinkCostumeSwap)(u32*, u32, u32, u32, int); // ffcc patch: Link's clothes\n")
# A change of filter empties the cache (the next frame decodes every texture again) and reports a change, so a still
# scene (RenderFrameIdentical) is drawn again. The frame count feeds the animated-texture check.
ffcc_patch(texcache_h GPU3D_Texcache.h "    bool Update(u8& clrBitmapDirty)
    {
" "    bool Update(u8& clrBitmapDirty)
    {
        FfccFrame++; // ffcc patch: texture filters
        const bool ffccChanged = TexLoader.FfccFilter() != FfccLastFilter || TexLoader.FfccCostume() != FfccLastCostume;
        if (ffccChanged)
        {
            Reset();
            FfccLastFilter = TexLoader.FfccFilter();
            FfccLastCostume = TexLoader.FfccCostume();
        }

")
ffcc_patch(texcache_h GPU3D_Texcache.h "            return true;
        }

        return false;
    }
" "            return true;
        }

        return ffccChanged; // ffcc patch
    }
")
ffcc_patch(texcache_h GPU3D_Texcache.h "                FreeTextures[entry.WidthLog2][entry.HeightLog2].push_back(entry.Texture);"
  "                FreeTextures[entry.FfccScale][entry.WidthLog2][entry.HeightLog2].push_back(entry.Texture); // ffcc patch")
# GetTexture: smooth (optional) says whether the texture is to be drawn smoothed.
ffcc_patch(texcache_h GPU3D_Texcache.h "    void GetTexture(u32 texParam, u32 palBase, TexHandleT& textureHandle, u32& layer, u32*& helper)
    {
" "    void GetTexture(u32 texParam, u32 palBase, TexHandleT& textureHandle, u32& layer, u32*& helper, u8* smooth = nullptr) // ffcc patch
    {
")
ffcc_patch(texcache_h GPU3D_Texcache.h "            helper = &it->second.LastVariant;
            return;
" "            helper = &it->second.LastVariant;
            if (smooth) *smooth = it->second.FfccSmooth; // ffcc patch
            return;
")
# Enlarge (texfilter_run) unless the texture keeps changing (texfilter_changing), the result would pass the largest
# texture side (the card's, and 2048 to bound memory on phones), or the filter declines (a soft see-through picture).
# Enlarged textures go to arrays of their scale only (FfccScale: 0 = 1x, 1-3 = 2x-4x), so a 1x and an enlarged texture
# never share a GL_TEXTURE_2D_ARRAY; an array holds at least one layer (a 2048 x 2048 one is over the 8 MB budget).
ffcc_patch(texcache_h GPU3D_Texcache.h "        auto& texArrays = TexArrays[widthLog2][heightLog2];
        auto& freeTextures = FreeTextures[widthLog2][heightLog2];
" "        // ffcc patch: Link's clothes (before texture filter so xBR/HQx upscale costumes too)
        const int ffccCostume = TexLoader.FfccCostume();
        if (ffccCostume != 0 && fmt == 5 && FfccLinkCostumeSwap)
            FfccLinkCostumeSwap(DecodingBuffer, width, height, fmt, ffccCostume);
        // ffcc patch: texture filters
        u32* ffccData = DecodingBuffer;
        u32 texW = width, texH = height;
        const int ffccMode = TexLoader.FfccFilter();
        const int ffccK = texfilter_scale(ffccMode);
        entry.FfccSmooth = ffccMode == TF_SMOOTH;
        const u8 ffccSeams = ffccMode ? FfccSeams(DecodingBuffer, width, height) : 0;
        if (ffccK > 1)
        {
            const u64 picture = entry.TextureHash[0] ^ (entry.TextureHash[1] * 0x9E3779B97F4A7C15ull) ^ (entry.TexPalHash * 0xC2B2AE3D27D4EB4Full);
            const bool changing = texfilter_changing(&FfccAnim, texParam, palBase, picture, FfccFrame) != 0;
            const u32 maxSide = std::min<u32>(TexLoader.FfccMaxSide(), 2048);
            uint8_t* big = nullptr;
            int bigW = 0, bigH = 0;
            if (!changing && width * ffccK <= maxSide && height * ffccK <= maxSide &&
                texfilter_run(ffccMode, (const uint8_t*)DecodingBuffer, (int)width, (int)height, fmt != 1 && fmt != 6, &big, &bigW, &bigH))
            {
                ffccData = (u32*)big;
                texW = (u32)bigW;
                texH = (u32)bigH;
                entry.FfccScale = (u8)(ffccK - 1);
            }
            else
                entry.FfccSmooth = 1;
        }
        if (entry.FfccSmooth) entry.FfccSmooth |= ffccSeams << 1;

        auto& texArrays = TexArrays[entry.FfccScale][widthLog2][heightLog2];
        auto& freeTextures = FreeTextures[entry.FfccScale][widthLog2][heightLog2];
")
ffcc_patch(texcache_h GPU3D_Texcache.h "            u32 layers = std::min<u32>((8*1024*1024) / (width*height*4), 64);
" "            u32 layers = std::max<u32>(1, std::min<u32>((8*1024*1024) / (texW*texH*4), 64)); // ffcc patch
")
ffcc_patch(texcache_h GPU3D_Texcache.h "            array = TexLoader.GenerateTexture(width, height, layers);"
  "            array = TexLoader.GenerateTexture(texW, texH, layers); // ffcc patch")
ffcc_patch(texcache_h GPU3D_Texcache.h "        TexLoader.UploadTexture(storagePlace.TextureID, width, height, storagePlace.Layer, DecodingBuffer);"
  "        TexLoader.UploadTexture(storagePlace.TextureID, texW, texH, storagePlace.Layer, ffccData); // ffcc patch")
ffcc_patch(texcache_h GPU3D_Texcache.h "        helper = &Cache.emplace(std::make_pair(key, entry)).first->second.LastVariant;
" "        helper = &Cache.emplace(std::make_pair(key, entry)).first->second.LastVariant;
        if (smooth) *smooth = entry.FfccSmooth; // ffcc patch
")
ffcc_patch(texcache_h GPU3D_Texcache.h "        for (u32 i = 0; i < 8; i++)
        {
            for (u32 j = 0; j < 8; j++)
            {
                for (u32 k = 0; k < TexArrays[i][j].size(); k++)
                    TexLoader.DeleteTexture(TexArrays[i][j][k]);
                TexArrays[i][j].clear();
                FreeTextures[i][j].clear();
            }
        }
" "        for (u32 s = 0; s < 4; s++) // ffcc patch: and each scale
        for (u32 i = 0; i < 8; i++)
        {
            for (u32 j = 0; j < 8; j++)
            {
                for (u32 k = 0; k < TexArrays[s][i][j].size(); k++)
                    TexLoader.DeleteTexture(TexArrays[s][i][j][k]);
                TexArrays[s][i][j].clear();
                FreeTextures[s][i][j].clear();
            }
        }
")
ffcc_patch(texcache_h GPU3D_Texcache.h "        u8 WidthLog2 {}, HeightLog2 {};
" "        u8 WidthLog2 {}, HeightLog2 {};
        u8 FfccScale {};    // ffcc patch: 0 at its size, 1-3 enlarged 2x-4x
        u8 FfccSmooth {};   // ffcc patch: bit 0 drawn smoothed; 1, 2: its left and right, top and bottom edges do not meet
")
# (FfccAnim: the animated-texture places, kept across Reset(); a fixed 1024 places.)
ffcc_patch(texcache_h GPU3D_Texcache.h "    std::vector<TexArrayEntry> FreeTextures[8][8] {};
    std::vector<TexHandleT> TexArrays[8][8] {};
" "    std::vector<TexArrayEntry> FreeTextures[4][8][8] {}; // ffcc patch: [scale]
    std::vector<TexHandleT> TexArrays[4][8][8] {};
    u32 FfccFrame = 0;
    int FfccLastFilter = 0;
    int FfccLastCostume = 0;
    // Which opposite edges of a decoded picture (RGB6A5) do not go on into each other: 1 left and right, 2 top and bottom.
    // They meet (grass, water, bricks) when they differ hardly more than the texels next to them do.
    static u8 FfccSeams(const u32* t, u32 w, u32 h)
    {
        const auto diff = [](u32 a, u32 b) -> u32 {
            const bool ca = (a >> 24) == 0, cb = (b >> 24) == 0;
            if (ca || cb) return ca == cb ? 0 : 96;
            u32 d = 0;
            for (int s = 0; s < 24; s += 8) d += (u32)std::abs((int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF));
            return d;
        };
        u8 seams = 0;
        u32 wrap = 0, inner = 0;
        for (u32 y = 0; y < h; y++)
        {
            const u32* r = t + y * w;
            wrap += diff(r[0], r[w - 1]);
            inner += diff(r[0], r[1]) + diff(r[w - 2], r[w - 1]);
        }
        if (wrap > inner + 3 * h) seams |= 1; // (twice the mean of the two, and 3 of 189 for flat ones)
        wrap = inner = 0;
        const u32 *last = t + (h - 1) * w, *above = last - w;
        for (u32 x = 0; x < w; x++)
        {
            wrap += diff(t[x], last[x]);
            inner += diff(t[x], t[w + x]) + diff(above[x], last[x]);
        }
        if (wrap > inner + 3 * w) seams |= 2;
        return seams;
    }
    tf_anim FfccAnim {};
")
ffcc_write_patched(texcache_h ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Texcache.h)
# The loader says which filter applies (none for the Compute renderer) and the largest texture side.
file(READ ${MS}/GPU3D_TexcacheOpenGL.h texcache_gl_h)
string(REPLACE "\r\n" "\n" texcache_gl_h "${texcache_gl_h}")
ffcc_patch(texcache_gl_h GPU3D_TexcacheOpenGL.h "    void DeleteTexture(GLuint handle);
" "    void DeleteTexture(GLuint handle);
    int FfccFilter() const; // ffcc patch: texture filters
    int FfccCostume() const; // ffcc patch: Link's clothes (OpenGL and Compute)
    u32 FfccMaxSide() const;
")
ffcc_write_patched(texcache_gl_h ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_TexcacheOpenGL.h)
file(READ ${MS}/GPU3D_TexcacheOpenGL.cpp texcache_gl_src)
string(REPLACE "\r\n" "\n" texcache_gl_src "${texcache_gl_src}")
ffcc_patch(texcache_gl_src GPU3D_TexcacheOpenGL.cpp "void TexcacheOpenGLLoader::DeleteTexture(GLuint handle)
" "extern int FfccTexFilter; // ffcc patch: texture filters (OpenGL renderer only)
extern int FfccLinkCostume; // ffcc patch: Link's clothes (OpenGL and Compute)
int TexcacheOpenGLLoader::FfccFilter() const
{
    return IsCompute ? 0 : FfccTexFilter;
}

int TexcacheOpenGLLoader::FfccCostume() const
{
    return FfccLinkCostume;
}

u32 TexcacheOpenGLLoader::FfccMaxSide() const
{
    GLint side = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &side);
    return side > 0 ? (u32)side : 2048;
}

void TexcacheOpenGLLoader::DeleteTexture(GLuint handle)
")
# The OpenGL renderer's textures are normalised (RGBA8), not integer, so the GPU can smooth them itself (ffcc_smooth_tex.glsl):
# colours (0-63) are kept times 4 and alpha (0-31) times 8, which leaves the filter's result more bits. The Compute renderer
# reads integers: its textures stay as they were.
ffcc_patch(texcache_gl_src GPU3D_TexcacheOpenGL.cpp "GL_RGBA8UI, width, height, layers, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, nullptr);\n"
  "GL_RGBA8, width, height, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); // ffcc patch\n")
ffcc_patch(texcache_gl_src GPU3D_TexcacheOpenGL.cpp "    glBindTexture(GL_TEXTURE_2D_ARRAY, handle);\n"
  "    glBindTexture(GL_TEXTURE_2D_ARRAY, handle);\n    if (!IsCompute) // ffcc patch: colours times 4, alpha times 8\n    {\n        static thread_local std::vector<u32> scaled;\n        const u32* from = (const u32*)data;\n        const size_t count = (size_t)width * height;\n        scaled.resize(count);\n        for (size_t i = 0; i < count; i++)\n            scaled[i] = ((from[i] & 0x003F3F3F) << 2) | ((from[i] & 0x1F000000) << 3);\n        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, width, height, 1, GL_RGBA, GL_UNSIGNED_BYTE, scaled.data());\n        return;\n    }\n")
ffcc_patch(texcache_gl_src GPU3D_TexcacheOpenGL.cpp "#include \"GPU3D_TexcacheOpenGL.h\"\n" "#include \"GPU3D_TexcacheOpenGL.h\"\n#include <vector>\n")
ffcc_write_patched(texcache_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_TexcacheOpenGL.cpp)
foreach(f GPU3D_OpenGL.h GPU3D_Compute.h GPU_OpenGL.h GPU3D_Texcache.cpp)
  configure_file(${MS}/${f} ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/${f} COPYONLY)
endforeach()

# ARM.cpp: opt-in interpreter attribution census (engine/runtime/src/interp_census.hpp), gated by
# FfccInterpCensus.ctx (null by default). Kept out of NDS.h/ARM.h so no other melonDS TU changes layout or ABI.
file(READ ${MS}/ARM.cpp arm_src)
string(REPLACE "\r\n" "\n" arm_src "${arm_src}")
ffcc_patch(arm_src ARM.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\n\n// ffcc patch: interpreter attribution census\nstruct FfccInterpCensusTap {\n    void* ctx = nullptr;\n    void (*execute)(void* ctx, u32 cpu, u32 entry_pc, u64 instructions) = nullptr;\n};\nFfccInterpCensusTap FfccInterpCensus{};\n")
ffcc_patch(arm_src ARM.cpp "template <CPUExecuteMode mode>\nvoid ARMv5::Execute()\n{\n"
  "template <CPUExecuteMode mode>\nvoid ARMv5::Execute()\n{\n    const bool ffcc_track = FfccInterpCensus.ctx != nullptr;\n    const u32 ffcc_entry_pc = ffcc_track ? (R[15] - ((CPSR & 0x20) ? 2 : 4)) : 0;\n    u64 ffcc_insns = 0;\n")
ffcc_patch(arm_src ARM.cpp "            NDS.ARM9Timestamp = NDS.ARM9Target;\n            return;\n"
  "            NDS.ARM9Timestamp = NDS.ARM9Target;\n            if (ffcc_track) FfccInterpCensus.execute(FfccInterpCensus.ctx, 9, ffcc_entry_pc, 0);\n            return;\n")
ffcc_patch(arm_src ARM.cpp "                    AddCycles_C();\n            }\n\n            // TODO optimize this shit!!!\n            if (Halted)\n            {\n                if (Halted == 1 && NDS.ARM9Timestamp < NDS.ARM9Target)\n"
  "                    AddCycles_C();\n            }\n            ffcc_insns++;\n\n            // TODO optimize this shit!!!\n            if (Halted)\n            {\n                if (Halted == 1 && NDS.ARM9Timestamp < NDS.ARM9Target)\n")
ffcc_patch(arm_src ARM.cpp "    if (Halted == 2)\n        Halted = 0;\n}\ntemplate void ARMv5::Execute<CPUExecuteMode::Interpreter>();"
  "    if (Halted == 2)\n        Halted = 0;\n    if (ffcc_track) FfccInterpCensus.execute(FfccInterpCensus.ctx, 9, ffcc_entry_pc, ffcc_insns);\n}\ntemplate void ARMv5::Execute<CPUExecuteMode::Interpreter>();")
ffcc_patch(arm_src ARM.cpp "template <CPUExecuteMode mode>\nvoid ARMv4::Execute()\n{\n"
  "template <CPUExecuteMode mode>\nvoid ARMv4::Execute()\n{\n    const bool ffcc_track = FfccInterpCensus.ctx != nullptr;\n    const u32 ffcc_entry_pc = ffcc_track ? (R[15] - ((CPSR & 0x20) ? 2 : 4)) : 0;\n    u64 ffcc_insns = 0;\n")
ffcc_patch(arm_src ARM.cpp "            NDS.ARM7Timestamp = NDS.ARM7Target;\n            return;\n"
  "            NDS.ARM7Timestamp = NDS.ARM7Target;\n            if (ffcc_track) FfccInterpCensus.execute(FfccInterpCensus.ctx, 7, ffcc_entry_pc, 0);\n            return;\n")
ffcc_patch(arm_src ARM.cpp "                    AddCycles_C();\n            }\n\n            // TODO optimize this shit!!!\n            if (Halted)\n            {\n                if (Halted == 1 && NDS.ARM7Timestamp < NDS.ARM7Target)\n"
  "                    AddCycles_C();\n            }\n            ffcc_insns++;\n\n            // TODO optimize this shit!!!\n            if (Halted)\n            {\n                if (Halted == 1 && NDS.ARM7Timestamp < NDS.ARM7Target)\n")
ffcc_patch(arm_src ARM.cpp "        Halted = 2;\n    }\n}\n\ntemplate void ARMv4::Execute<CPUExecuteMode::Interpreter>();"
  "        Halted = 2;\n    }\n    if (ffcc_track) FfccInterpCensus.execute(FfccInterpCensus.ctx, 7, ffcc_entry_pc, ffcc_insns);\n}\n\ntemplate void ARMv4::Execute<CPUExecuteMode::Interpreter>();")
ffcc_write_patched(arm_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARM.cpp)

# ---- Software 3D renderer: save states ----
# Its 3D is drawn on a thread of its own. melonDS starts that thread again after every save or load, also when the frame
# was already finished; from then on it is a frame ahead of the emulation, and reads polygons while they are replaced (a
# crash, or a half-drawn picture). FfccFramePending: a frame was started and FinishRendering() has not waited for it yet.
# The class gains a member, so every file that sees it is compiled from melonds_patched (as for the texture cache above).
file(READ ${MS}/GPU3D_Soft.h gpu3d_soft_h)
ffcc_patch(gpu3d_soft_h GPU3D_Soft.h "    void EnableRenderThread();\n"
  "    void EnableRenderThread();\n    void FfccResumeAfterSavestate(); // ffcc patch\n")
ffcc_patch(gpu3d_soft_h GPU3D_Soft.h "    void RenderThreadFunc();\n"
  "    void RenderThreadFunc();\n    bool FfccFramePending = false; // ffcc patch\n")
ffcc_write_patched(gpu3d_soft_h ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Soft.h)
file(READ ${MS}/GPU3D_Soft.cpp gpu3d_soft_src)
ffcc_patch(gpu3d_soft_src GPU3D_Soft.cpp "    if (Threaded && Sema_RenderStart)\n    {\n"
  "    if (Threaded && Sema_RenderStart)\n    {\n        FfccFramePending = true; // ffcc patch\n")
ffcc_patch(gpu3d_soft_src GPU3D_Soft.cpp "SoftRenderer3D::SoftRenderer3D("
  "void SoftRenderer3D::FfccResumeAfterSavestate() // ffcc patch\n{\n    if (FfccFramePending)\n        EnableRenderThread(); // (drawn again from the start)\n    else\n        Platform::Semaphore_Post(Sema_ScanlineCount, 192); // (its last lines may still be wanted)\n}\n\nSoftRenderer3D::SoftRenderer3D(")
ffcc_patch(gpu3d_soft_src GPU3D_Soft.cpp "        Platform::Semaphore_Wait(Sema_RenderDone);\n}"
  "        Platform::Semaphore_Wait(Sema_RenderDone);\n    FfccFramePending = false; // ffcc patch\n}")
ffcc_patch(gpu3d_soft_src GPU3D_Soft.cpp "        // \"Render thread, you're up! Get moving.\"\n"
  "        Platform::Semaphore_Reset(Sema_ScanlineCount); // ffcc patch: (no lines left over from the last frame)\n        FfccFramePending = true; // ffcc patch\n        // \"Render thread, you're up! Get moving.\"\n")
ffcc_write_patched(gpu3d_soft_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Soft.cpp)
file(READ ${MS}/GPU_Soft.cpp gpu_soft_src)
ffcc_patch(gpu_soft_src GPU_Soft.cpp "        rend3d->EnableRenderThread();"
  "        rend3d->FfccResumeAfterSavestate(); // ffcc patch")
ffcc_write_patched(gpu_soft_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU_Soft.cpp)
foreach(f GPU_Soft.h GPU2D_Soft.cpp)
  configure_file(${MS}/${f} ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/${f} COPYONLY)
endforeach()

set(melonDS_VERSION "1.1")
set(MELONDS_VERSION_SUFFIX "-ffcc")
configure_file(${MS}/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen/version.h)

add_library(melonds_core STATIC
  ${MS}/ARCodeFile.cpp ${MS}/ARDatabaseDAT.cpp ${MS}/AREngine.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARM.cpp ${MS}/ARMInterpreter.cpp
  ${MS}/ARMInterpreter_ALU.cpp ${MS}/ARMInterpreter_Branch.cpp ${MS}/ARMInterpreter_LoadStore.cpp ${MS}/CP15.cpp
  ${MS}/CRC32.cpp ${MS}/DMA.cpp ${MS}/DMA_Timings.cpp ${MS}/DSi.cpp ${MS}/DSi_AES.cpp ${MS}/DSi_Camera.cpp
  ${MS}/DSi_DSP.cpp ${MS}/DSi_I2C.cpp ${MS}/DSi_I2S.cpp ${MS}/DSi_NAND.cpp ${MS}/DSi_NDMA.cpp ${MS}/DSi_NWifi.cpp
  ${MS}/DSi_SD.cpp ${MS}/DSi_SPI_TSC.cpp ${MS}/FATIO.cpp ${MS}/FATStorage.cpp ${MS}/GBACart.cpp
  ${MS}/GBACartMotionPak.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU_Soft.cpp ${MS}/GPU2D.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU2D_Soft.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Soft.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Texcache.cpp ${MS}/Mic.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDS.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDSCart.cpp ${MS}/ROMList.cpp
  ${MS}/FreeBIOS.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/RTC.cpp ${MS}/Savestate.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPI.cpp ${MS}/SPI_Firmware.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPU.cpp
  ${MS}/Utils.cpp ${MS}/Wifi.cpp ${MS}/WifiAP.cpp
  ${MS}/DSP_HLE/UcodeBase.cpp ${MS}/DSP_HLE/AACUcode.cpp ${MS}/DSP_HLE/G711Ucode.cpp ${MS}/DSP_HLE/GraphicsUcode.cpp
  ${MS}/NDSCart/CartCommon.cpp ${MS}/NDSCart/CartRetail.cpp ${MS}/NDSCart/CartRetailNAND.cpp
  ${MS}/NDSCart/CartRetailIR.cpp ${MS}/NDSCart/CartRetailBT.cpp ${MS}/NDSCart/CartSD.cpp
  ${MS}/NDSCart/CartHomebrew.cpp ${MS}/NDSCart/CartR4.cpp
  ${MS}/fatfs/ff.c ${MS}/fatfs/ffsystem.c ${MS}/fatfs/ffunicode.c
  ${MS}/sha1/sha1.c ${MS}/tiny-AES-c/aes.c ${MS}/xxhash/xxhash.c ${MS}/blip-buf/blip_buf.c)
set_target_properties(melonds_core PROPERTIES CXX_STANDARD 17)
target_include_directories(melonds_core SYSTEM PUBLIC ${MS} ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen)
# (melonds_patched first: its texture cache headers replace melonDS's everywhere, see the texture filters above)
target_include_directories(melonds_core SYSTEM BEFORE PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched)
target_link_libraries(melonds_core PUBLIC ntr_texfilter)
# (the seam camera's clip transform and render choice: runtime/include/ntr/seam_camera.h, in GPU3D.cpp and GPU.cpp)
target_include_directories(melonds_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/include)  # (engine/third_party/texfilter; its header is in the cache's)

if(NTR_METAL)
  set(NTR_METAL_BACKEND_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../backends/melonds/metal)
  set(NTR_METAL_BACKEND_MM_SRCS
    ${NTR_METAL_BACKEND_DIR}/MetalContext.mm
    ${NTR_METAL_BACKEND_DIR}/GPU3D_TexcacheMetal.mm
    ${NTR_METAL_BACKEND_DIR}/GPU3D_Metal.mm
    ${NTR_METAL_BACKEND_DIR}/GPU2D_Metal.mm
    ${NTR_METAL_BACKEND_DIR}/GPU_Metal.mm)
  add_library(ntr_metal_backend STATIC
    ${NTR_METAL_BACKEND_MM_SRCS}
    ${NTR_METAL_BACKEND_DIR}/MetalHudLayout.cpp)
  set_target_properties(ntr_metal_backend PROPERTIES CXX_STANDARD 20 OBJCXX_STANDARD 20)
  set_source_files_properties(${NTR_METAL_BACKEND_MM_SRCS} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_compile_options(ntr_metal_backend PRIVATE -Wall -Wextra -Wno-unused-parameter -fwrapv)
  target_include_directories(ntr_metal_backend PUBLIC ${NTR_METAL_BACKEND_DIR}
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/include)
  target_include_directories(ntr_metal_backend SYSTEM PRIVATE ${MS} ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen)
  target_include_directories(ntr_metal_backend SYSTEM BEFORE PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched)
  target_compile_definitions(ntr_metal_backend PUBLIC NTR_METAL=1)
  target_link_libraries(ntr_metal_backend PUBLIC "-framework Metal" "-framework QuartzCore" ntr_texfilter)
  target_link_libraries(melonds_core PUBLIC ntr_metal_backend)
  target_include_directories(melonds_core PUBLIC ${NTR_METAL_BACKEND_DIR})
  target_compile_definitions(melonds_core PUBLIC NTR_METAL=1)
else()
  # OpenGL renderers (classic and compute-shader 3D, upscaled 2D) and the GL function loader they use.
  target_sources(melonds_core PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU_OpenGL.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU2D_OpenGL.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_OpenGL.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Compute.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_TexcacheOpenGL.cpp ${MS}/OpenGLSupport.cpp ${MS}/frontend/glad/glad.c)
  # (PlatformOGL.h's fallback for MELONDS_GL_HEADER is double-quoted, so define it as melonDS's frontend does.)
  if(NTR_GLES_SHADERS)
    target_compile_definitions(melonds_core PRIVATE NTR_GLES_SHADERS=1)  # (ffcc_hd_sprites.inc has its own shaders)
  endif()
  target_compile_definitions(melonds_core PUBLIC OGLRENDERER_ENABLED MELONDS_GL_HEADER=\"frontend/glad/glad.h\")
endif()

# The GL renderers' GLSL sources, embedded as C string headers (as melonDS's own OpenGL_shaders/CMakeLists.txt does).
set(MELONDS_SHADERS 2DLayerPreVS 2DLayerPreFS 2DSpritePreVS 2DSpritePreFS 2DSpriteVS 2DSpriteFS 2DCompositorVS
  2DCompositorFS FinalPassVS FinalPassFS CaptureVS CaptureFS CaptureDownscaleVS CaptureDownscaleFS 3DClearVS 3DClearFS
  3DClearBitmapVS 3DClearBitmapFS 3DRenderVS 3DRenderFS 3DFinalPassVS 3DFinalPassEdgeFS 3DFinalPassFogFS)
# Widescreen (FfccWideExtra): the 2D compositor, the sprite pass, the final pass and the display capture work on
# (256 + 2 * uExtra) pixels across for engine A. In the compositor, fTexcoord.xy is the DS pixel (x runs from -uExtra to
# 256 + uExtra - 1: the backgrounds only have 0-255) and fTexcoord.zw the pixel of the wide texture.
file(READ ${MS}/OpenGL_shaders/2DCompositorVS.glsl shader_2DCompositorVS)
string(REPLACE "\r\n" "\n" shader_2DCompositorVS "${shader_2DCompositorVS}")
ffcc_patch(shader_2DCompositorVS 2DCompositorVS.glsl "uniform int uScaleFactor;\n"
  "uniform int uScaleFactor;\nuniform int uExtra;\n")
ffcc_patch(shader_2DCompositorVS 2DCompositorVS.glsl "    fTexcoord.xy = vPosition * vec2(256, 192);\n    fTexcoord.zw = fTexcoord.xy * uScaleFactor;\n"
  "    vec2 wide = vPosition * vec2(256 + 2 * uExtra, 192);\n    fTexcoord.xy = wide - vec2(uExtra, 0);\n    fTexcoord.zw = wide * uScaleFactor;\n")
ffcc_write_patched(shader_2DCompositorVS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DCompositorVS.glsl)
file(READ ${MS}/OpenGL_shaders/2DCompositorFS.glsl shader_2DCompositorFS)
string(REPLACE "\r\n" "\n" shader_2DCompositorFS "${shader_2DCompositorFS}")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "uniform int uScaleFactor;\n"
  "uniform int uScaleFactor;\nuniform int uExtra;\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "            vec4 color = texelFetch(OBJLayerTex, ivec3(curpos * uScaleFactor, 0), 0);\n            ivec4 flags = ivec4(texelFetch(OBJLayerTex, ivec3(curpos * uScaleFactor, 1), 0) * 255.0);\n"
  "            vec4 color = texelFetch(OBJLayerTex, ivec3((curpos + ivec2(uExtra, 0)) * uScaleFactor, 0), 0);\n            ivec4 flags = ivec4(texelFetch(OBJLayerTex, ivec3((curpos + ivec2(uExtra, 0)) * uScaleFactor, 1), 0) * 255.0);\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    if (uScanline[line].MosaicSize.x > 0)\n        MosaicX = texelFetch(MosaicTex, ivec2(bgcoord.x, uScanline[line].MosaicSize.x), 0).r;\n"
  "    // (the wide sides have no background pixels, only the 3D layer and sprites)\n    bool outside = (fTexcoord.x < 0.0) || (fTexcoord.x >= 256.0);\n    if (uScanline[line].MosaicSize.x > 0 && !outside)\n        MosaicX = texelFetch(MosaicTex, ivec2(bgcoord.x, uScanline[line].MosaicSize.x), 0).r;\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    layercol[3] = BG3CalcAndFetch(bgcoord, line);\n"
  "    layercol[3] = BG3CalcAndFetch(bgcoord, line);\n    if (outside)\n    {\n        layercol[1] = vec4(0);\n        layercol[2] = vec4(0);\n        layercol[3] = vec4(0);\n        if (!uEnable3D) layercol[0] = vec4(0);\n    }\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "uniform int uExtra;\n"
  "uniform int uExtra;\nuniform vec4 uTextHud, uTextRect; // the pickup text: (anchor.xy, x offset, scale), (x0, y0, x1, y1)\nuniform bool uVeil, uWideScene; // ph patch\nuniform bool uVeilEven; // ph patch: the pause veil as an even half shade\nuniform ivec2 uIris; // ph patch: where a closing circle's picture is: black beyond it\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "        if (!uEnable3D) layercol[0] = vec4(0);\n    }\n"
  "        if (!uEnable3D) layercol[0] = vec4(0);\n    }\n    if (uTextRect.z > uTextRect.x)  // (the pickup text of background 2, moved like the HUD)\n    {\n        vec2 a = uTextHud.xy, o = vec2(uTextHud.z, 0);\n        vec2 lo = a + (uTextRect.xy - a) * uTextHud.w + o, hi = a + (uTextRect.zw - a) * uTextHud.w + o;\n        vec2 p = fTexcoord.xy;\n        if (all(greaterThanEqual(p, lo)) && all(lessThan(p, hi)))\n        {\n            vec2 q = a + (p - o - a) / uTextHud.w;\n            layercol[2] = BG2CalcAndFetch(vec2(q.x, fract(q.y)), clamp(int(q.y), 0, 191));\n        }\n        else if (all(greaterThanEqual(p, uTextRect.xy)) && all(lessThan(p, uTextRect.zw)))\n            layercol[2] = vec4(0);\n    }\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    if (uScanline[line].MosaicSize.z > 0)\n    {\n        CalcSpriteMosaic("
  "    if (uScanline[line].MosaicSize.z > 0 && !outside)\n    {\n        CalcSpriteMosaic(")
# Layer jobs (GPU2D_OpenGL.cpp above). uJob 0: the screen as the DS shows it. Else bit 7 set, and bits 0-3 the
# backgrounds drawn (BG0 is the 3D when engine A's 3D is on), bit 4 the sprites, bit 5 the backdrop kept (else alpha 0
# where only the backdrop shows, and a layer blended over the bare backdrop keeps its own share as its alpha), bit 6
# no bitmaps (bitmap and display-capture backgrounds and bitmap sprites left out). Blending and fades work as on the DS
# between the layers drawn.
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "uniform int uScaleFactor;\n"
  "uniform int uScaleFactor;\nuniform int uJob; // ffcc patch: layer jobs\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    int winmask = uScanline[line].WinMask;\n" [=[
    if (uJob != 0) // ffcc patch: a layer job draws only its layers
    {
        for (int i = 0; i < 4; i++)
        {
            int type = uBGConfig[i].Type;
            bool bitmap = (type == 4) || (type == 5) || (type >= 7);
            if (((uJob >> i) & 1) == 0 || (((uJob >> 6) & 1) != 0 && bitmap))
                layercol[i] = vec4(0.0);
        }
        if (((uJob >> 4) & 1) == 0 || (((uJob >> 6) & 1) != 0 && objflags.r == 2))
            layercol[4] = vec4(0.0);
    }

    if (uVeil && outside && layercol[4].a == 0.0) // ph patch: repeat pause veil sprite across widescreen sides
    {
        ivec2 edge = ivec2(((fTexcoord.x < 0.0 ? 0 : 255) + uExtra) * uScaleFactor, coord.y);
        layercol[4] = texelFetch(OBJLayerTex, ivec3(edge, 0), 0);
        layercol[5] = texelFetch(OBJLayerTex, ivec3(edge, 1), 0);
        objflags = ivec4(layercol[5] * 255.0);
    }
    // ph patch: the pause veil, one picture whose every other row is dark, as the even half shade it stands for (the
    // Single layout, much larger than the DS; LinkFarore's darkens the scene evenly). A row of it is the same colour two
    // rows on with nothing between.
    vec4 veil = vec4(0.0);
    if (uVeilEven)
    {
        int vx = outside ? ((fTexcoord.x < 0.0 ? 0 : 255) + uExtra) * uScaleFactor : coord.x, vh = 192 * uScaleFactor;
        vec4 row[7]; // (from three rows up to three down)
        for (int i = 0; i < 7; i++)
        {
            int vy = coord.y + (i - 3) * uScaleFactor;
            row[i] = vy < 0 || vy >= vh ? vec4(0.0) : texelFetch(OBJLayerTex, ivec3(vx, vy, 0), 0);
        }
        if (row[3].a > 0.0)
        {
            if ((row[2].a == 0.0 && row[1] == row[3]) || (row[4].a == 0.0 && row[5] == row[3])) veil = row[3], layercol[4] = vec4(0.0);
        }
        else if (row[2].a > 0.0 && row[1].a == 0.0 && row[0] == row[2]) veil = row[2];
        else if (row[4].a > 0.0 && row[5].a == 0.0 && row[6] == row[4]) veil = row[4];
    }
    if (uWideScene && outside && uIris.x < uIris.y && (fTexcoord.x < float(min(uIris.x, 0)) || fTexcoord.x >= float(max(uIris.y, 256)))) return vec4(0, 0, 0, 1);

    int winmask = uScanline[line].WinMask;
]=])
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    if (effect == 1)\n    {\n        // blending\n"
  "    ivec4 jobtop = col1; // ffcc patch: layer jobs (the top layer before blending)\n    if (effect == 1)\n    {\n        // blending\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    return vec4(vec3(col1.rgb << 2) / 255.0, 1);\n" [=[
    if (uJob != 0 && ((uJob >> 5) & 1) == 0) // ffcc patch: a layer job without the backdrop
    {
        if (mask1 == 32)
            return vec4(vec3(col1.rgb << 2) / 255.0, 0.0);
        if (mask2 == 8192 && (effect == 1 || effect == 4))
        {
            float share = (effect == 4) ? float(eva) / 32.0 : min(float(eva), 16.0) / 16.0;
            return vec4(vec3(jobtop.rgb << 2) / 255.0, share);
        }
    }
    if (veil.a > 0.0) return vec4(mix(vec3(col1.rgb << 2) / 255.0, veil.rgb, 0.5), 1); // ph patch
    return vec4(vec3(col1.rgb << 2) / 255.0, 1);
]=])
# HD pictures: a drawing's edge (flag 3, ffcc_hd::soft_edges) is a share of its colour over what is behind the sprite.
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "            col1 = ivec4(layercol[4] * 255.0) >> ivec4(2,2,2,3);\n            mask1 = (1 << 4);\n            specialcase = (objflags.r != 0);\n"
  "            col1 = ivec4(layercol[4] * 255.0) >> ivec4(2,2,2,3);\n            if (objflags.r == 3) // ffcc patch: HD pictures\n                col1 = ivec4(min(ivec3(layercol[4].rgb * 63.0 + vec3(col2.rgb) * (1.0 - layercol[4].a) + 0.5), ivec3(63)), 31);\n            mask1 = (1 << 4);\n            specialcase = (objflags.r == 1 || objflags.r == 2);\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "        if (mask2 == 8192 && (effect == 1 || effect == 4))\n"
  "        if (mask1 == 16 && mask2 == 8192 && objflags.r == 3 && layercol[4].a < 1.0) // (a drawing's edge)\n            return vec4(layercol[4].rgb / layercol[4].a, layercol[4].a);\n        if (mask2 == 8192 && (effect == 1 || effect == 4))\n")
ffcc_write_patched(shader_2DCompositorFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DCompositorFS.glsl)
file(READ ${MS}/OpenGL_shaders/2DSpriteVS.glsl shader_2DSpriteVS)
string(REPLACE "\r\n" "\n" shader_2DSpriteVS "${shader_2DSpriteVS}")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "in ivec2 vPosition;\n"
  "uniform int uExtra;\nuniform vec4 uHud[128]; // per sprite: anchor.xy, x offset, scale\nin ivec2 vPosition;\n")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "    vec2 fbsize = vec2(256, 192);\n"
  "    vec2 fbsize = vec2(256 + 2 * uExtra, 192);\n")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "    gl_Position = vec4(((vec2(vPosition) * 2) / fbsize) - 1, z, 1);\n"
  "    vec4 hud = uHud[vSpriteIndex];\n    vec2 pos = hud.xy + (vec2(vPosition) - hud.xy) * hud.w + vec2(hud.z, 0);\n    gl_Position = vec4((((pos + vec2(uExtra, 0)) * 2) / fbsize) - 1, z, 1);\n")
# Issue #282: the Adreno 650's driver (Retroid Pocket 5, OpenGL ES 3.2 V@0746) draws every sprite through a rotation
# matrix when the fragment shader reads the sprite's settings from the uniform buffer, though the vertex shader reads the
# same buffer right. The vertex shader hands them on instead (flat: every pixel of a sprite has the same ones), on every GPU.
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "flat out int fSpriteIndex;\n" [=[
flat out int fSpriteIndex;
flat out ivec4 fSprite0; // ph patch (issue #282): width, height, mode, type
flat out ivec4 fSprite1; // palette offset, tile offset, tile stride, matrix (-1: not rotated)
flat out ivec4 fSprite2; // BG priority, mosaic
flat out ivec4 fRotscale;
]=])
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "    fSpriteIndex = vSpriteIndex;\n" [=[
    fSpriteIndex = vSpriteIndex;
    int rot = uOAM[vSpriteIndex].Rotscale; // ph patch (issue #282)
    fSprite0 = ivec4(uOAM[vSpriteIndex].Size, uOAM[vSpriteIndex].OBJMode, uOAM[vSpriteIndex].Type);
    fSprite1 = ivec4(uOAM[vSpriteIndex].PalOffset, uOAM[vSpriteIndex].TileOffset, uOAM[vSpriteIndex].TileStride, rot);
    fSprite2 = ivec4(uOAM[vSpriteIndex].BGPrio, uOAM[vSpriteIndex].Mosaic ? 1 : 0, 0, 0);
    fRotscale = ivec4(256, 0, 0, 256);
    if (rot != -1) fRotscale = uRotscale[rot];
]=])
# HD pictures (ffcc_hd_sprites.inc): each sprite's place in the atlas, 0 where the DS's pixels are drawn.
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "flat out ivec4 fRotscale;\n" "flat out ivec4 fRotscale;\nflat out int fHdAt;\nuniform ivec4 uHdAt[32];\n")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "    if (rot != -1) fRotscale = uRotscale[rot];\n"
  "    if (rot != -1) fRotscale = uRotscale[rot];\n    fHdAt = uHdAt[vSpriteIndex >> 2][vSpriteIndex & 3];\n")
ffcc_write_patched(shader_2DSpriteVS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DSpriteVS.glsl)
file(READ ${MS}/OpenGL_shaders/2DSpriteFS.glsl shader_2DSpriteFS)
string(REPLACE "\r\n" "\n" shader_2DSpriteFS "${shader_2DSpriteFS}")
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "layout(std140) uniform ubSpriteConfig\n{\n    int uVRAMMask;\n    ivec4 uRotscale[32];\n    sOAM uOAM[128];\n};\n\n" "")
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "flat in int fSpriteIndex;\n"
  "flat in int fSpriteIndex;\nflat in ivec4 fSprite0, fSprite1, fSprite2, fRotscale; // ph patch (issue #282): see 2DSpriteVS\n")
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "uRotscale[uOAM[fSpriteIndex].Rotscale]" "fRotscale")
foreach(field "Size|fSprite0.xy" "OBJMode|fSprite0.z" "Type|fSprite0.w" "PalOffset|fSprite1.x" "TileOffset|fSprite1.y"
        "TileStride|fSprite1.z" "Rotscale|fSprite1.w" "BGPrio|fSprite2.x" "Mosaic|(fSprite2.y != 0)")
  string(REPLACE "|" ";" field "${field}")
  list(GET field 0 from)
  list(GET field 1 to)
  ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "uOAM[fSpriteIndex].${from}" "${to}")
endforeach()
# HD pictures (ffcc_hd_sprites.inc): the enlarged picture, premultiplied, read between its texels.
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "void main()\n{\n    vec4 col, flags = vec4(0);\n" [=[
flat in int fHdAt;
uniform sampler2D HdTex, HdArtTex, HdFineTex;
uniform float uHdArtUp;
uniform bool uHdSoft; // (the pictures' edges, over what the sprites behind them left: soft_edges())

vec4 HdSpritePixel(vec2 coord)
{
    if (fHdAt >= 0x40000000) // (a map's picture with twice the pixels, each one whole)
    {
        ivec2 from = ivec2(fHdAt & 0xFFFF, (fHdAt >> 16) & 0x3FFF);
        return texelFetch(HdFineTex, from + clamp(ivec2(floor(coord * 2.0)), ivec2(0), fSprite0.xy * 2 - 1), 0);
    }
    int n = abs(fHdAt) - 1;
    vec2 at = vec2(float(n & 0xFFFF), float(n >> 16));
    if (fHdAt < 0) // (our own drawings: the pieces lie on their sheet as they do on the screen)
    {
        vec4 a = texture(HdArtTex, (at + coord * uHdArtUp) / vec2(textureSize(HdArtTex, 0)));
        return a.a == 0.0 ? vec4(0.0) : vec4(a.rgb / a.a, a.a);
    }
    vec2 p = clamp(coord * 4.0, vec2(0.5), vec2(fSprite0.xy) * 4.0 - 0.5);
    vec4 c = texture(HdTex, (at + p) / vec2(4096.0, 2048.0));
    return c.a == 0.0 ? vec4(0.0) : vec4(c.rgb / c.a, c.a);
}

void main()
{
    vec4 col, flags = vec4(0);
    if (uHdSoft && (fHdAt == 0 || fSprite0.z != 0)) discard;
]=])
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "        col = GetSpritePixel(fSpriteIndex, coord);\n"
  "        col = fHdAt != 0 ? HdSpritePixel(coord) : GetSpritePixel(fSpriteIndex, coord);\n")
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "    if (col.a == 0) discard;\n" [=[
    if (fHdAt != 0)
    {
        if (uHdSoft)
        {
            if (col.a < 0.02 || col.a >= 0.98) discard;
            oColor = col;
            oFlags = vec4(3.0 / 255.0, fSprite2.y != 0 ? 1.0 : 0.0, 0.0, float(fSprite2.x) / 255.0);
            return;
        }
        // (a see-through sprite or a window's shape has a hard edge)
        col.a = col.a >= (fSprite0.z == 0 ? 0.98 : 0.5) ? 1.0 : 0.0;
    }
    if (col.a == 0) discard;
]=])
ffcc_write_patched(shader_2DSpriteFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DSpriteFS.glsl)
file(READ ${MS}/OpenGL_shaders/FinalPassFS.glsl shader_FinalPassFS)
string(REPLACE "\r\n" "\n" shader_FinalPassFS "${shader_FinalPassFS}")
ffcc_patch(shader_FinalPassFS FinalPassFS.glsl "uniform sampler2DArray AuxInputTex;\n"
  "uniform sampler2DArray AuxInputTex;\nuniform int uExtra;\n")
ffcc_patch(shader_FinalPassFS FinalPassFS.glsl "    ivec4 col_main = ivec4(texture(MainInputTexA, fTexcoord.xy, 0) * 255.0) >> 2;\n    ivec4 col_sub = ivec4(texture(MainInputTexB, fTexcoord.xy, 0) * 255.0) >> 2;\n"
  "    // Engine A's picture fills the (wide) output; engine B's and the display modes' are 256 wide, in the middle.\n    float xs = (fTexcoord.x * (256.0 + 2.0 * uExtra) - uExtra) / 256.0;\n    bool sides = (xs < 0.0) || (xs > 1.0);\n    ivec4 col_main = ivec4(texture(MainInputTexA, fTexcoord.xy, 0) * 255.0) >> 2;\n    ivec4 col_sub = sides ? ivec4(0) : (ivec4(texture(MainInputTexB, vec2(xs, fTexcoord.y), 0) * 255.0) >> 2);\n")
ffcc_patch(shader_FinalPassFS FinalPassFS.glsl "texture(AuxInputTex, vec3(fTexcoord.xz, uAuxLayer))"
  "(sides ? vec4(0) : texture(AuxInputTex, vec3(xs, fTexcoord.z, uAuxLayer)))")
ffcc_write_patched(shader_FinalPassFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/FinalPassFS.glsl)
file(READ ${MS}/OpenGL_shaders/CaptureFS.glsl shader_CaptureFS)
string(REPLACE "\r\n" "\n" shader_CaptureFS "${shader_CaptureFS}")
ffcc_patch(shader_CaptureFS CaptureFS.glsl "uniform sampler2DArray InputTexB;\n"
  "uniform sampler2DArray InputTexB;\nuniform int uExtra;\nuniform int uInputAWidth;\n")
ffcc_patch(shader_CaptureFS CaptureFS.glsl "    if (uDstMode == 0)\n    {\n        // source A only\n"
  "    // (engine A's picture and the 3D are wide: the capture is of the middle 256 pixels; compute pads InputA width)\n    coordA.x = (coordA.x * 256.0 + float(uExtra)) / float(uInputAWidth);\n\n    if (uDstMode == 0)\n    {\n        // source A only\n")
ffcc_write_patched(shader_CaptureFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/CaptureFS.glsl)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_smooth_tex.glsl)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_smooth_tex.glsl ffcc_smooth_tex_body)
string(REPLACE "\r\n" "\n" ffcc_smooth_tex_body "${ffcc_smooth_tex_body}")
file(READ ${MS}/OpenGL_shaders/3DRenderFS.glsl shader_3DRenderFS)
string(REPLACE "\r\n" "\n" shader_3DRenderFS "${shader_3DRenderFS}")
ffcc_patch(shader_3DRenderFS 3DRenderFS.glsl "vec4 FinalColor()\n{\n" "${ffcc_smooth_tex_body}vec4 FinalColor()\n{\n")
# (texture filters: fPolygonAttr.z 3 is a texture drawn smoothed, set by 3DRenderVS below; + 4, + 8: its far edges left out across, down)
ffcc_patch(shader_3DRenderFS 3DRenderFS.glsl "            tcol = vec4(texture(CurTexture, texcoord)) / vec4(63,63,63,31);\n"
  "            tcol = texture(CurTexture, texcoord) * kTexScale;\n        else if ((fPolygonAttr.z & 3) == 3) // ffcc patch: smoothed\n            tcol = SmoothTexel(texcoord);\n")
ffcc_patch(shader_3DRenderFS 3DRenderFS.glsl "uniform usampler2DArray CurTexture;\n" "uniform sampler2DArray CurTexture; // ffcc patch: normalised\n")
ffcc_patch(shader_3DRenderFS 3DRenderFS.glsl "            oAttr.b = 0;\n            oAttr.a = 1;\n"
  "            oAttr.b = 0;\n            oAttr.a = 1;\n            if (((fPolygonAttr.x >> 4) & 0x3) == 3) // ffcc patch: a dark shadow volume's alpha for the lighting\n                oAttr.a = max(col.r, max(col.g, col.b)) < 0.15 ? col.a : 0.0;\n")
ffcc_write_patched(shader_3DRenderFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/3DRenderFS.glsl)
file(READ ${MS}/OpenGL_shaders/3DClearFS.glsl shader_3DClearFS)
string(REPLACE "\r\n" "\n" shader_3DClearFS "${shader_3DClearFS}")
ffcc_patch(shader_3DClearFS 3DClearFS.glsl "    oAttr.a = 1;\n" "    oAttr.a = 0.0; // ffcc patch\n")
ffcc_write_patched(shader_3DClearFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/3DClearFS.glsl)
file(READ ${MS}/OpenGL_shaders/3DClearBitmapFS.glsl shader_3DClearBitmapFS)
string(REPLACE "\r\n" "\n" shader_3DClearBitmapFS "${shader_3DClearBitmapFS}")
ffcc_patch(shader_3DClearBitmapFS 3DClearBitmapFS.glsl "    oAttr.a = 1;\n" "    oAttr.a = 0.0; // ffcc patch\n")
ffcc_write_patched(shader_3DClearBitmapFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/3DClearBitmapFS.glsl)
# 3DRenderVS: the DS's "depth equal" test (polygon attribute bit 14) passes within a margin (0x200 in Z-buffer mode, 0xFF
# in W-buffer mode); melonDS's OpenGL renderer uses plain GL_LEQUAL ("TODO: proper 'equal' depth test!" in
# GPU3D_OpenGL.cpp), so a coplanar piece a hair behind wins and loses from frame to frame: flicker (PH's cut grass,
# user report and check, 2026-11-03). Moving those polygons toward the camera by the margin lets GL_LEQUAL pass where
# the DS's test passes. OpenGL renderer only (Compute and software emulate the test exactly).
file(READ ${MS}/OpenGL_shaders/3DRenderVS.glsl shader_3DRenderVS)
string(REPLACE "\r\n" "\n" shader_3DRenderVS "${shader_3DRenderVS}")
ffcc_patch(shader_3DRenderVS 3DRenderVS.glsl "    fpos.z = (float(vPosition.z << zshift) / 8388608.0) - 1.0;\n#endif\n"
  "    fpos.z = (float(vPosition.z << zshift) / 8388608.0) - 1.0;\n#endif\n    if ((attr & 0x4000) != 0) // ffcc patch: depth-equal margin\n    {\n#ifdef WBuffer\n        fZ -= 255.0 / 16777216.0;\n#else\n        fpos.z -= 1024.0 / 16777216.0;\n#endif\n    }\n")
# Texture filters: bit 14 of the texture layer word marks a texture drawn smoothed (GPU3D_OpenGL.cpp): fPolygonAttr.z 3
# (0 is a texture read as it is; 1 and 2 the display captures, whose word has a y offset above, never -1).
ffcc_patch(shader_3DRenderVS 3DRenderVS.glsl "    int capyoffset = vPolygonAttr.y >> 16;\n    int attrz = 0;\n"
  "    int capyoffset = vPolygonAttr.y >> 16;\n    int attrz = 0;\n    int texlayer = vPolygonAttr.y & 0xFFFF; // ffcc patch: texture filters\n    if (capyoffset == -1 && texlayer != 0xFFFF && (texlayer & 0x4000) != 0)\n    {\n        attrz = 3 + ((texlayer >> 11) & 4) + ((texlayer >> 9) & 8);\n        texlayer = texlayer & 0x0FFF;\n    }\n")
ffcc_patch(shader_3DRenderVS 3DRenderVS.glsl "    fPolygonAttr = ivec3(vPolygonAttr.x, vPolygonAttr.y & 0xFFFF, attrz);\n"
  "    fPolygonAttr = ivec3(vPolygonAttr.x, texlayer, attrz); // ffcc patch\n")
ffcc_write_patched(shader_3DRenderVS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/3DRenderVS.glsl)

# The phone: OpenGL ES 3.2 copies of all of them (ours where patched above), made by gles_shaders.cmake. NTR_GLES_SHADERS
# builds the PC program with them too (the gles-test preset: NVIDIA's and AMD's drivers take ES shaders), to test the
# phone's renderer on the PC.
option(NTR_GLES_SHADERS "Use the OpenGL ES copies of melonDS's shaders on PC too (testing the phone's renderer)" OFF)
if(ANDROID OR NTR_GLES_SHADERS)
  set(GLES_SRC_DIR ${MS}/OpenGL_shaders)
  set(GLES_PATCHED_DIR ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders)
  set(GLES_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/melonds_gles/OpenGL_shaders)
  file(MAKE_DIRECTORY ${GLES_OUT_DIR})
  include(${CMAKE_CURRENT_SOURCE_DIR}/gles_shaders.cmake)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gles_shaders.cmake
               ${CMAKE_CURRENT_SOURCE_DIR}/gles_shader_fixes.cmake)
endif()

if(NOT NTR_METAL)
  set(melonds_shader_headers)
  foreach(sh ${MELONDS_SHADERS})
    set(out ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen/OpenGL_shaders/${sh}.h)
    set(in ${MS}/OpenGL_shaders/${sh}.glsl)
    if(sh MATCHES "^(2DCompositorVS|2DCompositorFS|2DSpriteVS|2DSpriteFS|FinalPassFS|CaptureFS|3DClearFS|3DClearBitmapFS|3DRenderVS|3DRenderFS)$")
      set(in ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/${sh}.glsl)
    endif()
    if(ANDROID OR NTR_GLES_SHADERS)
      set(in ${GLES_OUT_DIR}/${sh}.glsl)
    endif()
    add_custom_command(OUTPUT ${out}
      COMMAND ${CMAKE_COMMAND} -D INPUT_FILE=${in} -D OUTPUT_FILE=${out} -D VAR_NAME=${sh}
              -P ${MELONDS_DIR}/cmake/MakeEmbed.cmake
      DEPENDS ${in} ${MELONDS_DIR}/cmake/MakeEmbed.cmake
      VERBATIM)
    list(APPEND melonds_shader_headers ${out})
  endforeach()
  add_custom_target(melonds_shaders DEPENDS ${melonds_shader_headers})
  add_dependencies(melonds_core melonds_shaders)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
  target_compile_definitions(melonds_core PUBLIC ARCHITECTURE_x86_64=1)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
  target_compile_definitions(melonds_core PUBLIC ARCHITECTURE_ARM64=1)
endif()

# DSi DSP interpreter (unused by NDS games, but referenced by the DSi code that NDS.cpp links against).
add_library(melonds_teakra STATIC
  ${MS}/teakra/src/ahbm.cpp ${MS}/teakra/src/apbp.cpp ${MS}/teakra/src/btdmp.cpp ${MS}/teakra/src/disassembler.cpp
  ${MS}/teakra/src/dma.cpp ${MS}/teakra/src/timer.cpp ${MS}/teakra/src/memory_interface.cpp ${MS}/teakra/src/mmio.cpp
  ${MS}/teakra/src/parser.cpp ${MS}/teakra/src/processor.cpp ${MS}/teakra/src/teakra.cpp)
set_target_properties(melonds_teakra PROPERTIES CXX_STANDARD 17)
target_include_directories(melonds_teakra PUBLIC ${MS}/teakra/include PRIVATE ${MS}/teakra/src)
target_link_libraries(melonds_core PRIVATE melonds_teakra)

if(MSVC)
  # Third-party code: no warnings, and the GNU semantics melonDS expects (wrapping signed overflow).
  target_compile_options(melonds_core PRIVATE /w /clang:-fwrapv)
  target_compile_options(melonds_teakra PRIVATE /w)
  target_compile_definitions(melonds_core PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX _USE_MATH_DEFINES)
  target_include_directories(melonds_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/compat)
  # sha1.c detects endianness from POSIX headers only.
  set_source_files_properties(${MS}/sha1/sha1.c PROPERTIES COMPILE_DEFINITIONS
    "LITTLE_ENDIAN=1234;BIG_ENDIAN=4321;PDP_ENDIAN=3412;BYTE_ORDER=1234")
else()
  target_compile_options(melonds_core PRIVATE -w -fwrapv)
  target_compile_options(melonds_teakra PRIVATE -w)
endif()
if(WIN32)
  target_link_libraries(melonds_core PRIVATE ole32 comctl32 wsock32 ws2_32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(melonds_core PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
  target_link_libraries(melonds_teakra PRIVATE Threads::Threads)
endif()

# ---- SDL3 (zlib licence): window, input and audio for the game executable ----
# Downloaded at configure time into the build directory (not vendored).
if(FFCC_BUILD_GAME)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG "${NTR_SDL_VERSION}"
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(SDL3)

endif()
