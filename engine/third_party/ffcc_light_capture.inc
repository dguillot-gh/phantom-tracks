// ffcc patch: the scene for the real-time lighting (runtime/include/ntr/light_capture.h).
bool FfccLightCapture = false;
FfccLightScene FfccLightScenes[kLightReal + kLightReplayed];
static int ffcc_light_at[2] = {-1, -1};   // the scene being built: the game's, the interpolation's (-1: the next one begins)
static int ffcc_light_next[2] = {0, 0};
static uint32_t ffcc_light_serial = 0;

static FfccLightScene& ffcc_light_scene()
{
    const int r = FfccGxReplaying ? 1 : 0;
    if (ffcc_light_at[r] < 0)
    {
        ffcc_light_at[r] = r ? kLightReal + ffcc_light_next[1] : ffcc_light_next[0];
        ffcc_light_next[r] = (ffcc_light_next[r] + 1) % (r ? kLightReplayed : kLightReal);
        FfccLightScenes[ffcc_light_at[r]].begin(++ffcc_light_serial);
    }
    return FfccLightScenes[ffcc_light_at[r]];
}

static void ffcc_light_camera(const s32* m)
{
    FfccLightScene& s = ffcc_light_scene();
    if (s.camera_ok) return;
    memcpy(s.camera, m, sizeof s.camera);
    s.camera_ok = true;
}

static void ffcc_light_poly(const Vertex* v, int n, const s32* proj, const u32* viewport, int squeeze, u32 attr, u32 texparam, u32 texpal)
{
    if (proj[11] == 0 || proj[3] != 0 || proj[7] != 0) return; // (not in perspective: the HUD, fades, menus)
    FfccLightScene& s = ffcc_light_scene();
    if (!s.projection_ok)
    {
        memcpy(s.projection, proj, sizeof s.projection);
        for (int i = 0; i < 6; i++) s.viewport[i] = viewport[i];
        s.squeeze = squeeze;
        s.projection_ok = true;
    }
    else if (memcmp(s.projection, proj, sizeof s.projection) != 0) return;
    if (s.polys.size() >= 8192) return;
    FfccLightPoly p;
    for (int i = 0; i < 4; i++)
    {
        const Vertex& c = v[i < n ? i : n - 1];
        p.pos[i][0] = c.Position[0], p.pos[i][1] = c.Position[1], p.pos[i][2] = c.Position[3];
        p.tex[i][0] = c.TexCoords[0], p.tex[i][1] = c.TexCoords[1];
    }
    for (int k = 0; k < 3; k++) p.color[k] = (uint8_t)(v[0].Color[k] >> 12);
    p.attr = attr, p.texparam = texparam, p.texpal = texpal, p.n = (uint8_t)n;
    s.polys.push_back(p);
}

static u32 ffcc_light_tag() // (for a stored polygon's attributes; 0: no scene)
{
    const int at = ffcc_light_at[FfccGxReplaying ? 1 : 0];
    return FfccLightCapture && at >= 0 ? (u32)(at + 1) << 8 : 0;
}

static void ffcc_light_flush() { ffcc_light_at[FfccGxReplaying ? 1 : 0] = -1; }
