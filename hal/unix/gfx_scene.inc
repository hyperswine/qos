/* ---- text ------------------------------------------------------------
 * A text entity is Ent (mode, "string") pos yaw (em, em, 1) colour: the
 * mesh slot carries the string, mode 0 stands the text up in its local
 * XY plane (the 2D layer; a billboard-ish label), mode 1 lays it flat on
 * the ground (local y -> world -z, so it reads from +Z looking down).
 * pos is the PEN: the left end of the baseline.  Each glyph is its whole
 * atlas cell placed at the pen, so the only per-glyph datum is the
 * advance.  Six vertices per glyph, streamed each frame, drawn after
 * the meshes: blended, depth-tested, not depth-written. */
static void clip_reset(void) {
  G.clip[0] = -CLIP_FAR; G.clip[1] = -CLIP_FAR; G.clip[2] = CLIP_FAR; G.clip[3] = CLIP_FAR;
}
static void stage_text(int mode, const unsigned char *s, uw len, v3 pos, float yaw, v3 sc, v3 col, float alpha) {
  m4 model = m4mul(m4translate(pos), m4rotY(yaw));
  if (mode == 1) {
    m4 flat = m4id();
    flat.m[5] = 0; flat.m[6] = -1; flat.m[9] = 1; flat.m[10] = 0;
    model = m4mul(model, flat);
  }
  model = m4mul(model, m4scale(sc));
  const float cell = (float)FONT_CELL / FONT_EM;
  const float x0 = -(float)FONT_PEN_X / FONT_EM, ytop = (float)FONT_PEN_Y / FONT_EM, ybot = ytop - cell;
  const float du = (float)FONT_CELL / FONT_ATLAS_W, dv = (float)FONT_CELL / FONT_ATLAS_H;
  float pen = 0;
  for (uw i = 0; i < len; i++) {
    int c = s[i];
    if (c < 32 || c > 126) c = '?';
    int gi = c - 32;
    if (c != ' ') {
      if (G.ntext == MAX_TEXT) fpr_cpanic("gfx: too much text in one frame");
      float u0 = (float)(gi % FONT_COLS) * du, v0 = (float)(gi / FONT_COLS) * dv;
      float lx0 = pen + x0, lx1 = lx0 + cell;
      float q[4][4] = {{lx0, ytop, u0, v0}, {lx1, ytop, u0 + du, v0}, {lx1, ybot, u0 + du, v0 + dv}, {lx0, ybot, u0, v0 + dv}};
      static const int order[6] = {0, 2, 1, 0, 3, 2};
      float *o = G.tstage + (size_t)G.ntext * 6 * TVF;
      for (int k = 0; k < 6; k++) {
        const float *v = q[order[k]];
        const float *m = model.m;
        o[0] = m[0] * v[0] + m[4] * v[1] + m[12];
        o[1] = m[1] * v[0] + m[5] * v[1] + m[13];
        o[2] = m[2] * v[0] + m[6] * v[1] + m[14];
        o[3] = v[2]; o[4] = v[3];
        o[5] = col.x; o[6] = col.y; o[7] = col.z; o[8] = alpha;
        o[9] = G.clip[0]; o[10] = G.clip[1]; o[11] = G.clip[2]; o[12] = G.clip[3];
        o += TVF;
      }
      G.ntext++;
    }
    pen += font_adv[gi];
  }
}
/* ==== the FPRISC scene walker ======================================== */
/* value layout (fpr.h/runtime.c): Int = (n<<1)|1; objects = hdr{tid,var}
 * + V fields at +8.  T_LIST var 0/1 = Nil/Cons(head,tail); tuples tid 4
 * (triples tid 5), arity implied by this schema. */
static float fmilli(V v) {
  if (!ISINT(v)) fpr_cpanic("gfx: expected Int (milli-units) in scene");
  return (float)UNTAG(v) / 1000.0f;
}
static V *fields(V v, uint32_t tid, const char *what) {
  if (ISINT(v) || TID(v) != tid) fpr_cpanic(what);
  return (V *)((char *)v + 8);
}
/* scene (4 fields) and entity (5 fields) arrived as flat tuples in the
 * PoC -- which the compiler now honestly rejects (Tup2/Tup3 only), so
 * they are app-declared CONSTRUCTORS (e.g. Scene s d l c / Ent m p y
 * s c in gfxdemo.fpr).  Constructor payloads lay out exactly like
 * tuple payloads (hdr + V fields at +8) and the walker's contract is
 * POSITIONAL, so any 4-/5-field heap value works: check only that it
 * is a heap object and read the fields. */
static V *nfields(V v, const char *what) {
  if (ISINT(v)) fpr_cpanic(what);
  return (V *)((char *)v + 8);
}
static v3 walk_v3(V v) {
  V *f = fields(v, 5, "gfx: expected (x, y, z) triple");
  return (v3){fmilli(f[0]), fmilli(f[1]), fmilli(f[2])};
}
/* a colour: (r, g, b) opaque, or (r, g, b, a) -- alpha in milli */
static float walk_color(V v, v3 *col) {
  if (!ISINT(v) && TID(v) == T_TUP4) {
    V *f = (V *)((char *)v + 8);
    *col = (v3){fmilli(f[0]), fmilli(f[1]), fmilli(f[2])};
    float a = fmilli(f[3]);
    return a < 0 ? 0 : a > 1 ? 1 : a;
  }
  *col = walk_v3(v);
  return 1.0f;
}
/* entity = (mesh, pos, yawMilli, scale, color): stage one instance */
static void walk_entity(V v) {
  V *f = nfields(v, "gfx: expected entity (Ent mesh pos yaw scale color)");
  V ms = f[0];
  if (!ISINT(ms) && TID(ms) == 4) { /* (mode, "text"): a text entity */
    V *tf = (V *)((char *)ms + 8);
    if (!ISINT(tf[0]) || ISINT(tf[1]) || TID(tf[1]) != T_STR)
      fpr_cpanic("gfx: text entity must be Ent (modeInt, String) pos yaw scale color");
    str_t *ts = (str_t *)tf[1];
    v3 tcol;
    float ta = walk_color(f[4], &tcol);
    stage_text((int)UNTAG(tf[0]), (const unsigned char *)ts->bytes, ts->len, walk_v3(f[1]), fmilli(f[2]), walk_v3(f[3]), tcol, ta);
    return;
  }
  if (ISINT(ms) || TID(ms) != T_STR) fpr_cpanic("gfx: entity mesh must be a String or (mode, text)");
  str_t *s = (str_t *)ms;
  if (s->len == 4 && !memcmp(s->bytes, "clip", 4)) { /* a state change, not a mesh */
    v3 cp = walk_v3(f[1]), cs = walk_v3(f[3]);
    if (cs.x <= 0 || cs.y <= 0) clip_reset();
    else {
      G.clip[0] = cp.x - cs.x * 0.5f; G.clip[1] = cp.y - cs.y * 0.5f;
      G.clip[2] = cp.x + cs.x * 0.5f; G.clip[3] = cp.y + cs.y * 0.5f;
    }
    return;
  }
  mesh_t *m = gfx_mesh((const char *)s->bytes, s->len);
  if (m->nstage == MAX_INST) fpr_cpanic("gfx: too many instances of one mesh");
  inst_t *it = &m->stage[m->nstage++];
  v3 pos = walk_v3(f[1]);
  m4 rot;
  if (!ISINT(f[2]) && TID(f[2]) == 5) {
    v3 r = walk_v3(f[2]);
    rot = m4mul(m4rotY(r.y), m4mul(m4rotX(r.x), m4rotZ(r.z)));
  } else {
    rot = m4rotY(fmilli(f[2]));
  }
  v3 sc = walk_v3(f[3]);
  v3 col;
  float alpha = walk_color(f[4], &col);
  m4 model = m4mul(m4translate(pos), m4mul(rot, m4scale(sc)));
  memcpy(it->model, model.m, sizeof it->model);
  it->color[0] = col.x; it->color[1] = col.y; it->color[2] = col.z; it->color[3] = alpha;
  memcpy(it->clip, G.clip, sizeof it->clip);
}
static void walk_list(V v, void (*each)(V)) {
  for (;;) {
    if (ISINT(v) || TID(v) != T_LIST) fpr_cpanic("gfx: expected a list in scene");
    if (VAR(v) == 0) return; /* Nil: the V_NIL immediate, never dereferenced */
    V *f = (V *)((char *)v + 8);
    each(f[0]);
    v = f[1];
  }
}
static void stage_clear(void) {
  for (int i = 0; i < G.nmeshes; i++) G.meshes[i].nstage = 0;
  G.ntext = 0;
}

/* ---- packed-dynamics vector reader ----------------------------------
 * The walker may run HOST-SIDE (qosp) against an APP-side vector, so
 * it reads the storage raw -- these mirrors restate vec.c's layout,
 * which is PINNED ("field offsets here are mirrored by Codegen.hs"):
 * one contiguous span per column (cap at 0, base at W). */
typedef struct { uw cap; uw *base; } gfx_col_t;
typedef struct {
  uint32_t tid, var;
  uw len, eltid, elvar, ncols;
  uint8_t *kinds;   /* one byte per column: bit 0 raw word, bit 1 float bits, bit 3 wide (vec_layout.h VK_*) */
  gfx_col_t **cols; /* the column directory */
} gfx_vec_t;

static sw gfx_vec_int_at(V vec, uw i) {
  gfx_vec_t *x = (gfx_vec_t *)vec;
  if (ISINT(vec) || x->ncols < 1)
    fpr_cpanic("gfx: packed dynamics: not an Int vector");
  if (i >= x->len) fpr_cpanic("gfx: packed dynamics: index out of range");
  gfx_col_t *c = x->cols[0];
  /* raw Int columns (kind bit 0) store RAW sw words; boxed store
   * tagged values -- match get_cell's convention exactly */
  uw raw = c->base[i];
  /* a float column here would be IEEE bits, not a number this packer
   * can use -- refuse rather than reinterpret (kind bit 1) */
  if (x->kinds[0] & 2) fpr_cpanic("gfx: packed dynamics: float column, expected Int");
  if (x->kinds[0] & 1) return (sw)raw;
  /* a wide Int column (VK_WIDE) has held an Int beyond the small range once.
   * Its small Ints are still raw words; a large one is a word whose top two
   * bits differ (VW_SMALL), and no position or colour is that large */
  if (x->kinds[0] & 8) {
    if ((raw ^ (raw << 1)) >> (sizeof(uw) * 8 - 1))
      fpr_cpanic("gfx: packed dynamics: an Int too large for a scene");
    return (sw)raw;
  }
  V v = (V)raw;
  if (!ISINT(v)) fpr_cpanic("gfx: packed dynamics: element not an Int");
  return UNTAG(v);
}

/* ==== the raw surface (gfx_raw.h) ====================================
 * The V-CONSTRUCTING layer was factored out (gfx_fpr.c) the same way
 * net.c's socket tier was (net_raw.c), and for the same reason: this
 * core has exactly two consumers -- the co-compiled posix HAL, and
 * qosp's HAL table.  What stays here is allocation-free with respect
 * to the FPRISC heap: gfx_render_scene WALKS the scene value read-only
 * (fine across images: qosp shares the app's address space and fpr.h
 * layout), and results leave through out-params; whichever side wraps
 * this builds its V results with ITS OWN allocator. */
static int gfx_render_pass(uint64_t scenev, int64_t *draws_out, int64_t *dyn_bytes_out) {
  V scene = (V)scenev;
  if (!G.inited) fpr_cpanic("glRender: glInit first");
#ifdef FPR_DESKTOP_GL
  gfx_sync_target();
#endif
  gfx_bind_thread();
  V *f = nfields(scene, "gfx: scene must be (Scene statics dynamics lights camera)");
  int draws = 0; sw dynBytes = 0;

  /* statics: compiled to GPU buffers ONCE PER STATICS VALUE.  Value
   * identity is the invalidation: a shell that flips screens hands a
   * different (immutable, retained) statics list, and the compiled
   * buffers rebuild -- the gen_view discipline, on GPU buffers.  Same
   * pointer = same value here because the app RETAINS the list it
   * passes (a freed-and-recycled address cannot still be handed in). */
  if (G.staticCompiled && G.lastStatics != (uint64_t)f[0]) {
    for (int i = 0; i < G.nmeshes; i++) {
      mesh_t *m = &G.meshes[i];
      if (m->staticVBO) { glDeleteBuffers(1, &m->staticVBO); m->staticVBO = 0; }
      m->staticCount = 0;
    }
    G.staticCompiled = 0;
  }
  if (!G.staticCompiled) {
    stage_clear();
    clip_reset();
    walk_list(f[0], walk_entity);
    for (int i = 0; i < G.nmeshes; i++) {
      mesh_t *m = &G.meshes[i];
      if (!m->nstage) continue;
      glGenBuffers(1, &m->staticVBO);
      glBindBuffer(GL_ARRAY_BUFFER, m->staticVBO);
      glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)m->nstage * sizeof(inst_t)), m->stage,
                   GL_STATIC_DRAW);
      m->staticCount = m->nstage;
    }
    G.staticCompiled = 1;
    G.lastStatics = (uint64_t)f[0];
  }

  /* dynamics: staged from the value and re-uploaded, every frame.
   * Two shapes are accepted:
   *   a LIST of Ent values -- the general walk; or
   *   (vecHandle, n)       -- PACKED dynamics: n cube instances laid
   *                           out [x y z yaw sx sy sz r g b] * n in
   *                           one Int vector.  The app owns the vector
   *                           (typically double-buffered, mutated in
   *                           place with Vector.set) and no per-frame
   *                           list is ever allocated -- the gen_view
   *                           delta as a linear framebuffer handle. */
  stage_clear();
  {
    V dyn = f[1];
    int packed = 0;
    if (!ISINT(dyn) && TID(dyn) == 4) { /* a 2-tuple, not a list cell */
      V *df = (V *)((char *)dyn + 8);
      if (!ISINT(df[0]) && ISINT(df[1])) {
        uw n = (uw)UNTAG(df[1]);
        mesh_t *m = gfx_mesh("cube", 4);
        if (n > MAX_INST) fpr_cpanic("gfx: packed dynamics: too many instances");
        for (uw i = 0; i < n; i++) {
          uw b = i * 10;
          sw w[10];
          for (int k = 0; k < 10; k++)
            w[k] = gfx_vec_int_at(df[0], b + (uw)k);
          inst_t *it = &m->stage[m->nstage++];
          v3 pos = {(float)w[0] / 1000.0f, (float)w[1] / 1000.0f, (float)w[2] / 1000.0f};
          v3 sc = {(float)w[4] / 1000.0f, (float)w[5] / 1000.0f, (float)w[6] / 1000.0f};
          v3 col = {(float)w[7] / 1000.0f, (float)w[8] / 1000.0f, (float)w[9] / 1000.0f};
          m4 model = m4mul(m4translate(pos),
                           m4mul(m4rotY((float)w[3] / 1000.0f), m4scale(sc)));
          memcpy(it->model, model.m, sizeof it->model);
          it->color[0] = col.x; it->color[1] = col.y; it->color[2] = col.z; it->color[3] = 1.0f;
          it->clip[0] = -CLIP_FAR; it->clip[1] = -CLIP_FAR; it->clip[2] = CLIP_FAR; it->clip[3] = CLIP_FAR;
        }
        packed = 1;
      }
    }
    clip_reset();
    if (!packed) walk_list(f[1], walk_entity);
  }
  /* Camera: an INT is the 2D case -- the eye distance in milli, looking
   * at the origin with the standard fov.  That form exists because a
   * TUPLE here is a heap value nested in a per-frame message, and a
   * nested heap value gets no ARC entry of its own: its slab is either
   * pinned with the root or reclaimed while the walker still needs it.
   * An Int is immediate, so the frame path allocates nothing at all --
   * this is what a 20-minute "heap exhausted" fuse on a Pi cost.
   * The tuple form stays for the 3D scenes that move the camera. */
  m4 view, proj;
  v3 eyePos;
  int is3D = !ISINT(f[3]);
  if (!is3D) {
    float z = (float)UNTAG(f[3]) / 1000.0f;
    eyePos = (v3){0, 0, z};
    view = m4lookAt(eyePos, (v3){0, 0, 0}, (v3){0, 1, 0});
    proj = m4persp(0.927f, (float)G.w / (float)G.h, 0.1f, 100.0f);
  } else {
    V *cam = fields(f[3], 5, "gfx: camera must be (eye, target, fovMilli)");
    eyePos = walk_v3(cam[0]);
    view = m4lookAt(eyePos, walk_v3(cam[1]), (v3){0, 1, 0});
    proj = m4persp(fmilli(cam[2]), (float)G.w / (float)G.h, 0.1f, 100.0f);
  }
  v3 lp = {5, 5, 5}, lc = {1, 1, 1};
  v3 sky = {0.06f, 0.07f, 0.09f}, amb = {0.15f, 0.15f, 0.15f};
  float fogNear = 1000.0f, fogFar = 2000.0f; /* no sky entry: fog off */
  V lv = f[2];
  if (!ISINT(lv) && TID(lv) == T_LIST && VAR(lv) == 1) {
    V *lf = (V *)((char *)lv + 8);
    V *l0 = fields(lf[0], 4, "gfx: light must be (pos, color)");
    lp = walk_v3(l0[0]); lc = walk_v3(l0[1]);
    /* a second entry is the sky: (clearAndFogColor, ambientColor); with
     * it, distance fog settles the far edge of the world into the sky
     * between 30 and 78 units from the eye */
    V rest = lf[1];
    if (!ISINT(rest) && TID(rest) == T_LIST && VAR(rest) == 1) {
      V *rf = (V *)((char *)rest + 8);
      V *l1 = fields(rf[0], 4, "gfx: sky must be (fogColor, ambient)");
      sky = walk_v3(l1[0]); amb = walk_v3(l1[1]);
      fogNear = 30.0f; fogFar = 78.0f;
    }
  }

  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  glViewport(0, 0, G.pixelW, G.pixelH);
  glEnable(GL_DEPTH_TEST);
  glClearColor(sky.x, sky.y, sky.z, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glUseProgram(G.prog);
  glUniform1i(G.uUnlit, 0);
  glUniform1i(G.uHemi, is3D);
  glUniform3f(G.uEyePos, eyePos.x, eyePos.y, eyePos.z);
  glUniformMatrix4fv(G.uView, 1, GL_FALSE, view.m);
  glUniformMatrix4fv(G.uProj, 1, GL_FALSE, proj.m);
  glUniform3f(G.uLightPos, lp.x, lp.y, lp.z);
  glUniform3f(G.uLightColor, lc.x, lc.y, lc.z);
  glUniform3f(G.uAmbient, amb.x, amb.y, amb.z);
  glUniform3f(G.uFog, sky.x, sky.y, sky.z);
  glUniform2f(G.uFogRange, fogNear, fogFar);

  for (int i = 0; i < G.nmeshes; i++) {
    mesh_t *m = &G.meshes[i];
    if (!m->staticCount) continue;
    glBindVertexArray(m->vao);
    gfx_bind_instances(m->staticVBO);
    glDrawElementsInstanced(GL_TRIANGLES, m->indexCount, GL_UNSIGNED_INT, 0, m->staticCount);
    draws++;
  }
  { int64_t b = 0;
    for (int i = 0; i < G.nmeshes; i++) draws += draw_opaque_dyn(&G.meshes[i], &b);
    draws += draw_translucent(&view, &proj, sky, fogNear, fogFar, &b);
    dynBytes += (sw)b; }
  *draws_out = draws;
  *dyn_bytes_out = dynBytes;
  return 0;
}

#ifndef FPR_DESKTOP_GL
/* Import the display controller's linear XRGB buffer into the GPU. This
 * keeps the existing KMS ownership and CPU fallback, but avoids readback
 * and CPU scaling on drivers supporting cross-device dma-buf rendering. */
static int gfx_gpu_scanout_init(void) {
  if (G.scanoutTried) return G.scanoutFbo != 0;
  G.scanoutTried = 1;
  const char *enabled = getenv("FPR_DRM_GPU_BLIT");
  if (!enabled || strcmp(enabled, "1")) return 0;
  const char *exts = eglQueryString(G.dpy, EGL_EXTENSIONS);
  PFNEGLCREATEIMAGEKHRPROC create = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
  PFNEGLDESTROYIMAGEKHRPROC destroy = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
  PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC storage =
      (PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC)eglGetProcAddress("glEGLImageTargetRenderbufferStorageOES");
  int fd = -1;
  if (!exts || !strstr(exts, "EGL_EXT_image_dma_buf_import") ||
      !create || !destroy || !storage || (fd = drm_scanout_export_fd(&G.drm)) < 0)
    goto fail;
  EGLint attrs[] = {EGL_WIDTH, (EGLint)G.drm.mw, EGL_HEIGHT, (EGLint)G.drm.mh,
      EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_XRGB8888,
      EGL_DMA_BUF_PLANE0_FD_EXT, fd, EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
      EGL_DMA_BUF_PLANE0_PITCH_EXT, (EGLint)G.drm.pitch, EGL_NONE};
  G.scanoutImage = create(G.dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, 0, attrs);
  close(fd); fd = -1;
  if (G.scanoutImage == EGL_NO_IMAGE_KHR) goto fail;
  glGenRenderbuffers(1, &G.scanoutColor);
  glBindRenderbuffer(GL_RENDERBUFFER, G.scanoutColor);
  storage(GL_RENDERBUFFER, (GLeglImageOES)G.scanoutImage);
  glGenFramebuffers(1, &G.scanoutFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, G.scanoutFbo);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, G.scanoutColor);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
      glGetError() != GL_NO_ERROR) goto fail;
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  qos_hostlog("[gfx] GPU scanout blit: dma-buf XRGB %ux%u, no CPU readback", G.drm.mw, G.drm.mh);
  return 1;
fail:
  if (fd >= 0) close(fd);
  qos_hostlog("[gfx] GPU scanout import unavailable (EGL 0x%x GL 0x%x); using CPU presentation",
              eglGetError(), glGetError());
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  if (G.scanoutFbo) glDeleteFramebuffers(1, &G.scanoutFbo);
  if (G.scanoutColor) glDeleteRenderbuffers(1, &G.scanoutColor);
  if (G.scanoutImage != EGL_NO_IMAGE_KHR && destroy) destroy(G.dpy, G.scanoutImage);
  G.scanoutFbo = G.scanoutColor = 0; G.scanoutImage = EGL_NO_IMAGE_KHR;
  return 0;
}

static int gfx_gpu_scanout_present(void) {
  if (!gfx_gpu_scanout_init()) return 0;
  int x, y, w, h;
  drm_scanout_rect(&G.drm, &x, &y, &w, &h);
  int sw = G.drm.scale ? G.w : w, sh = G.drm.scale ? G.h : h;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, G.fbo);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, G.scanoutFbo);
  const GLfloat black[] = {0, 0, 0, 1};
  glClearBufferfv(GL_COLOR, 0, black);
  /* GL's bottom row becomes the monitor's top row in the shared buffer. */
  glBlitFramebuffer(0, G.h, sw, G.h - sh, x, y, x + w, y + h,
                    GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glFinish(); /* GPU writes must complete before the existing live scanout. */
  GLenum error = glGetError();
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  if (error != GL_NO_ERROR) {
    qos_hostlog("[gfx] GPU scanout blit failed (GL 0x%x); using CPU presentation", error);
    /* Keep imported objects alive until process exit, but never retry this path. */
    G.scanoutFbo = 0;
    return 0;
  }
  drm_scanout_damage(&G.drm, 0, 0, (int)G.drm.mw, (int)G.drm.mh);
  return 1;
}
#endif

static void gfx_present(void) {
#ifdef FPR_DESKTOP_GL
  {
    int fbw, fbh;
    glfwGetFramebufferSize(G.window, &fbw, &fbh);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, G.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, G.pixelW, G.pixelH, 0, 0, fbw, fbh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glfwSwapBuffers(G.window);
    glfwPollEvents();
  }
#else
  /* scanout present: FBO -> dumb buffer, every rendered frame */
  if (G.drm.on) {
    if (gfx_gpu_scanout_present()) return;
    glReadPixels(0, 0, G.w, G.h, GL_RGBA, GL_UNSIGNED_BYTE, G.drm.rd);
    drm_scanout_present(&G.drm);
  } else {
    /* An offscreen frame still needs a submission boundary. With neither
     * swap nor scanout readback, V3D keeps extending one command list until
     * buffer allocation fails (and Mesa 24.0.9 dereferences the null BO).
     * Flush submits asynchronously; snapshots retain their explicit finish. */
    glFlush();
  }
#endif
}

int gfx_render_scene(uint64_t scenev, int64_t *draws_out, int64_t *dyn_bytes_out) {
  retained_ui_valid = 0;
  int r = gfx_render_pass(scenev, draws_out, dyn_bytes_out);
  gfx_present();
  return r;
}

/* Compare exact staged pixels' inputs, not object addresses or a hash.
 * Only a UI over an empty 3D scene with the default clear colour qualifies.
 * This lets a CPU renderer leave its previous frame visible while input is
 * polled at the normal MVU rate. Animated text/geometry still redraws. */
static int nil_list(V v) { return !ISINT(v) && TID(v) == T_LIST && VAR(v) == 0; }
static int retain_ui(V scene, V ui, int64_t dist) {
  static unsigned char *previous, *current;
  static size_t previous_size, previous_cap, current_cap;
  V *s = nfields(scene, "gfx: expected scene");
  V lights = s[2];
  int default_clear = nil_list(lights) ||
    (!ISINT(lights) && TID(lights) == T_LIST && VAR(lights) == 1 &&
     nil_list(((V *)((char *)lights + 8))[1]));
  if (!getenv("FPR_GFX_RETAIN_UI") || !nil_list(s[0]) || !nil_list(s[1]) || !default_clear || !ISINT(s[3])) {
    retained_ui_valid = 0;
    return 0;
  }
  if (!nil_list(lights)) {
    V *pair = fields(((V *)((char *)lights + 8))[0], 4, "gfx: light must be (pos, color)");
    (void)walk_v3(pair[0]); (void)walk_v3(pair[1]);
  }
  gfx_bind_thread();
  stage_clear(); clip_reset(); walk_list(ui, walk_entity);
  size_t text_bytes = (size_t)G.ntext * 6 * TVF * sizeof(float);
  uint64_t meta[] = {(uint64_t)G.w, (uint64_t)G.h, (uint64_t)dist,
    mesh_generation, (uint64_t)G.nmeshes, (uint64_t)G.ntext,
    getenv("FPR_GFX_UNLIT_UI") != NULL};
  size_t size = sizeof meta + text_bytes;
  for (int i=0; i<G.nmeshes; i++) size += sizeof(uint64_t) + (size_t)G.meshes[i].nstage * sizeof(inst_t);
  if (size > current_cap) {
    unsigned char *p = realloc(current, size);
    if (!p) fpr_cpanic("gfx: retained UI allocation failed");
    current = p; current_cap = size;
  }
  size_t at = 0;
  memcpy(current, meta, sizeof meta); at += sizeof meta;
  memcpy(current + at, G.tstage, text_bytes); at += text_bytes;
  for (int i=0; i<G.nmeshes; i++) {
    uint64_t count = (uint64_t)G.meshes[i].nstage;
    size_t bytes = (size_t)count * sizeof(inst_t);
    memcpy(current + at, &count, sizeof count); at += sizeof count;
    if (bytes) memcpy(current + at, G.meshes[i].stage, bytes);
    at += bytes;
  }
  if (retained_ui_valid && size == previous_size && !memcmp(previous, current, size)) {
    if (!retained_ui_reported && getenv("FPR_GFX_TRACE")) qos_hostlog("[gfx] unchanged UI retained; input polling continues");
    retained_ui_reported = 1;
    return 1;
  }
  unsigned char *old = previous; size_t old_cap = previous_cap;
  previous = current; previous_cap = current_cap; previous_size = size;
  current = old; current_cap = old_cap;
  retained_ui_valid = 1; retained_ui_reported = 0;
  return 0;
}

/* the 2D layer: a second pass over the same frame -- the depth buffer
 * cleared (the UI is in front of everything), the colour kept, the
 * camera the Int form at dist milli on +Z looking at the origin (scene2d's
 * pixel space: 1 px = 25 milli, the distance IS the visible world height),
 * the light behind the camera so faces carry their instance colour.  The
 * list is walked as dynamics; then the frame is presented. */
int gfx_render_overlay(uint64_t scenev, uint64_t uiv, int64_t dist, int64_t *draws_out, int64_t *dyn_bytes_out) {
  if (!G.inited) fpr_cpanic("glRender: glInit first");
#ifdef FPR_DESKTOP_GL
  gfx_sync_target();
#endif
  int64_t profile_start = gfx_profile_enabled() ? gfx_profile_us() : 0;
  if (retain_ui((V)scenev, (V)uiv, dist)) {
    *draws_out = 0; *dyn_bytes_out = 0;
    gfx_profile_frame(profile_start, profile_start ? gfx_profile_us() : 0, 1);
    return 0;
  }
  int trace = getenv("FPR_GFX_TRACE") != NULL;
  struct timespec started, drawn, presented;
  if (trace) { clock_gettime(CLOCK_MONOTONIC, &started); qos_hostlog("[gfx] frame begin"); }
  int64_t d2 = 0, b2 = 0;
  int r = gfx_render_pass(scenev, draws_out, dyn_bytes_out);
  stage_clear();
  clip_reset();
  walk_list((V)uiv, walk_entity);
  float z = (float)dist / 1000.0f;
  float curAspect = (G.h > 0) ? (float)G.w / (float)G.h : 1.6f;
  float refAspect = (G.initW > 0 && G.initH > 0) ? (float)G.initW / (float)G.initH : curAspect;
  if (curAspect < refAspect && curAspect > 0.0f) z *= refAspect / curAspect;
  m4 view = m4lookAt((v3){0, 0, z}, (v3){0, 0, 0}, (v3){0, 1, 0});
  m4 proj = m4persp(0.927f, curAspect, 0.1f, 200.0f);
  /* An empty 2D base is just the clear colour set by gfx_render_pass.
   * Never replace a populated scene or change game overlay compositing. */
  GLuint target = G.fbo;
#ifdef FPR_DESKTOP_GL
  V *base = nfields((V)scenev, "gfx: expected scene");
  if (ISINT(base[3]) && nil_list(base[0]) && nil_list(base[1])) {
    GLuint aa = gfx_ui_target();
    if (aa) {
      target = aa;
      /* MSAA exposes even subpixel cracks between the straight bands and
       * quarter discs of a rounded box. Leave glyph positions untouched. */
      for (int i = 0; i < G.nmeshes; i++) {
        mesh_t *m = &G.meshes[i];
        if (strcmp(m->name, "quad") && strcmp(m->name, "corner") && strcmp(m->name, "arc")) continue;
        for (int j = 0; j < m->nstage; j++) {
          float *model = m->stage[j].model;
          if (model[10] != 0.001f || model[1] != 0 || model[2] != 0 || model[6] != 0) continue;
          if (dist != 25 * G.h) continue;
          float step = (z - model[14]) / G.h;
          model[12] = gfx_ui_aligned(model[12], step * 0.5f);
          model[13] = gfx_ui_aligned(model[13], step * 0.5f);
          model[0] = gfx_ui_aligned(model[0], step);
          model[5] = gfx_ui_aligned(model[5], step);
        }
      }
    }
  }
#endif
  glBindFramebuffer(GL_FRAMEBUFFER, target);
  glViewport(0, 0, G.pixelW, G.pixelH);
  glClear(GL_DEPTH_BUFFER_BIT | (target == G.fbo ? 0 : GL_COLOR_BUFFER_BIT));
  glUseProgram(G.prog);
  glUniform1i(G.uUnlit, getenv("FPR_GFX_UNLIT_UI") != NULL);
  glUniform1i(G.uHemi, 0);
  glUniform3f(G.uEyePos, 0.0f, 0.0f, z);
  glUniformMatrix4fv(G.uView, 1, GL_FALSE, view.m);
  glUniformMatrix4fv(G.uProj, 1, GL_FALSE, proj.m);
  glUniform3f(G.uLightPos, 0.0f, 0.0f, z * 40.0f);
  glUniform3f(G.uLightColor, 0.85f, 0.85f, 0.85f);
  glUniform3f(G.uAmbient, 0.15f, 0.15f, 0.15f);
  glUniform3f(G.uFog, 0.0f, 0.0f, 0.0f);
  glUniform2f(G.uFogRange, 1000.0f, 2000.0f);
  for (int i = 0; i < G.nmeshes; i++) d2 += draw_opaque_dyn(&G.meshes[i], &b2);
  d2 += draw_translucent(&view, &proj, (v3){0, 0, 0}, 1000.0f, 2000.0f, &b2);
#ifdef FPR_DESKTOP_GL
  if (target != G.fbo) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, G.fbo);
    glBlitFramebuffer(0, 0, G.pixelW, G.pixelH, 0, 0, G.pixelW, G.pixelH,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  }
#endif
  *draws_out += d2;
  *dyn_bytes_out += b2;
  if (trace) { clock_gettime(CLOCK_MONOTONIC, &drawn); qos_hostlog("[gfx] frame drawn"); }
  int64_t profile_drawn = profile_start ? gfx_profile_us() : 0;
  gfx_present();
  gfx_profile_frame(profile_start, profile_drawn, 0);
  if (trace) {
    clock_gettime(CLOCK_MONOTONIC, &presented);
    double draw_ms = (drawn.tv_sec - started.tv_sec) * 1000.0 + (drawn.tv_nsec - started.tv_nsec) / 1000000.0;
    double present_ms = (presented.tv_sec - drawn.tv_sec) * 1000.0 + (presented.tv_nsec - drawn.tv_nsec) / 1000000.0;
    qos_hostlog("[gfx] frame: draw %.1f ms, present %.1f ms", draw_ms, present_ms);
  }
  return r;
}

int gfx_save_ppm(const char *path) {
  if (!G.inited) fpr_cpanic("glSavePpm: glInit first");
  gfx_bind_thread();
  int w = G.pixelW, h = G.pixelH;
  unsigned char *pix = malloc((size_t)w * h * 4);
  if (!pix) return 1;
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  glFinish();
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  FILE *fp = fopen(path, "wb");
  if (!fp) { free(pix); return 1; }
  fprintf(fp, "P6\n%d %d\n255\n", w, h);
  for (int y = h - 1; y >= 0; y--) { /* GL is bottom-up; PPM top-down */
    const unsigned char *src = pix + (size_t)y * w * 4;
    for (int x = 0; x < w; x++) fwrite(src + x * 4, 1, 3, fp);
  }
  fclose(fp);
  free(pix);
  return 0;
}

