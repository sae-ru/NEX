#pragma once
// All ranges passed here have already been bounds-checked. A word is always
// little-endian. The caller limits element count to INT32_MAX for exact sums.
#include <bit>
#include <cstdint>
#include <cstring>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
#include <immintrin.h>
#endif

namespace nexrt::reduce {
inline int32_t read(const uint8_t *p) {
  int32_t v;
  std::memcpy(&v,p,4);
  if constexpr(std::endian::native==std::endian::little) return v;
  return std::bit_cast<int32_t>(uint32_t(p[0]) | uint32_t(p[1])<<8 |
                                uint32_t(p[2])<<16 | uint32_t(p[3])<<24);
}
template<bool Filter>
inline int64_t scalar(const uint8_t *p,size_t n,int32_t threshold) {
  int64_t sum=0;
  for(size_t i=0;i<n;++i) {
    auto v=read(p+4*i);
    if(!Filter || v>threshold)sum+=v;
  }
  return sum;
}
#if defined(__aarch64__) && defined(__ARM_NEON)
template<bool Filter>
inline int64_t neon(const uint8_t *p,size_t n,int32_t threshold) {
  int64x2_t x{},y{},z{},w{};
  auto mask=[&](const uint8_t *q){
    auto v=vreinterpretq_s32_u8(vld1q_u8(q));
    if constexpr(Filter)v=vandq_s32(v,vreinterpretq_s32_u32(vcgtq_s32(v,vdupq_n_s32(threshold))));
    return v;
  };
  while(n>=16){
    x=vpadalq_s32(x,mask(p));
    y=vpadalq_s32(y,mask(p+16));
    z=vpadalq_s32(z,mask(p+32));
    w=vpadalq_s32(w,mask(p+48));
    p+=64;n-=16;
  }
  while(n>=4){x=vpadalq_s32(x,mask(p));p+=16;n-=4;}
  return vaddvq_s64(vaddq_s64(vaddq_s64(x,y),vaddq_s64(z,w))) + scalar<Filter>(p,n,threshold);
}
#elif defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
template<bool Filter>
__attribute__((target("avx2"))) inline int64_t avx(const uint8_t *p,size_t n,int32_t threshold) {
  __m256i sums[4]={};
  while(n>=16){
#pragma clang loop unroll(full)
    for(int i=0;i<4;++i){
      auto v=_mm_loadu_si128(reinterpret_cast<const __m128i*>(p+i*16));
      if constexpr(Filter)v=_mm_and_si128(v,_mm_cmpgt_epi32(v,_mm_set1_epi32(threshold)));
      sums[i]=_mm256_add_epi64(sums[i],_mm256_cvtepi32_epi64(v));
    }
    p+=64;n-=16;
  }
  auto v=_mm256_add_epi64(_mm256_add_epi64(sums[0],sums[1]),_mm256_add_epi64(sums[2],sums[3]));
  int64_t lanes[4];
  std::memcpy(lanes,&v,sizeof(v));
  return lanes[0]+lanes[1]+lanes[2]+lanes[3]+scalar<Filter>(p,n,threshold);
}
#endif
template<bool Filter=false>
inline int64_t sum(const uint8_t *p,size_t n,int32_t threshold=0) {
#if defined(__aarch64__) && defined(__ARM_NEON)
  if constexpr(std::endian::native==std::endian::little)return neon<Filter>(p,n,threshold);
#elif defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
  if(__builtin_cpu_supports("avx2"))return avx<Filter>(p,n,threshold);
#endif
  return scalar<Filter>(p,n,threshold);
}
}  // namespace nexrt::reduce
