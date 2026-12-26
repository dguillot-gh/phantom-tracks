// The OpenGL 2D sprite self-check (issue #282: on the Retroid Pocket 5's Adreno 650, driver V@0746, every sprite is drawn
// through a rotation matrix it does not have). Included into GPU2D_OpenGL.cpp, inside namespace melonDS.
//
// At start the sprite program draws a sheet of known sprites from a texture whose colours are its own coordinates, so
// each pixel read back says which texel the driver took; the CPU works out the right one. The same is done with other
// spellings of the same shader ("variants"), and the game is drawn with the fix meant for every GPU (5, the fragment
// shader reads nothing of a sprite from the uniform buffer), or another variant that is right if that one is not. The log names what came out wrong, with the matrix fitted to it. Later, a few times
// while playing, the game's own sprites are drawn with every variant and the pictures compared.
// PT_GL2D_TEST: 0 or unset automatic, 1 the original always, 2.. variant N-1 always. PT_GL2D_FAULT=1 (tests): breaks the
// original on purpose, the way the reporters' driver does.
static constexpr int kPhVariants = 8;
static const char* const kPhVariantName[kPhVariants] = {"original", "rotation from VS", "rotation >= 0", "fields copied",
    "bools as ints", "all fields from VS", "no rotation branch", "raw ivec4 buffer"};
static struct
{
    bool made = false, live = false;
    GLuint prog[kPhVariants] = {};
    int chosen = 0, force = -1;
    GLuint coordTex = 0, fb = 0, out[2] = {}, vao = 0, vbo = 0, ubo = 0, mosUbo = 0;
    int calls[2] = {}, checks = 0;
} ph282;

static int ph282_env(const char* n) { const char* v = getenv(n); return v ? atoi(v) : 0; }

static int ph282_swap(std::string& s, const std::string& from, const std::string& to)
{
    int n = 0;
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()), n++) s.replace(at, from.size(), to);
    if (!n) Log(LogLevel::Error, "GL2D check: shader text not found: %.60s\n", from.c_str());
    return n;
}

static void ph282_source(int v, std::string& vs, std::string& fs)
{
    for (std::string* s : {&vs, &fs}) s->erase(std::remove(s->begin(), s->end(), '\r'), s->end());  // (made on Windows: CRLF)
    const std::string rot = "uRotscale[uOAM[fSpriteIndex].Rotscale]", is = "uOAM[fSpriteIndex].", in = "flat in int fSpriteIndex;";
    const std::string vout = "flat out int fSpriteIndex;", vset = "    fSpriteIndex = vSpriteIndex;\n", main = "void main()\n{\n";
    // The fault, as the reporters' pictures show it: every sprite takes the rotated way, and its matrix is read at the
    // sprite's width times 64 bytes (a sprite's size) instead of its matrix number times 16.
    const bool fault = v == 0 && ph282_env("PT_GL2D_FAULT") == 1;
    if (fault) ph282_swap(fs, is + "Rotscale != -1", is + "Rotscale != -2");
    if (v == 1)
    {
        ph282_swap(vs, vout, vout + "\nflat out int fRotscale;\nflat out ivec4 fRotMatrix;");
        ph282_swap(vs, vset, vset + "    int rot = uOAM[vSpriteIndex].Rotscale;\n    fRotscale = rot;\n"
                                    "    fRotMatrix = ivec4(256, 0, 0, 256);\n    if (rot != -1) fRotMatrix = uRotscale[rot];\n");
        ph282_swap(fs, rot, "fRotMatrix");
        ph282_swap(fs, is + "Rotscale", "fRotscale");
        ph282_swap(fs, in, in + "\nflat in int fRotscale;\nflat in ivec4 fRotMatrix;");
    }
    if (v == 2) ph282_swap(fs, is + "Rotscale != -1", is + "Rotscale >= 0");
    if (v == 3)
    {
        ph282_swap(fs, is, "gOAM_");
        ph282_swap(fs, main, "ivec2 gOAM_Size;\nint gOAM_OBJMode, gOAM_Type, gOAM_PalOffset, gOAM_TileOffset, gOAM_TileStride, "
            "gOAM_Rotscale, gOAM_BGPrio;\nbool gOAM_Mosaic;\n" + main +
            "    gOAM_Size = uOAM[fSpriteIndex].Size; gOAM_OBJMode = uOAM[fSpriteIndex].OBJMode;\n"
            "    gOAM_Type = uOAM[fSpriteIndex].Type; gOAM_PalOffset = uOAM[fSpriteIndex].PalOffset;\n"
            "    gOAM_TileOffset = uOAM[fSpriteIndex].TileOffset; gOAM_TileStride = uOAM[fSpriteIndex].TileStride;\n"
            "    gOAM_Rotscale = uOAM[fSpriteIndex].Rotscale; gOAM_BGPrio = uOAM[fSpriteIndex].BGPrio;\n"
            "    gOAM_Mosaic = uOAM[fSpriteIndex].Mosaic;\n");
    }
    if (v == 4)
    {
        for (std::string* s : {&vs, &fs})
        {
            ph282_swap(*s, "    bvec2 Flip;", "    ivec2 Flip;");
            ph282_swap(*s, "    bool Mosaic;", "    int Mosaic;");
        }
        ph282_swap(vs, "uOAM[vSpriteIndex].Flip)", "bvec2(uOAM[vSpriteIndex].Flip))");
        ph282_swap(fs, "if (uOAM[fSpriteIndex].Mosaic)", "if (uOAM[fSpriteIndex].Mosaic != 0)");
    }
    if (v == 5 || v == 6)
    {
        // (the fragment shader reads nothing of the sprite from the uniform buffer)
        ph282_swap(vs, vout, vout + "\nflat out ivec4 fO0;\nflat out ivec4 fO1;\nflat out ivec4 fO2;\nflat out ivec4 fRotMatrix;");
        ph282_swap(vs, vset, vset + "    int rot = uOAM[vSpriteIndex].Rotscale;\n"
            "    fO0 = ivec4(uOAM[vSpriteIndex].Size, uOAM[vSpriteIndex].OBJMode, uOAM[vSpriteIndex].Type);\n"
            "    fO1 = ivec4(uOAM[vSpriteIndex].PalOffset, uOAM[vSpriteIndex].TileOffset, uOAM[vSpriteIndex].TileStride, rot);\n"
            "    fO2 = ivec4(uOAM[vSpriteIndex].BGPrio, uOAM[vSpriteIndex].Mosaic ? 1 : 0, 0, 0);\n"
            "    fRotMatrix = ivec4(256, 0, 0, 256);\n    if (rot != -1) fRotMatrix = uRotscale[rot];\n");
        ph282_swap(fs, rot, "fRotMatrix");
        if (v == 6)
        {
            // every sprite is drawn about its centre, the plain ones through the matrix 1
            ph282_swap(vs, "uOAM[vSpriteIndex].Flip);\n", "uOAM[vSpriteIndex].Flip) - (sprsize / 2.0);\n");
            ph282_swap(fs, "if (uOAM[fSpriteIndex].Rotscale != -1)", "");
        }
        const char* const f[9][2] = {{"Size", "fO0.xy"}, {"OBJMode", "fO0.z"}, {"Type", "fO0.w"}, {"PalOffset", "fO1.x"},
            {"TileOffset", "fO1.y"}, {"TileStride", "fO1.z"}, {"BGPrio", "fO2.x"}, {"Mosaic", "(fO2.y != 0)"}, {"Rotscale", "fO1.w"}};
        for (int i = 0; i < (v == 6 ? 8 : 9); i++) ph282_swap(fs, is + f[i][0], f[i][1]);
        ph282_swap(fs, in, in + "\nflat in ivec4 fO0;\nflat in ivec4 fO1;\nflat in ivec4 fO2;\nflat in ivec4 fRotMatrix;");
    }
    if (v == 7 || fault)
    {
        // the buffer as plain ivec4s: 0 the mask, 1-32 the matrices, then four a sprite
        ph282_swap(fs, rot, fault ? "uRaw[1 + uRaw[34 + fSpriteIndex * 4].x * 4]" : "uRaw[1 + uRaw[36 + fSpriteIndex * 4].y]");
        const char* const f[9][2] = {{"Size", "uRaw[34 + fSpriteIndex * 4].xy"}, {"OBJMode", "uRaw[35 + fSpriteIndex * 4].x"},
            {"Type", "uRaw[35 + fSpriteIndex * 4].y"}, {"PalOffset", "uRaw[35 + fSpriteIndex * 4].z"},
            {"TileOffset", "uRaw[35 + fSpriteIndex * 4].w"}, {"TileStride", "uRaw[36 + fSpriteIndex * 4].x"},
            {"Rotscale", "uRaw[36 + fSpriteIndex * 4].y"}, {"BGPrio", "uRaw[36 + fSpriteIndex * 4].z"},
            {"Mosaic", "(uRaw[36 + fSpriteIndex * 4].w != 0)"}};
        for (auto& e : f) ph282_swap(fs, is + e[0], e[1]);
        ph282_swap(fs, "uniform ubSpriteConfig\n{\n    int uVRAMMask;\n    ivec4 uRotscale[32];\n    sOAM uOAM[128];\n};",
                       "uniform ubSpriteRaw\n{\n    ivec4 uRaw[545];\n};");
    }
}

static GLuint ph282_make(int v)
{
    std::string vs = k2DSpriteVS, fs = k2DSpriteFS;
    ph282_source(v, vs, fs);
    GLuint p = 0;
    if (!OpenGL::CompileVertexFragmentProgram(p, vs, fs, std::string("sprites: ") + kPhVariantName[v],
            {{"vPosition", 0}, {"vTexcoord", 1}, {"vSpriteIndex", 2}}, {{"oColor", 0}, {"oFlags", 1}}))
        return 0;
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "SpriteTex"), 0);
    glUniform1i(glGetUniformLocation(p, "Capture128Tex"), 1);
    glUniform1i(glGetUniformLocation(p, "Capture256Tex"), 2);
    const struct { const char* n; int at; } blocks[] = {{"ubSpriteConfig", 21}, {"ubSpriteRaw", 21}, {"ubSpriteScanlineConfig", 24}};
    for (auto& b : blocks)
    {
        const GLuint i = glGetUniformBlockIndex(p, b.n);
        if (i != GL_INVALID_INDEX) glUniformBlockBinding(p, i, b.at);
    }
    return p;
}

// The first 64 sprites of `cfg` (`ubo` holds it), 128 x 128 pixels each, 8 in a row, drawn with program `p` from the
// coordinate texture and compared with the CPU's answer. Returns the sprites that are wrong; `why` describes them.
template <class Config>
static int ph282_sheet(GLuint p, const Config& cfg, int count, GLuint ubo, GLuint mosUbo, const s32* mosLines, std::string& why)
{
    const int n = std::min(count, 64), rows = (n + 7) / 8;
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "uExtra"), 384);
    glUniform1i(glGetUniformLocation(p, "uRenderTransparent"), 0);
    std::vector<float> hud(128 * 4, 0.0f);
    for (int i = 0; i < 128; i++) hud[i * 4 + 3] = 1.0f;
    glUniform4fv(glGetUniformLocation(p, "uHud"), 128, hud.data());
    glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);
    glBindBufferBase(GL_UNIFORM_BUFFER, 21, ubo);
    glBindBufferBase(GL_UNIFORM_BUFFER, 24, mosUbo);
    glBindFramebuffer(GL_FRAMEBUFFER, ph282.fb);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, 1024, 1024);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, ph282.coordTex);
    glEnable(GL_SCISSOR_TEST);
    glBindVertexArray(ph282.vao);
    glBindBuffer(GL_ARRAY_BUFFER, ph282.vbo);
    for (int r = 0; r < rows; r++)
    {
        s16 vtx[8 * 6 * 5];
        int k = 0;
        for (int i = r * 8; i < std::min(n, r * 8 + 8); i++)
        {
            const auto& sp = cfg.uOAM[i];
            const s16 x0 = s16((i & 7) * 128 - 384), x1 = s16(x0 + sp.BoundSize[0]), y1 = s16(sp.BoundSize[1]), id = s16(i);
            const s16 q[6][4] = {{x0, y1, 0, 1}, {x1, 0, 1, 0}, {x1, y1, 1, 1}, {x0, y1, 0, 1}, {x0, 0, 0, 0}, {x1, 0, 1, 0}};
            for (auto& c : q) { for (s16 e : c) vtx[k++] = e; vtx[k++] = id; }
        }
        glViewport(0, r * 128, 1024, 192);
        glScissor(0, r * 128, 1024, 128);
        glBufferSubData(GL_ARRAY_BUFFER, 0, k * sizeof(s16), vtx);
        glDrawArrays(GL_TRIANGLES, 0, k / 5);
    }
    glDisable(GL_SCISSOR_TEST);
    std::vector<u8> col(1024 * 1024 * 4), flg(1024 * 1024 * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(0, 0, 1024, rows * 128, GL_RGBA, GL_UNSIGNED_BYTE, col.data());
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    glReadPixels(0, 0, 1024, rows * 128, GL_RGBA, GL_UNSIGNED_BYTE, flg.data());
    glReadBuffer(GL_COLOR_ATTACHMENT0);

    int bad = 0;
    for (int i = 0; i < n; i++)
    {
        const auto& sp = cfg.uOAM[i];
        const bool rotated = sp.Rotscale != (u32)-1;
        if (sp.Type >= 3 || (sp.OBJMode == 3 && sp.PalOffset == 0) || (sp.Mosaic && !mosLines)) continue;
        int wrong = 0, total = 0, flagsWrong = 0;
        double sxx = 0, sxy = 0, syy = 0, sx = 0, sy = 0, s1 = 0, u[3] = {}, w[3] = {};
        for (int y = 0; y < (int)sp.BoundSize[1]; y++)
            for (int x = 0; x < (int)sp.BoundSize[0]; x++)
            {
                const size_t at = ((size_t)((i / 8) * 128 + y) * 1024 + (i & 7) * 128 + x) * 4;
                const u8 *c = &col[at], *f = &flg[at];
                const double bw = sp.BoundSize[0], bh = sp.BoundSize[1];
                double cx = x + 0.5, cy = y + 0.5;
                if (rotated) { cx -= bw / 2; cy -= bh / 2; }
                else { if (sp.Flip[0]) cx = bw - cx; if (sp.Flip[1]) cy = bh - cy; }
                if (sp.Mosaic)
                {
                    const double ymin = rotated ? -(double)sp.Size[1] / 2 : 0;
                    if (cy >= ymin) cy = std::max(cy - (y - mosLines[y]), ymin);
                }
                double tx = cx, ty = cy;
                if (rotated)
                {
                    const s32* m = cfg.uRotscale[sp.Rotscale & 31];
                    tx = (cx * m[0] + cy * m[1]) / 256 + sp.Size[0] / 2;
                    ty = (cx * m[2] + cy * m[3]) / 256 + sp.Size[1] / 2;
                }
                const bool drawn = c[3] != 0 || c[2] != 0;
                if (drawn)
                {
                    // what was drawn, for the fit: x and y from the sprite's corner, mirroring undone
                    const double px = !rotated && sp.Flip[0] ? bw - x - 0.5 : x + 0.5, py = !rotated && sp.Flip[1] ? bh - y - 0.5 : y + 0.5, pu = c[0] + 0.5, pv = c[1] + 0.5;
                    sxx += px * px; sxy += px * py; syy += py * py; sx += px; sy += py; s1++;
                    u[0] += px * pu; u[1] += py * pu; u[2] += pu; w[0] += px * pv; w[1] += py * pv; w[2] += pv;
                }
                const double e = 0.02;  // (a texel's edge may fall either way)
                if (tx - std::floor(tx) < e || tx - std::floor(tx) > 1 - e || ty - std::floor(ty) < e || ty - std::floor(ty) > 1 - e) continue;
                total++;
                const bool want = tx >= 0 && ty >= 0 && tx < sp.Size[0] && ty < sp.Size[1];
                if (want != drawn || (want && (c[0] != (int)tx || c[1] != (int)ty || c[2] != i))) wrong++;
                else if (want && sp.OBJMode != 2 && (f[3] != sp.BGPrio || (f[1] != 0) != (sp.Mosaic != 0))) flagsWrong++;
            }
        if (!wrong && !flagsWrong) continue;
        if (bad++ < 6)
        {
            char t[400];
            snprintf(t, sizeof(t), "\n    sprite %d (%dx%d type %d mode %d prio %d flip %d%d mosaic %d rot %d stride %d tile %d pal %d): %d of %d texels, %d flags wrong", i,
                sp.Size[0], sp.Size[1], sp.Type, sp.OBJMode, sp.BGPrio, sp.Flip[0], sp.Flip[1], sp.Mosaic, (int)sp.Rotscale,
                sp.TileStride, sp.TileOffset, sp.PalOffset, wrong, total, flagsWrong);
            why += t;
            // least squares: u = a x + b y + c, v = d x + e y + f
            const double d = sxx * (syy * s1 - sy * sy) - sxy * (sxy * s1 - sy * sx) + sx * (sxy * sy - syy * sx);
            if (s1 > 16 && std::fabs(d) > 1e-3)
            {
                double m[2][3];
                for (int k = 0; k < 2; k++)
                {
                    const double* q = k ? w : u;
                    m[k][0] = (q[0] * (syy * s1 - sy * sy) - sxy * (q[1] * s1 - sy * q[2]) + sx * (q[1] * sy - syy * q[2])) / d;
                    m[k][1] = (sxx * (q[1] * s1 - q[2] * sy) - q[0] * (sxy * s1 - sy * sx) + sx * (sxy * q[2] - q[1] * sx)) / d;
                    m[k][2] = (sxx * (syy * q[2] - sy * q[1]) - sxy * (sxy * q[2] - q[1] * sx) + q[0] * (sxy * sy - syy * sx)) / d;
                }
                snprintf(t, sizeof(t), "; drawn with matrix (%.0f %.0f %.0f %.0f) + (%.1f %.1f), pixels %.0f", m[0][0] * 256, m[0][1] * 256,
                    m[1][0] * 256, m[1][1] * 256, m[0][2], m[1][2], s1);
                why += t;
                double best = 1e9; int bi = -1;
                for (int k = 0; k < 32 + 128 * 4; k++)  // (the matrices, then the sprites, four rows each)
                {
                    const s32* q = cfg.uRotscale[0] + k * 4;
                    const double dd = std::fabs(q[0] - m[0][0] * 256) + std::fabs(q[1] - m[0][1] * 256) + std::fabs(q[2] - m[1][0] * 256) + std::fabs(q[3] - m[1][1] * 256);
                    if (dd < best) best = dd, bi = k;
                }
                if (bi < 32) snprintf(t, sizeof(t), "; nearest is matrix %d (off by %.0f)", bi, best);
                else snprintf(t, sizeof(t), "; nearest is row %d of sprite %d (off by %.0f)", bi & 3, (bi - 32) / 4, best);
                why += t;
                const s32* q = cfg.uRotscale[0] + sp.Size[0] * 16;
                const double dw = std::fabs(q[0] - m[0][0] * 256) + std::fabs(q[1] - m[0][1] * 256) + std::fabs(q[2] - m[1][0] * 256) + std::fabs(q[3] - m[1][1] * 256);
                snprintf(t, sizeof(t), "; the entry at width x 64 bytes is off by %.0f", dw);
                why += t;
            }
        }
    }
    return bad;
}

// After the sprite program is made (once per GL context): the variants, the known sprites, the choice.
template <class Config>
static void ph282_init(GLuint& shader, GLint& transLoc)
{
    ph282 = {};
    ph282.made = true;
    Log(LogLevel::Info, "GL2D check: %s, %s\n", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
    for (int v = 0; v < kPhVariants; v++) ph282.prog[v] = ph282_make(v);

    std::vector<u8> px(1024 * 512 * 4);
    for (int y = 0; y < 512; y++) for (int x = 0; x < 1024; x++)
    {
        u8* c = &px[(y * 1024 + x) * 4];
        c[0] = x & 63; c[1] = y & 63; c[2] = u8((y >> 6) * 16 + (x >> 6)); c[3] = 255;
    }
    const auto tex = [](GLuint& t, int w, int h, const void* data)
    {
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    };
    glActiveTexture(GL_TEXTURE0);
    tex(ph282.coordTex, 1024, 512, px.data());
    tex(ph282.out[0], 1024, 1024, nullptr);
    tex(ph282.out[1], 1024, 1024, nullptr);
    glGenFramebuffers(1, &ph282.fb);
    glBindFramebuffer(GL_FRAMEBUFFER, ph282.fb);
    const GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    for (int k = 0; k < 2; k++) glFramebufferTexture2D(GL_FRAMEBUFFER, bufs[k], GL_TEXTURE_2D, ph282.out[k], 0);
    glDrawBuffers(2, bufs);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenVertexArrays(1, &ph282.vao);
    glBindVertexArray(ph282.vao);
    glGenBuffers(1, &ph282.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, ph282.vbo);
    glBufferData(GL_ARRAY_BUFFER, 8 * 6 * 5 * sizeof(s16), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribIPointer(0, 2, GL_SHORT, 10, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribIPointer(1, 2, GL_SHORT, 10, (void*)4);
    glEnableVertexAttribArray(2); glVertexAttribIPointer(2, 1, GL_SHORT, 10, (void*)8);

    // The known sprites: 32 different matrices, every field a value of its own.
    static Config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.uVRAMMask = 255;
    for (int k = 0; k < 32; k++)
    {
        const double a = 0.15 + k * 0.19, s = 200 + k * 9;
        cfg.uRotscale[k][0] = (s32)std::lround(std::cos(a) * s); cfg.uRotscale[k][1] = (s32)std::lround(-std::sin(a) * s);
        cfg.uRotscale[k][2] = (s32)std::lround(std::sin(a) * s); cfg.uRotscale[k][3] = (s32)std::lround(std::cos(a) * s);
    }
    const int sizes[6] = {64, 32, 16, 8, 64, 32};
    for (int i = 0; i < 64; i++)
    {
        auto& sp = cfg.uOAM[i];
        const bool rotated = i % 3 == 2;
        sp.Position[0] = 5 + i; sp.Position[1] = 7 + i;
        sp.Size[0] = sizes[i % 6]; sp.Size[1] = sizes[(i / 6 + i) % 6];
        for (int k = 0; k < 2; k++) sp.BoundSize[k] = sp.Size[k] << (rotated && (i & 1) ? 1 : 0);
        if (!rotated) { sp.Flip[0] = (i >> 2) & 1; sp.Flip[1] = (i >> 3) & 1; }
        sp.OBJMode = i % 7 == 3 ? 1 : 0; sp.Type = i % 2; sp.PalOffset = (i % 16) * 16;
        sp.TileOffset = 0x1000 + i * 128; sp.TileStride = 256 << (i % 3); sp.Rotscale = rotated ? (u32)((i * 5) & 31) : (u32)-1;
        sp.BGPrio = (i / 2) & 3; sp.Mosaic = i % 11 == 5;
    }
    s32 mos[192];
    for (int y = 0; y < 192; y++) mos[y] = y - y % 4;
    glGenBuffers(1, &ph282.ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, ph282.ubo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(cfg), nullptr, GL_STREAM_DRAW);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(cfg), &cfg);
    glGenBuffers(1, &ph282.mosUbo);
    glBindBuffer(GL_UNIFORM_BUFFER, ph282.mosUbo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(mos), mos, GL_STREAM_DRAW);

    bool right[kPhVariants] = {};
    for (int v = 0; complete && v < kPhVariants; v++)
    {
        if (!ph282.prog[v]) { Log(LogLevel::Info, "GL2D check: %d %s: DOES NOT COMPILE\n", v, kPhVariantName[v]); continue; }
        std::string why;
        const int bad = ph282_sheet(ph282.prog[v], cfg, 64, ph282.ubo, ph282.mosUbo, mos, why);
        Log(LogLevel::Info, "GL2D check: %d %s: %s, %d of 64 known sprites wrong%s\n", v, kPhVariantName[v], bad ? "WRONG" : "right", bad, why.c_str());
        right[v] = !bad;
    }
    // (5 is the fix meant for every GPU, so it is the one to try; the others only where it is not right)
    int first = -1;
    for (int v : {5, 6, 7, 1, 3, 4, 2, 0}) if (first < 0 && right[v]) first = v;
    const int mode = ph282_env("PT_GL2D_TEST");
    ph282.chosen = mode >= 1 && mode <= kPhVariants && ph282.prog[mode - 1] ? mode - 1 : first >= 0 ? first : 5;
    if (!ph282.prog[ph282.chosen]) { ph282.chosen = 0; ph282.prog[0] = shader; }
    Log(LogLevel::Info, "GL2D check: the game's sprites are drawn with %d %s (%s)%s, gl error 0x%x\n", ph282.chosen, kPhVariantName[ph282.chosen],
        mode ? "set by hand" : "chosen", complete ? "" : ", NO FRAMEBUFFER", glGetError());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);
    if (shader != ph282.prog[ph282.chosen]) glDeleteProgram(shader);
    shader = ph282.prog[ph282.chosen];
    transLoc = glGetUniformLocation(shader, "uRenderTransparent");
}

// Whether this section's sprites are to be compared now: a few times while playing, per screen.
static bool ph282_due(int unit, int sprites, int yend)
{
    if (!ph282.made || ph282.live || yend < 192 || sprites < 3) return false;
    const int c = ++ph282.calls[unit];
    return ph282.checks < 24 && (c == 60 || c == 300 || c == 900 || (c % 1800 == 0));
}
