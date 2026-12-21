/* Indexed, orthographic meshes. The SDK selects one preprojected LOD.
 * Each vertex contains x, y and view depth in [0,63]. Faces are back
 * to front. Never keep a pointer into the incoming actor message. */
typedef struct { int16_t x[3],y[3]; unsigned char ink; } face;
static face triangles[20 * 48];
static unsigned faces, biggest_tile, submitted;
static int mesh(int x, int y, int side, int ink, const uint8_t *data, unsigned len) {
  if (side < 8 || side > 112 || ink < 0 || ink > 248 || len < 2) return 0;
  unsigned nv=data[0], nf=data[1];
  if (!nv || nv>127 || !nf || nf>48 || faces+nf>20*48 || len!=2+3*(nv+nf)) return 0;
  const uint8_t *v=data+2, *indices=v+3*nv;
  for (unsigned i=0;i<3*nv;i++) if (v[i]>63) return 0;
  unsigned base=faces;
  for (unsigned i=0;i<nf;i++) {
    face *f=triangles+faces;
    int depth=0;
    for (int j=0;j<3;j++) {
      unsigned k=*indices++;
      if (k>=nv) return 0;
      f->x[j]=x+(v[3*k]*side+32)/64;
      f->y[j]=y+(v[3*k+1]*side+32)/64;
      depth+=v[3*k+2];
    }
    int area=(f->x[1]-f->x[0])*(f->y[2]-f->y[0])-(f->x[2]-f->x[0])*(f->y[1]-f->y[0]);
    if (area<=0) continue;
    f->ink=ink+depth/24;
    faces++;
  }
  items[count++]=(sprite){x,y,side+1,side+1,0,(int)base,(int)faces,-1};
  return 1;
}

static int face_command(volatile uint32_t *p,const face *f,int ox,int oy,int depth) {
  int l=TILE_W,r=-1,t=TILE_H,b=-1;
  for (int i=0;i<3;i++) {
    int x=f->x[i]-ox,y=f->y[i]-oy;
    if (x<l) l=x;
    if (x>r) r=x;
    if (y<t) t=y;
    if (y>b) b=y;
  }
  if (l>=TILE_W || r<0 || t>=TILE_H || b<0) return 0;
  l=l<0 ? 0 : l&~3;
  r=r>=TILE_W ? TILE_W-1 : r;
  t=t<0 ? 0 : t;
  b=b>=TILE_H ? TILE_H-1 : b;
  p[0]=6 | ((f->ink>>6)<<3);
  p[1]=l | (t<<8) | (r<<16) | (b<<24);
  for (int i=0;i<3;i++) {
    int j=(i+1)%3,dx=f->x[j]-f->x[i],dy=f->y[j]-f->y[i];
    p[2+3*i]=dx*(oy+t-f->y[i])-dy*(ox+l-f->x[i]);
    p[3+3*i]=-dy;
    p[4+3*i]=dx;
  }
  p[11]=depth<<8;
  p[12]=p[13]=p[15]=p[16]=p[18]=p[19]=0;
  p[14]=(f->ink%32)*256;
  p[17]=(f->ink/32%2)*256;
  return 1;
}
