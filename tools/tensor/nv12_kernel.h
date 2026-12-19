#pragma once
namespace nx::gpu {
// Conversion is fused with nearest-neighbour resize and layout conversion.
// Only the NV12 planes are read. No download or staged CPU image is needed.
inline constexpr char convert_source[] = R"cuda(
extern "C" __global__ void convert(const unsigned char* y,const unsigned char* uv,
  int yp,int up,int w,int h,int ow,int oh,int full,int bt709,float* out){
  int col=blockIdx.x*blockDim.x+threadIdx.x;
  int row=blockIdx.y*blockDim.y+threadIdx.y;
  if(col>=ow || row>=oh) return;
  int x=(long long)col*w/ow, r=(long long)row*h/oh;
  int k=(r>>1)*up+(x&~1);
  float lum=y[r*yp+x], u=uv[k]-128.f, v=uv[k+1]-128.f;
  if(!full){lum=(lum-16.f)*(255.f/219.f);u*=255.f/224.f;v*=255.f/224.f;}
  float red=lum+(bt709?1.5748f:1.402f)*v;
  float green=lum-(bt709?0.187324f:0.344136f)*u-(bt709?0.468124f:0.714136f)*v;
  float blue=lum+(bt709?1.8556f:1.772f)*u;
  int i=row*ow+col, plane=ow*oh;
  out[i]=fminf(1.f,fmaxf(0.f,red/255.f));
  out[i+plane]=fminf(1.f,fmaxf(0.f,green/255.f));
  out[i+2*plane]=fminf(1.f,fmaxf(0.f,blue/255.f));
}
)cuda";
} // namespace nx::gpu
