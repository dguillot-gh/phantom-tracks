// The console round the two screens, drawn by a fragment shader (no pictures): folding handhelds with the proportions of
// a DS, a DS Lite, a DSi and a DSi XL, in the frame's colours (frame_colors.hpp), their buttons pushed in as the player
// does. Their input is the point in DS pixels (layout.hpp, ph::console); the screens' places are left black.
// Each is the common part and the model's own. (In pieces: some compilers take no string over 16 KB.)
#pragma once

namespace ntr {
inline const char* const kConsoleCommon[] = {
R"(
// La consola como marco: lo comun a los cuatro modelos (DS, Lite, DSi, DSi XL). Portatil plegable abierta, de frente.
// El programa compila este archivo + el de un modelo (que trae las piezas y main), uno detras del otro.
// GLSL ES 3.00 / GLSL 3.30 core. Sin texturas. 1 u = 1 pixel de DS.
in vec2 vP;          // posicion en u: (0,0) esquina sup. izq. de la consola; +y abajo
out vec4 oColor;     // color y alfa sin premultiplicar
uniform int uFinish; // 0 dorado, 1 negro, 2 blanco, 3 plata, 4 rojo, 5 azul, 6 celeste, 7 rosa, 8 verde
uniform int uPressed;
uniform float uSeconds;

const vec2 LT = vec2(-0.6247, -0.7809);   // hacia la luz (arriba a la izquierda)

// ---------------------------------------------------------------- estado del pixel
bool bA, bB, bSel, bSta, bRt, bLf, bUp, bDn, bR, bL, bX, bY;
// material: plastico, lo que suma la luz, tintas, cristal, color de la sombra (>1 = ese canal se apaga mas), LED apagado
vec3 mAlb, mHi, mTinta, mTintaCh, mVidrio, mCalido, mApagado;
float mKn, mKs, mTope, mGrab, mGrano, mDk;
vec3 mPz, mPzHi;    // plastico de las piezas de otro color (los botones grises de la DS)
float mOscuro;      // 1 en los acabados oscuros (tinta clara), 0 en los claros
float gTone;        // tono del plastico
float gL;           // luz con signo (relieve)
float gSh;          // sombra arrojada / oclusion
float gDk;          // huecos y ranuras
float gGr;          // cuanto grano lleva (menos en botones)
float gReb;         // el azul de la noche en los cantos de abajo y de la derecha
float gPz;          // cuanto es pieza de otro color
vec3 gOvr;          // lo que no es plastico (cristal, agujeros, tinta, LED)
float gOvA;
vec4 gHalo;
float gGrab;        // brillo de canto de lo grabado

// ---------------------------------------------------------------- utilidades
float cv(float d, float px) { return clamp(0.5 - d / px, 0.0, 1.0); }

// caja redondeada: (distancia, gradiente hacia afuera)
vec3 rb(vec2 p, vec2 c, vec2 h, float r) {
    vec2 q = p - c;
    vec2 s = vec2(q.x < 0.0 ? -1.0 : 1.0, q.y < 0.0 ? -1.0 : 1.0);
    vec2 a = abs(q) - h + r;
    if (a.x > 0.0 && a.y > 0.0) { float l = length(a); return vec3(l - r, s * a / max(l, 1e-4)); }
    if (a.x > a.y) return vec3(a.x - r, s.x, 0.0);
    return vec3(a.y - r, 0.0, s.y);
}
// caja con radio distinto arriba y abajo
vec3 rb2(vec2 p, vec2 c, vec2 h, float rt, float rbm) {
    return rb(p, c, h, (p.y < c.y) ? rt : rbm);
}
// chaflan de un borde elevado: 1 en el borde, 0 a w hacia adentro (solo dentro, con su cobertura)
float bv(float d, float w, float px) { return clamp(1.0 + d / w, 0.0, 1.0) * cv(d, px); }
// la misma banda, por fuera del borde
float bo(float d, float w, float px) { return clamp(1.0 - d / w, 0.0, 1.0) * cv(-d, px); }
// linea fina que conserva su peso cuando el pixel es mas grande que ella
float ln(float d, float w, float px) {
    float ww = max(w, 0.62 * px);
    return exp(-(d * d) / (ww * ww)) * (w / ww);
}
float sg(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}
// arco: centro en el origen, direccion media ang (pantalla, +y abajo), media abertura ap, radio r
float ar(vec2 q, float ang, float ap, float r) {
    vec2 d = vec2(cos(ang), sin(ang));
    vec2 w = vec2(dot(q, d), abs(q.x * d.y - q.y * d.x));
    float a = atan(w.y, w.x);
    if (a < ap) return abs(length(w) - r);
    return length(w - r * vec2(cos(ap), sin(ap)));
}
// grano del satinado
float h21(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(h21(i), h21(i + vec2(1.0, 0.0)), f.x), mix(h21(i + vec2(0.0, 1.0)), h21(i + vec2(1.0, 1.0)), f.x), f.y);
}

// ---------------------------------------------------------------- letras (alto 1, de -0.5 a 0.5)
// 0 A, 1 B, 2 X, 3 Y, 4 S, 5 T, 6 R, 7 E, 8 L, 9 C, 10 P, 11 O, 12 W
float glifo(int k, vec2 p) {
    float d = 9.0;
    if (k == 0) {
        d = min(sg(p, vec2(-0.40, 0.5), vec2(0.0, -0.5)), sg(p, vec2(0.0, -0.5), vec2(0.40, 0.5)));
        d = min(d, sg(p, vec2(-0.25, 0.19), vec2(0.25, 0.19)));
    } else if (k == 1) {
        d = sg(p, vec2(-0.30, -0.5), vec2(-0.30, 0.5));
        d = min(d, sg(p, vec2(-0.30, -0.5), vec2(0.06, -0.5)));
        d = min(d, sg(p, vec2(-0.30, -0.03), vec2(0.09, -0.03)));
        d = min(d, sg(p, vec2(-0.30, 0.5), vec2(0.09, 0.5)));
        d = min(d, ar(p - vec2(0.06, -0.265), 0.0, 1.5708, 0.235));
        d = min(d, ar(p - vec2(0.09, 0.235), 0.0, 1.5708, 0.265));
    } else if (k == 2) {
        d = min(sg(p, vec2(-0.37, -0.5), vec2(0.37, 0.5)), sg(p, vec2(0.37, -0.5), vec2(-0.37, 0.5)));
    } else if (k == 3) {
        d = min(sg(p, vec2(-0.39, -0.5), vec2(0.0, 0.03)), sg(p, vec2(0.39, -0.5), vec2(0.0, 0.03)));
        d = min(d, sg(p, vec2(0.0, 0.03), vec2(0.0, 0.5)));
    } else if (k == 4) {
        vec2 q = vec2(p.x / 1.16, p.y);
        d = min(ar(q - vec2(0.0, -0.25), 3.7088, 2.1380, 0.25), ar(q - vec2(0.0, 0.25), 0.5672, 2.1380, 0.25));
    } else if (k == 5) {
        d = min(sg(p, vec2(-0.34, -0.5), vec2(0.34, -0.5)), sg(p, vec2(0.0, -0.5), vec2(0.0, 0.5)));
    } else if (k == 6) {
        d = sg(p, vec2(-0.29, -0.5), vec2(-0.29, 0.5));
        d = min(d, sg(p, vec2(-0.29, -0.5), vec2(0.04, -0.5)));
        d = min(d, sg(p, vec2(-0.29, 0.0), vec2(0.04, 0.0)));
        d = min(d, ar(p - vec2(0.04, -0.25), 0.0, 1.5708, 0.25));
        d = min(d, sg(p, vec2(0.04, 0.0), vec2(0.31, 0.5)));
    } else if (k == 7) {
        d = sg(p, vec2(-0.27, -0.5), vec2(-0.27, 0.5));
        d = min(d, sg(p, vec2(-0.27, -0.5), vec2(0.27, -0.5)));
        d = min(d, sg(p, vec2(-0.27, 0.0), vec2(0.19, 0.0)));
        d = min(d, sg(p, vec2(-0.27, 0.5), vec2(0.27, 0.5)));
    } else if (k == 8) {
        d = min(sg(p, vec2(-0.25, -0.5), vec2(-0.25, 0.5)), sg(p, vec2(-0.25, 0.5), vec2(0.27, 0.5)));
    } else if (k == 9) {
        d = sg(p, vec2(-0.30, -0.2), vec2(-0.30, 0.2));
        d = min(d, ar(p - vec2(0.0, -0.2), 4.4070, 1.2654, 0.30));
        d = min(d, ar(p - vec2(0.0, 0.2), 1.8762, 1.2654, 0.30));
    } else if (k == 10) {
        d = sg(p, vec2(-0.28, -0.5), vec2(-0.28, 0.5));
        d = min(d, sg(p, vec2(-0.28, -0.5), vec2(0.03, -0.5)));
        d = min(d, sg(p, vec2(-0.28, 0.04), vec2(0.03, 0.04)));
        d = min(d, ar(p - vec2(0.03, -0.23), 0.0, 1.5708, 0.27));
    } else if (k == 11) {
        d = min(sg(p, vec2(-0.31, -0.19), vec2(-0.31, 0.19)), sg(p, vec2(0.31, -0.19), vec2(0.31, 0.19)));
        d = min(d, ar(p - vec2(0.0, -0.19), 4.7124, 1.5708, 0.31));
        d = min(d, ar(p - vec2(0.0, 0.19), 1.5708, 1.5708, 0.31));
    } else {
        d = min(sg(p, vec2(-0.50, -0.5), vec2(-0.26, 0.5)), sg(p, vec2(-0.26, 0.5), vec2(0.0, -0.32)));
)",
R"(
        d = min(d, min(sg(p, vec2(0.0, -0.32), vec2(0.26, 0.5)), sg(p, vec2(0.26, 0.5), vec2(0.50, -0.5))));
    }
    return d;
}

// las tres palabras: START, SELECT, POWER (6 letras cada una; la que sobra no se dibuja)
const int T_PAL[18] = int[18](4, 5, 0, 6, 5, 5,   4, 7, 8, 7, 9, 5,   10, 11, 12, 7, 6, 6);
// centro de cada letra (en altos de letra): ancho propio de cada una y pares T-A, A-R, L-E, O-W ajustados a ojo
const float X_PAL[18] = float[18](0.29, 1.22, 2.08, 3.08, 3.96, 0.0,   0.29, 1.15, 1.97, 2.73, 3.60, 4.42,
                                  0.28, 1.17, 2.22, 3.24, 4.05, 0.0);
const float ANCHO_START = 4.30;    // ancho de cada palabra, en altos de letra
const float ANCHO_SELECT = 4.76;
const float ANCHO_POWER = 4.36;

// rotulo chico (pal: 0 START, 1 SELECT, 2 POWER) que empieza en o: devuelve la cobertura de la tinta
float rotulo(vec2 p, vec2 o, int pal, float alto, float px) {
    vec2 q = (p - o) / alto;
    if (q.x < -0.4 || q.x > 5.3 || abs(q.y) > 0.85) return 0.0;
    int n = (pal == 1) ? 6 : 5;
    float d = 9.0;
    for (int i = 0; i < 6; i++) {
        if (i >= n) break;
        d = min(d, glifo(T_PAL[pal * 6 + i], q - vec2(X_PAL[pal * 6 + i], 0.0)));
    }
    float hw = max(0.58 * alto / 6.3, 0.48 * px);
    return cv(d * alto - hw, px);
}

// cruz redondeada con los rincones suavizados
vec3 cruz(vec2 p, vec2 c, float l, float w, float r) {
    vec3 a = rb(p, c, vec2(l, w), r);
    vec3 b = rb(p, c, vec2(w, l), r);
    const float K = 2.2;
    float h = clamp(0.5 + 0.5 * (b.x - a.x) / K, 0.0, 1.0);
    float d = mix(b.x, a.x, h) - K * h * (1.0 - h);
    vec2 g = mix(b.yz, a.yz, h);
    return vec3(d, g / max(length(g), 1e-4));
}

// boton: hueco, sombra y cara apenas abombada (plana con canto, nunca bola). Caja de medio lado h y radio r
// (redondo: h = (R, R), r = R). pz: cuanto es de otro color (mPz).
void botonCaja(vec2 p, vec2 c, vec2 h, float r, bool on, float pz, float px) {
    vec2 q = p - c;
    if (abs(q.x) > h.x + 8.0 || abs(q.y) > h.y + 8.0) return;
    float R = min(h.x, h.y);
    float k = R / 15.4;
    vec3 H = rb(p, c, h, r);
    float dh = H.x;
    // oclusion alrededor y sombra arrojada (menor si esta hundido)
    gSh = max(gSh, 0.34 * (1.0 - smoothstep(0.0, 3.6 * k + 0.8, dh)));
    vec2 so = (on ? 0.40 : 1.0) * vec2(2.1, 2.7) * (0.55 + 0.45 * k);
    float ds = rb(p - so, c, h, r).x;
    gSh = max(gSh, (on ? 0.36 : 0.62) * (1.0 - smoothstep(-2.2 * k - 0.4, 2.6 * k + 0.6, ds)));
    // el hueco del que sale, con su labio de luz abajo a la derecha
    float dho = dh - 0.62 * k - 0.12;
    float hole = cv(dho, px);
    gL += 0.34 * ln(dho - 0.75, 0.65, px) * max(dot(H.yz, -LT), 0.0);
    gDk = mix(gDk, on ? 0.80 : 0.60, hole);
    // la cara
    vec2 cc = c + vec2(0.0, on ? 1.0 : 0.0);
    vec3 F = rb(p, cc, h, r);
    float d = F.x;
    float a = cv(d, px);
    vec2 g = F.yz;
    float rr = clamp(1.0 + d / R, 0.0, 1.0);
    float lb = 0.44 * rr * rr * dot(g, LT);                           // abombado suave
    lb += 0.95 * bv(d, max(2.6 * k, 1.3 * px), px) * dot(g, LT);      // canto
    lb += 0.05;
    // hundido: la pared del hueco le hace sombra por arriba a la izquierda
    float dp = rb(p - vec2(1.5, 1.9) * (0.5 + 0.5 * k), cc, h, r).x;
    float pared = 0.44 * smoothstep(-1.4 - 1.6 * k, 1.6, dp);
    gTone = mix(gTone, on ? 0.90 : 1.0, a);
    gL = mix(gL, lb - (on ? 0.10 : 0.0), a);
    gSh = mix(gSh, on ? max(0.12, pared) : 0.0, a);
    gDk = mix(gDk, 0.0, a);
    gGr = mix(gGr, 0.30, a);
    gPz = mix(gPz, pz, a);
}
void boton(vec2 p, vec2 c, float R, bool on, float pz, float px) { botonCaja(p, c, vec2(R), R, on, pz, px); }

// letra grande: (tinta, brillo del canto de abajo a la derecha)
vec2 letra(int k, vec2 p, vec2 c, float alto, float px) {
    vec2 q = p - c;
    if (abs(q.x) > alto * 0.5 + 3.0 || abs(q.y) > alto * 0.5 + 3.0) return vec2(0.0);
    float hw = max(1.18 * alto / 11.6, 0.5 * px);
    float a = cv(glifo(k, q / alto) * alto - hw, px);
    float b = cv(glifo(k, (q - vec2(0.55, 0.70)) / alto) * alto - hw, px);
    return vec2(a, max(b - a, 0.0));
}

// los cuatro botones en rombo con sus letras (X arriba, A derecha, B abajo, Y izquierda)
void abxy(vec2 p, vec2 c, float D, float R, float alto, vec3 ink, float pz, float px) {
    if (abs(p.x - c.x) > D + R + 10.0 || abs(p.y - c.y) > D + R + 10.0) return;
    vec2 cXb = c + vec2(0.0, -D), cAb = c + vec2(D, 0.0), cBb = c + vec2(0.0, D), cYb = c + vec2(-D, 0.0);
    boton(p, cXb, R, bX, pz, px);
    boton(p, cYb, R, bY, pz, px);
    boton(p, cAb, R, bA, pz, px);
    boton(p, cBb, R, bB, pz, px);
    float s = alto / 11.6;
    vec2 e = vec2(0.0);
    e = max(e, letra(2, p, cXb + vec2(0.0, bX ? 1.0 : 0.0), alto, px));
    e = max(e, letra(3, p, cYb + vec2(0.0, (bY ? 1.0 : 0.0) + 0.5 * s), alto, px));
    e = max(e, letra(0, p, cAb + vec2(0.0, (bA ? 1.0 : 0.0) - 0.4 * s), alto, px));
    e = max(e, letra(1, p, cBb + vec2(0.6 * s, bB ? 1.0 : 0.0), alto, px));
    gOvr = mix(gOvr, ink, e.x); gOvA = max(gOvA, e.x);
    gGrab = max(gGrab, e.y);
}

// cruceta: medio largo L y medio ancho W del brazo; se inclina hacia el lado apretado.
// mm = (inicio, fin, medio grosor) de las cuatro rayas, desde el centro (fin 0: sin rayas); cuenco: hondura del centro
void cruceta(vec2 p, vec2 c, float L, float W, vec3 ink, vec3 mm, float cuenco, float pz, float px) {
    if (abs(p.x - c.x) > L + 12.0 || abs(p.y - c.y) > L + 12.0) return;
    float k = L / 37.6;
    float r = 3.0 * (0.4 + 0.6 * k);
    vec2 t = vec2((bRt ? 1.0 : 0.0) - (bLf ? 1.0 : 0.0), (bDn ? 1.0 : 0.0) - (bUp ? 1.0 : 0.0));
    float apr = min(dot(t, t), 1.0);
    // oclusion y sombra: del lado apretado casi no queda
    vec3 Oc = cruz(p, c, L, W, r);
    gSh = max(gSh, 0.34 * (1.0 - smoothstep(0.0, 5.0, Oc.x)));
    float lado = dot((p - c) / L, t);
    float alto = 1.0 - 0.60 * apr * smoothstep(-0.9, 0.9, lado) + 0.35 * apr * (1.0 - smoothstep(-1.0, -0.2, lado));
    vec3 Sd = cruz(p - vec2(2.4, 3.1) * alto, c, L, W, r);
    gSh = max(gSh, 0.64 * (1.0 - smoothstep(-2.6, 3.0, Sd.x)));
    // asiento: holgura de 1.2 u, con su labio de luz abajo a la derecha
    float dho = Oc.x - 1.2;
    gDk = mix(gDk, 0.62, cv(dho, px));
    gL += 0.34 * ln(dho - 0.75, 0.65, px) * max(dot(Oc.yz, -LT), 0.0);
    // cara, corrida hacia el lado apretado
    vec2 cc = c + t * 0.9;
    vec3 Cz = cruz(p, cc, L - 0.2, W - 0.2, r);
    float a = cv(Cz.x, px);
    vec2 rel = (p - cc) / L;
    float tb = clamp(1.0 + Cz.x / max(3.2, 1.3 * px), 0.0, 1.0);
    float lc = 0.95 * tb * tb * dot(Cz.yz, LT);            // canto redondeado
    lc += 0.05;
    // concavidad del centro: un cuenco suave donde descansa el pulgar
    float rc = length(p - cc);
    float ru = rc / (9.5 * k);
    float cu = ru * (1.0 - smoothstep(0.78, 1.12, ru));
    float du = -dot((p - cc) / max(rc, 1e-4), LT);
    lc += cuenco * cu * ((du > 0.0) ? 0.90 : 0.30) * du;
    lc += 0.06 * dot(t, LT);                               // la cara entera se inclina
)",
R"(
    lc -= 0.30 * clamp(dot(rel, t), -1.0, 1.0);            // y el lado hundido se apaga
    gTone = mix(gTone, 1.0 - 0.05 * apr, a);
    gL = mix(gL, lc, a);
    gSh = mix(gSh, 0.16 * apr * smoothstep(-0.2, 1.0, dot(rel, t)), a);
    gDk = mix(gDk, 0.0, a);
    gGr = mix(gGr, 0.30, a);
    gPz = mix(gPz, pz, a);
    // las 4 rayas
    if (mm.y > 0.0) {
        vec2 q = abs(p - cc);
        vec2 m = (q.x > q.y) ? q : q.yx;
        float dm = sg(m, vec2(mm.x, 0.0), vec2(mm.y, 0.0));
        float hw = max(mm.z, 0.5 * px);
        float am = cv(dm - hw, px) * a;
        vec2 q2 = abs(p - cc - vec2(0.55, 0.70));
        vec2 m2 = (q.x > q.y) ? q2 : q2.yx;
        float bm = cv(sg(m2, vec2(mm.x, 0.0), vec2(mm.y, 0.0)) - hw, px) * a;
        gOvr = mix(gOvr, ink, am); gOvA = max(gOvA, am);
        gGrab = max(gGrab, max(bm - am, 0.0));
    }
}

// agujero de bocina: v = posicion respecto a su centro
void agujero(vec2 v, float R, float px) {
    float r = length(v);
    if (r > R + 3.0) return;
    vec2 g = v / max(r, 1e-4);
    float aHo = cv(r - R, px);
    // labio: oscuro arriba a la izquierda, claro abajo a la derecha
    gL += 0.55 * ln(r - R - 0.7, 0.7, px) * dot(g, -LT);
    vec3 fondo = mAlb * (0.07 + 0.16 * smoothstep(-0.4, 1.0, dot(g, -LT)) * smoothstep(0.5, 2.2, r));
    gOvr = mix(gOvr, fondo, aHo); gOvA = max(gOvA, aHo);
}
// ranura (bocina de la DSi, microfono): capsula oscura con su labio
void ranura(vec2 p, vec2 c, vec2 h, float px) {
    if (abs(p.x - c.x) > h.x + 3.0 || abs(p.y - c.y) > h.y + 3.0) return;
    vec3 S = rb(p, c, h, min(h.x, h.y));
    float a = cv(S.x, px);
    gL += 0.50 * ln(S.x - 0.7, 0.7, px) * dot(S.yz, -LT);
    vec3 fondo = mAlb * (0.06 + 0.14 * smoothstep(-0.4, 1.0, dot(S.yz, -LT)) * smoothstep(-2.0, -0.3, S.x));
    gOvr = mix(gOvr, fondo, a); gOvA = max(gOvA, a);
}
// tope de goma: capsula o cuadradito con su volumen y su sombra
void tope(vec2 p, vec2 c, vec2 h, float r, float px) {
    if (abs(p.x - c.x) > h.x + 6.0 || abs(p.y - c.y) > h.y + 6.0) return;
    vec3 T = rb(p, c, h, r);
    float aT = cv(T.x, px);
    float TS = rb(p - vec2(1.5, 2.0), c, h, r).x;
    gSh = max(gSh, 0.44 * (1.0 - smoothstep(-2.0, 2.4, TS)) * (1.0 - aT));
    gDk = max(gDk, 0.30 * ln(T.x - 0.2, 0.5, px));
    gTone *= mix(1.0, mTope, aT);
    float tt = clamp(1.0 + T.x / 4.2, 0.0, 1.0);
    gL += aT * (0.06 + 0.80 * tt * tt * dot(T.yz, LT));
    gSh *= 1.0 - aT;
    gGr = mix(gGr, 0.45, aT);
}
// LED en capsula: enc = su color encendido; on = 0 apagado. lat: cuanto mira al frente; m: mascara de su pieza
const vec3 LED_VERDE = vec3(0.47, 0.86, 0.52);
void led(vec2 p, vec2 c, vec2 h, vec3 enc, float on, float lat, float m, float px) {
    if (abs(p.x - c.x) > h.x + 9.0 || abs(p.y - c.y) > h.y + 9.0) return;
    vec3 E = rb(p, c, h, min(h.x, h.y));
    float a = cv(E.x, px) * m;
    float pulso = 1.0 + 0.035 * sin(uSeconds * 1.9) * on;
    vec3 col = enc * (0.80 + 0.20 * lat) * pulso;
    float nuc = 1.0 - smoothstep(0.0, 1.0, abs((p.y - c.y) / max(h.y, 1e-3) + 0.10) * 1.4 + abs(p.x - c.x) / max(h.x, 1e-3) * 0.3);
    col = mix(col, mix(enc, vec3(1.0), 0.72), 0.40 * nuc);
    col = mix(mApagado * (0.70 + 0.45 * lat), col, on);
    gDk = max(gDk, 0.42 * bo(E.x, 0.8, px) * m);
    gOvr = mix(gOvr, col, a); gOvA = max(gOvA, a);
    float ha = 0.25 * exp(-max(E.x, 0.0) / 2.2) * (1.0 - a) * m * pulso * (0.55 + 0.45 * lat) * on;
    if (ha > gHalo.a) gHalo = vec4(enc, ha);
}

// ---------------------------------------------------------------- principio y fin
void inicio() {
    bA = (uPressed & 1) != 0; bB = (uPressed & 2) != 0; bSel = (uPressed & 4) != 0; bSta = (uPressed & 8) != 0;
    bRt = (uPressed & 16) != 0; bLf = (uPressed & 32) != 0; bUp = (uPressed & 64) != 0; bDn = (uPressed & 128) != 0;
    bR = (uPressed & 256) != 0; bL = (uPressed & 512) != 0; bX = (uPressed & 1024) != 0; bY = (uPressed & 2048) != 0;
    mOscuro = 0.0;
    if (uFinish == 1) {            // negro mate, azul noche: con silueta contra el mar
        mAlb = vec3(0.150, 0.155, 0.180); mHi = vec3(0.185, 0.192, 0.215); mKn = 0.60; mKs = 0.62;
        mTinta = vec3(0.76, 0.76, 0.72); mTintaCh = vec3(0.72, 0.72, 0.68); mTope = 1.16; mGrab = 0.0;
        mVidrio = vec3(0.014, 0.015, 0.019); mCalido = vec3(1.0); mGrano = 0.030; mDk = 0.80;
        mApagado = vec3(0.30, 0.21, 0.13); mOscuro = 1.0;
    } else if (uFinish == 2) {     // blanco marfil, sombra lavanda suave
        mAlb = vec3(0.958, 0.950, 0.918); mHi = vec3(0.060, 0.060, 0.066); mKn = 0.40; mKs = 0.32;
        mTinta = vec3(0.47, 0.48, 0.52); mTintaCh = vec3(0.45, 0.46, 0.50); mTope = 0.93; mGrab = 0.30;
        mVidrio = vec3(0.020, 0.021, 0.024); mCalido = vec3(1.07, 1.05, 0.88); mGrano = 0.010; mDk = 0.66;
        mApagado = vec3(0.34, 0.27, 0.20);
    } else if (uFinish == 3) {     // plata: aluminio satinado, sombra azul acero
        mAlb = vec3(0.745, 0.752, 0.766); mHi = vec3(0.150, 0.152, 0.160); mKn = 0.50; mKs = 0.46;
        mTinta = vec3(0.300, 0.318, 0.360); mTintaCh = vec3(0.285, 0.302, 0.345); mTope = 0.88; mGrab = 0.60;
        mVidrio = vec3(0.018, 0.019, 0.022); mCalido = vec3(1.10, 1.03, 0.86); mGrano = 0.022; mDk = 0.84;
        mApagado = vec3(0.30, 0.24, 0.17);
    } else if (uFinish == 4) {     // rojo tinto metalico, sombra vino
        mAlb = vec3(0.470, 0.090, 0.132); mHi = vec3(0.290, 0.115, 0.150); mKn = 0.56; mKs = 0.54;
        mTinta = vec3(0.960, 0.840, 0.800); mTintaCh = vec3(0.940, 0.820, 0.780); mTope = 1.10; mGrab = 0.0;
        mVidrio = vec3(0.020, 0.015, 0.016); mCalido = vec3(0.86, 1.10, 0.96); mGrano = 0.026; mDk = 0.84;
        mApagado = vec3(0.34, 0.20, 0.13); mOscuro = 1.0;
    } else if (uFinish == 5) {     // azul electrico, sombra ultramar
        mAlb = vec3(0.085, 0.235, 0.800); mHi = vec3(0.110, 0.170, 0.200); mKn = 0.58; mKs = 0.56;
        mTinta = vec3(0.860, 0.910, 1.000); mTintaCh = vec3(0.840, 0.890, 0.980); mTope = 1.10; mGrab = 0.0;
        mVidrio = vec3(0.013, 0.015, 0.022); mCalido = vec3(1.12, 1.10, 0.80); mGrano = 0.024; mDk = 0.84;
        mApagado = vec3(0.30, 0.22, 0.15); mOscuro = 1.0;
    } else if (uFinish == 6) {     // celeste hielo, sombra turquesa
        mAlb = vec3(0.640, 0.840, 0.880); mHi = vec3(0.110, 0.105, 0.100); mKn = 0.46; mKs = 0.40;
        mTinta = vec3(0.210, 0.400, 0.470); mTintaCh = vec3(0.200, 0.385, 0.455); mTope = 0.92; mGrab = 0.45;
        mVidrio = vec3(0.016, 0.020, 0.023); mCalido = vec3(1.20, 1.00, 0.86); mGrano = 0.014; mDk = 0.76;
        mApagado = vec3(0.32, 0.26, 0.18);
    } else if (uFinish == 7) {     // rosa, sombra frambuesa
        mAlb = vec3(0.940, 0.680, 0.760); mHi = vec3(0.060, 0.085, 0.080); mKn = 0.44; mKs = 0.38;
        mTinta = vec3(0.600, 0.270, 0.400); mTintaCh = vec3(0.580, 0.255, 0.385); mTope = 0.93; mGrab = 0.40;
        mVidrio = vec3(0.022, 0.017, 0.020); mCalido = vec3(0.86, 1.12, 0.98); mGrano = 0.012; mDk = 0.72;
        mApagado = vec3(0.36, 0.25, 0.19);
)",
R"(
    } else if (uFinish == 8) {     // verde lima suave, sombra oliva
        mAlb = vec3(0.655, 0.800, 0.410); mHi = vec3(0.120, 0.120, 0.105); mKn = 0.46; mKs = 0.42;
        mTinta = vec3(0.230, 0.350, 0.090); mTintaCh = vec3(0.215, 0.335, 0.085); mTope = 0.90; mGrab = 0.50;
        mVidrio = vec3(0.018, 0.021, 0.015); mCalido = vec3(1.10, 0.92, 1.20); mGrano = 0.016; mDk = 0.78;
        mApagado = vec3(0.31, 0.25, 0.15);
    } else {                       // champana dorado, sombra miel
        mAlb = vec3(0.812, 0.736, 0.560); mHi = vec3(0.160, 0.150, 0.118); mKn = 0.46; mKs = 0.44;
        mTinta = vec3(0.40, 0.345, 0.230); mTintaCh = vec3(0.370, 0.316, 0.210); mTope = 0.88; mGrab = 0.75;
        mVidrio = vec3(0.020, 0.019, 0.018); mCalido = vec3(0.88, 1.0, 1.24); mGrano = 0.019; mDk = 0.86;
        mApagado = vec3(0.30, 0.25, 0.16);
    }
    mPz = mAlb; mPzHi = mHi;
    gTone = 1.0; gL = 0.0; gSh = 0.0; gDk = 0.0; gGr = 1.0; gReb = 0.0; gPz = 0.0;
    gOvr = vec3(0.0); gOvA = 0.0; gHalo = vec4(0.0); gGrab = 0.0;
}

// compone el pixel. scr = (x izquierda, y de arriba, y de abajo) de las pantallas, que quedan en negro puro
vec4 fin(vec2 p, float px, float alpha, vec3 scr) {
    float fino = smoothstep(1.1, 0.45, px);
    float n = (vnoise(p * 1.9) - 0.5) * fino + (vnoise(p * 1.07 + 17.0) - 0.5) * 0.45;
    float pz = clamp(gPz, 0.0, 1.0);
    vec3 hi = mix(mHi, mPzHi, pz);
    vec3 cal = mix(mCalido, vec3(1.0), pz);
    vec3 col = mix(mAlb, mPz, pz) * gTone * (1.0 + mGrano * gGr * n);
    col = col * (1.0 + mKn * cal * clamp(gL, -1.6, 0.0)) + hi * max(gL, 0.0);
    col *= 1.0 - mKs * cal * clamp(gSh, 0.0, 1.0);
    col *= 1.0 - mDk * clamp(gDk, 0.0, 1.0);
    col += vec3(0.010, 0.020, 0.046) * gReb;                                // la noche en el canto de abajo y la derecha
    col += hi * mGrab * gGrab * (1.0 - gOvA);
    col = mix(col, gOvr, clamp(gOvA, 0.0, 1.0));
    col = mix(col, gHalo.rgb, gHalo.a);
    // hombro suave: las luces no se queman en plano (importa en el blanco)
    vec3 ov = max(col - 0.86, 0.0);
    col = col - ov + 0.14 * (1.0 - exp(-ov / 0.14));
    // tramado de medio paso de 8 bits: sin bandas en los degradados anchos
    col += (h21(gl_FragCoord.xy + 0.37) + h21(gl_FragCoord.yx + 11.5) - 1.0) / 255.0;
    // las pantallas: negro puro (el juego las pinta encima)
    float mid = 0.5 * (scr.y + scr.z) + 96.0;
    vec2 ds = abs(vec2(p.x - scr.x - 128.0, abs(p.y - mid) - 0.5 * (scr.z - scr.y))) - vec2(128.0, 96.0);
    col *= 1.0 - cv(max(ds.x, ds.y), px);
    return vec4(clamp(col, 0.0, 1.0), alpha);
}
)",
};
inline const char* const kConsoleDs[] = {
R"(
// DS original (148.7 x 84.7 mm por mitad): 620 x 556 u. Medidas tomadas de las fotos rectificadas (ref/ds_azul.jpg);
// 1 u = 0.24 mm a lo ancho; la bisagra y el espacio bajo las pantallas, mas compactos que los reales.
// Va detras de comun.glsl.
const float CX = 310.0;                   // eje de simetria
const float EJE = 267.0;                  // eje de la bisagra
const float BIS_R = 13.0;                 // radio de la bisagra
const float BIS_H = 144.0;                // medio largo de la bisagra (x 166..454): corta, al centro
const float TAPA_Y = 261.0;               // canto de abajo de la tapa
const float BASE_Y = 266.0;               // canto de arriba de la base
const vec2 C_CRUZ = vec2(71.0, 410.0);
const float CRUZ_L = 42.0;                // medio largo del brazo (20 mm de punta a punta)
const float CRUZ_W = 13.8;
const vec2 C_ABXY = vec2(557.0, 413.0);
const float ABXY_D = 34.0;
const float ABXY_R = 14.2;                // botones chicos (6.5 mm)
const vec2 C_POWER = vec2(68.0, 332.0);
const vec2 C_SELECT = vec2(530.0, 326.0);
const vec2 C_START = vec2(576.0, 326.0);
const vec2 PASTILLA = vec2(18.0, 6.4);    // medio tamano de SELECT / START
const float BANDEJA_X = 166.0;            // |x - CX| donde empiezan las bandejas de los mandos
const float BANDEJA_Y0 = 290.0;
const float BANDEJA_Y1 = 522.0;

void main() {
    vec2 p = vP;
    float px = 0.5 * (fwidth(p.x) + fwidth(p.y));
    inicio();
    // los botones y la cruceta son grises en todos los colores (mas oscuros si el cuerpo es claro)
    mPz = mix(vec3(0.335, 0.345, 0.375), vec3(0.400, 0.412, 0.445), mOscuro);
    mPzHi = vec3(0.170, 0.175, 0.190);
    vec3 tintaPz = mPz * 0.50;                    // letras grabadas en el gris
    const float CRUZ_PZ = 1.0;

    float sx = (p.x < CX) ? -1.0 : 1.0;
    float ax = abs(p.x - CX);

    // ------------------------------------------------------------ siluetas
    vec3 L0 = rb2(p, vec2(CX, 0.5 * TAPA_Y), vec2(310.0, 0.5 * TAPA_Y), 21.0, 9.0);
    vec3 B0 = rb2(p, vec2(CX, 0.5 * (BASE_Y + 556.0)), vec2(310.0, 0.5 * (556.0 - BASE_Y)), 11.0, 25.0);
    vec3 Hg = rb(p, vec2(CX, EJE), vec2(BIS_H, BIS_R), 2.6);
    bool onG = (sx < 0.0) ? bL : bR;
    vec3 Gt0 = rb(vec2(ax, p.y), vec2(261.0, BASE_Y + 1.4 + (onG ? 1.6 : 0.0)), vec2(31.0, 5.2), 3.2);   // gatillo, detras
    float aL = cv(L0.x, px), aB = cv(B0.x, px), aH = cv(Hg.x, px), aGa = cv(Gt0.x, px);
    float alpha = max(max(aL, aB), max(aH, aGa));
    if (alpha <= 0.0) { oColor = vec4(0.0); return; }

    // satinado general: luz de estudio de esquina a esquina y un lomo muy ancho; nada de brillos
    gL += 0.23 * dot((p - vec2(CX, 278.0)) / vec2(310.0, 278.0), LT);
    gL += 0.11 * cos((dot(p, vec2(0.50, 0.866)) - ((p.y < EJE) ? 160.0 : 450.0)) / 100.0);

    if (p.y < 0.5 * (TAPA_Y + BASE_Y) && aL > 0.0) {
        // ======================================================== TAPA
        float wL = max(6.5, 1.4 * px);
        gL += 0.92 * bv(L0.x, wL, px) * dot(L0.yz, LT);                     // canto exterior, con espesor
        // la tapa es abombada: cae suave hacia los cantos, sobre todo arriba
        float cj = clamp(1.0 + L0.x / 26.0, 0.0, 1.0);
        gL += 0.34 * cj * cj * dot(L0.yz, LT);
        gReb = bv(L0.x, 7.0, px) * max(dot(L0.yz, -LT), 0.0);
        // la cara de la tapa: plana, con una linea de union fina por dentro del canto
        gDk = max(gDk, 0.16 * ln(L0.x + 7.6, 0.5, px));
        gL += 0.12 * ln(L0.x + 8.7, 0.7, px) * max(dot(L0.yz, -LT), 0.0);

        // topes cuadraditos (4)
        {
            vec2 ct = vec2(CX + sx * 196.0, (p.y < 130.0) ? 11.5 : 246.0);
            vec3 T = rb(p, ct, vec2(5.0, 5.0), 1.3);
            if (T.x < 4.0) {
                vec3 Ti = rb(p, ct, vec2(2.7, 2.7), 0.7);                   // el hueco del marco
                float aT = cv(T.x, px), aI = cv(Ti.x, px);
                float TS = rb(p - vec2(1.3, 1.7), ct, vec2(5.0, 5.0), 1.3).x;
                gSh = max(gSh, 0.40 * (1.0 - smoothstep(-1.6, 2.0, TS)) * (1.0 - aT));
                gDk = max(gDk, 0.28 * ln(T.x - 0.2, 0.5, px));
                gTone *= mix(1.0, mTope, aT * (1.0 - aI));
                gL += aT * (1.0 - aI) * (0.10 + 0.70 * clamp(1.0 + T.x / 2.2, 0.0, 1.0) * dot(T.yz, LT));
                gL += aT * (1.0 - aI) * 0.55 * bo(Ti.x, 1.2, px) * dot(-Ti.yz, LT);      // la pared de dentro
                gSh = mix(gSh, 0.50 * smoothstep(-3.4, 0.4, rb(p - vec2(1.0, 1.3), ct, vec2(2.7, 2.7), 0.7).x) + 0.12, aI);
                gGr = mix(gGr, 0.45, aT);
            }
        }

        // bocinas: 4 filas de 7 puntitos a cada lado
        {
            vec2 q = vec2(ax - 225.0, p.y - 190.0);
            if (abs(q.x) < 50.0 && abs(q.y) < 34.0) {
                vec2 hc = vec2(clamp(floor(q.x / 14.5 + 0.5), -3.0, 3.0) * 14.5, (clamp(floor(q.y / 17.5), -2.0, 1.0) + 0.5) * 17.5);
                vec2 v = q - hc; v.x *= sx;
                agujero(v, 1.75, px);
            }
        }

        // el escalon de la bisagra: la tapa se rebaja donde entra el cilindro
        {
            float ez = (1.0 - smoothstep(BIS_H + 2.0, BIS_H + 3.2, ax)) * step(EJE - BIS_R - 3.6, p.y);
            vec3 Ez = rb(p, vec2(CX, EJE), vec2(BIS_H + 2.6, BIS_R + 3.6), 2.0);
            gSh = max(gSh, 0.32 * cv(Ez.x, px));
            gDk = max(gDk, 0.34 * ln(Ez.x, 0.55, px) * step(p.y, TAPA_Y));
            gL += 0.22 * ln(Ez.x - 1.2, 0.8, px) * max(dot(Ez.yz, LT), 0.0) * step(p.y, TAPA_Y) + 0.0 * ez;
        }

        // el marco negro de la pantalla: una pieza brillante encajada, con la pantalla hundida dentro
        vec3 Fr = rb(p, vec2(CX, 134.0), vec2(147.0, 116.0), 5.0);          // 163..457 x 18..250
        float aF = cv(Fr.x, px);
        gDk = max(gDk, 0.50 * ln(Fr.x, 0.6, px));
        gL += 0.30 * ln(Fr.x - 1.2, 0.75, px) * max(dot(Fr.yz, -LT), 0.0);  // labio de luz del encaje
        gSh = max(gSh, 0.20 * (1.0 - smoothstep(0.0, 3.0, Fr.x)) * max(dot(Fr.yz, LT), 0.0));
        if (aF > 0.0) {
            vec3 Sc = rb(p, vec2(CX, 134.0), vec2(134.0, 102.0), 1.6);      // el hueco: 176..444 x 32..236
            float aS = cv(Sc.x, px);
            vec3 fc = vec3(0.052, 0.054, 0.064);
            fc += vec3(0.050, 0.054, 0.066) * bv(Fr.x, 2.6, px) * max(dot(Fr.yz, LT), 0.0);      // canto de arriba y la izquierda
            fc += vec3(0.012, 0.016, 0.026) * bv(Fr.x, 5.0, px) * max(dot(Fr.yz, -LT), 0.0);     // la noche abajo y a la derecha
            fc += 0.012 * dot((p - vec2(CX, 134.0)) / vec2(147.0, 116.0), LT);                   // satinado
            // la pared del hueco: la de abajo y la derecha miran a la luz
            float pw = bo(Sc.x, 2.4, px);
            fc += vec3(0.050, 0.052, 0.060) * pw * max(dot(-Sc.yz, LT), 0.0);
            fc *= 1.0 - 0.55 * pw * max(dot(Sc.yz, LT), 0.0);
            // el cristal, con la sombra de la pared de arriba y de la izquierda
            vec3 gc = mVidrio;
)",
R"(
            float ScS = rb(p - vec2(2.4, 3.0), vec2(CX, 134.0), vec2(134.0, 102.0), 1.6).x;
            gc *= 1.0 - 0.55 * smoothstep(-5.0, 0.5, ScS);
            gOvr = mix(fc, gc, aS); gOvA = aF;
        }
    }
    if (aB > 0.0 && p.y > BASE_Y - 1.0) {
        // ======================================================== BASE
        float wB = max(6.5, 1.4 * px);
        gL += 0.92 * bv(B0.x, wB, px) * dot(B0.yz, LT);                     // canto exterior, con espesor
        gReb = bv(B0.x, 9.0, px) * max(dot(B0.yz, -LT), 0.0);

        // el labio del frente: la cara cae hacia el canto de abajo
        float caida = smoothstep(BANDEJA_Y1 + 3.0, 552.0, p.y);
        gL -= 0.20 * caida;
        gL += 0.16 * ln(p.y - (BANDEJA_Y1 + 4.0), 1.6, px) * step(B0.x, -6.0);

        // las bandejas de los mandos: el panel de la pantalla queda elevado y baja en diagonal hacia los lados
        vec3 Tr = rb(vec2(ax, p.y), vec2(BANDEJA_X + 90.0, 0.5 * (BANDEJA_Y0 + BANDEJA_Y1)),
                     vec2(90.0, 0.5 * (BANDEJA_Y1 - BANDEJA_Y0)), 5.0);
        float aT = cv(Tr.x, px);
        vec2 nT = vec2(Tr.y * sx, Tr.z);                                    // hacia fuera de la bandeja
        float wr = 3.2 + 10.8 * max(-Tr.y, 0.0);                            // rampa ancha del lado de la pantalla
        float tr = clamp(Tr.x / wr, 0.0, 1.0);
        float mr = (1.0 - tr * tr * (3.0 - 2.0 * tr)) * (1.0 - aT);
        float dr = dot(-nT, LT);
        gL += mr * ((dr > 0.0) ? 0.95 : 0.74) * dr;
        gL += 0.22 * ln(Tr.x - wr, 0.8, px) * max(dr, 0.0) * step(0.5, -Tr.y);      // filo de arriba de la rampa
        float TrS = rb(vec2(ax, p.y) - vec2(2.4 * sx, 3.0), vec2(BANDEJA_X + 90.0, 0.5 * (BANDEJA_Y0 + BANDEJA_Y1)),
                       vec2(90.0, 0.5 * (BANDEJA_Y1 - BANDEJA_Y0)), 5.0).x;
        gSh = max(gSh, 0.40 * aT * smoothstep(-9.0, 0.6, TrS));             // sombra de las paredes sobre el fondo
        gTone *= mix(1.0, 0.955, aT);
        gL -= 0.05 * aT;
        gL += 0.05 * (1.0 - aT) * step(BANDEJA_Y0, p.y);                    // el panel elevado recibe mas luz

        // la pantalla tactil: su margen negro y la caida al cristal
        vec3 Gb = rb(p, vec2(CX, 400.0), vec2(133.0, 101.0), 1.8);          // 177..443 x 299..501
        float aG = cv(Gb.x, px);
        float aGr = cv(Gb.x - 5.6, px);
        float dg = dot(-Gb.yz, LT);
        gL += aGr * (1.0 - aG) * ((dg > 0.0) ? 0.80 : 0.42) * dg;
        gDk = max(gDk, 0.30 * bo(Gb.x, 1.0, px));
        gDk = max(gDk, 0.14 * ln(Gb.x - 5.9, 0.5, px));
        if (aG > 0.0) { gOvr = mVidrio; gOvA = aG; }

        // sombra de contacto de la bisagra sobre la cara
        float bajo = (1.0 - smoothstep(EJE + BIS_R - 1.5, EJE + BIS_R + 10.0, p.y)) * (1.0 - smoothstep(BIS_H - 1.0, BIS_H + 6.0, ax + 0.0 * sx));
        gSh = max(gSh, 0.60 * bajo * bajo);

        // ---------------------------------------------------- cruceta, A B X Y, pastillas
        cruceta(p, C_CRUZ, CRUZ_L, CRUZ_W, tintaPz, vec3(0.0), 1.0, CRUZ_PZ, px);
        abxy(p, C_ABXY, ABXY_D, ABXY_R, 10.4, tintaPz, 1.0, px);
        botonCaja(p, C_SELECT, PASTILLA, 4.4, bSel, 1.0, px);
        botonCaja(p, C_START, PASTILLA, 4.4, bSta, 1.0, px);
        botonCaja(p, C_POWER, vec2(17.0, 6.4), 2.0, false, 1.0, px);
        // la cruceta, mas oscura; los botones de abajo (A, B), un poco mas claros
        if (p.x < CX) gTone *= mix(1.0, 0.62, gPz * step(abs(p.y - C_CRUZ.y), CRUZ_L + 2.0));
        else gTone *= 1.0 + 0.30 * gPz * smoothstep(-20.0, 26.0, (p.x - C_ABXY.x) + (p.y - C_ABXY.y)) * step(380.0, p.y);
        // los rotulos van sobre las propias pastillas, en gris claro (como en la foto)
        if (p.y < 345.0 && p.y > 316.0) {
            const float ALTO = 5.3;
            float tx = rotulo(p, vec2(C_SELECT.x - 0.5 * ANCHO_SELECT * ALTO, C_SELECT.y + (bSel ? 1.1 : 0.1)), 1, ALTO, px);
            tx = max(tx, rotulo(p, vec2(C_START.x - 0.5 * ANCHO_START * ALTO, C_START.y + (bSta ? 1.1 : 0.1)), 0, ALTO, px));
            tx = max(tx, rotulo(p, vec2(C_POWER.x - 0.5 * ANCHO_POWER * ALTO, C_POWER.y + 0.1), 2, ALTO, px));
            gOvr = mix(gOvr, min(mPz * 1.95, vec3(0.80)), tx * 0.92); gOvA = max(gOvA, tx * 0.92);
        }

        // microfono (abajo a la izquierda) y los dos LED (abajo, a la derecha del centro)
        if (p.y > 530.0) {
            ranura(p, vec2(177.0, 540.5), vec2(1.3, 3.4), px);
            led(p, vec2(428.0, 540.5), vec2(1.35, 3.6), LED_VERDE, 1.0, 1.0, aB, px);
            led(p, vec2(444.0, 540.5), vec2(1.35, 3.6), LED_VERDE, 0.0, 1.0, aB, px);
        }
    }

    // ------------------------------------------------------------ gatillos L / R
    // van por detras de la base: asoman en la rendija entre la tapa y la base
    {
        float v = (1.0 - aB) * (1.0 - aL) * aGa;
        if (v > 0.0) {
            float lg = 0.60 * bv(Gt0.x, max(2.2, 1.2 * px), px) * dot(vec2(Gt0.y * sx, Gt0.z), LT) - 0.12;
            gTone = mix(gTone, onG ? 0.70 : 0.90, v);
            gL = mix(gL, lg, v);
            gSh = mix(gSh, onG ? 0.50 : 0.22, v);
            gDk *= 1.0 - v; gOvA *= 1.0 - v; gGrab *= 1.0 - v; gReb *= 1.0 - v; gPz *= 1.0 - v;
        }
    }

    // ============================================================ BISAGRA
    // corta y al centro: bloque de la base, cilindro de la tapa partido en dos, y dos bloques a la derecha
    if (aH > 0.0) {
        float hx = p.x - CX;
        // costuras (de izquierda a derecha) y a quien pertenece cada tramo
        float s1 = -120.0, s2 = -8.0, s3 = 88.0, s4 = 114.0;
        bool deBase = hx < s1 || hx > s3;
        bool lengua = hx > s2 && hx < s3;                                   // la lengueta de la tapa, mas plana
        float R = lengua ? BIS_R - 1.6 : BIS_R;
        float c = clamp((p.y - EJE) / R, -1.0, 1.0);
        float nz = sqrt(max(1.0 - c * c, 0.0));
        float lh = 0.66 * (-0.56 * c + 0.78 * (nz - 1.0));
        float cl = (c + 0.44) / 0.34;
        lh += 0.62 * exp(-cl * cl);                                         // lomo satinado
        lh += 0.16 * smoothstep(0.45, 1.0, c);                              // rebote de la cara de abajo
        lh = max(lh, -0.84);
        lh *= 1.30;
        if (lengua) lh = lh * 0.55 - 0.12;
        // los extremos
        float te = clamp(1.0 + Hg.x / 5.0, 0.0, 1.0);
        lh += 0.70 * te * te * abs(Hg.y) * dot(Hg.yz, LT);
        float rebH = bv(Hg.x, 6.0, px) * max(dot(Hg.yz, -LT), 0.0);
        gTone = mix(gTone, 1.0, aH); gL = mix(gL, lh, aH); gSh = mix(gSh, 0.0, aH); gDk = mix(gDk, 0.0, aH);
        gGr = mix(gGr, 1.0, aH); gReb = mix(gReb, rebH, aH); gPz *= 1.0 - aH;
        gOvA *= 1.0 - aH; gGrab *= 1.0 - aH;
        // costuras: ranura oscura con su filo de luz a la derecha
        float dsm = min(min(abs(hx - s1), abs(hx - s2)), min(abs(hx - s3), abs(hx - s4)));
)",
R"(
        float sgn = min(min(hx - s1 < 0.0 ? 9.0 : hx - s1, hx - s2 < 0.0 ? 9.0 : hx - s2), min(hx - s3 < 0.0 ? 9.0 : hx - s3, hx - s4 < 0.0 ? 9.0 : hx - s4));
        gDk = max(gDk, 0.62 * ln(dsm, 0.6, px) * aH);
        gL += 0.22 * ln(sgn - 1.6, 0.8, px) * aH * nz;
        // las muescas oscuras de arriba: sobre el bloque izquierdo y sobre la lengueta
        {
            float xa = (hx < s1) ? -BIS_H + 4.0 : s2 + 5.0, xb = (hx < s1) ? s1 - 3.5 : s3 - 5.0;
            if (hx < s1 || lengua) {
                vec3 Mu = rb(p, vec2(CX + 0.5 * (xa + xb), EJE - BIS_R + 3.1), vec2(0.5 * (xb - xa), 1.7), 1.2);
                gDk = max(gDk, 0.74 * cv(Mu.x, px) * aH);
                gL += 0.26 * ln(Mu.x - 0.9, 0.7, px) * max(dot(Mu.yz, -LT), 0.0) * aH;
            }
        }
        // cada tramo se despega de la mitad que no es la suya: una ranura donde la toca
        if (deBase) {                                                       // la tapa le da sombra y se despega de ella
            gSh = max(gSh, 0.50 * (1.0 - smoothstep(0.0, 4.5, p.y - (EJE - BIS_R))) * aH);
            gDk = max(gDk, 0.55 * ln(p.y - (EJE - BIS_R + 0.6), 0.7, px) * aH);
        }
        else gSh = max(gSh, 0.34 * smoothstep(EJE + BIS_R - 4.0, EJE + BIS_R, p.y) * aH);            // se mete en la base
    }
    // la tapa, donde se funde con su cilindro: un valle suave; y la base bajo sus bloques
    if (p.y < EJE - BIS_R + 1.0 && aL > 0.0) {
        float cerca = (1.0 - smoothstep(BIS_H - 3.0, BIS_H + 6.0, ax)) * smoothstep(EJE - BIS_R - 7.0, EJE - BIS_R, p.y);
        gSh = max(gSh, 0.30 * cerca * cerca * (1.0 - aH));
    }

    oColor = fin(p, px, alpha, vec3(182.0, 38.0, 304.0));
}
)",
nullptr};
inline const char* const kConsoleLite[] = {
R"(
// DS Lite (133 x 73.9 mm): 554 x 518 u. Proporciones medidas sobre las fotos rectificadas; 1 u = 0.24 mm.
// Va detras de comun.glsl.
// ---------------------------------------------------------------- medidas (u)
const vec2 C_CRUZ = vec2(63.5, 365.0);    // centro de la cruceta
const float CRUZ_L = 37.6;                // medio largo del brazo (18.6 mm con su falda)
const float CRUZ_W = 13.0;                // medio ancho del brazo (6.2 mm)
const vec2 C_ABXY = vec2(488.5, 351.0);   // centro del rombo
const float ABXY_D = 32.5;                // del centro del rombo al de cada boton
const float ABXY_R = 15.4;                // radio del boton (8 mm con su falda)
const vec2 C_START = vec2(449.0, 457.0);
const vec2 C_SELECT = vec2(449.0, 490.0);
const float SS_R = 6.7;
const float EJE = 256.0;                  // eje de la bisagra
const float BIS_R = 12.5;                 // radio de las tapas cilindricas
const float BAR_R = 11.7;                 // radio de la barra central (un pelo mas delgada)
const float COSTURA = 211.0;              // de x = 277 a la union tapa cilindrica / barra (x 66 y 488)

void main() {
    vec2 p = vP;
    float px = 0.5 * (fwidth(p.x) + fwidth(p.y));

    inicio();

    float sx = (p.x < 277.0) ? -1.0 : 1.0;
    float ax = abs(p.x - 277.0);

    // ------------------------------------------------------------ siluetas
    vec3 L0 = rb2(p, vec2(277.0, 123.0), vec2(277.0, 123.0), 15.0, 4.0);     // tapa: y 0..246
    vec3 B0 = rb2(p, vec2(277.0, 390.0), vec2(277.0, 128.0), 8.0, 16.0);     // mitad inferior: y 262..518
    vec3 Hg = rb(p, vec2(277.0, EJE), vec2(277.0, BIS_R), 10.0);             // bisagra, a ras de los lados
    float dHg = max(Hg.x, abs(p.y - EJE) - ((ax < COSTURA) ? BAR_R : BIS_R));
    bool onG = (sx < 0.0) ? bL : bR;
    vec3 Gt0 = rb(vec2(ax, p.y), vec2(259.5, 264.0 + (onG ? 1.4 : 0.0)), vec2(17.5, 5.6), 3.4);   // gatillo, detras
    float aL = cv(L0.x, px), aB = cv(B0.x, px), aH = cv(dHg, px), aGa = cv(Gt0.x, px);
    float alpha = max(max(aL, aB), max(aH, aGa));
    if (alpha <= 0.0) { oColor = vec4(0.0); return; }

    // satinado general: luz de estudio de esquina a esquina y un lomo muy ancho; nada de brillos
    gL += 0.17 * dot((p - vec2(277.0, 259.0)) / vec2(277.0, 259.0), LT);
    gL += 0.08 * cos((dot(p, vec2(0.50, 0.866)) - ((p.y < EJE) ? 150.0 : 430.0)) / 95.0);

    if (p.y < EJE) {
        // ======================================================== TAPA
        float wL = max(5.6, 1.4 * px);
        float haciaEje = 1.0 - smoothstep(231.0, 242.0, p.y);                   // el canto se apaga al entrar en la bisagra
        gL += 0.92 * bv(L0.x, wL, px) * dot(L0.yz, LT) * haciaEje;           // canto exterior del reborde, con espesor
        gReb = bv(L0.x, 7.0, px) * max(dot(L0.yz, -LT), 0.0) * haciaEje;
        // panel hundido (sin reborde del lado de la bisagra)
        vec3 Pn = rb(p, vec2(277.0, 134.0), vec2(267.6, 124.6), 7.0);
        float aP = cv(Pn.x, px);
        gL += 0.07 * (1.0 - aP);                                             // el reborde, un pelin mas claro
        gL += 0.85 * bv(Pn.x, max(2.6, 1.3 * px), px) * dot(-Pn.yz, LT);     // escalon hacia el panel
        float PnS = rb(p - vec2(2.6, 3.3), vec2(277.0, 134.0), vec2(267.6, 124.6), 7.0).x;
        gSh = max(gSh, 0.34 * aP * smoothstep(-6.5, 0.8, PnS));               // sombra ancha del reborde sobre el panel
        gTone *= mix(1.0, 0.985, aP);

        // lenguetas de los cantos: una junta apenas
        {
            vec3 Lg = rb(vec2(ax, p.y), vec2(277.0, 39.5), vec2(7.0, 17.5), 1.6);
            float m = aL * step(ax, 276.0);
            gDk = max(gDk, 0.20 * ln(Lg.x, 0.45, px) * m);
            gL += 0.10 * ln(Lg.x + 1.0, 0.6, px) * m * max(dot(vec2(Lg.y * sx, Lg.z), LT), 0.0);
        }

        // topes de goma (4): capsulas con su volumen y su sombra
        tope(p, vec2(277.0 + sx * 202.0, (p.y < 123.0) ? 19.0 : 231.0), vec2(6.4, 4.6), 3.4, px);

        // la lente de la pantalla: al ras, con su ranura fina
        vec3 Ln = rb(p, vec2(277.0, 124.0), vec2(142.0, 110.0), 4.0);
        float aLn = cv(Ln.x, px);
        gSh *= 1.0 - 0.75 * aLn;
        gTone *= mix(1.0, 1.02, aLn);
        gL += 0.045 * aLn;
        gDk = max(gDk, 0.46 * ln(Ln.x, 0.55, px));
        gL += 0.34 * ln(Ln.x - 1.15 * dot(Ln.yz, -LT), 0.75, px) * abs(dot(Ln.yz, LT));
        // margen de cristal negro
        vec3 Gt = rb(p, vec2(277.0, 124.0), vec2(132.6, 100.6), 2.2);
        float aG = cv(Gt.x, px);
        gOvr = mVidrio; gOvA = aG;
        gDk = max(gDk, 0.35 * bo(Gt.x, 1.1, px));

        // bocinas: 2 filas de 3
        {
            vec2 q = vec2(ax - 210.0, p.y - 124.0);
            if (abs(q.x) < 30.0 && abs(q.y) < 20.0) {
                vec2 hc = vec2(clamp(floor(q.x / 21.0 + 0.5), -1.0, 1.0) * 21.0, q.y < 0.0 ? -10.5 : 10.5);
                vec2 v = q - hc; v.x *= sx;
                agujero(v, 2.35, px);
            }
        }

        // el valle donde la tapa entra en su cilindro (la barra) y la oclusion sobre las tapas cilindricas
        float valle = smoothstep(EJE - BAR_R - 8.0, EJE - BAR_R, p.y);
        gSh = max(gSh, mix(0.14, 0.32, 1.0 - smoothstep(COSTURA - 4.0, COSTURA + 4.0, ax)) * valle * valle);
    } else {
        // ======================================================== MITAD INFERIOR
        float wB = max(5.8, 1.4 * px);
        gL += 0.92 * bv(B0.x, wB, px) * dot(B0.yz, LT);                      // canto exterior, con espesor
        gReb = bv(B0.x, 8.0, px) * max(dot(B0.yz, -LT), 0.0);
        gDk = max(gDk, 0.24 * ln(B0.x + 7.4, 0.5, px));                       // linea de union
        gL += 0.16 * ln(B0.x + 8.5, 0.7, px) * max(dot(B0.yz, -LT), 0.0);
        // sombra de contacto de la bisagra sobre la cara: corta, calida; mas tenue bajo las tapas (son la misma pieza)
        float bajo = 1.0 - smoothstep(EJE + BIS_R - 1.5, EJE + BIS_R + 7.5, p.y);
        gSh = max(gSh, mix(0.46, 0.30, smoothstep(COSTURA - 3.0, COSTURA + 3.0, ax)) * bajo * bajo);

        // plataforma elevada de la pantalla tactil: nace bajo la bisagra
        vec3 Pl = rb(p, vec2(277.0, 380.0), vec2(148.0, 124.0), 6.5);       // 129..425 x 256..504
        float aPl = cv(Pl.x, px);
        // rampa ancha a la izquierda (x 107..129) y abajo (y 504..513); a la derecha solo el escalon
        float wr = 2.4 + 20.0 * max(-Pl.y, 0.0) + 6.6 * max(Pl.z, 0.0);
        float mr = (1.0 - smoothstep(0.0, 1.0, clamp(Pl.x / wr, 0.0, 1.0))) * (1.0 - aPl);
        float dr = dot(Pl.yz, LT);
        gL += mr * ((dr > 0.0) ? 0.54 : 0.30) * dr;
        float PlS = rb(p - vec2(2.0, 2.6), vec2(277.0, 380.0), vec2(148.0, 124.0), 6.5).x;
        gSh = max(gSh, 0.40 * (1.0 - aPl) * (1.0 - smoothstep(-2.4, 2.6, PlS)));
        gSh = max(gSh, 0.16 * (1.0 - aPl) * (1.0 - smoothstep(0.0, 4.0, Pl.x)) * smoothstep(-0.3, 0.3, Pl.y + Pl.z));
        gL += 0.80 * bv(Pl.x, max(2.4, 1.3 * px), px) * dr;
        gL += 0.035 * aPl;
)",
R"(
        // la caida al cristal: un solo plano inclinado alrededor del margen negro
        vec3 Gb = rb(p, vec2(277.0, 388.0), vec2(132.6, 100.6), 1.8);
        float aG = cv(Gb.x, px);
        float aGr = cv(Gb.x - 7.4, px);                                     // 137..417 x 280..496
        float dg = dot(-Gb.yz, LT);
        gL += aGr * (1.0 - aG) * ((dg > 0.0) ? 0.80 : 0.40) * dg;
        gTone *= mix(1.0, 0.985, aGr);
        gDk = max(gDk, 0.30 * bo(Gb.x, 1.0, px));
        gOvr = mVidrio; gOvA = aG;

        // ---------------------------------------------------- cruceta, A B X Y, START / SELECT
        cruceta(p, C_CRUZ, CRUZ_L, CRUZ_W, mTinta, vec3(16.8, 28.6, 1.15), 1.0, 0.0, px);
        abxy(p, C_ABXY, ABXY_D, ABXY_R, 11.6, mTinta, 0.0, px);
        if (p.x > 436.0 && p.x < 502.0 && p.y > 444.0 && p.y < 503.0) {
            boton(p, C_START, SS_R, bSta, 0.0, px);
            boton(p, C_SELECT, SS_R, bSel, 0.0, px);
            float tx = rotulo(p, C_START + vec2(12.2, 0.2), 0, 6.3, px);
            tx = max(tx, rotulo(p, C_SELECT + vec2(12.2, 0.2), 1, 6.3, px));
            gOvr = mix(gOvr, mTintaCh, tx); gOvA = max(gOvA, tx);
        }

        // ---------------------------------------------------- gatillos L / R
        // van por detras: solo asoma su esquina en el hueco entre la tapa cilindrica y el cuerpo
        {
            float v = 1.0 - aB;
            float lg = 0.60 * bv(Gt0.x, max(2.2, 1.2 * px), px) * dot(vec2(Gt0.y * sx, Gt0.z), LT) - 0.10;
            gTone = mix(gTone, onG ? 0.76 : 0.93, v);
            gL = mix(gL, lg, v);
            gSh = mix(gSh, onG ? 0.46 : 0.16, v);
            gDk *= aB;
            gOvA *= aB; gGrab *= aB;
            gReb *= aB;
        }
    }

    // ============================================================ BISAGRA
    if (aH > 0.0) {
        bool barra = ax < COSTURA;
        float c = clamp((p.y - EJE) / (barra ? BAR_R : BIS_R), -1.0, 1.0);
        float nz = sqrt(max(1.0 - c * c, 0.0));
        float lh = 0.66 * (-0.56 * c + 0.78 * (nz - 1.0));
        float cl = (c + 0.44) / 0.34;
        lh += 0.50 * exp(-cl * cl);                                         // lomo satinado, y 248..253
        lh += 0.16 * smoothstep(0.45, 1.0, c);                              // rebote de la cara de abajo
        lh = max(lh, -0.84);                                                // la panza nunca se va a negro
        // extremos casi esfericos
        float te = clamp(1.0 + Hg.x / 9.0, 0.0, 1.0);
        lh += 0.80 * te * te * abs(Hg.y) * dot(Hg.yz, LT);
        float rebH = bv(Hg.x, 7.0, px) * max(dot(Hg.yz, -LT), 0.0);
        // la barra, un pelo mas hundida que las tapas
        if (barra) lh -= 0.035;
        gTone = mix(gTone, 1.0, aH); gL = mix(gL, lh, aH); gSh = mix(gSh, 0.0, aH); gDk = mix(gDk, 0.0, aH);
        gGr = mix(gGr, 1.0, aH); gReb = mix(gReb, rebH, aH);
        gOvA *= 1.0 - aH; gGrab *= 1.0 - aH;

        // ranura del microfono
        vec3 Mi = rb(p, vec2(277.0, EJE - 0.5), vec2(1.15, 4.7), 1.15);
        float aMi = cv(Mi.x, px) * aH;
        gL += 0.40 * ln(Mi.x - 0.8, 0.7, px) * max(dot(Mi.yz, -LT), 0.0) * aH;
        gOvr = mix(gOvr, mAlb * 0.06, aMi); gOvA = max(gOvA, aMi);

        // los dos LED de la tapa derecha: encendido (verde suave) y carga (apagado)
        float lat = pow(nz, 0.6);
        led(p, vec2(525.5, EJE - 0.6), vec2(1.25, 5.3), LED_VERDE, 1.0, lat, aH, px);
        led(p, vec2(533.5, EJE - 0.6), vec2(1.25, 5.3), LED_VERDE, 0.0, lat, aH, px);
    }
    // la junta de las tapas cilindricas: sube por la costura y dobla, con esquina redonda, bajo la oreja de la tapa
    {
        float dj = rb(vec2(ax, p.y), vec2(COSTURA + 60.0, EJE - BIS_R + 40.0), vec2(60.0, 40.0), 2.6).x;
        float mj = step(p.y, EJE + BIS_R - 0.2) * max(aH, aL);
        gDk = max(gDk, 0.58 * ln(dj + 0.1, 0.55, px) * mj);
        gL += 0.20 * ln(dj + 1.5, 0.8, px) * mj * aH;                        // filo de luz de la tapa cilindrica
        // la tapa se funde con su barra: solo un pliegue suave
        if (p.y < EJE) gDk = max(gDk, 0.16 * ln(p.y - (EJE - BAR_R), 0.8, px) * smoothstep(COSTURA - 1.0, COSTURA - 7.0, ax));
    }

    oColor = fin(p, px, alpha, vec3(149.0, 28.0, 292.0));
}
)",
nullptr};
inline const char* const kConsoleDsi[] = {
R"(
// DSi (137 x 74.9 mm por mitad): 532 x 518 u. Medidas tomadas de la foto rectificada (ref/dsi_negra.jpg);
// 1 u = 0.2575 mm a lo ancho; la bisagra y el espacio bajo las pantallas, mas compactos que los reales.
// Va detras de comun.glsl.
//@medidas
const float ANCHO = 532.0;
const float ALTO = 518.0;
const vec3 PANT = vec3(138.0, 28.0, 292.0);   // x izquierda, y de arriba, y de abajo de las pantallas
const float EJE = 256.0;                  // eje de la bisagra
const float BIS_R = 12.0;                 // radio de las tapas de la bisagra
const float CAPA = 72.0;                  // largo de cada tapa de la bisagra (el resto es el cilindro de la tapa)
const float R_TAPA = 11.0;                // radio de las esquinas de arriba de la tapa
const float R_BASE = 12.0;                // radio de las esquinas de abajo de la base
const float LENTE = 10.5;                 // la lente de arriba: cuanto sobresale de la pantalla
const float PLAT = 13.0;                  // el marco de la pantalla tactil
const vec2 C_TOPE = vec2(199.0, 21.0);    // topes: |x - centro|, y del de arriba (el de abajo, simetrico en la tapa)
const vec2 C_BOCINA = vec2(199.0, 181.0); // bocina: |x - centro|, y
const vec2 C_CRUZ = vec2(66.0, 357.0);
const float CRUZ_L = 34.0;
const float CRUZ_W = 11.4;
const vec3 CRUZ_RAYA = vec3(13.5, 24.0, 0.85);
const vec2 C_ABXY = vec2(467.0, 342.0);
const float ABXY_D = 30.0;
const float ABXY_R = 12.6;
const float ABXY_ALTO = 9.8;
const vec2 C_START = vec2(433.0, 447.0);
const vec2 C_SELECT = vec2(433.0, 477.0);
const float SS_R = 6.3;
const vec2 C_POWER = vec2(99.0, 477.0);
const float POWER_R = 7.2;
const float POWER_SIMBOLO = 0.0;          // 0: aro fino alrededor del boton; 1: el simbolo de encendido sobre el boton
const float ROT = 5.7;                    // alto de los rotulos
const float CAM_X = 261.0;                // camara y microfono, en el centro de la bisagra
const float MIC_X = 297.0;
const vec3 LED_X = vec3(20.0, 32.0, 44.0);    // los 3 LED de la tapa izquierda de la bisagra (el ultimo, encendido)
const vec2 LED_H = vec2(1.3, 3.3);
//@fin

// los tres iconos diminutos sobre los LED (inalambrico, carga, encendido): cobertura de la tinta
float iconos(vec2 p, float y, float px) {
    float s = (LED_X.y - LED_X.x) * 0.30;
    if (abs(p.y - y) > 1.6 * s || p.x > LED_X.z + 2.0 * s) return 0.0;
    vec2 q = (p - vec2(LED_X.x, y)) / s;                                   // ondas: punto y dos arcos
    float d = length(q - vec2(0.0, 0.85)) - 0.14;
    d = min(d, min(ar(q - vec2(0.0, 0.85), 4.7124, 0.80, 0.80), ar(q - vec2(0.0, 0.85), 4.7124, 0.80, 1.55)));
    q = (p - vec2(LED_X.y, y)) / s;                                         // clavija: cuerpo, dos patas y cable
    d = min(d, max(abs(q.x) - 0.52, abs(q.y + 0.05) - 0.42) - 0.12);
    d = min(d, sg(vec2(abs(q.x), q.y), vec2(0.30, -0.55), vec2(0.30, -1.0)));
    d = min(d, sg(q, vec2(0.0, 0.45), vec2(0.0, 1.0)));
    q = (p - vec2(LED_X.z, y)) / s;                                         // encendido: aro abierto y raya
    d = min(d, min(ar(q - vec2(0.0, 0.10), 1.5708, 2.45, 0.82), sg(q, vec2(0.0, -1.0), vec2(0.0, -0.05))));
    return cv(d * s - max(0.40, 0.45 * px), px);
}

// la bocina: una ranura ovalada a cada lado
void bocina(vec2 p, float sx, float px) {
    ranura(p, vec2(0.5 * ANCHO + sx * C_BOCINA.x, C_BOCINA.y), vec2(9.5, 2.5), px);
}

void main() {
    vec2 p = vP;
    float px = 0.5 * (fwidth(p.x) + fwidth(p.y));
    inicio();
    const float CX = 0.5 * ANCHO;
    const float TAPA_Y = EJE - BIS_R;
    const float BASE_Y = EJE + BIS_R;
    const vec3 LED_AZUL = vec3(0.42, 0.70, 1.00);
    mApagado *= 0.55;                             // los LED apagados de la DSi casi no se ven
    // el boton POWER: plateado en la negra, del color del cuerpo (un punto mas claro) en las demas
    mPz = (uFinish == 1) ? vec3(0.560, 0.570, 0.600) : mAlb * 1.05;
    float sx = (p.x < CX) ? -1.0 : 1.0;
    float ax = abs(p.x - CX);
    bool barra = ax < CX - CAPA;

    // ------------------------------------------------------------ siluetas
    vec3 L0 = rb2(p, vec2(CX, 0.5 * TAPA_Y + 2.0), vec2(CX, 0.5 * TAPA_Y + 2.0), R_TAPA, 3.0);
    vec3 B0 = rb2(p, vec2(CX, 0.5 * (BASE_Y + ALTO) - 2.0), vec2(CX, 0.5 * (ALTO - BASE_Y) + 2.0), 3.0, R_BASE);
    vec3 Hg = rb(p, vec2(CX, EJE), vec2(CX, BIS_R), 6.0);
    float dHg = max(Hg.x, abs(p.y - EJE) - (barra ? BIS_R - 0.9 : BIS_R));
    float aL = cv(L0.x, px), aB = cv(B0.x, px), aH = cv(dHg, px);
    float alpha = max(max(aL, aB), aH);
    if (alpha <= 0.0) { oColor = vec4(0.0); return; }

    // satinado general: mate, luz de estudio de esquina a esquina y un lomo muy ancho
    gL += 0.20 * dot((p - vec2(CX, 0.5 * ALTO)) / vec2(CX, 0.5 * ALTO), LT);
    gL += 0.09 * cos((dot(p, vec2(0.50, 0.866)) - ((p.y < EJE) ? 150.0 : 430.0)) / 95.0);

    if (p.y < EJE) {
        // ======================================================== TAPA (plana)
        float haciaEje = 1.0 - smoothstep(TAPA_Y - 12.0, TAPA_Y - 2.0, p.y);
        gL += 0.90 * bv(L0.x, max(4.2, 1.4 * px), px) * dot(L0.yz, LT) * haciaEje;      // canto exterior
        gReb = bv(L0.x, 6.0, px) * max(dot(L0.yz, -LT), 0.0) * haciaEje;
        // reborde fino: un escalon bajo por dentro del canto, con su linea de union
        float dR = L0.x + 5.4;
        gL += 0.045 * cv(-dR, px) * haciaEje;
        gL += 0.40 * bv(dR, max(1.7, 1.2 * px), px) * dot(-L0.yz, LT) * haciaEje;
        gDk = max(gDk, 0.17 * ln(dR, 0.5, px) * haciaEje);
        // los iconos de los LED, en la esquina de la tapa
        if (p.x < CX && p.y > TAPA_Y - 22.0) {
            float ic = 0.90 * iconos(p, TAPA_Y - 9.0, px);
            gOvr = mix(gOvr, mTintaCh, ic); gOvA = max(gOvA, ic);
        }

        // topes cuadrados, al ras
        {
            vec3 T = rb(p, vec2(CX + sx * C_TOPE.x, (p.y < 0.5 * TAPA_Y) ? C_TOPE.y : TAPA_Y - C_TOPE.y - 1.0), vec2(5.0, 5.0), 1.6);
            float aT = cv(T.x, px);
            gDk = max(gDk, 0.26 * ln(T.x, 0.5, px));
            gL += 0.16 * ln(T.x - 1.0, 0.7, px) * max(dot(T.yz, -LT), 0.0);
            gTone *= mix(1.0, mix(0.955, 1.10, mOscuro), aT);
            gGr = mix(gGr, 0.4, aT);
        }

        // las muescas de los cantos: una junta apenas
        {
            vec3 Lg = rb(vec2(ax, p.y), vec2(CX, C_TOPE.y + 11.0), vec2(4.6, 14.5), 1.4);
            float m = aL * step(ax, CX - 1.0);
            gDk = max(gDk, 0.20 * ln(Lg.x, 0.45, px) * m);
            gL += 0.10 * ln(Lg.x + 1.0, 0.6, px) * m * max(dot(vec2(Lg.y * sx, Lg.z), LT), 0.0);
        }

        bocina(p, sx, px);

        // la lente de la pantalla: al ras, mas lisa, con su ranura fina
        vec2 cs = vec2(PANT.x + 128.0, PANT.y + 96.0);
        vec3 Ln = rb(p, cs, vec2(128.0 + LENTE, 96.0 + LENTE), 4.0);
        float aLn = cv(Ln.x, px);
        gTone *= mix(1.0, mix(0.965, 0.90, mOscuro), aLn);
        gGr = mix(gGr, 0.25, aLn);
        gL += 0.03 * aLn;
        gDk = max(gDk, 0.42 * ln(Ln.x, 0.55, px));
)",
R"(
        gL += 0.30 * ln(Ln.x - 1.15 * dot(Ln.yz, -LT), 0.75, px) * abs(dot(Ln.yz, LT));
        gL += 0.46 * bv(Ln.x, max(1.9, 1.2 * px), px) * dot(Ln.yz, LT);                  // bisel de la lente
        // margen de cristal negro
        vec3 Gt = rb(p, cs, vec2(131.4, 99.4), 1.6);
        float aG = cv(Gt.x, px);
        gDk = max(gDk, 0.30 * bo(Gt.x, 1.0, px));
        if (aG > 0.0) { gOvr = mVidrio; gOvA = aG; }

        // donde la tapa entra en su cilindro: un valle; sobre las tapas de la bisagra, su sombra
        float valle = smoothstep(TAPA_Y - 7.0, TAPA_Y, p.y);
        gSh = max(gSh, (barra ? 0.26 : 0.16) * valle * valle);
    } else {
        // ======================================================== BASE (plana)
        gL += 0.90 * bv(B0.x, max(4.6, 1.4 * px), px) * dot(B0.yz, LT);                 // canto exterior
        gReb = bv(B0.x, 7.0, px) * max(dot(B0.yz, -LT), 0.0);
        float dR = B0.x + 5.8;                                                          // reborde fino y linea de union
        gL += 0.045 * cv(-dR, px);
        gL += 0.40 * bv(dR, max(1.7, 1.2 * px), px) * dot(-B0.yz, LT);
        gDk = max(gDk, 0.20 * ln(dR, 0.5, px));
        // los gatillos L / R: asoma su canto en las esquinas de arriba de la base, bajo las tapas de la bisagra
        {
            bool onG = (sx < 0.0) ? bL : bR;
            vec2 q = vec2(ax, p.y);
            vec2 cg = vec2(CX - 0.5 * CAPA - 1.0, BASE_Y + 1.0), hg = vec2(0.5 * CAPA - 7.0, 4.6);
            vec3 Gt = rb(q, cg, hg, 2.2);
            float aGt = cv(Gt.x, px);
            float GtS = rb(q - vec2(1.2 * sx, 1.6), cg, hg, 2.2).x;
            if (!onG) gSh = max(gSh, 0.36 * (1.0 - smoothstep(-1.4, 1.8, GtS)) * (1.0 - aGt));
            gDk = max(gDk, (onG ? 0.50 : 0.32) * ln(Gt.x, 0.5, px));
            gL += aGt * (0.55 * bv(Gt.x, max(2.0, 1.2 * px), px) * dot(vec2(Gt.y * sx, Gt.z), LT) + (onG ? -0.20 : 0.06));
            gTone *= mix(1.0, onG ? 0.84 : 0.97, aGt);
            gGr = mix(gGr, 0.4, aGt);
        }
        // sombra de contacto de la bisagra sobre la cara
        float bajo = 1.0 - smoothstep(BASE_Y - 1.5, BASE_Y + 7.0, p.y);
        gSh = max(gSh, (barra ? 0.46 : 0.26) * bajo * bajo);

        // el marco de la pantalla tactil: un escalon bajo, y la caida al cristal
        vec2 cs = vec2(PANT.x + 128.0, PANT.z + 96.0);
        vec3 Pl = rb(p, cs, vec2(128.0 + PLAT, 96.0 + PLAT), 5.0);
        float aPl = cv(Pl.x, px);
        float PlS = rb(p - vec2(1.6, 2.1), cs, vec2(128.0 + PLAT, 96.0 + PLAT), 5.0).x;
        gSh = max(gSh, 0.34 * (1.0 - aPl) * (1.0 - smoothstep(-2.0, 2.2, PlS)));
        gL += 0.70 * bv(Pl.x, max(2.2, 1.3 * px), px) * dot(Pl.yz, LT);
        gL += 0.03 * aPl;
        gDk = max(gDk, 0.22 * ln(Pl.x - 0.3, 0.5, px));
        vec3 Gb = rb(p, cs, vec2(131.6, 99.6), 1.6);
        float aG = cv(Gb.x, px);
        float aGr = cv(Gb.x - 5.4, px);
        float dg = dot(-Gb.yz, LT);
        gL += aGr * (1.0 - aG) * ((dg > 0.0) ? 0.78 : 0.40) * dg;
        gDk = max(gDk, 0.30 * bo(Gb.x, 1.0, px));
        if (aG > 0.0) { gOvr = mVidrio; gOvA = aG; }

        // ---------------------------------------------------- cruceta, A B X Y, START / SELECT, POWER
        cruceta(p, C_CRUZ, CRUZ_L, CRUZ_W, mTinta, CRUZ_RAYA, 0.35, 0.0, px);
        abxy(p, C_ABXY, ABXY_D, ABXY_R, ABXY_ALTO, mTinta, 0.0, px);
        boton(p, C_START, SS_R, bSta, 0.0, px);
        boton(p, C_SELECT, SS_R, bSel, 0.0, px);
        boton(p, C_POWER, POWER_R, false, 1.0, px);
        if (p.y > C_START.y - 8.0) {
            float tx = rotulo(p, C_START + vec2(SS_R + 5.0, 0.2), 0, ROT, px);
            tx = max(tx, rotulo(p, C_SELECT + vec2(SS_R + 5.0, 0.2), 1, ROT, px));
            tx = max(tx, rotulo(p, C_POWER + vec2(-POWER_R - 6.5 - ANCHO_POWER * ROT, 0.2), 2, ROT, px));
            // POWER: su aro (DSi) o el simbolo de encendido sobre el boton (XL)
            vec2 qp = p - C_POWER;
            float dp = (POWER_SIMBOLO > 0.5)
                ? min(ar(qp - vec2(0.0, 0.4), 1.5708, 2.45, 0.50 * POWER_R), sg(qp, vec2(0.0, -0.66 * POWER_R), vec2(0.0, -0.05 * POWER_R))) - 0.20
                : abs(length(qp) - POWER_R - 2.5);
            tx = max(tx, ((POWER_SIMBOLO > 0.5) ? 0.85 : 0.50) * cv(dp - max(0.45, 0.45 * px), px));
            gOvr = mix(gOvr, mTintaCh, tx); gOvA = max(gOvA, tx);
        }
    }

    // ============================================================ BISAGRA (de lado a lado)
    if (aH > 0.0) {
        float c = clamp((p.y - EJE) / (barra ? BIS_R - 0.9 : BIS_R), -1.0, 1.0);
        float nz = sqrt(max(1.0 - c * c, 0.0));
        float lh = 0.62 * (-0.56 * c + 0.78 * (nz - 1.0));
        float cl = (c + 0.44) / 0.36;
        lh += 0.40 * exp(-cl * cl);                                         // lomo mate
        lh += 0.15 * smoothstep(0.45, 1.0, c);                              // rebote de la cara de abajo
        lh = max(lh, -0.84);
        float te = clamp(1.0 + Hg.x / 7.0, 0.0, 1.0);                       // extremos redondeados
        lh += 0.80 * te * te * abs(Hg.y) * dot(Hg.yz, LT);
        float rebH = bv(Hg.x, 6.0, px) * max(dot(Hg.yz, -LT), 0.0);
        if (barra) lh -= 0.03;
        gTone = mix(gTone, 1.0, aH); gL = mix(gL, lh, aH); gSh = mix(gSh, 0.0, aH); gDk = mix(gDk, 0.0, aH);
        gGr = mix(gGr, 1.0, aH); gReb = mix(gReb, rebH, aH);
        gOvA *= 1.0 - aH; gGrab *= 1.0 - aH;
        // costura entre el cilindro y cada tapa, con su filo de luz
        float dc = ax - (CX - CAPA);
        gDk = max(gDk, 0.60 * ln(dc, 0.6, px) * aH);
        gL += 0.20 * ln(dc - 1.6, 0.8, px) * aH * nz;
        float lat = pow(nz, 0.6);

        if (barra) {
            // camara: aro, cristal oscuro y la lente con un reflejo apenas
            vec2 qc = p - vec2(CAM_X, EJE);
            float rc = length(qc);
            if (rc < 12.0) {
                vec2 g = qc / max(rc, 1e-4);
                gL += 0.45 * ln(rc - 7.4, 0.8, px) * dot(g, -LT);            // labio del aro
                float aAro = cv(rc - 6.6, px);
                vec3 cc = mix(vec3(0.050, 0.052, 0.060), vec3(0.095, 0.100, 0.115), smoothstep(-0.3, 0.9, dot(g, LT)) * smoothstep(3.0, 6.0, rc));
                cc = mix(cc, vec3(0.016, 0.018, 0.026), cv(rc - 3.9, px));    // el pozo
                float rl = length(qc - vec2(0.0, 0.0));
                cc = mix(cc, vec3(0.060, 0.075, 0.110) + 0.05 * smoothstep(1.0, -1.6, dot(qc, -LT)), cv(rl - 2.3, px));   // la lente
                cc += vec3(0.10, 0.12, 0.16) * exp(-dot(qc - vec2(-0.8, -0.9), qc - vec2(-0.8, -0.9)) / 0.8);
                gOvr = mix(gOvr, cc, aAro * aH); gOvA = max(gOvA, aAro * aH);
            }
            // microfono
            agujero(p - vec2(MIC_X, EJE), 1.25, px);
        } else if (p.x < CX) {
            // los 3 LED: inalambrico y carga (apagados) y encendido (azul suave)
            led(p, vec2(LED_X.x, EJE - 0.5), LED_H, LED_AZUL, 0.0, lat, aH, px);
)",
R"(
            led(p, vec2(LED_X.y, EJE - 0.5), LED_H, LED_AZUL, 0.0, lat, aH, px);
            led(p, vec2(LED_X.z, EJE - 0.5), LED_H, LED_AZUL, 1.0, lat, aH, px);
        }
    }
    // las juntas: la tapa se despega de las tapas de la bisagra; el cilindro, de la base
    {
        float mj = max(aH, max(aL, aB));
        if (!barra) gDk = max(gDk, 0.55 * ln(p.y - (TAPA_Y + 0.2), 0.55, px) * mj * step(ax, CX - 5.0));
        else {
            gDk = max(gDk, 0.50 * ln(p.y - (BASE_Y - 0.9), 0.55, px) * mj);
            gDk = max(gDk, 0.14 * ln(p.y - (TAPA_Y + 0.9), 0.8, px) * mj);    // con su tapa, solo un pliegue
        }
    }

    oColor = fin(p, px, alpha, PANT);
}
)",
nullptr};
inline const char* const kConsoleXl[] = {
R"(
// DSi XL (161 x 91.4 mm por mitad, pantallas de 4.2"): 484 x 496 u. Medidas tomadas de la foto rectificada
// (ref/dsixl_vino.jpg); 1 u = 0.333 mm a lo ancho: las pantallas, mucho mas grandes respecto al cuerpo.
// Va detras de comun.glsl.
//@medidas
const float ANCHO = 484.0;
const float ALTO = 496.0;
const vec3 PANT = vec3(114.0, 24.0, 274.0);   // x izquierda, y de arriba, y de abajo de las pantallas
const float EJE = 245.0;                  // eje de la bisagra
const float BIS_R = 11.0;                 // radio de las tapas de la bisagra
const float CAPA = 56.0;                  // largo de cada tapa de la bisagra (el resto es el cilindro de la tapa)
const float R_TAPA = 23.0;                // radio de las esquinas de arriba de la tapa: mas redondas
const float R_BASE = 27.0;                // radio de las esquinas de abajo de la base
const float LENTE = 8.6;                  // la lente de arriba: cuanto sobresale de la pantalla (marco fino)
const float PLAT = 10.5;                  // el marco de la pantalla tactil
const vec2 C_TOPE = vec2(188.0, 20.0);    // topes: |x - centro|, y del de arriba (el de abajo, simetrico en la tapa)
const vec2 C_BOCINA = vec2(186.5, 132.0); // bocina: |x - centro|, y
const vec2 C_CRUZ = vec2(53.0, 330.0);
const float CRUZ_L = 28.0;
const float CRUZ_W = 9.6;
const vec3 CRUZ_RAYA = vec3(11.0, 19.5, 0.75);
const vec2 C_ABXY = vec2(429.5, 327.0);
const float ABXY_D = 23.5;
const float ABXY_R = 10.3;
const float ABXY_ALTO = 8.2;
const vec2 C_START = vec2(402.0, 430.0);
const vec2 C_SELECT = vec2(402.0, 455.0);
const float SS_R = 5.6;
const vec2 C_POWER = vec2(81.0, 453.0);
const float POWER_R = 7.4;
const float POWER_SIMBOLO = 1.0;          // 0: aro fino alrededor del boton; 1: el simbolo de encendido sobre el boton
const float ROT = 5.0;                    // alto de los rotulos
const float CAM_X = 237.0;                // camara y microfono, en el centro de la bisagra
const float MIC_X = 258.0;
const vec3 LED_X = vec3(14.0, 21.5, 29.0);    // los 3 LED de la tapa izquierda de la bisagra (el ultimo, encendido)
const vec2 LED_H = vec2(1.05, 2.9);
//@fin

// los tres iconos diminutos sobre los LED (inalambrico, carga, encendido): cobertura de la tinta
float iconos(vec2 p, float y, float px) {
    float s = (LED_X.y - LED_X.x) * 0.30;
    if (abs(p.y - y) > 1.6 * s || p.x > LED_X.z + 2.0 * s) return 0.0;
    vec2 q = (p - vec2(LED_X.x, y)) / s;                                   // ondas: punto y dos arcos
    float d = length(q - vec2(0.0, 0.85)) - 0.14;
    d = min(d, min(ar(q - vec2(0.0, 0.85), 4.7124, 0.80, 0.80), ar(q - vec2(0.0, 0.85), 4.7124, 0.80, 1.55)));
    q = (p - vec2(LED_X.y, y)) / s;                                         // clavija: cuerpo, dos patas y cable
    d = min(d, max(abs(q.x) - 0.52, abs(q.y + 0.05) - 0.42) - 0.12);
    d = min(d, sg(vec2(abs(q.x), q.y), vec2(0.30, -0.55), vec2(0.30, -1.0)));
    d = min(d, sg(q, vec2(0.0, 0.45), vec2(0.0, 1.0)));
    q = (p - vec2(LED_X.z, y)) / s;                                         // encendido: aro abierto y raya
    d = min(d, min(ar(q - vec2(0.0, 0.10), 1.5708, 2.45, 0.82), sg(q, vec2(0.0, -1.0), vec2(0.0, -0.05))));
    return cv(d * s - max(0.40, 0.45 * px), px);
}

// la bocina: 7 agujeritos en flor a cada lado
void bocina(vec2 p, float sx, float px) {
    vec2 q = p - vec2(0.5 * ANCHO + sx * C_BOCINA.x, C_BOCINA.y);
    if (abs(q.x) > 16.0 || abs(q.y) > 16.0) return;
    const float RF = 10.6;
    vec2 a = abs(q);
    agujero(q, 1.55, px);                                                   // el del centro
    agujero(vec2(a.x - RF, q.y), 1.55, px);                                 // izquierda y derecha
    agujero(vec2(a.x - 0.5 * RF, a.y - 0.866 * RF) * sign(q), 1.55, px);    // los cuatro en diagonal
}

void main() {
    vec2 p = vP;
    float px = 0.5 * (fwidth(p.x) + fwidth(p.y));
    inicio();
    const float CX = 0.5 * ANCHO;
    const float TAPA_Y = EJE - BIS_R;
    const float BASE_Y = EJE + BIS_R;
    const vec3 LED_AZUL = vec3(0.42, 0.70, 1.00);
    mApagado *= 0.55;                             // los LED apagados de la DSi casi no se ven
    // el boton POWER: plateado en la negra, del color del cuerpo (un punto mas claro) en las demas
    mPz = (uFinish == 1) ? vec3(0.560, 0.570, 0.600) : mAlb * 1.05;
    float sx = (p.x < CX) ? -1.0 : 1.0;
    float ax = abs(p.x - CX);
    bool barra = ax < CX - CAPA;

    // ------------------------------------------------------------ siluetas
    vec3 L0 = rb2(p, vec2(CX, 0.5 * TAPA_Y + 2.0), vec2(CX, 0.5 * TAPA_Y + 2.0), R_TAPA, 3.0);
    vec3 B0 = rb2(p, vec2(CX, 0.5 * (BASE_Y + ALTO) - 2.0), vec2(CX, 0.5 * (ALTO - BASE_Y) + 2.0), 3.0, R_BASE);
    vec3 Hg = rb(p, vec2(CX, EJE), vec2(CX, BIS_R), 6.0);
    float dHg = max(Hg.x, abs(p.y - EJE) - (barra ? BIS_R - 0.9 : BIS_R));
    float aL = cv(L0.x, px), aB = cv(B0.x, px), aH = cv(dHg, px);
    float alpha = max(max(aL, aB), aH);
    if (alpha <= 0.0) { oColor = vec4(0.0); return; }

    // satinado general: mate, luz de estudio de esquina a esquina y un lomo muy ancho
    gL += 0.20 * dot((p - vec2(CX, 0.5 * ALTO)) / vec2(CX, 0.5 * ALTO), LT);
    gL += 0.09 * cos((dot(p, vec2(0.50, 0.866)) - ((p.y < EJE) ? 150.0 : 430.0)) / 95.0);

    if (p.y < EJE) {
        // ======================================================== TAPA (plana)
        float haciaEje = 1.0 - smoothstep(TAPA_Y - 12.0, TAPA_Y - 2.0, p.y);
        gL += 0.90 * bv(L0.x, max(4.2, 1.4 * px), px) * dot(L0.yz, LT) * haciaEje;      // canto exterior
        gReb = bv(L0.x, 6.0, px) * max(dot(L0.yz, -LT), 0.0) * haciaEje;
        // reborde fino: un escalon bajo por dentro del canto, con su linea de union
        float dR = L0.x + 5.4;
        gL += 0.045 * cv(-dR, px) * haciaEje;
        gL += 0.40 * bv(dR, max(1.7, 1.2 * px), px) * dot(-L0.yz, LT) * haciaEje;
        gDk = max(gDk, 0.17 * ln(dR, 0.5, px) * haciaEje);
        // los iconos de los LED, en la esquina de la tapa
        if (p.x < CX && p.y > TAPA_Y - 22.0) {
            float ic = 0.90 * iconos(p, TAPA_Y - 9.0, px);
            gOvr = mix(gOvr, mTintaCh, ic); gOvA = max(gOvA, ic);
        }

        // topes cuadrados, al ras
        {
            vec3 T = rb(p, vec2(CX + sx * C_TOPE.x, (p.y < 0.5 * TAPA_Y) ? C_TOPE.y : TAPA_Y - C_TOPE.y - 1.0), vec2(5.0, 5.0), 1.6);
            float aT = cv(T.x, px);
            gDk = max(gDk, 0.26 * ln(T.x, 0.5, px));
            gL += 0.16 * ln(T.x - 1.0, 0.7, px) * max(dot(T.yz, -LT), 0.0);
            gTone *= mix(1.0, mix(0.955, 1.10, mOscuro), aT);
            gGr = mix(gGr, 0.4, aT);
        }

        // las muescas de los cantos: una junta apenas
        {
            vec3 Lg = rb(vec2(ax, p.y), vec2(CX, C_TOPE.y + 11.0), vec2(4.6, 14.5), 1.4);
            float m = aL * step(ax, CX - 1.0);
            gDk = max(gDk, 0.20 * ln(Lg.x, 0.45, px) * m);
            gL += 0.10 * ln(Lg.x + 1.0, 0.6, px) * m * max(dot(vec2(Lg.y * sx, Lg.z), LT), 0.0);
        }

        bocina(p, sx, px);

)",
R"(
        // la lente de la pantalla: al ras, mas lisa, con su ranura fina
        vec2 cs = vec2(PANT.x + 128.0, PANT.y + 96.0);
        vec3 Ln = rb(p, cs, vec2(128.0 + LENTE, 96.0 + LENTE), 4.0);
        float aLn = cv(Ln.x, px);
        gTone *= mix(1.0, mix(0.965, 0.90, mOscuro), aLn);
        gGr = mix(gGr, 0.25, aLn);
        gL += 0.03 * aLn;
        gDk = max(gDk, 0.42 * ln(Ln.x, 0.55, px));
        gL += 0.30 * ln(Ln.x - 1.15 * dot(Ln.yz, -LT), 0.75, px) * abs(dot(Ln.yz, LT));
        gL += 0.46 * bv(Ln.x, max(1.9, 1.2 * px), px) * dot(Ln.yz, LT);                  // bisel de la lente
        // margen de cristal negro
        vec3 Gt = rb(p, cs, vec2(131.4, 99.4), 1.6);
        float aG = cv(Gt.x, px);
        gDk = max(gDk, 0.30 * bo(Gt.x, 1.0, px));
        if (aG > 0.0) { gOvr = mVidrio; gOvA = aG; }

        // donde la tapa entra en su cilindro: un valle; sobre las tapas de la bisagra, su sombra
        float valle = smoothstep(TAPA_Y - 7.0, TAPA_Y, p.y);
        gSh = max(gSh, (barra ? 0.26 : 0.16) * valle * valle);
    } else {
        // ======================================================== BASE (plana)
        gL += 0.90 * bv(B0.x, max(4.6, 1.4 * px), px) * dot(B0.yz, LT);                 // canto exterior
        gReb = bv(B0.x, 7.0, px) * max(dot(B0.yz, -LT), 0.0);
        float dR = B0.x + 5.8;                                                          // reborde fino y linea de union
        gL += 0.045 * cv(-dR, px);
        gL += 0.40 * bv(dR, max(1.7, 1.2 * px), px) * dot(-B0.yz, LT);
        gDk = max(gDk, 0.20 * ln(dR, 0.5, px));
        // los gatillos L / R: asoma su canto en las esquinas de arriba de la base, bajo las tapas de la bisagra
        {
            bool onG = (sx < 0.0) ? bL : bR;
            vec2 q = vec2(ax, p.y);
            vec2 cg = vec2(CX - 0.5 * CAPA - 1.0, BASE_Y + 1.0), hg = vec2(0.5 * CAPA - 7.0, 4.6);
            vec3 Gt = rb(q, cg, hg, 2.2);
            float aGt = cv(Gt.x, px);
            float GtS = rb(q - vec2(1.2 * sx, 1.6), cg, hg, 2.2).x;
            if (!onG) gSh = max(gSh, 0.36 * (1.0 - smoothstep(-1.4, 1.8, GtS)) * (1.0 - aGt));
            gDk = max(gDk, (onG ? 0.50 : 0.32) * ln(Gt.x, 0.5, px));
            gL += aGt * (0.55 * bv(Gt.x, max(2.0, 1.2 * px), px) * dot(vec2(Gt.y * sx, Gt.z), LT) + (onG ? -0.20 : 0.06));
            gTone *= mix(1.0, onG ? 0.84 : 0.97, aGt);
            gGr = mix(gGr, 0.4, aGt);
        }
        // sombra de contacto de la bisagra sobre la cara
        float bajo = 1.0 - smoothstep(BASE_Y - 1.5, BASE_Y + 7.0, p.y);
        gSh = max(gSh, (barra ? 0.46 : 0.26) * bajo * bajo);

        // el marco de la pantalla tactil: un escalon bajo, y la caida al cristal
        vec2 cs = vec2(PANT.x + 128.0, PANT.z + 96.0);
        vec3 Pl = rb(p, cs, vec2(128.0 + PLAT, 96.0 + PLAT), 5.0);
        float aPl = cv(Pl.x, px);
        float PlS = rb(p - vec2(1.6, 2.1), cs, vec2(128.0 + PLAT, 96.0 + PLAT), 5.0).x;
        gSh = max(gSh, 0.34 * (1.0 - aPl) * (1.0 - smoothstep(-2.0, 2.2, PlS)));
        gL += 0.70 * bv(Pl.x, max(2.2, 1.3 * px), px) * dot(Pl.yz, LT);
        gL += 0.03 * aPl;
        gDk = max(gDk, 0.22 * ln(Pl.x - 0.3, 0.5, px));
        vec3 Gb = rb(p, cs, vec2(131.6, 99.6), 1.6);
        float aG = cv(Gb.x, px);
        float aGr = cv(Gb.x - 5.4, px);
        float dg = dot(-Gb.yz, LT);
        gL += aGr * (1.0 - aG) * ((dg > 0.0) ? 0.78 : 0.40) * dg;
        gDk = max(gDk, 0.30 * bo(Gb.x, 1.0, px));
        if (aG > 0.0) { gOvr = mVidrio; gOvA = aG; }

        // ---------------------------------------------------- cruceta, A B X Y, START / SELECT, POWER
        cruceta(p, C_CRUZ, CRUZ_L, CRUZ_W, mTinta, CRUZ_RAYA, 0.35, 0.0, px);
        abxy(p, C_ABXY, ABXY_D, ABXY_R, ABXY_ALTO, mTinta, 0.0, px);
        boton(p, C_START, SS_R, bSta, 0.0, px);
        boton(p, C_SELECT, SS_R, bSel, 0.0, px);
        boton(p, C_POWER, POWER_R, false, 1.0, px);
        if (p.y > C_START.y - 8.0) {
            float tx = rotulo(p, C_START + vec2(SS_R + 5.0, 0.2), 0, ROT, px);
            tx = max(tx, rotulo(p, C_SELECT + vec2(SS_R + 5.0, 0.2), 1, ROT, px));
            tx = max(tx, rotulo(p, C_POWER + vec2(-POWER_R - 6.5 - ANCHO_POWER * ROT, 0.2), 2, ROT, px));
            // POWER: su aro (DSi) o el simbolo de encendido sobre el boton (XL)
            vec2 qp = p - C_POWER;
            float dp = (POWER_SIMBOLO > 0.5)
                ? min(ar(qp - vec2(0.0, 0.4), 1.5708, 2.45, 0.50 * POWER_R), sg(qp, vec2(0.0, -0.66 * POWER_R), vec2(0.0, -0.05 * POWER_R))) - 0.20
                : abs(length(qp) - POWER_R - 2.5);
            tx = max(tx, ((POWER_SIMBOLO > 0.5) ? 0.85 : 0.50) * cv(dp - max(0.45, 0.45 * px), px));
            gOvr = mix(gOvr, mTintaCh, tx); gOvA = max(gOvA, tx);
        }
    }

    // ============================================================ BISAGRA (de lado a lado)
    if (aH > 0.0) {
        float c = clamp((p.y - EJE) / (barra ? BIS_R - 0.9 : BIS_R), -1.0, 1.0);
        float nz = sqrt(max(1.0 - c * c, 0.0));
        float lh = 0.62 * (-0.56 * c + 0.78 * (nz - 1.0));
        float cl = (c + 0.44) / 0.36;
        lh += 0.40 * exp(-cl * cl);                                         // lomo mate
        lh += 0.15 * smoothstep(0.45, 1.0, c);                              // rebote de la cara de abajo
        lh = max(lh, -0.84);
        float te = clamp(1.0 + Hg.x / 7.0, 0.0, 1.0);                       // extremos redondeados
        lh += 0.80 * te * te * abs(Hg.y) * dot(Hg.yz, LT);
        float rebH = bv(Hg.x, 6.0, px) * max(dot(Hg.yz, -LT), 0.0);
        if (barra) lh -= 0.03;
        gTone = mix(gTone, 1.0, aH); gL = mix(gL, lh, aH); gSh = mix(gSh, 0.0, aH); gDk = mix(gDk, 0.0, aH);
        gGr = mix(gGr, 1.0, aH); gReb = mix(gReb, rebH, aH);
        gOvA *= 1.0 - aH; gGrab *= 1.0 - aH;
        // costura entre el cilindro y cada tapa, con su filo de luz
        float dc = ax - (CX - CAPA);
        gDk = max(gDk, 0.60 * ln(dc, 0.6, px) * aH);
        gL += 0.20 * ln(dc - 1.6, 0.8, px) * aH * nz;
        float lat = pow(nz, 0.6);

        if (barra) {
            // camara: aro, cristal oscuro y la lente con un reflejo apenas
            vec2 qc = p - vec2(CAM_X, EJE);
            float rc = length(qc);
            if (rc < 12.0) {
                vec2 g = qc / max(rc, 1e-4);
                gL += 0.45 * ln(rc - 7.4, 0.8, px) * dot(g, -LT);            // labio del aro
                float aAro = cv(rc - 6.6, px);
                vec3 cc = mix(vec3(0.050, 0.052, 0.060), vec3(0.095, 0.100, 0.115), smoothstep(-0.3, 0.9, dot(g, LT)) * smoothstep(3.0, 6.0, rc));
                cc = mix(cc, vec3(0.016, 0.018, 0.026), cv(rc - 3.9, px));    // el pozo
                float rl = length(qc - vec2(0.0, 0.0));
                cc = mix(cc, vec3(0.060, 0.075, 0.110) + 0.05 * smoothstep(1.0, -1.6, dot(qc, -LT)), cv(rl - 2.3, px));   // la lente
                cc += vec3(0.10, 0.12, 0.16) * exp(-dot(qc - vec2(-0.8, -0.9), qc - vec2(-0.8, -0.9)) / 0.8);
)",
R"(
                gOvr = mix(gOvr, cc, aAro * aH); gOvA = max(gOvA, aAro * aH);
            }
            // microfono
            agujero(p - vec2(MIC_X, EJE), 1.25, px);
        } else if (p.x < CX) {
            // los 3 LED: inalambrico y carga (apagados) y encendido (azul suave)
            led(p, vec2(LED_X.x, EJE - 0.5), LED_H, LED_AZUL, 0.0, lat, aH, px);
            led(p, vec2(LED_X.y, EJE - 0.5), LED_H, LED_AZUL, 0.0, lat, aH, px);
            led(p, vec2(LED_X.z, EJE - 0.5), LED_H, LED_AZUL, 1.0, lat, aH, px);
        }
    }
    // las juntas: la tapa se despega de las tapas de la bisagra; el cilindro, de la base
    {
        float mj = max(aH, max(aL, aB));
        if (!barra) gDk = max(gDk, 0.55 * ln(p.y - (TAPA_Y + 0.2), 0.55, px) * mj * step(ax, CX - 5.0));
        else {
            gDk = max(gDk, 0.50 * ln(p.y - (BASE_Y - 0.9), 0.55, px) * mj);
            gDk = max(gDk, 0.14 * ln(p.y - (TAPA_Y + 0.9), 0.8, px) * mj);    // con su tapa, solo un pliegue
        }
    }

    oColor = fin(p, px, alpha, PANT);
}
)",
nullptr};
// (in console::kModels' order)
inline const char* const* const kConsoleModels[] = {kConsoleDs, kConsoleLite, kConsoleDsi, kConsoleXl};
}  // namespace ntr
