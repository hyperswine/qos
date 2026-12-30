static void gfx_bind_thread(void) {
  pthread_t self = pthread_self();
  if (G.haveTid && pthread_equal(G.boundTid, self)) return;
#ifdef FPR_DESKTOP_GL
  glfwMakeContextCurrent(G.window);
#else
  if (!eglMakeCurrent(G.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, G.ctx))
    fpr_cpanic("gfx: eglMakeCurrent (thread rebind) failed");
#endif
  G.boundTid = self; G.haveTid = 1;
}

static const char *kVS =
#ifdef FPR_DESKTOP_GL
    "#version 330 core\n"
#else
    "#version 310 es\n"
    "precision highp float;\n"
#endif
    "layout(location=0) in vec3 inPos;\n"
    "layout(location=1) in vec3 inNormal;\n"
    "layout(location=2) in vec4 iM0;\n"
    "layout(location=3) in vec4 iM1;\n"
    "layout(location=4) in vec4 iM2;\n"
    "layout(location=5) in vec4 iM3;\n"
    "layout(location=6) in vec4 iColor;\n"
    "layout(location=7) in vec4 iClip;\n"
    "uniform mat4 uView; uniform mat4 uProj;\n"
    "out vec3 vN; out vec3 vW; out vec3 vC; out float vZ; out float vA; out vec4 vClip;\n"
    "void main(){ mat4 model = mat4(iM0,iM1,iM2,iM3);\n"
    "  vec4 world = model*vec4(inPos,1.0); vW = world.xyz; vClip = iClip;\n"
    "  vN = mat3(model)*inNormal; vC = iColor.rgb; vA = iColor.a;\n"
    "  vec4 eye = uView*world; vZ = -eye.z;\n"
    "  gl_Position = uProj*eye; }\n";
static const char *kFS =
#ifdef FPR_DESKTOP_GL
  "#version 330 core\n"
#else
    "#version 310 es\n"
    "precision highp float;\n"
#endif
    "in vec3 vN; in vec3 vW; in vec3 vC; in float vZ; in float vA; in vec4 vClip;\n"
    "uniform vec3 uLightPos; uniform vec3 uLightColor;\n"
    "uniform vec3 uAmbient; uniform vec3 uFog; uniform vec2 uFogRange;\n"
    "uniform bool uUnlit; uniform vec3 uEyePos; uniform bool uHemi;\n"
    "out vec4 fragColor;\n"
    "void main(){ if (vW.x < vClip.x || vW.x > vClip.z || vW.y < vClip.y || vW.y > vClip.w) discard;\n"
    "  if (uUnlit) { fragColor = vec4(vC, vA); return; }\n"
    "  float maxC = max(vC.r, max(vC.g, vC.b));\n"
    "  vec3 base = maxC > 1.05 ? vC / maxC : vC;\n"
    "  vec3 n = normalize(vN);\n"
    "  vec3 l = normalize(uLightPos - vW);\n"
    "  float d = max(dot(n,l), 0.0);\n"
    "  vec3 amb = uAmbient;\n"
    "  vec3 rim = vec3(0.0);\n"
    "  if (uHemi) {\n"
    "    float h = n.y * 0.5 + 0.5;\n"
    "    vec3 skyBounce = mix(uAmbient, uFog, 0.35) * 1.15;\n"
    "    vec3 gndBounce = uAmbient * vec3(0.58, 0.54, 0.46);\n"
    "    amb = mix(gndBounce, skyBounce, h);\n"
    "    vec3 v = normalize(uEyePos - vW);\n"
    "    float fres = pow(1.0 - max(dot(n, v), 0.0), 3.0);\n"
    "    rim = mix(uFog, uLightColor, 0.45) * (fres * h * 0.22);\n"
    "  }\n"
    "  vec3 c = base * amb + d * base * uLightColor + rim;\n"
    "  if (maxC > 1.05) {\n"
    "    float em = clamp((maxC - 1.0) * 2.0, 0.0, 1.0);\n"
    "    c = mix(c, base * min(maxC, 1.35), em);\n"
    "  }\n"
    "  float f = clamp((vZ - uFogRange.x)/(uFogRange.y - uFogRange.x), 0.0, 1.0);\n"
    "  fragColor = vec4(mix(c, uFog, f), vA); }\n";

/* text: streamed quads (pos, uv, colour), unlit, the SDF atlas
 * thresholded per pixel -- fwidth keeps the edge one pixel soft at
 * every size, which is the whole reason for a distance field */
static const char *kTVS =
#ifdef FPR_DESKTOP_GL
    "#version 330 core\n"
#else
    "#version 310 es\n"
    "precision highp float;\n"
#endif
    "layout(location=0) in vec3 inPos;\n"
    "layout(location=1) in vec2 inUV;\n"
    "layout(location=2) in vec4 inCol;\n"
    "layout(location=3) in vec4 inClip;\n"
    "uniform mat4 uView; uniform mat4 uProj;\n"
    "out vec2 vUV; out vec4 vC; out float vZ; out vec3 vW; out vec4 vClip;\n"
    "void main(){ vec4 eye = uView*vec4(inPos,1.0); vZ = -eye.z; vW = inPos; vClip = inClip;\n"
    "  vUV = inUV; vC = inCol; gl_Position = uProj*eye; }\n";
static const char *kTFS =
#ifdef FPR_DESKTOP_GL
    "#version 330 core\n"
#else
    "#version 310 es\n"
    "precision highp float;\n"
#endif
    "in vec2 vUV; in vec4 vC; in float vZ; in vec3 vW; in vec4 vClip;\n"
    "uniform sampler2D uTex; uniform vec3 uFog; uniform vec2 uFogRange;\n"
    "out vec4 fragColor;\n"
    "void main(){ if (vW.x < vClip.x || vW.x > vClip.z || vW.y < vClip.y || vW.y > vClip.w) discard;\n"
    "  float s = texture(uTex, vUV).r;\n"
#ifdef FPR_DESKTOP_GL
    /* A Euclidean gradient keeps diagonals as crisp as vertical stems. */
    "  float w = clamp(length(vec2(dFdx(s),dFdy(s))) * 0.65, 0.012, 0.25);\n"
#else
    "  float w = clamp(fwidth(s) * 0.9, 0.02, 0.25);\n"
#endif
    "  float a = smoothstep(0.5 - w, 0.5 + w, s);\n"
    "  float f = clamp((vZ - uFogRange.x)/(uFogRange.y - uFogRange.x), 0.0, 1.0);\n"
    "  fragColor = vec4(mix(vC.rgb, uFog, f), a * vC.a); }\n";

static GLuint gfx_shader(GLenum type, const char *src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, 0);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetShaderInfoLog(s, sizeof log, 0, log);
    qos_hostlog("gfx: shader error: %s", log);
    fpr_cpanic("gfx: shader compile failed");
  }
  return s;
}

#ifndef FPR_DESKTOP_GL
int fpr_gpu_vec_axpb(uw *col, uw len, sw av, sw bv) {
  static GLuint program, buffer;
  static GLint uA, uB, uN;
  if (!G.inited || !G.haveTid || !pthread_equal(G.boundTid, pthread_self()) || len > UINT32_MAX)
    return 0;
  if (!program) {
    static const char *source =
        "#version 310 es\n"
        "layout(local_size_x=256) in;\n"
        "layout(std430, binding=0) buffer Data { int values[]; };\n"
        "uniform int uA; uniform int uB; uniform uint uN;\n"
        "void main(){ uint i=gl_GlobalInvocationID.x; if(i<uN) values[i]=uA*values[i]+uB; }\n";
    GLuint shader = gfx_shader(GL_COMPUTE_SHADER, source);
    program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(program); program = 0; return 0; }
    uA = glGetUniformLocation(program, "uA");
    uB = glGetUniformLocation(program, "uB");
    uN = glGetUniformLocation(program, "uN");
    glGenBuffers(1, &buffer);
  }
  size_t bytes = (size_t)len * sizeof(int32_t);
  int32_t *values = malloc(bytes);
  if (!values) return 0;
  for (uw i = 0; i < len; i++) values[i] = (int32_t)(sw)col[i];
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
  glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)bytes, values, GL_STREAM_COPY);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffer);
  glUseProgram(program);
  glUniform1i(uA, (GLint)av);
  glUniform1i(uB, (GLint)bv);
  glUniform1ui(uN, (GLuint)len);
  glDispatchCompute((GLuint)((len + 255) / 256), 1, 1);
  glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
  void *mapped = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)bytes, GL_MAP_READ_BIT);
  if (!mapped) { free(values); return 0; }
  memcpy(values, mapped, bytes);
  glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
  for (uw i = 0; i < len; i++) col[i] = (uw)(sw)values[i];
  free(values);
  return 1;
}

/* mirrors runtime/vec.c col_t: cap at 0, base (contiguous) at W */
typedef struct {
  uw cap;
  uw *base;
} gfx_gpu_col_t;

int fpr_gpu_vec_fold_pair_sum(void *col0v, void *col1v, uw len, sw seed, sw *out) {
  static GLuint program, input[2], output;
  if (len < 65536 || !G.inited || !G.haveTid ||
      !pthread_equal(G.boundTid, pthread_self()) || len > UINT32_MAX)
    return 0;
  if (!program) {
    static const char *source =
        "#version 310 es\n"
        "layout(local_size_x=256) in;\n"
        "layout(std430, binding=0) readonly buffer Left { int left[]; };\n"
        "layout(std430, binding=1) readonly buffer Right { int right[]; };\n"
        "layout(std430, binding=2) writeonly buffer Sums { int sums[]; };\n"
        "uniform uint uN;\n"
        "void main(){ uint i=gl_GlobalInvocationID.x; if(i<uN) sums[i]=left[i]+right[i]; }\n";
    GLuint shader = gfx_shader(GL_COMPUTE_SHADER, source);
    program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(program); program = 0; return 0; }
    glGenBuffers(2, input);
    glGenBuffers(1, &output);
  }
  gfx_gpu_col_t *cols[2] = {(gfx_gpu_col_t *)col0v, (gfx_gpu_col_t *)col1v};
  size_t bytes = (size_t)len * sizeof(int32_t);
  int32_t *values[2] = {malloc(bytes), malloc(bytes)};
  if (!values[0] || !values[1]) { free(values[0]); free(values[1]); return 0; }
  for (int k = 0; k < 2; k++) {
    sw *span = (sw *)cols[k]->base;
    for (uw i = 0; i < len; i++) {
      if (span[i] < INT32_MIN || span[i] > INT32_MAX) {
        free(values[0]); free(values[1]); return 0;
      }
      values[k][i] = (int32_t)span[i];
    }
  }
  for (uw i = 0; i < len; i++) {
    int64_t pair = (int64_t)values[0][i] + values[1][i];
    if (pair < INT32_MIN || pair > INT32_MAX) {
      free(values[0]); free(values[1]); return 0;
    }
  }
  for (int k = 0; k < 2; k++) {
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, input[k]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)bytes, values[k], GL_STREAM_COPY);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (GLuint)k, input[k]);
  }
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, output);
  glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)bytes, 0, GL_STREAM_READ);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, output);
  glUseProgram(program);
  glUniform1ui(glGetUniformLocation(program, "uN"), (GLuint)len);
  glDispatchCompute((GLuint)((len + 255) / 256), 1, 1);
  glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
  void *mapped = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)bytes, GL_MAP_READ_BIT);
  if (!mapped) { free(values[0]); free(values[1]); return 0; }
  int32_t *lane_sums = mapped;
  uw acc = (uw)seed;
  for (uw i = 0; i < len; i++) acc += (uw)(sw)lane_sums[i];
  glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
  free(values[0]); free(values[1]);
  *out = (sw)acc;
  return 1;
}
#endif

/* Surfaceless EGL supports software Mesa and STAR64's vendor PowerVR Mesa.
 * Optional dma-buf blits present through the GPU; CPU readback is the fallback. */
#ifndef FPR_DESKTOP_GL
static EGLDisplay egl_display(const char **how) {
  PFNEGLGETPLATFORMDISPLAYEXTPROC getPlat =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  const char *exts = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
  if (getPlat && exts && strstr(exts, "EGL_MESA_platform_surfaceless")) {
    EGLDisplay d = getPlat(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, 0);
    if (d != EGL_NO_DISPLAY) { *how = "surfaceless"; return d; }
  }
  *how = "default";
  return eglGetDisplay(EGL_DEFAULT_DISPLAY);
}
#endif

#ifdef FPR_DESKTOP_GL
static void gfx_desktop_pixels(int *w, int *h) {
  int fw, fh;
  glfwGetFramebufferSize(G.window, &fw, &fh);
  const char *setting = getenv("FPR_GFX_RENDER_SCALE");
  int scale = setting && !strcmp(setting,"1") ? 1 :
              setting && !strcmp(setting,"2") ? 2 : 0;
  gfx_pixels(G.w, G.h, fw, fh, scale, w, h);
  qos_hostlog("[desktopgl] logical %dx%d, display %dx%d, render %dx%d",
              G.w, G.h, fw, fh, *w, *h);
}

/* Multisample coverage at native pixel centres. Keep the usual single-sample
 * target for readback, presentation and 3D. Never filter neighbouring pixels
 * or change the SDF shader. Allocate once per backing size, on first UI use. */
static void gfx_drop_ui_target(void) {
  if (G.uiFbo) glDeleteFramebuffers(1, &G.uiFbo);
  if (G.uiColor) glDeleteRenderbuffers(1, &G.uiColor);
  if (G.uiDepth) glDeleteRenderbuffers(1, &G.uiDepth);
  G.uiFbo = G.uiColor = G.uiDepth = 0;
}

static GLuint gfx_ui_target(void) {
  if (G.uiTried) return G.uiFbo;
  G.uiTried = 1;
  const char *setting = getenv("FPR_GFX_UI_MSAA");
  if (setting && !strcmp(setting, "0")) return 0;
  GLint samples = 0;
  glGetIntegerv(GL_MAX_SAMPLES, &samples);
  samples = gfx_ui_samples(G.pixelW, G.pixelH, samples);
  if (!samples) return 0;
  glGenFramebuffers(1, &G.uiFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, G.uiFbo);
  glGenRenderbuffers(1, &G.uiColor);
  glBindRenderbuffer(GL_RENDERBUFFER, G.uiColor);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, G.pixelW, G.pixelH);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, G.uiColor);
  glGenRenderbuffers(1, &G.uiDepth);
  glBindRenderbuffer(GL_RENDERBUFFER, G.uiDepth);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, G.pixelW, G.pixelH);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, G.uiDepth);
  GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  if (status != GL_FRAMEBUFFER_COMPLETE) {
    qos_hostlog("[desktopgl] UI MSAA unavailable (0x%x), using single sampling", status);
    gfx_drop_ui_target();
  }
  return G.uiFbo;
}
#endif

static void gfx_target_storage(int w, int h) {
#ifdef FPR_DESKTOP_GL
  gfx_drop_ui_target();
  G.uiTried = 0;
#endif
  glBindTexture(GL_TEXTURE_2D, G.fboColor);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
  glBindRenderbuffer(GL_RENDERBUFFER, G.fboDepth);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
  G.pixelW = w; G.pixelH = h;
}

void gfx_init(int w, int h) { /* raw export: gfx_raw.h */
  if (G.inited) return;
  const char *requested_size = getenv("FPR_GFX_SIZE");
  int requested_w, requested_h;
  if (requested_size && sscanf(requested_size, "%dx%d", &requested_w, &requested_h) == 2 &&
      requested_w >= 64 && requested_h >= 64 && requested_w <= 8192 && requested_h <= 8192) {
    w = requested_w; h = requested_h;
  }
#ifdef FPR_DESKTOP_GL
  if (w <= 0) w = 1280;
  if (h <= 0) h = 720;
  if (!glfwInit()) fpr_cpanic("desktopgl: glfwInit failed");
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
  G.window = glfwCreateWindow(w, h, "FPRISC Desktop GL", 0, 0);
  if (!G.window) fpr_cpanic("desktopgl: glfwCreateWindow failed");
  glfwMakeContextCurrent(G.window);
  glfwSetKeyCallback(G.window, gfx_key_cb);
  glfwSetCharCallback(G.window, gfx_char_cb);
  glfwSetCursorPosCallback(G.window, gfx_cursor_cb);
  glfwSetMouseButtonCallback(G.window, gfx_mouse_cb);
  glfwSetScrollCallback(G.window, gfx_scroll_cb);
  glfwSetWindowFocusCallback(G.window, gfx_focus_cb);
  glfwSetWindowSizeCallback(G.window, gfx_size_cb);
  glfwSetFramebufferSizeCallback(G.window, gfx_framebuffer_cb);
  glfwSwapInterval(1);
  G.boundTid = pthread_self(); G.haveTid = 1;
  qos_hostlog("[desktopgl] GLFW  OpenGL %s  %s",
              glGetString(GL_VERSION), glGetString(GL_RENDERER));
#else
  /* THE MONITOR LINK GOES FIRST, always -- before EGL.
   *
   * Only the DRM master may modeset, and the master is whoever opened the
   * primary node first.  Initialising EGL opens it: Mesa's loader probes
   * /dev/dri/card* to find a driver for it.  So an EGL-first order hands
   * Mesa the master and leaves the scanout with EBUSY and nowhere to put
   * a frame -- on a Pi exactly as much as under QEMU.
   *
   * AUTO RESOLUTION: w or h of 0 means "the display's own mode", so the
   * FBO is created at exactly the monitor's resolution (1:1 blit, whole
   * screen, no scaling).  An explicit size is kept and blitted centred.
   * With no display (or FPR_DRM=0) the classic 640x480 stands, so
   * headless runs and replay checks are unchanged. */
  /* A CPU renderer can trade raster resolution for response time while
   * keeping the application's scene coordinates and the monitor mode. */
  const char *size = getenv("FPR_GFX_SIZE");
  int sw, sh;
  if (size && sscanf(size, "%dx%d", &sw, &sh) == 2 &&
      sw >= 64 && sh >= 64 && sw <= 8192 && sh <= 8192) { w = sw; h = sh; }
  int autoSize = (w <= 0 || h <= 0);
  drm_scanout_init(&G.drm, autoSize ? 0 : w, autoSize ? 0 : h);
  if (G.drm.on && autoSize) {
    w = (int)G.drm.mw;
    h = (int)G.drm.mh;
    G.drm.gw = w;
    G.drm.gh = h;
    G.drm.rd = (unsigned char *)malloc((size_t)w * h * 4);
    if (!G.drm.rd) G.drm.on = 0;
  }
  if (!G.drm.on && autoSize) {
    /* headless: FPR_GFX_SIZE=WxH forces a size (development aid for
     * exercising the wide-layout path without a display) */
    const char *e = getenv("FPR_GFX_SIZE");
    w = 640;
    h = 480;
    if (e && sscanf(e, "%dx%d", &w, &h) != 2) { w = 640; h = 480; }
    if (w < 64 || h < 64 || w > 8192 || h > 8192) { w = 640; h = 480; }
  }
  const char *how = "?";
  G.dpy = egl_display(&how);
  if (G.dpy == EGL_NO_DISPLAY) fpr_cpanic("gfx: no EGL display (is Mesa installed?)");
  EGLint maj, min;
  if (!eglInitialize(G.dpy, &maj, &min)) fpr_cpanic("gfx: eglInitialize failed");
  eglBindAPI(EGL_OPENGL_ES_API);
  static const EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                   EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
  EGLConfig cfg; EGLint n = 0;
  eglChooseConfig(G.dpy, cfgAttr, &cfg, 1, &n);
  static const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3,
                                   EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  G.ctx = eglCreateContext(G.dpy, n ? cfg : 0, EGL_NO_CONTEXT, ctxAttr);
  if (G.ctx == EGL_NO_CONTEXT) fpr_cpanic("gfx: eglCreateContext(ES 3.1) failed");
  if (!eglMakeCurrent(G.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, G.ctx))
    fpr_cpanic("gfx: eglMakeCurrent (surfaceless) failed");
  G.boundTid = pthread_self(); G.haveTid = 1;
  qos_hostlog("[gfx] EGL %d.%d (%s)  %s / %s", maj, min, how,
              glGetString(GL_RENDERER), glGetString(GL_VERSION));
#endif

  GLuint vs = gfx_shader(GL_VERTEX_SHADER, kVS), fs = gfx_shader(GL_FRAGMENT_SHADER, kFS);
  G.prog = glCreateProgram();
  glAttachShader(G.prog, vs); glAttachShader(G.prog, fs);
  glLinkProgram(G.prog);
  GLint ok = 0;
  glGetProgramiv(G.prog, GL_LINK_STATUS, &ok);
  if (!ok) fpr_cpanic("gfx: program link failed");
  glDeleteShader(vs); glDeleteShader(fs);
  G.uProj = glGetUniformLocation(G.prog, "uProj");
  G.uView = glGetUniformLocation(G.prog, "uView");
  G.uLightPos = glGetUniformLocation(G.prog, "uLightPos");
  G.uLightColor = glGetUniformLocation(G.prog, "uLightColor");
  G.uAmbient = glGetUniformLocation(G.prog, "uAmbient");
  G.uFog = glGetUniformLocation(G.prog, "uFog");
  G.uFogRange = glGetUniformLocation(G.prog, "uFogRange");
  G.uUnlit = glGetUniformLocation(G.prog, "uUnlit");
  G.uEyePos = glGetUniformLocation(G.prog, "uEyePos");
  G.uHemi = glGetUniformLocation(G.prog, "uHemi");
  {
    GLuint tvs = gfx_shader(GL_VERTEX_SHADER, kTVS), tfs = gfx_shader(GL_FRAGMENT_SHADER, kTFS);
    G.tprog = glCreateProgram();
    glAttachShader(G.tprog, tvs); glAttachShader(G.tprog, tfs);
    glLinkProgram(G.tprog);
    GLint tok = 0;
    glGetProgramiv(G.tprog, GL_LINK_STATUS, &tok);
    if (!tok) fpr_cpanic("gfx: text program link failed");
    glDeleteShader(tvs); glDeleteShader(tfs);
    G.tuView = glGetUniformLocation(G.tprog, "uView");
    G.tuProj = glGetUniformLocation(G.tprog, "uProj");
    G.tuFog = glGetUniformLocation(G.tprog, "uFog");
    G.tuFogRange = glGetUniformLocation(G.tprog, "uFogRange");
    G.tuTex = glGetUniformLocation(G.tprog, "uTex");
    glGenTextures(1, &G.ttex);
    glBindTexture(GL_TEXTURE_2D, G.ttex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, FONT_ATLAS_W, FONT_ATLAS_H, 0, GL_RED, GL_UNSIGNED_BYTE, font_atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenVertexArrays(1, &G.tvao);
    glBindVertexArray(G.tvao);
    glGenBuffers(1, &G.tvbo);
    glBindBuffer(GL_ARRAY_BUFFER, G.tvbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, TVF * sizeof(float), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, TVF * sizeof(float), (void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, TVF * sizeof(float), (void *)(5 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, TVF * sizeof(float), (void *)(9 * sizeof(float)));
    glBindVertexArray(0);
    G.tstage = malloc((size_t)MAX_TEXT * 6 * TVF * sizeof(float));
    if (!G.tstage) fpr_cpanic("gfx: text staging alloc");
    G.ntext = 0;
  }

  /* offscreen target: surfaceless EGL has no default framebuffer */
  G.w = w; G.h = h; G.initW = w; G.initH = h;
  glGenTextures(1, &G.fboColor);
  glGenRenderbuffers(1, &G.fboDepth);
#ifdef FPR_DESKTOP_GL
  gfx_desktop_pixels(&w, &h);
#endif
  gfx_target_storage(w, h);
  glGenFramebuffers(1, &G.fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, G.fboColor, 0);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, G.fboDepth);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    fpr_cpanic("gfx: offscreen framebuffer incomplete");
  G.inited = 1;
}

void gfx_dims(int *w, int *h) { /* raw export: gfx_raw.h */
  *w = G.inited ? G.w : 0;
  *h = G.inited ? G.h : 0;
}

/* content-addressed upload: a MeshId is uploaded once, ever */
/* upload interleaved [px py pz nx ny nz] + indices as the mesh's buffers */
static void mesh_upload(mesh_t *m, const float *v, int nv, const uint32_t *ix, int ni) {
  mesh_generation++;
  glGenVertexArrays(1, &m->vao);
  glBindVertexArray(m->vao);
  glGenBuffers(1, &m->vbo);
  glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)nv * sizeof(float)), v, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void *)(3 * sizeof(float)));
  glGenBuffers(1, &m->ebo);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ebo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)ni * sizeof(uint32_t)), ix, GL_STATIC_DRAW);
  m->indexCount = ni;
  m->stage = malloc(MAX_INST * sizeof(inst_t));
  m->nstage = 0;
}

/* Registration and lazy built-ins share a name index. Draw and transparency
 * passes still traverse the original insertion-ordered mesh array. */
static uint32_t mesh_name_hash(const char *name, uw len) {
  uint32_t hash = 2166136261u;
  for (uw i = 0; i < len; i++)
    hash = (hash ^ (unsigned char)name[i]) * 16777619u;
  return hash;
}

static mesh_t *mesh_named(const char *name, uw len, uint32_t hash) {
  if (!G.mesh_cap) return NULL;
  for (int slot = G.mesh_buckets[hash % G.mesh_cap]; slot; ) {
    mesh_t *m = &G.meshes[slot - 1];
    if (m->name_hash == hash && m->name_len == len && !memcmp(m->name, name, len))
      return m;
    slot = m->next_named;
  }
  return NULL;
}

static void mesh_index_slot(int i) {
  mesh_t *m = &G.meshes[i];
  int *head = &G.mesh_buckets[m->name_hash % G.mesh_cap];
  m->next_named = *head;
  *head = i + 1;
}

static mesh_t *mesh_slot(const char *name, uw len, uint32_t hash) {
  if (G.nmeshes == G.mesh_cap) {
    /* grow: callers hold no mesh_t* across a call that can add a mesh */
    int cap = G.mesh_cap ? G.mesh_cap * 2 : MESHES_FIRST;
    mesh_t *grown = realloc(G.meshes, (size_t)cap * sizeof(mesh_t));
    if (!grown) fpr_cpanic("gfx: out of memory growing the mesh table");
    memset(grown + G.mesh_cap, 0, (size_t)(cap - G.mesh_cap) * sizeof(mesh_t));
    G.meshes = grown; G.mesh_cap = cap;
    free(G.mesh_buckets);
    G.mesh_buckets = calloc((size_t)cap, sizeof *G.mesh_buckets);
    if (!G.mesh_buckets) fpr_cpanic("gfx: out of memory indexing meshes");
    for (int i = 0; i < G.nmeshes; i++) mesh_index_slot(i);
  }
  mesh_t *m = &G.meshes[G.nmeshes++];
  memset(m, 0, sizeof *m);
  m->name = malloc(len + 1);
  if (!m->name) fpr_cpanic("gfx: out of memory storing mesh name");
  memcpy(m->name, name, len);
  m->name[len] = 0;
  m->name_len = len;
  m->name_hash = hash;
  mesh_index_slot(G.nmeshes - 1);
  return m;
}

/* the registered tier: a mesh the PROGRAM carries (tools/mkmesh.sol from
 * an STL) as text -- whitespace-separated milli ints, 9 per triangle
 * (three corners) -- registered once after glInit through glMesh.  The
 * normal is the triangle's own, so a low-poly model shades as facets.
 * Re-registering a name replaces its geometry.  Returns the triangle
 * count, -1 for malformed text. */
int64_t gfx_mesh_load(const char *name, const char *text, uint64_t len) {
  gfx_bind_thread();
  /* count numbers: a number is an optional '-' and a digit run, whatever
   * separates them (a chunk boundary may carry no space at all) */
  uint64_t nint = 0;
  for (uint64_t i = 0; i < len;) {
    if (text[i] == '-' || (text[i] >= '0' && text[i] <= '9')) {
      nint++;
      if (text[i] == '-') i++;
      while (i < len && text[i] >= '0' && text[i] <= '9') i++;
    } else
      i++;
  }
  if (nint == 0 || nint % 9) {
    qos_hostlog("[gfx] mesh %s: malformed text (%llu numbers, not a multiple of 9)", name, (unsigned long long)nint);
    return -1;
  }
  int ntri = (int)(nint / 9);
  float *v = malloc((size_t)ntri * 3 * 6 * sizeof(float));
  uint32_t *ix = malloc((size_t)ntri * 3 * sizeof(uint32_t));
  if (!v || !ix) fpr_cpanic("gfx: mesh alloc");
  uint64_t i = 0;
  for (int t = 0; t < ntri; t++) {
    v3 c[3];
    for (int k = 0; k < 3; k++) {
      float w[3];
      for (int a = 0; a < 3; a++) {
        while (i < len && !(text[i] == '-' || (text[i] >= '0' && text[i] <= '9'))) i++;
        int neg = 0; long val = 0;
        if (text[i] == '-') { neg = 1; i++; }
        while (i < len && text[i] >= '0' && text[i] <= '9') { val = val * 10 + (text[i] - '0'); i++; }
        w[a] = (float)(neg ? -val : val) / 1000.0f;
      }
      c[k] = (v3){w[0], w[1], w[2]};
    }
    v3 e1 = v3sub(c[1], c[0]), e2 = v3sub(c[2], c[0]);
    v3 n = v3norm(v3cross(e1, e2));
    for (int k = 0; k < 3; k++) {
      float *o = &v[(size_t)(t * 3 + k) * 6];
      o[0] = c[k].x; o[1] = c[k].y; o[2] = c[k].z; o[3] = n.x; o[4] = n.y; o[5] = n.z;
      ix[t * 3 + k] = (uint32_t)(t * 3 + k);
    }
  }
  uw nlen = strlen(name);
  uint32_t hash = mesh_name_hash(name, nlen);
  mesh_t *m = mesh_named(name, nlen, hash);
  if (m) { /* replace: drop the old buffers */
    glDeleteBuffers(1, &m->vbo); glDeleteBuffers(1, &m->ebo); glDeleteVertexArrays(1, &m->vao);
    if (m->staticVBO) { glDeleteBuffers(1, &m->staticVBO); m->staticVBO = 0; m->staticCount = 0; G.staticCompiled = 0; }
    if (m->dynVBO) { glDeleteBuffers(1, &m->dynVBO); m->dynVBO = 0; }
    free(m->stage);
  } else
    m = mesh_slot(name, nlen, hash);
  mesh_upload(m, v, ntri * 3 * 6, ix, ntri * 3);
  free(v); free(ix);
  qos_hostlog("[gfx] mesh %s: %d triangles", m->name, ntri);
  return ntri;
}

static mesh_t *gfx_mesh(const char *name, uw len) {
  uint32_t hash = mesh_name_hash(name, len);
  mesh_t *m = mesh_named(name, len, hash);
  if (m) return m;
  m = mesh_slot(name, len, hash);

  static rawmesh_t raw; /* big; static scratch — single-threaded by the service actor */
  if (!strcmp(m->name, "cube")) mesh_cube(&raw);
  else if (!strcmp(m->name, "plane")) mesh_plane(&raw);
  else if (!strcmp(m->name, "sphere")) mesh_sphere(&raw);
  else if (!strcmp(m->name, "disc")) mesh_disc(&raw);
  else if (!strcmp(m->name, "coin")) mesh_coin(&raw);
  else if (!strcmp(m->name, "corner")) mesh_corner(&raw);
  else if (!strcmp(m->name, "quad")) mesh_quad(&raw);
  else if (!strcmp(m->name, "arc")) mesh_arc(&raw);
  else fpr_cpanic("gfx: unknown mesh id (registry: cube plane sphere quad disc coin corner arc, or a glMesh-registered name)");

  mesh_upload(m, raw.v, raw.nv, raw.ix, raw.ni);
  if (!m->stage) fpr_cpanic("gfx: instance staging alloc");
  return m;
}

/* bind the instance stream from instance `first` on (no BaseInstance in
 * ES 3.1: the translucent tail is drawn from an offset pointer) */
static void gfx_bind_instances_at(GLuint vbo, int first) {
  size_t base = (size_t)first * sizeof(inst_t);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  for (int i = 0; i < 4; i++) {
    GLuint loc = (GLuint)(2 + i);
    glEnableVertexAttribArray(loc);
    glVertexAttribPointer(loc, 4, GL_FLOAT, GL_FALSE, sizeof(inst_t),
                          (void *)(base + (size_t)(i * 4) * sizeof(float)));
    glVertexAttribDivisor(loc, 1);
  }
  glEnableVertexAttribArray(6);
  glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(inst_t),
                        (void *)(base + offsetof(inst_t, color)));
  glVertexAttribDivisor(6, 1);
  glEnableVertexAttribArray(7);
  glVertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, sizeof(inst_t),
                        (void *)(base + offsetof(inst_t, clip)));
  glVertexAttribDivisor(7, 1);
}
static void gfx_bind_instances(GLuint vbo) { gfx_bind_instances_at(vbo, 0); }

/* the dynamics of one mesh: partitioned in place (opaque first), uploaded,
 * and the OPAQUE part drawn.  The translucent tail (alpha < 1) is left
 * for draw_translucent, which sorts every mesh's tail and the text
 * together, far to near, so a veil over a chip and a label behind smoke
 * both come out right whatever mesh they use. */
static float *g_sort_view;
static float view_z(const inst_t *it) {
  const float *v = g_sort_view;
  return v[2] * it->model[12] + v[6] * it->model[13] + v[10] * it->model[14] + v[14];
}
static int draw_opaque_dyn(mesh_t *m, int64_t *bytes) {
  int n = m->nstage, nopq = 0;
  for (int i = 0; i < n; i++)
    if (m->stage[i].color[3] >= 0.999f) {
      if (i != nopq) { inst_t t = m->stage[i]; m->stage[i] = m->stage[nopq]; m->stage[nopq] = t; }
      nopq++;
    }
  m->nopaque = nopq;
  if (!nopq) return 0;
  if (!m->dynVBO) glGenBuffers(1, &m->dynVBO);
  glBindBuffer(GL_ARRAY_BUFFER, m->dynVBO);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)nopq * sizeof(inst_t)), m->stage, GL_DYNAMIC_DRAW);
  *bytes += (int64_t)((size_t)nopq * sizeof(inst_t));
  glBindVertexArray(m->vao);
  gfx_bind_instances_at(m->dynVBO, 0);
  glDrawElementsInstanced(GL_TRIANGLES, m->indexCount, GL_UNSIGNED_INT, 0, nopq);
  return 1;
}

/* one translucent item: a mesh instance (mesh >= 0) or a text glyph */
struct titem { float z; int mesh, idx; };
static int cmp_titem_far_first(const void *a, const void *b) {
  float za = ((const titem_t *)a)->z, zb = ((const titem_t *)b)->z;
  return za < zb ? -1 : za > zb ? 1 : 0;
}
static float text_view_z(int g) {
  const float *v = g_sort_view, *o = G.tstage + (size_t)g * 6 * TVF;
  return v[2] * o[0] + v[6] * o[1] + v[10] * o[2] + v[14];
}
static void text_set_uniforms(const m4 *view, const m4 *proj, v3 fog, float fogNear, float fogFar) {
  glUseProgram(G.tprog);
  glUniformMatrix4fv(G.tuView, 1, GL_FALSE, view->m);
  glUniformMatrix4fv(G.tuProj, 1, GL_FALSE, proj->m);
  glUniform3f(G.tuFog, fog.x, fog.y, fog.z);
  glUniform2f(G.tuFogRange, fogNear, fogFar);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, G.ttex);
  glUniform1i(G.tuTex, 0);
}
static int draw_translucent(const m4 *view, const m4 *proj, v3 fog, float fogNear, float fogFar, int64_t *bytes) {
  int total = G.ntext;
  for (int i = 0; i < G.nmeshes; i++) total += G.meshes[i].nstage - G.meshes[i].nopaque;
  if (!total) return 0;
  if (total > G.titemCap) {
    G.titemCap = total + 1024;
    G.titems = realloc(G.titems, (size_t)G.titemCap * sizeof(titem_t));
    G.tinst = realloc(G.tinst, (size_t)G.titemCap * sizeof(inst_t));
    G.tsorted = realloc(G.tsorted, (size_t)G.titemCap * 6 * TVF * sizeof(float));
    if (!G.titems || !G.tinst || !G.tsorted) fpr_cpanic("gfx: translucent staging alloc");
  }
  g_sort_view = (float *)view->m;
  int n = 0;
  for (int i = 0; i < G.nmeshes; i++) {
    mesh_t *m = &G.meshes[i];
    for (int k = m->nopaque; k < m->nstage; k++) {
      G.titems[n].z = view_z(&m->stage[k]); G.titems[n].mesh = i; G.titems[n].idx = k; n++;
    }
  }
  for (int g = 0; g < G.ntext; g++) {
    G.titems[n].z = text_view_z(g); G.titems[n].mesh = -1; G.titems[n].idx = g; n++;
  }
  qsort(G.titems, (size_t)n, sizeof(titem_t), cmp_titem_far_first);
  /* lay the sorted instances and glyphs out contiguously, so a run is a
   * range in one buffer */
  int ni = 0, ng = 0;
  for (int i = 0; i < n; i++) {
    titem_t *t = &G.titems[i];
    if (t->mesh >= 0) G.tinst[ni++] = G.meshes[t->mesh].stage[t->idx];
    else { memcpy(G.tsorted + (size_t)ng * 6 * TVF, G.tstage + (size_t)t->idx * 6 * TVF, 6 * TVF * sizeof(float)); ng++; }
  }
  if (!G.tinstVBO) glGenBuffers(1, &G.tinstVBO);
  if (ni) {
    glBindBuffer(GL_ARRAY_BUFFER, G.tinstVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)ni * sizeof(inst_t)), G.tinst, GL_DYNAMIC_DRAW);
    *bytes += (int64_t)((size_t)ni * sizeof(inst_t));
  }
  if (ng) {
    glBindBuffer(GL_ARRAY_BUFFER, G.tvbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)ng * 6 * TVF * sizeof(float)), G.tsorted, GL_DYNAMIC_DRAW);
    *bytes += (int64_t)((size_t)ng * 6 * TVF * sizeof(float));
    text_set_uniforms(view, proj, fog, fogNear, fogFar);
  }
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDepthMask(GL_FALSE);
  int draws = 0, ii = 0, gi = 0;
  for (int i = 0; i < n;) {
    int mesh = G.titems[i].mesh, j = i;
    while (j < n && G.titems[j].mesh == mesh) j++;
    int count = j - i;
    if (mesh >= 0) {
      mesh_t *m = &G.meshes[mesh];
      glUseProgram(G.prog);
      glBindVertexArray(m->vao);
      gfx_bind_instances_at(G.tinstVBO, ii);
      glDrawElementsInstanced(GL_TRIANGLES, m->indexCount, GL_UNSIGNED_INT, 0, count);
      ii += count;
    } else {
      glUseProgram(G.tprog);
      glBindVertexArray(G.tvao);
      glDrawArrays(GL_TRIANGLES, gi * 6, count * 6);
      gi += count;
    }
    draws++;
    i = j;
  }
  glDepthMask(GL_TRUE);
  glDisable(GL_BLEND);
  glBindVertexArray(0);
  glUseProgram(G.prog);
  return draws;
}

