/* ==== small math (vecmath.hpp, column-major, ported verbatim) ======== */
typedef struct { float x, y, z; } v3;
static v3 v3sub(v3 a, v3 b) { return (v3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static float v3dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static v3 v3cross(v3 a, v3 b) {
  return (v3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static v3 v3norm(v3 a) {
  float l = sqrtf(v3dot(a, a));
  return l > 0 ? (v3){a.x / l, a.y / l, a.z / l} : a;
}
typedef struct { float m[16]; } m4;
static m4 m4id(void) { m4 r = {{0}}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
static m4 m4mul(m4 a, m4 b) {
  m4 r = {{0}};
  for (int c = 0; c < 4; c++)
    for (int rw = 0; rw < 4; rw++) {
      float s = 0;
      for (int k = 0; k < 4; k++) s += a.m[k * 4 + rw] * b.m[c * 4 + k];
      r.m[c * 4 + rw] = s;
    }
  return r;
}
static m4 m4translate(v3 t) { m4 r = m4id(); r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z; return r; }
static m4 m4scale(v3 s) { m4 r = m4id(); r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z; return r; }
static m4 m4rotX(float a) {
  m4 r = m4id();
  float c = cosf(a), s = sinf(a);
  r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c;
  return r;
}
static m4 m4rotY(float a) {
  m4 r = m4id();
  float c = cosf(a), s = sinf(a);
  r.m[0] = c; r.m[2] = s; r.m[8] = -s; r.m[10] = c;
  return r;
}
static m4 m4rotZ(float a) {
  m4 r = m4id();
  float c = cosf(a), s = sinf(a);
  r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c;
  return r;
}
static m4 m4persp(float fovy, float aspect, float zn, float zf) {
  m4 r = {{0}};
  float f = 1.0f / tanf(fovy / 2.0f);
  r.m[0] = f / aspect; r.m[5] = f;
  r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1;
  r.m[14] = (2 * zf * zn) / (zn - zf);
  return r;
}
static m4 m4lookAt(v3 eye, v3 center, v3 up) {
  v3 f = v3norm(v3sub(center, eye));
  v3 s = v3norm(v3cross(f, up));
  v3 u = v3cross(s, f);
  m4 r = m4id();
  r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
  r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
  r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
  r.m[12] = -v3dot(s, eye); r.m[13] = -v3dot(u, eye); r.m[14] = v3dot(f, eye);
  return r;
}

/* ==== mesh data (mesh_data.hpp generators, C'd) ====================== */
/* interleaved [px py pz nx ny nz]; the registry is the one place a
 * MeshId string maps to geometry (content-addressing seam) */
#define MAX_VERTS (17 * 25 * 6)
#define MAX_IDX (16 * 24 * 6)
typedef struct { float v[MAX_VERTS]; int nv; uint32_t ix[MAX_IDX]; int ni; } rawmesh_t;

static void mesh_cube(rawmesh_t *m) {
  static const float F[6][15] = { /* n, v0..v3 (unit cube corners) */
      {0,0,1,  -1,-1,1,  1,-1,1,  1,1,1,  -1,1,1},
      {0,0,-1, 1,-1,-1, -1,-1,-1, -1,1,-1, 1,1,-1},
      {1,0,0,  1,-1,1,  1,-1,-1, 1,1,-1,  1,1,1},
      {-1,0,0, -1,-1,-1, -1,-1,1, -1,1,1, -1,1,-1},
      {0,1,0,  -1,1,1,  1,1,1,   1,1,-1,  -1,1,-1},
      {0,-1,0, -1,-1,-1, 1,-1,-1, 1,-1,1, -1,-1,1}};
  m->nv = m->ni = 0;
  for (int f = 0; f < 6; f++) {
    uint32_t base = (uint32_t)(m->nv / 6);
    for (int k = 0; k < 4; k++) {
      const float *v = &F[f][3 + k * 3];
      float out[6] = {v[0] * 0.5f, v[1] * 0.5f, v[2] * 0.5f, F[f][0], F[f][1], F[f][2]};
      memcpy(&m->v[m->nv], out, sizeof out);
      m->nv += 6;
    }
    uint32_t tri[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
    memcpy(&m->ix[m->ni], tri, sizeof tri);
    m->ni += 6;
  }
}
static void mesh_plane(rawmesh_t *m) {
  static const float V[] = {-1,0,-1, 0,1,0,  1,0,-1, 0,1,0,
                            1,0,1,  0,1,0,  -1,0,1, 0,1,0};
  static const uint32_t I[] = {0, 1, 2, 0, 2, 3};
  memcpy(m->v, V, sizeof V); m->nv = 24;
  memcpy(m->ix, I, sizeof I); m->ni = 6;
}
static void mesh_sphere(rawmesh_t *m) { /* UV sphere r=0.5, 16x24 */
  const int stacks = 16, slices = 24;
  m->nv = m->ni = 0;
  for (int i = 0; i <= stacks; i++) {
    float phi = (float)i / stacks * 3.14159265f;
    for (int j = 0; j <= slices; j++) {
      float th = (float)j / slices * 6.2831853f;
      float nx = sinf(phi) * cosf(th), ny = cosf(phi), nz = sinf(phi) * sinf(th);
      float out[6] = {nx * 0.5f, ny * 0.5f, nz * 0.5f, nx, ny, nz};
      memcpy(&m->v[m->nv], out, sizeof out);
      m->nv += 6;
    }
  }
  for (int i = 0; i < stacks; i++)
    for (int j = 0; j < slices; j++) {
      uint32_t a = (uint32_t)(i * (slices + 1) + j), b = a + (uint32_t)slices + 1;
      uint32_t tri[6] = {a, b, a + 1, a + 1, b, b + 1};
      memcpy(&m->ix[m->ni], tri, sizeof tri);
      m->ni += 6;
    }
}

/* a flat unit disc (r = 0.5, 32 segments): "disc" faces +Z (the 2D layer's
 * rounded corners, badges, dots), "coin" lies in XZ facing +Y (rings and
 * pads on a ground plane) */
static void mesh_disc_at(rawmesh_t *m, int up) {
  const int seg = 32;
  m->nv = m->ni = 0;
  float n[3] = {0, up ? 1.0f : 0, up ? 0 : 1.0f};
  float c[6] = {0, 0, 0, n[0], n[1], n[2]};
  memcpy(&m->v[m->nv], c, sizeof c); m->nv += 6;
  for (int j = 0; j < seg; j++) {
    float th = (float)j / seg * 6.2831853f;
    float x = cosf(th) * 0.5f, y = sinf(th) * 0.5f;
    float out[6] = {x, up ? 0 : y, up ? -y : 0, n[0], n[1], n[2]};
    memcpy(&m->v[m->nv], out, sizeof out); m->nv += 6;
  }
  for (int j = 0; j < seg; j++) {
    uint32_t tri[3] = {0, (uint32_t)(1 + j), (uint32_t)(1 + (j + 1) % seg)};
    memcpy(&m->ix[m->ni], tri, sizeof tri); m->ni += 3;
  }
}
/* a unit square in XY facing +Z: the 2D layer's fill.  Single-sided, so
 * a translucent one blends ONCE (a thin cube blends its back face too,
 * which is what made glass over a field come out three times darker
 * than its alpha says) */
static void mesh_quad(rawmesh_t *m) {
  static const float V[] = {-0.5f,-0.5f,0, 0,0,1,  0.5f,-0.5f,0, 0,0,1,
                            0.5f,0.5f,0, 0,0,1,  -0.5f,0.5f,0, 0,0,1};
  static const uint32_t I[] = {0, 1, 2, 0, 2, 3};
  memcpy(m->v, V, sizeof V); m->nv = 24;
  memcpy(m->ix, I, sizeof I); m->ni = 6;
}
/* a quarter ANNULUS facing +Z (radii 0.92 and 1, the +x,+y quadrant):
 * the corner of a rounded one-px border at radius r is one of these at
 * scale r, so a border can ring a translucent fill without lying under
 * it */
static void mesh_arc(rawmesh_t *m) {
  const int seg = 8;
  const float in = 0.92f;
  m->nv = m->ni = 0;
  for (int j = 0; j <= seg; j++) {
    float th = (float)j / seg * 1.5707963f, c = cosf(th), sn = sinf(th);
    float a[6] = {c * in, sn * in, 0, 0, 0, 1}, b[6] = {c, sn, 0, 0, 0, 1};
    memcpy(&m->v[m->nv], a, sizeof a); m->nv += 6;
    memcpy(&m->v[m->nv], b, sizeof b); m->nv += 6;
  }
  for (int j = 0; j < seg; j++) {
    uint32_t i0 = (uint32_t)(j * 2), o0 = i0 + 1, i1 = i0 + 2, o1 = i0 + 3;
    uint32_t tri[6] = {i0, o0, o1, i0, o1, i1};
    memcpy(&m->ix[m->ni], tri, sizeof tri); m->ni += 6;
  }
}
static void mesh_disc(rawmesh_t *m) { mesh_disc_at(m, 0); }
static void mesh_coin(rawmesh_t *m) { mesh_disc_at(m, 1); }
/* a quarter disc facing +Z: the +x,+y quadrant of a unit-radius circle
 * with its centre at the origin.  Rounded rectangles are three rects and
 * four of these (mirrored by a negative scale), so a translucent shape
 * never overlaps itself */
static void mesh_corner(rawmesh_t *m) {
  const int seg = 8;
  m->nv = m->ni = 0;
  float c[6] = {0, 0, 0, 0, 0, 1};
  memcpy(&m->v[m->nv], c, sizeof c); m->nv += 6;
  for (int j = 0; j <= seg; j++) {
    float th = (float)j / seg * 1.5707963f;
    float out[6] = {cosf(th), sinf(th), 0, 0, 0, 1};
    memcpy(&m->v[m->nv], out, sizeof out); m->nv += 6;
  }
  for (int j = 0; j < seg; j++) {
    uint32_t tri[3] = {0, (uint32_t)(1 + j), (uint32_t)(2 + j)};
    memcpy(&m->ix[m->ni], tri, sizeof tri); m->ni += 3;
  }
}

