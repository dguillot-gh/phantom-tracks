// Declarations for our patches to melonDS's GPU3D.cpp and NDSCart.cpp (applied at configure time, see
// third_party/CMakeLists.txt).
#pragma once

#include "types.h"
#include "ntr/hd_art.hpp"
#include "ntr/link_sprites.hpp"

namespace melonDS {
// Called for every GX command FIFO entry the geometry engine executes (not while replaying).
extern void (*FfccGxCommandHook)(void* context, u8 command, u32 param);
// Called at the end of every VBlank; `flushed` when it swapped in a new polygon list (not while replaying).
extern void (*FfccGxVBlankHook)(void* context, bool flushed);
extern void* FfccGxCommandHookContext;  // passed to both hooks
// While set, the geometry engine raises no GX FIFO interrupts or DMA requests (commands fed to it by the runtime).
extern bool FfccGxReplaying;
// The console's own geometry engine. Any other one (gx_ahead.hpp) replays scenes on another thread meanwhile, and keeps to
// its own: it touches nothing of the console's, and reads these, set before it starts: whether its scenes are widened, and
// what the previous scene used of polygon and vertex RAM (FfccSceneBase, for FfccStableUV). FfccOtherIris: FfccIris of the
// scene it replayed.
class GPU3D;
extern GPU3D* FfccGxLive;
extern bool FfccOtherWide;
extern int FfccOtherBase[2], FfccSceneBase[2], FfccOtherIris[2];
// Widescreen: extra pixels on each side of the top screen's picture, at 1x (0 = 4:3). The geometry engine widens a
// full-screen viewport by it, and the OpenGL renderer's 3D texture, engine A's 2D (sprites, composite) and the final
// output follow (with the 256 DS pixels in the middle). Set before the renderer is made.
extern int FfccWideExtra;
// The HUD (engine A's sprite clusters at the screen's side edges): moved to the edges of the wide picture when
// FfccHudEdges, and scaled by FfccHudScale percent about the screen's corner.
extern int FfccHudEdges, FfccHudScale;
// GPU2D_OpenGL.cpp: the HUD clusters it moved this frame (x0, y0, x1, y1 in DS pixels before the move, x offset).
extern int FfccHudMoved[32][5];
extern int FfccHudMovedCount;
// Frames since the game's HUD (a sprite at a side edge, top or bottom band) was last on engine A's screen (st patch).
extern int FfccHudSeen;
// GPU3D_OpenGL.cpp / GPU3D_Compute.cpp: called with the finished 3D picture (colour texture, depth texture or 0, width,
// height, scale) before engine A composites it, in the GL context (engine/runtime/src/gl_cinema.cpp).
extern void (*FfccPost3DHook)(void*, unsigned, unsigned, int, int, int);
extern void* FfccPost3DContext;
// GPU3D_OpenGL.cpp: the emulated frame's own 3D is not drawn while FfccMaySkip3D (every picture shown has its 3D from
// GlBetween, which sets FfccShown3D); FfccOwed3D: the renderer's 3D output is not the latest scene for that.
extern bool FfccMaySkip3D, FfccOwed3D, FfccShown3D;
// The HUD's clusters go to their side in the top and bottom bands, the bottom bar stays with the Menu button.
extern int FfccHudSides;
// Where the game has its HUD (ntr::HudProfile): 1 the Menu button at the right, 2 clusters hanging from the top edge,
// 4 the hearts at the top left show the HUD is up.
extern int FfccHudProfile;
// 1: a cluster at a side edge in the middle band goes to that edge too (ntr::set_hud_edge_controls: a vehicle's
// controls). 2: that, and all sprites in the left 48 columns go to the left edge (a tall gauge there). 3: those in the
// right 48 columns to the right edge too.
extern int FfccHudEdgeMid;
// With 2: the column's sprites above row 150 (the gauge) stay this many DS pixels in from the edge, clear of the phone's
// own buttons there. With 0: all that goes to the left edge does.
extern int FfccHudColumnIn;
// A cutscene's letterbox window counts as open on every row: no bars (ntr::set_no_letterbox).
extern int FfccNoBars;
extern int FfccVeilEven;
// Where the picture of a door's closing circle is in the scene shown, left and right in DS pixels (none: equal): on the
// widescreen sides the compositor draws black beyond it. FfccIrisNow: the same of the scene being built. A replay measures
// its own, and gives the game's back. FfccIrisShown: of the 3D picture the compositor has, taken as that is rendered (the
// last lines of a frame are put together after the next scene is in: its circle beside this picture left strips open).
extern int FfccIris[2], FfccIrisShown[2], FfccIrisNow[3];
extern int FfccFullBars;
// GPU2D_OpenGL.cpp: layer jobs (ntr::LayerJob), set between frames: job k draws engine FfccLayerJobEngine[k]'s layers
// FfccLayerJobMask[k] (bits 0-3 BG, 4 sprites, 5 backdrop kept, 6 no bitmaps) into FfccLayerJobTex[k], a one-layer
// GL_TEXTURE_2D_ARRAY of FfccLayerJobW x FfccLayerJobH texels; FfccLayerJobDone[k] is set when its last line is drawn.
extern int FfccLayerJobCount;
extern int FfccLayerJobEngine[16], FfccLayerJobMask[16], FfccLayerJobDone[16];
extern unsigned FfccLayerJobTex[16];
extern int FfccLayerJobW[16], FfccLayerJobH[16];
// A new renderer: the jobs' textures deleted (`names_valid`: the GL context they were made in is current) or forgotten.
void FfccLayerJobsReset(bool names_valid);
// GPU3D.cpp: a full-screen viewport follows the scene's wide state each frame (VBlank).
extern int FfccWideFollowScene;
// Stable texture mapping: quads with texture coordinates no perspective transform fits are cut into a grid.
extern int FfccStableUV;
// GPU3D_Texcache.h (OpenGL renderer): the texture filter (ntr::TextureFilter: 0 off, 1 smooth, 2-4 xBR, 5-7 HQx).
extern int FfccTexFilter;
// GPU2D_OpenGL.cpp: the 2D sprites as our own drawings (ntr::VideoSettings::hd_sprites, ffcc_hd_sprites.inc).
extern int FfccHdSprites;
extern const ntr::HdArtSheet* FfccHdArt;  // our own drawings of some of them (ntr/hd_art.hpp)
// GPU3D_Texcache.h (OpenGL and Compute): Link's clothes (0 original, 1 red, 2 blue, 3 purple).
extern int FfccLinkCostume;
extern void (*FfccLinkCostumeSwap)(u32* buf, u32 width, u32 height, u32 fmt, int choice);
extern const ntr::LinkSprites* FfccLinkSprites;  // his head on the maps (GPU2D_OpenGL.cpp, ntr/link_sprites.hpp)
// NDSCart.cpp: cartridge transfers without gaps, at 4 cycles a word.
extern bool FfccFastCart;
// GPU.cpp: the renderers' CPU time (ns) since last taken, measured while FfccRenderTiming is set (frame timing log).
extern long long FfccRenderNs;
extern int FfccRenderTiming;
// GPU.cpp: what each texture slot (128 KB) held when its memory was taken away: read there while no bank is mapped.
extern u8 FfccTexKept[4][128 * 1024];
extern bool FfccTexKeptOn[4];
}  // namespace melonDS
