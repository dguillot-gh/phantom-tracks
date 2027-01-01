    // MMPX (Morgan McGuire and Mara Gagiu, "MMPX Style-Preserving Pixel Art Magnification", 2021; MIT): the four pixels
    // J K / L M that the pixel E becomes, from those round it. Only colours that are there already, never a mixture.
    // Written in what C++ and GLSL have in common: fine_pixels.hpp and the shader in ffcc_hd_sprites.inc both take it from
    // here. P(x, y): the colour so far from E, as a number; light(c): how light it is (nothing at all is the lightest).
    int A = P(-1, -1), B = P(0, -1), C = P(1, -1), D = P(-1, 0), E = P(0, 0), F = P(1, 0), G = P(-1, 1), H = P(0, 1), I = P(1, 1);
    int J = E, K = E, L = E, M = E;
    if (A != E || B != E || C != E || D != E || F != E || G != E || H != E || I != E)
    {
        int N = P(0, -2), S = P(0, 2), Q = P(-2, 0), R = P(2, 0);
        int lb = light(B), ld = light(D), le = light(E), lf = light(F), lh = light(H);
        // 1:1 slopes
        if (D == B && D != H && D != F && (le >= ld || E == A) && (E == A || E == C || E == G) && (le < ld || A != D || E != N || E != Q)) J = D;
        if (B == F && B != D && B != H && (le >= lb || E == C) && (E == A || E == C || E == I) && (le < lb || C != B || E != N || E != R)) K = B;
        if (H == D && H != F && H != B && (le >= lh || E == G) && (E == A || E == G || E == I) && (le < lh || G != H || E != S || E != Q)) L = H;
        if (F == H && F != B && F != D && (le >= lf || E == I) && (E == C || E == G || E == I) && (le < lf || I != H || E != R || E != S)) M = F;
        // where lines meet
        if (E != F && E == C && E == I && E == D && E == Q && F == B && F == H && F != P(3, 0)) { K = F; M = F; }
        if (E != D && E == A && E == G && E == F && E == R && D == B && D == H && D != P(-3, 0)) { J = D; L = D; }
        if (E != H && E == G && E == I && E == B && E == N && H == D && H == F && H != P(0, 3)) { L = H; M = H; }
        if (E != B && E == A && E == C && E == H && E == S && B == D && B == F && B != P(0, -3)) { J = B; K = B; }
        if (lb < le && E == G && E == H && E == I && E == S && E != A && E != D && E != C && E != F) { J = B; K = B; }
        if (lh < le && E == A && E == B && E == C && E == N && E != D && E != G && E != I && E != F) { L = H; M = H; }
        if (lf < le && E == A && E == D && E == G && E == Q && E != B && E != C && E != I && E != H) { K = F; M = F; }
        if (ld < le && E == C && E == F && E == I && E == R && E != B && E != A && E != G && E != H) { J = D; L = D; }
        // 2:1 slopes
        if (H != B)
        {
            if (H != A && H != E && H != C)
            {
                if (H == G && H == F && H == R && H != D && H != P(2, -1)) L = M;
                if (H == I && H == D && H == Q && H != F && H != P(-2, -1)) M = L;
            }
            if (B != I && B != G && B != E)
            {
                if (B == A && B == F && B == R && B != D && B != P(2, 1)) J = K;
                if (B == C && B == D && B == Q && B != F && B != P(-2, 1)) K = J;
            }
        }
        if (F != D)
        {
            if (D != I && D != E && D != C)
            {
                if (D == A && D == H && D == S && D != B && D != P(1, 2)) J = L;
                if (D == G && D == B && D == N && D != H && D != P(1, -2)) L = J;
            }
            if (F != E && F != A && F != G)
            {
                if (F == C && F == H && F == S && F != B && F != P(-1, 2)) K = M;
                if (F == I && F == B && F == N && F != H && F != P(-1, -2)) M = K;
            }
        }
    }
