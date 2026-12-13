// ------------------------------------------------------------------ generic programs
// SMS_GX_GENERIC_SHADERS=1: every draw uses one of a handful of programs made at start, which read
// the TEV stages, the colour channels' lighting and the texture coordinates' generation from
// uniforms (the same state genVS/genFS turn into code), instead of a program per material. A
// material the game has not drawn before then costs nothing: no compile ever happens while the game
// runs (Mesa on the Switch compiles on the GL thread, tens to hundreds of milliseconds each, and keeps
// nothing between sessions). They compute what genVS/genFS compute, operation for operation.
//
// What Mesa's nouveau compiler (the Switch's) gets wrong or makes slow is avoided: no vector component
// picked by a variable (comp(), a chain of selects), no sampler array indexed by a variable
// (sampleMap(), a switch), no early return from main.

static const char* kGenericVsDecl = R"(
layout(std140) uniform GenBlock {   // the draw's material (binding 1, written with the vertices)
  ivec4 g_stage[16];   // colour env, alpha env, order, konst selection
  ivec4 g_ind[16];     // .x: the stage's indirect command
  ivec4 g_misc;        // numStages, alphaFunc, fogType, numInd
  ivec4 g_swap;        // the four swap tables
  ivec4 g_iref;        // iref, indirect scales (stage 0 | 1 << 8, stage 2 | 3 << 8)
  ivec4 g_gv;          // numTexGens, numChans, dualTex, clip
  ivec4 g_chan;        // colour 0, colour 1, alpha 0, alpha 1 control
  ivec4 g_tg[8];       // texgen, post-transform
};
vec4 vtxClr(int c) { return c == 0 ? a_clr0 : a_clr1; }
vec2 aTex(int i) {
  switch (i) {
  case 0: return a_tex0; case 1: return a_tex1; case 2: return a_tex2; case 3: return a_tex3;
  case 4: return a_tex4; case 5: return a_tex5; case 6: return a_tex6; default: return a_tex7;
  }
}
uint texMtxIndex(int i) {
  switch (i) {
  case 0: return (a_mtx.x >> 8) & 255u; case 1: return (a_mtx.x >> 16) & 255u; case 2: return a_mtx.x >> 24;
  case 3: return a_mtx.y & 255u; case 4: return (a_mtx.y >> 8) & 255u; case 5: return (a_mtx.y >> 16) & 255u;
  case 6: return a_mtx.y >> 24; default: return a_mtx.z & 255u;
  }
}
// one lit part (rgb or alpha) of colour channel c, as genVS's channel code with emitLight
vec4 litPart(int c, int ctrl, bool alpha, vec3 vpos, vec3 N) {
  vec4 mat = (ctrl & 1) != 0 ? vtxClr(c) : u_chan[2 + c];
  if ((ctrl & 2) == 0) return mat;
  vec4 lsum = (ctrl & 64) != 0 ? vtxClr(c) : u_chan[c];
  int mask = ((ctrl >> 2) & 15) | (((ctrl >> 11) & 15) << 4);
  int diff = (ctrl >> 7) & 3;
  bool attn = ((ctrl >> 9) & 1) != 0, spot = ((ctrl >> 10) & 1) != 0;
  for (int l = 0; l < 8; l++) {
    if ((mask & (1 << l)) == 0) continue;
    vec4 lc = lightColor(l);
    vec3 L;
    float at = 1.0;
    if (!attn) {
      L = normalize(lightPos(l) - vpos);
    } else if (spot) {
      L = lightPos(l) - vpos; float d2 = dot(L, L); float rd = inversesqrt(d2); float d = d2 * rd; L *= rd;
      float cs = max(dot(L, lightDir(l)), 0.0); vec3 a = lightA(l); vec3 k = lightK(l);
      at = max(a.x + a.y * cs + a.z * cs * cs, 0.0) / max(k.x + k.y * d + k.z * d2, 1e-30);
    } else {
      L = normalize(lightPos(l)); float nl = dot(N, L);
      float t = nl > 0.0 ? max(dot(N, lightDir(l)), 0.0) : 0.0; vec3 a = lightA(l); vec3 k = lightK(l);
      at = max(a.x + a.y * t + a.z * t * t, 0.0) / max(k.x + k.y * t + k.z * t * t, 1e-30);
    }
    float dfn = diff == 0 ? 1.0 : diff == 1 ? dot(N, L) : max(dot(N, L), 0.0);
    if (alpha) lsum.a += at * dfn * lc.a; else lsum.rgb += at * dfn * lc.rgb;
  }
  return mat * clamp(lsum, 0.0, 1.0);
}
)";

static const char* kGenericVsMain = R"(
  vec4 col0 = vec4(0.0), col1 = vec4(0.0);
  if (g_gv.y > 0) { col0.rgb = litPart(0, g_chan.x, false, vpos, N).rgb; col0.a = litPart(0, g_chan.z, true, vpos, N).a; }
  if (g_gv.y > 1) { col1.rgb = litPart(1, g_chan.y, false, vpos, N).rgb; col1.a = litPart(1, g_chan.w, true, vpos, N).a; }
  v_c0 = col0;
  v_c1 = col1;
  vec3 tcs[8];
  for (int i = 0; i < 8; i++) {
    if (i >= g_gv.x) { tcs[i] = vec3(aTex(i), 1.0); continue; }
    int tg = g_tg[i].x, post = g_tg[i].y;
    bool projq = ((tg >> 1) & 1) != 0;
    int form = (tg >> 2) & 1, type = (tg >> 4) & 7, row = (tg >> 7) & 31, embSrc = (tg >> 12) & 7;
    vec4 src;
    if (row == 0) src = vec4(a_pos, 1.0);
    else if (row == 1) src = vec4(a_nrm, 1.0);
    else if (row == 2) src = a_clr0;
    else if (row == 3) src = vec4(a_bin, 1.0);
    else if (row == 4) src = vec4(a_tan, 1.0);
    else src = vec4(aTex((row - 5) & 7), 1.0, 1.0);
    if (form == 0 && row < 5) src = vec4(src.xy, 1.0, 1.0);
    vec3 t;
    if (type == 0) {
      int tm = int(texMtxIndex(i)) * 4;
      t = vec3(dot(R4(tm), src), dot(R4(tm + 4), src), projq ? dot(R4(tm + 8), src) : 1.0);
      if (g_gv.z != 0) {
        if (((post >> 8) & 1) != 0) t = normalize(t);
        int pw = 352 + (post & 63) * 4; vec4 pv = vec4(t, 1.0);
        t = vec3(dot(R4(pw), pv), dot(R4(pw + 4), pv), projq ? dot(R4(pw + 8), pv) : 1.0);
      }
    } else if (type == 1) {
      t = tcs[embSrc < i ? embSrc : 0];
    } else {
      t = vec3((type == 3 ? col1 : col0).rg, 1.0);
    }
    tcs[i] = t;
  }
  v_tc0 = tcs[0]; v_tc1 = tcs[1]; v_tc2 = tcs[2]; v_tc3 = tcs[3];
  v_tc4 = tcs[4]; v_tc5 = tcs[5]; v_tc6 = tcs[6]; v_tc7 = tcs[7];
}
)";

static const char* kGenericFsBody = R"(
layout(std140) uniform GenBlock {   // the draw's material (binding 1, written with the vertices)
  ivec4 g_stage[16];   // colour env, alpha env, order, konst selection
  ivec4 g_ind[16];     // .x: the stage's indirect command
  ivec4 g_misc;        // numStages, alphaFunc, fogType, numInd
  ivec4 g_swap;        // the four swap tables
  ivec4 g_iref;        // iref, indirect scales (stage 0 | 1 << 8, stage 2 | 3 << 8)
  ivec4 g_gv;          // numTexGens, numChans, dualTex, clip
  ivec4 g_chan;        // colour 0, colour 1, alpha 0, alpha 1 control
  ivec4 g_tg[8];       // texgen, post-transform
};
ivec4 cprev, creg0, creg1, creg2, tex, ras, konst;
int comp(ivec4 c, int i) { return i == 0 ? c.r : i == 1 ? c.g : i == 2 ? c.b : c.a; }
float compf(vec3 c, int i) { return i == 0 ? c.x : i == 1 ? c.y : c.z; }
ivec4 swz(ivec4 c, int sw) { return ivec4(comp(c, sw & 3), comp(c, (sw >> 2) & 3), comp(c, (sw >> 4) & 3), comp(c, (sw >> 6) & 3)); }
vec4 sampleMap(int m, vec2 uv) {
  switch (m) {
  case 0: return texture(u_tex[0], uv); case 1: return texture(u_tex[1], uv); case 2: return texture(u_tex[2], uv);
  case 3: return texture(u_tex[3], uv); case 4: return texture(u_tex[4], uv); case 5: return texture(u_tex[5], uv);
  case 6: return texture(u_tex[6], uv); default: return texture(u_tex[7], uv);
  }
}
vec3 tcoord(int c) {
  switch (c) {
  case 0: return v_tc0; case 1: return v_tc1; case 2: return v_tc2; case 3: return v_tc3;
  case 4: return v_tc4; case 5: return v_tc5; case 6: return v_tc6; default: return v_tc7;
  }
}
ivec4 reg(int i) { return i == 0 ? cprev : i == 1 ? creg0 : i == 2 ? creg1 : creg2; }
void setRgb(int i, ivec3 v) { if (i == 0) cprev.rgb = v; else if (i == 1) creg0.rgb = v; else if (i == 2) creg1.rgb = v; else creg2.rgb = v; }
void setA(int i, int v) { if (i == 0) cprev.a = v; else if (i == 1) creg0.a = v; else if (i == 2) creg1.a = v; else creg2.a = v; }
ivec3 carg(int i) {
  if (i < 8) { ivec4 r = reg(i >> 1); return (i & 1) != 0 ? ivec3(r.a) : r.rgb; }
  if (i == 8) return tex.rgb;
  if (i == 9) return ivec3(tex.a);
  if (i == 10) return ras.rgb;
  if (i == 11) return ivec3(ras.a);
  if (i == 12) return ivec3(255);
  if (i == 13) return ivec3(128);
  if (i == 14) return konst.rgb;
  return ivec3(0);
}
int aarg(int i) {
  if (i < 4) return reg(i).a;
  if (i == 4) return tex.a;
  if (i == 5) return ras.a;
  if (i == 6) return konst.a;
  return 0;
}
ivec3 konstC(int sel) {
  if (sel < 8) return ivec3(255 - 32 * sel);
  if (sel >= 12 && sel < 16) return u_konst[sel - 12].rgb;
  if (sel >= 16) return ivec3(comp(u_konst[sel & 3], (sel - 16) >> 2));
  return ivec3(255);
}
int konstA(int sel) {
  if (sel < 8) return 255 - 32 * sel;
  if (sel >= 16) return comp(u_konst[sel & 3], (sel - 16) >> 2);
  return 255;
}
bool alphaCmp(int f, int a, int ref) {
  if (f == 0) return false;
  if (f == 1) return a < ref;
  if (f == 2) return a == ref;
  if (f == 3) return a <= ref;
  if (f == 4) return a > ref;
  if (f == 5) return a != ref;
  if (f == 6) return a >= ref;
  return true;
}
void main() {
  cprev = u_tevreg[0]; creg0 = u_tevreg[1]; creg1 = u_tevreg[2]; creg2 = u_tevreg[3];
  ivec4 ras0 = texi(v_c0), ras1 = texi(v_c1);
  tex = ivec4(255); ras = ivec4(0); konst = ivec4(0);
  int bumpA = 0; vec2 prevTc = vec2(0.0);
  ivec3 ind[4];
  for (int i = 0; i < 4; i++) {
    ind[i] = ivec3(0);
    if (i < g_misc.w) {
      int map = (g_iref.x >> (6 * i)) & 7, coord = (g_iref.x >> (6 * i + 3)) & 7;
      int ss = ((i < 2 ? g_iref.y : g_iref.z) >> ((i & 1) * 8)) & 255;
      ind[i] = texi(sampleMap(map, proj(tcoord(coord)) / vec2(float(1 << (ss & 15)), float(1 << ((ss >> 4) & 15))))).abg;
    }
  }
  int lastC = 0, lastA = 0;
  for (int st = 0; st < NUM_STAGES; st++) {
    ivec4 S = g_stage[st];
    int ce = S.x, ae = S.y, ord = S.z, ks = S.w;
    int map = ord & 7, coord = (ord >> 3) & 7, en = (ord >> 6) & 1, chan = (ord >> 7) & 7;
    int rasSwap = comp(g_swap, ae & 3), texSwap = comp(g_swap, (ae >> 2) & 3);
    int indc = g_misc.w > 0 ? g_ind[st].x : 0;
    if (en != 0) {
      if (indc != 0) {
        int bt = indc & 3, fmt = (indc >> 2) & 3, bias = (indc >> 4) & 7, bs = (indc >> 7) & 3,
            mid = (indc >> 9) & 15, sw = (indc >> 13) & 7, tw = (indc >> 16) & 7, fb = (indc >> 20) & 1;
        int fmtMask = fmt == 0 ? 255 : fmt == 1 ? 31 : fmt == 2 ? 15 : 7;
        ivec3 sel = ind[bt < g_misc.w ? bt : 0];
        ivec3 iv = sel & ivec3(fmtMask);
        if (bs != 0) bumpA = (bs == 1 ? sel.x : bs == 2 ? sel.y : sel.z) & 0xF8;
        int bv = fmt == 0 ? -128 : 1;
        iv += ivec3((bias & 1) != 0 ? bv : 0, (bias & 2) != 0 ? bv : 0, (bias & 4) != 0 ? bv : 0);
        vec2 off = vec2(0.0);
        if (mid >= 1 && mid <= 3) {
          int m = mid - 1;
          ivec3 m0 = ivec3(u_indmtx[m * 2].xyz * 1024.0), m1 = ivec3(u_indmtx[m * 2 + 1].xyz * 1024.0);
          ivec2 it = ivec2(m0.x * iv.x + m0.y * iv.y + m0.z * iv.z, m1.x * iv.x + m1.y * iv.y + m1.z * iv.z) >> 3;
          int sc = int(u_indmtx[m * 2].w);
          it = sc >= 32 ? ivec2(0) : sc >= 0 ? it << sc : it >> -sc;
          off = vec2((it << 8) >> 8) / 128.0;
        }
        vec2 tcx = proj(tcoord(coord)) * u_texscale[coord] * u_texsize[map];
        if (sw == 6) tcx.x = 0.0; else if (sw >= 1 && sw <= 5) tcx.x = mod(tcx.x, float(256 >> (sw - 1)));
        if (tw == 6) tcx.y = 0.0; else if (tw >= 1 && tw <= 5) tcx.y = mod(tcx.y, float(256 >> (tw - 1)));
        tcx += off + (fb != 0 ? prevTc : vec2(0.0)); prevTc = tcx;
        tex = swz(texi(sampleMap(map, tcx / u_texsize[map])), texSwap);
      } else {
        tex = swz(texi(sampleMap(map, proj(tcoord(coord)) * u_texscale[coord])), texSwap);
      }
    }
    if (chan == 0) ras = swz(ras0, rasSwap);
    else if (chan == 1) ras = swz(ras1, rasSwap);
    else if (chan == 5) ras = ivec4(bumpA);
    else if (chan == 6) ras = ivec4(bumpA | (bumpA >> 5));
    else ras = ivec4(0);
    konst = ivec4(konstC(ks & 31), konstA((ks >> 5) & 31));
    // colour
    ivec3 A = carg((ce >> 12) & 15) & 255, B = carg((ce >> 8) & 15) & 255, Cc = carg((ce >> 4) & 15) & 255, D = carg(ce & 15);
    {
      int bias = (ce >> 16) & 3, op = (ce >> 18) & 1, clampv = (ce >> 19) & 1, scale = (ce >> 20) & 3, dest = (ce >> 22) & 3;
      ivec3 r;
      if (bias != 3) {
        r = op != 0 ? D - lerp3(A, B, Cc) : D + lerp3(A, B, Cc);
        r += ivec3(bias == 1 ? 128 : bias == 2 ? -128 : 0);
        r = scale == 1 ? r * 2 : scale == 2 ? r * 4 : scale == 3 ? r >> 1 : r;
      } else {
        int mode = (scale << 1) | op;
        bvec3 cond;
        if (mode == 0) cond = bvec3(A.r > B.r);
        else if (mode == 1) cond = bvec3(A.r == B.r);
        else if (mode == 2) cond = bvec3((A.g * 256 + A.r) > (B.g * 256 + B.r));
        else if (mode == 3) cond = bvec3((A.g * 256 + A.r) == (B.g * 256 + B.r));
        else if (mode == 4) cond = bvec3((A.b * 65536 + A.g * 256 + A.r) > (B.b * 65536 + B.g * 256 + B.r));
        else if (mode == 5) cond = bvec3((A.b * 65536 + A.g * 256 + A.r) == (B.b * 65536 + B.g * 256 + B.r));
        else if (mode == 6) cond = greaterThan(A, B);
        else cond = equal(A, B);
        r = D + ivec3(cond) * Cc;
      }
      setRgb(dest, clampv != 0 ? clamp(r, 0, 255) : clamp(r, -1024, 1023));
      lastC = dest;
    }
    // alpha
    {
      int Aa = aarg((ae >> 13) & 7) & 255, Ba = aarg((ae >> 10) & 7) & 255, Ca = aarg((ae >> 7) & 7) & 255, Da = aarg((ae >> 4) & 7);
      int bias = (ae >> 16) & 3, op = (ae >> 18) & 1, clampv = (ae >> 19) & 1, scale = (ae >> 20) & 3, dest = (ae >> 22) & 3;
      int ra;
      if (bias != 3) {
        ra = op != 0 ? Da - lerp1(Aa, Ba, Ca) : Da + lerp1(Aa, Ba, Ca);
        ra += bias == 1 ? 128 : bias == 2 ? -128 : 0;
        ra = scale == 1 ? ra * 2 : scale == 2 ? ra * 4 : scale == 3 ? ra >> 1 : ra;
      } else {
        int mode = (scale << 1) | op;
        bool cond;
        if (mode == 0) cond = A.r > B.r;
        else if (mode == 1) cond = A.r == B.r;
        else if (mode == 2) cond = (A.g * 256 + A.r) > (B.g * 256 + B.r);
        else if (mode == 3) cond = (A.g * 256 + A.r) == (B.g * 256 + B.r);
        else if (mode == 4) cond = (A.b * 65536 + A.g * 256 + A.r) > (B.b * 65536 + B.g * 256 + B.r);
        else if (mode == 5) cond = (A.b * 65536 + A.g * 256 + A.r) == (B.b * 65536 + B.g * 256 + B.r);
        else if (mode == 6) cond = Aa > Ba;
        else cond = Aa == Ba;
        ra = Da + (cond ? Ca : 0);
      }
      setA(dest, clampv != 0 ? clamp(ra, 0, 255) : clamp(ra, -1024, 1023));
      lastA = dest;
    }
  }
  ivec4 outc = ivec4(reg(lastC).rgb, reg(lastA).a) & 255;
  int af = g_misc.y;
  int c0 = af & 7, c1 = (af >> 3) & 7, aop = (af >> 6) & 3;
  if (!(c0 == 7 && c1 == 7 && aop <= 1)) {
    bool a = alphaCmp(c0, outc.a, u_alpharef.x), b = alphaCmp(c1, outc.a, u_alpharef.y);
    bool pass = aop == 0 ? (a && b) : aop == 1 ? (a || b) : aop == 2 ? (a != b) : (a == b);
    if (!pass) discard;
  }
  vec4 color = vec4(outc) / 255.0;
  int fogType = g_misc.z;
  if (fogType != 0) {
    float ze = u_fog.w != 0.0 ? u_fog.x * gl_FragCoord.z : u_fog.x / (u_fog.y - gl_FragCoord.z);
    float f = clamp(ze - u_fog.z, 0.0, 1.0);
    if (fogType == 4) f = 1.0 - exp2(-8.0 * f);
    else if (fogType == 5) f = 1.0 - exp2(-8.0 * f * f);
    else if (fogType == 6) f = exp2(-8.0 * (1.0 - f));
    else if (fogType == 7) f = exp2(-8.0 * (1.0 - f) * (1.0 - f));
    color.rgb = mix(color.rgb, u_fogcolor.rgb, f);
  }
  o_color = color;
}
)";

// the vertex shader's position and clipping part: genVS's, from its start to the lighting
static std::string genericVS() {
    ShaderKey k;
    memset(&k, 0, sizeof k);
    std::string base = genVS(k);   // position, clip distances (both written as 1.0 here: see below)
    size_t cut = base.find("  gl_ClipDistance[0]");
    std::string s = base.substr(0, cut);
    s.insert(s.find("void main() {"), kGenericVsDecl);
    s += "  if (g_gv.w != 0) { gl_ClipDistance[0] = clip.z + clip.w; gl_ClipDistance[1] = -clip.z; }\n"
         "  else { gl_ClipDistance[0] = 1.0; gl_ClipDistance[1] = 1.0; }\n";
    s += kGenericVsMain;
    return s;
}

// stages: a fixed count (1-4: the loop unrolls, and these cover nearly every material the game draws)
// or 0, the count from the block (any material)
static std::string genericFS(bool earlyZ, bool depthOnly, int stages) {
    std::string s = kFsHeader;
    if (earlyZ) s.insert(s.find('\n') + 1, "#extension GL_ARB_shader_image_load_store : require\nlayout(early_fragment_tests) in;\n");
    if (depthOnly) return s + "void main() { o_color = vec4(0.0); }\n";
    s += stages ? "#define NUM_STAGES " + std::to_string(stages) + "\n" : "#define NUM_STAGES g_misc.x\n";
    return s + kGenericFsBody;
}

static std::unordered_set<unsigned> s_genericProgs;   // the generic programs' GL names
static const int kGenericFixed = 4;   // programs with a fixed stage count: 1 to this
static ShaderProgram s_generic[2][2 + kGenericFixed];   // [earlyZ][0 depth only, 1 any count, 1 + n: n stages]
static bool s_genericReady = false;
static ProgramKey s_curKey;           // the current draw's key (shaderForCurrentState)

static bool genericWanted() {
    static int on = -1;
    if (on < 0) { const char* e = getenv("SMS_GX_GENERIC_SHADERS"); on = e && atoi(e) ? 1 : 0; }
    return on != 0;
}

// SMS_GX_GENERIC_FALLBACK=1: per-material programs as usual, but a material without its program yet is
// drawn with a generic one at once (Dolphin's "hybrid ubershaders"), and its program is not compiled
// while the game runs: its key is kept, and the next start prepares it behind its screen. So nothing
// the game shows is ever missing, and no frame (nor the sound) ever waits for the compiler.
// (s_genericFallback: declared in gx_shader.cpp, before the key cache that asks for it)
static bool genericFallbackWanted() {
    static int on = -1;
    if (on < 0) { const char* e = getenv("SMS_GX_GENERIC_FALLBACK"); on = e && atoi(e) ? 1 : 0; }
    return on != 0;
}

// at start, on the game's thread: the programs, compiled while the game shows nothing yet
static void genericSetup() {
    if (!genericWanted() && !genericFallbackWanted()) return;
    const auto t0 = std::chrono::steady_clock::now();
    const bool early = shaderHasEarlyFragmentTests();
    const std::string vs = genericVS();
    for (int ez = 0; ez < 2; ez++)
    for (int v = 0; v < 2 + kGenericFixed; v++) {
        const bool depth = v == 0;
        const int stages = v >= 2 ? v - 1 : 0;
        if (ez && !early) { s_generic[1][v] = s_generic[0][v]; continue; }
        const std::string fs = genericFS(ez != 0, depth, stages);
        ShaderProgram& sp = s_generic[ez][v];
        glt::sync([&] {
            GLuint a = compile(GL_VERTEX_SHADER, vs), b = compile(GL_FRAGMENT_SHADER, fs);
            GLuint p = glCreateProgram();
            glAttachShader(p, a);
            glAttachShader(p, b);
            bindAttributes(p);
            glLinkProgram(p);
            GLint ok = 0;
            glGetProgramiv(p, GL_LINK_STATUS, &ok);
            if (!ok) {
                char log[4096];
                glGetProgramInfoLog(p, sizeof log, nullptr, log);
                logmsg("generic program link failed: %s", log);
            }
            glDeleteShader(a);
            glDeleteShader(b);
            setupProgram(p, sp, true);
            // (not drawn once here as the others are: with no material of their own yet, that draw left
            // Citron's GPU hung at the next present; their code is made at the first real draw instead)
            static const bool prime = getenv("SMS_GX_GENERIC_PRIME") != nullptr;
            if (prime) primeProgram(p);
            GLuint blk = glGetUniformBlockIndex(p, "GenBlock");
            if (blk != GL_INVALID_INDEX) glUniformBlockBinding(p, blk, 1);
            s_genericProgs.insert(p);
            if (!ok) sp.prog = 0;
        });
        sp.id = -2 - (ez * 8 + v);
        // made slowly only when the driver's cache does not have them (the first start): then on the
        // preparation screen
        static const bool screen = !getenv("SMS_GX_GENERIC_NOSCREEN");
        if (screen && std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(200))
            prepareScreen(size_t(ez * (2 + kGenericFixed) + v + 1), size_t(2 * (2 + kGenericFixed)), true);
        if (const char* dir = getenv("SMS_GX_DUMP_SHADERS")) {
            char path[1024];
            snprintf(path, sizeof path, "%s/generic%d.vs", dir, ez * 8 + v);
            if (FILE* f = fopen(path, "w")) { fputs(vs.c_str(), f); fclose(f); }
            snprintf(path, sizeof path, "%s/generic%d.fs", dir, ez * 8 + v);
            if (FILE* f = fopen(path, "w")) { fputs(fs.c_str(), f); fclose(f); }
        }
    }
    bool ok = true;
    for (int v = 0; v < 2 + kGenericFixed; v++) ok = ok && s_generic[0][v].prog;
    s_genericReady = ok && genericWanted();
    s_genericFallback = ok && !genericWanted();
    const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1000.0;
    logmsg("generic programs: %s in %.0f ms", !ok ? "failed, per-material programs only"
           : s_genericReady ? "ready" : "ready, for materials not prepared yet", ms);
}

// the draw's material for a generic program, as GenBlock lays it out: its size in bytes, or 0 when the
// program is not a generic one (gx_render.cpp writes it beside the batch's vertices, binding 1)
size_t shaderGenericBlock(const ShaderProgram* sp, int32_t* out) {
    if (!s_genericProgs.count(sp->prog)) return 0;
    const ShaderKey& k = s_curKey.k;
    int32_t* o = out;
    for (int s = 0; s < 16; s++) {
        o[4 * s] = int32_t(k.colorEnv[s]);
        o[4 * s + 1] = int32_t(k.alphaEnv[s]);
        o[4 * s + 2] = int32_t(k.order[s]);
        o[4 * s + 3] = int32_t(k.ksel[s]);
    }
    o += 64;
    for (int s = 0; s < 16; s++) { o[4 * s] = int32_t(k.ind[s]); o[4 * s + 1] = o[4 * s + 2] = o[4 * s + 3] = 0; }
    o += 64;
    o[0] = int32_t(k.numStages); o[1] = int32_t(k.alphaFunc); o[2] = int32_t(k.fogType); o[3] = int32_t(k.numInd);
    o += 4;
    for (int t = 0; t < 4; t++) o[t] = int32_t(k.swap[t]);
    o += 4;
    o[0] = int32_t(k.iref); o[1] = int32_t(g.bp[BP_RAS1_SS0] & 0xFFFF); o[2] = int32_t(g.bp[BP_RAS1_SS1] & 0xFFFF); o[3] = 0;
    o += 4;
    o[0] = int32_t(k.numTexGens); o[1] = int32_t(k.numChans); o[2] = int32_t(k.dualTex); o[3] = int32_t(k.clip);
    o += 4;
    for (int i = 0; i < 4; i++) o[i] = int32_t(k.chan[i]);
    o += 4;
    for (int i = 0; i < 8; i++) { o[4 * i] = int32_t(k.texgen[i]); o[4 * i + 1] = int32_t(k.post[i]); o[4 * i + 2] = o[4 * i + 3] = 0; }
    o += 32;
    return size_t(o - out) * 4;
}
