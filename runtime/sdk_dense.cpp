#include "nex_dense.h"
#include "nex_host.h"
#include "nex_nms.h"
#include "nex_reduce.h"
#include <bit>
#include <charconv>
#include <cstring>
#include <deque>
#include <memory_resource>
#include <numeric>
#include <unordered_map>
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
#include <xmmintrin.h>
#endif

namespace nexrt::dense {
namespace {
using Input = std::span<const uint8_t>;
using Output = std::vector<uint8_t>;
using Poll = const std::function<void()> &;
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);

[[noreturn]] void reject(const char *code, const char *message) {
  throw DataError(code, message);
}
void checkSize(bool ok) {
  if (!ok) reject("E_SHAPE", "dense array dimensions do not match");
}
void checkIndex(int64_t index, size_t length) {
  if (index<0 || uint64_t(index)>=length) reject("E_BOUNDS", "invalid dense index");
}
void progress(size_t i, Poll poll) {
  if ((i & 4095)==4095 && poll) poll();
}
// Byte slices may be unaligned. No pointer casts or host-endian assumptions.
uint32_t word(Input bytes, size_t i) {
  auto p=bytes.data()+4*i;
  if constexpr (std::endian::native==std::endian::little) {
    uint32_t value;
    std::memcpy(&value,p,sizeof(value));
    return value;
  }
  return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
}
void store(std::span<uint8_t> out, size_t i, uint32_t value) {
  if constexpr (std::endian::native==std::endian::little)
    std::memcpy(out.data()+4*i,&value,sizeof(value));
  else
    for (size_t j=0;j<4;++j) out[4*i+j]=uint8_t(value>>(8*j));
}
float checked(double value) {
  // Binary32 overflows at FLT_MAX plus half an ulp, rounded to nearest-even.
  if (!(std::abs(value)<0x1.ffffffp+127)) reject("E_FLOAT_RANGE", "non-finite binary32");
  if (std::abs(value)>std::numeric_limits<float>::max())
    return std::copysign(std::numeric_limits<float>::max(), float(value<0 ? -1 : 1));
  float f=static_cast<float>(value);
  return f==0 ? 0 : f;
}
float real(Input a, size_t i) {
  const uint32_t bits=word(a,i);
  if ((bits&0x7fffffffu)>=0x7f800000u) reject("E_FLOAT_RANGE","non-finite binary32");
  return std::bit_cast<float>((bits<<1)==0 ? 0u : bits);
}
int32_t signedByte(uint8_t v) { return v>=128 ? int32_t(v)-256 : v; }
Value packed(Output out) { return Value(bytes(ByteBuffer::take(std::move(out)))); }

Value pack(Op op, const std::vector<Value> &items, Poll poll) {
  const size_t width=(op==Op::pack_i32 || op==Op::pack_f32) ? 4 : 1;
  checkSize(items.size()<=Output().max_size()/width);
  Output out(items.size()*width);
  for (size_t i=0;i<items.size();++i) {
    progress(i,poll);
    if (op==Op::pack_f32) {
      store(out,i,std::bit_cast<uint32_t>(checked(items[i].floating())));
      continue;
    }
    const auto value=items[i].scalar;
    if ((op==Op::pack_i32 && (value<INT32_MIN || value>INT32_MAX)) ||
        (op==Op::pack_i8 && (value<-128 || value>127)) ||
        (op==Op::pack_u8 && (value<0 || value>255)))
      reject("E_RANGE","integer outside element range");
    if (width==4) store(out,i,uint32_t(value));
    else out[i]=uint8_t(value);
  }
  return packed(std::move(out));
}

// Each tile processes adjacent output columns. The reduction axis always
// runs in source order. A pair of binary32 factors multiplies exactly in f64.
template<bool floating>
Value product(Input a, Input b, int64_t m, int64_t k, int64_t n, Poll poll) {
  constexpr int64_t limit=1LL<<26;
  constexpr int width=floating ? 4 : 1;
  checkSize(m>0 && k>0 && n>0);
  if (m>limit/k || m*k>limit/n) reject("E_LIMIT","dense matrix work limit exceeded");
  checkSize(a.size()==size_t(m*k*width) && b.size()==size_t(k*n*width));
  using Acc=std::conditional_t<floating,double,int64_t>;
  auto read=[](Input data, int64_t index) -> Acc {
    if constexpr (floating) return real(data,index);
    else return signedByte(data[index]);
  };
  constexpr int64_t tile=32;
  Output output(size_t(m*n)*4);
  for (int64_t row=0;row<m;++row) {
    for (int64_t start=0;start<n;start+=tile) {
      const int64_t count=std::min(tile,n-start);
      std::array<Acc,tile> sums{};
      for (int64_t j=0;j<k;++j) {
        if ((j&255)==0 && poll) poll();
        const auto factor=read(a,row*k+j);
        for (int64_t col=0;col<count;++col)
          sums[col]+=factor*read(b,j*n+start+col);
      }
      for (int64_t col=0;col<count;++col) {
        const auto at=row*n+start+col;
        if constexpr (floating) store(output,at,std::bit_cast<uint32_t>(checked(sums[col])));
        else {
          if (sums[col]<INT32_MIN || sums[col]>INT32_MAX)
            reject("E_COMPUTE_OVERFLOW","matrix result outside i32");
          store(output,at,uint32_t(sums[col]));
        }
      }
    }
  }
  return packed(std::move(output));
}

Value collections(Op op, const std::vector<Value> &items, int64_t width, Poll poll) {
  auto result=Data::make(Data::List);
  auto &out=result->values;
  const auto n=items.size();
  // Only temporary indexes may borrow arena storage. Published values
  // have their own owners, independent of the arena's lifetime.
  std::array<std::byte,2048> small;
  std::pmr::monotonic_buffer_resource arena(small.data(),small.size());
  if (op==Op::sorted_i64) {
    std::pmr::vector<int64_t> keys(&arena);
    keys.reserve(n);
    for (size_t i=0;i<n;++i) { progress(i,poll); keys.push_back(items[i].scalar); }
    size_t comparisons=0;
    std::sort(keys.begin(),keys.end(),[&](int64_t a,int64_t b){
      progress(comparisons++,poll);
      return a<b;
    });
    out.reserve(n);
    for (size_t i=0;i<n;++i) { progress(i,poll); out.emplace_back(keys[i]); }
  } else if (op==Op::window_max_i64) {
    if (width<=0) reject("E_RANGE","window must be positive");
    if (uint64_t(width)>n) return Value(std::move(result));
    out.reserve(n-size_t(width)+1);
    std::deque<size_t> window;
    for (size_t i=0;i<n;++i) {
      progress(i,poll);
      if (!window.empty() && i-window.front()>=uint64_t(width)) window.pop_front();
      while (!window.empty() && items[window.back()].scalar<=items[i].scalar) window.pop_back();
      window.push_back(i);
      if (i+1>=uint64_t(width)) out.emplace_back(items[window.front()].scalar);
    }
  } else if (op==Op::sum_i64 || op==Op::prefix_i64) {
    int64_t sum=0;
    if (op==Op::prefix_i64) out.reserve(n);
    for (size_t i=0;i<n;++i) {
      progress(i,poll);
      auto v=items[i].scalar;
      if ((v>0 && sum>INT64_MAX-v) || (v<0 && sum<INT64_MIN-v))
        reject("E_OVERFLOW","dense signed sum overflow");
      sum+=v;
      if (op==Op::prefix_i64) out.emplace_back(sum);
    }
    if (op==Op::sum_i64) return Value(sum);
  } else {
    std::pmr::unordered_map<int64_t,size_t> positions(&arena);
    positions.reserve(n);
    for (size_t i=0;i<n;++i) {
      progress(i,poll);
      const auto key=items[i].scalar;
      auto [it,inserted]=positions.try_emplace(key,out.size());
      if (inserted) {
        out.emplace_back(key);
        if (op==Op::histogram_i64) out.emplace_back(1);
      } else if (op==Op::histogram_i64) ++out[it->second+1].scalar;
    }
  }
  return Value(std::move(result));
}

Value scores(Op op, Input data, int64_t parameter, Poll poll) {
  const size_t length=data.size()/4;
  auto result=Data::make(Data::List);
  auto &out=result->values;
  if (op==Op::top_k_f32) {
    if (parameter<0 || uint64_t(parameter)>length) reject("E_RANGE","invalid k");
    const size_t k=size_t(parameter);
    std::vector<nms::Key> keys;
    keys.reserve(length);
    for (size_t i=0;i<length;++i) { progress(i,poll); keys.push_back({real(data,i),i}); }
    size_t comparisons=0;
    auto before=[&](const auto &a,const auto &b){
      progress(comparisons++,poll);
      return a.score==b.score ? a.index<b.index : a.score>b.score;
    };
    if (k && k<length) std::nth_element(keys.begin(),keys.begin()+k,keys.end(),before);
    std::sort(keys.begin(),keys.begin()+k,before);
    out.reserve(k);
    for (size_t i=0;i<k;++i) out.emplace_back(int64_t(keys[i].index));
  } else {
    checkSize(length%5==0);
    const size_t count=length/5;
    if (count>16384) reject("E_LIMIT","dense NMS row limit exceeded");
    out.reserve(count);
    auto score=[&](size_t i){return double(real(data,5*i+4));};
    auto read=[&](size_t i,double (&box)[4]){
      for (size_t j=0;j<4;++j) box[j]=real(data,5*i+j);
      return true;
    };
    auto keep=[&](size_t i){out.emplace_back(int64_t(i));};
    // Each coordinate has already been checked as an actual binary32
    // element. Only the side lengths need a narrowing conversion.
    const auto threshold=floatValue(parameter);
    bool valid=poll ? nms::select<true>(count,threshold,score,read,keep,poll)
                    : nms::select<true>(count,threshold,score,read,keep);
    if(!valid) reject("E_FLOAT_RANGE","non-finite binary32");
  }
  return Value(std::move(result));
}

// An index permutation keeps large payloads in place. The original index
// makes the comparison a total order even during partial selection.
Value ordered(Op op,const std::vector<Value> &keys,int64_t arg,Poll poll){
  const auto mode=(int64_t(op)-int64_t(Op::order_i64))%3;
  const size_t n=keys.size();
  if(mode && (arg<0 || uint64_t(arg)>n || (mode==2 && uint64_t(arg)==n)))
    reject("E_RANGE","invalid rank or count");
  const size_t k=mode?size_t(arg):n;
  std::vector<size_t> order(n);
  for(size_t i=0;i<n;++i){progress(i,poll);order[i]=i;}
  size_t comparisons=0;
  auto sortBy=[&](auto key){
    auto less=[&](size_t l,size_t r){
      progress(comparisons++,poll);
      const auto a=key(keys[l]),b=key(keys[r]);
      return a==b?l<r:a<b;
    };
    if(mode==2)std::nth_element(order.begin(),order.begin()+k,order.end(),less);
    else if(mode==1)std::partial_sort(order.begin(),order.begin()+k,order.end(),less);
    else std::sort(order.begin(),order.end(),less);
  };
  if(op>=Op::order_str)sortBy([](const Value &v){return std::string_view(v.object->text);});
  else if(op>=Op::order_f64)sortBy([](const Value &v){return v.floating();});
  else sortBy([](const Value &v){return v.scalar;});
  if(mode==2)return Value(int64_t(order[k]));
  auto out=Data::make(Data::List);
  out->values.reserve(k);
  for(size_t i=0;i<k;++i){progress(i,poll);out->values.emplace_back(int64_t(order[i]));}
  return Value(std::move(out));
}

#if defined(__clang__) || defined(__GNUC__)
// AVX2 and 128-bit targets share the exact same checked transform. The
// source and destination are distinct immutable/current and fresh buffers.
template<int Unit>
#if defined(__x86_64__) || defined(_M_X64)
__attribute__((target("avx2")))
#endif
size_t affineSimd(const uint8_t *__restrict src,uint8_t *__restrict dst,size_t count,float scale,float bias,uint32_t &bad){
#ifdef __clang__
#pragma clang fp contract(off)
#endif
  // With round-to-nearest the sum of two binary32 operands can
  // produce -0 only for -0 + -0. A +0 bias handles that case too,
  // so the final addition itself canonicalizes zero in every lane.
  if(bias==0.0f)bias=0.0f;
#if defined(__x86_64__) || defined(_M_X64)
  constexpr unsigned width=8;
#else
  constexpr unsigned width=4;
#endif
  using F = float __attribute__((vector_size(width*4)));
  using U = uint32_t __attribute__((vector_size(width*4)));
  // The destination is a fresh buffer. Nonnegative IEEE bit patterns order
  // all infinities and NaNs after finite values. One unsigned maximum per
  // vector therefore suffices, with one range check after each block.
  U highest[4]{};
  size_t i=0;
  for(;count-i>=width*4;i+=width*4){
#ifdef __clang__
#pragma clang loop unroll(full)
#elif defined(__GNUC__)
#pragma GCC unroll 4
#endif
    for(unsigned lane=0;lane<4;++lane){
      F input;
      const size_t offset=4*(i+lane*width);
      std::memcpy(&input,src+offset,sizeof(input));
      // With unit scale and a nonzero offset, exact cancellation
      // rounds to +0. No zero mask or separate multiply is needed.
      F result;
      if constexpr(Unit==-1)result=bias-input;
      else if constexpr(Unit==1)result=input+bias;
      else result=input*scale+bias;
      const auto bits=__builtin_bit_cast(U,result);
      const U magnitude=bits&0x7fffffffu;
      highest[lane]=magnitude>highest[lane]?magnitude:highest[lane];
      std::memcpy(dst+offset,&bits,sizeof(bits));
    }
  }
  U invalid{};
  for(unsigned lane=0;lane<4;++lane)
    invalid|=__builtin_bit_cast(U,highest[lane]>=0x7f800000u);
  for(;count-i>=width;i+=width){
    F input;
    std::memcpy(&input,src+4*i,sizeof(input));
    const F product=input*scale;
    const auto bits=__builtin_bit_cast(U, product+bias);
    const U magnitude=bits&0x7fffffffu;
    invalid|=__builtin_bit_cast(U, magnitude>=0x7f800000u);
    std::memcpy(dst+4*i,&bits,sizeof(bits));
  }
  for(unsigned lane=0;lane<width;++lane)bad|=invalid[lane];
  return i;
}
#endif

#include "nex_packed.h"

Value run(Op op, const Value &first, const Value &second, int64_t x,int64_t y,int64_t z,Poll poll,Value *destination=nullptr) {
#ifdef __clang__
#pragma clang fp contract(off)
#endif
  if(op>=Op::x_rows_sum_i32)return packedOperation(op,first,second,x,y,z,poll);
  if(op>=Op::order_i64)return ordered(op,first.object->values,x,poll);
  if(op==Op::find_bytes){
    auto text=[](const Value &v){
      auto bytes=byteBuffer(v.object).view();
      return bytes.empty()?std::string_view{}:std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    };
    const auto source=text(first),needle=text(second);
    if(x<0||uint64_t(x)>source.size())reject("E_BOUNDS","invalid byte offset");
    auto match=source.find(needle,size_t(x));
    return Value(match==std::string_view::npos?-1:int64_t(match));
  }
  if (op>=Op::sorted_i64 && op<=Op::histogram_i64) return collections(op,first.object->values,x,poll);
  // The compiler's direct affine call has no callbacks and inherits
  // the numeric frame's environment. General host calls still isolate it.
  std::optional<FloatEnvironment> environment;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
  // Win64 uses SSE for all scalar f32/f64 and AVX operations here.
  // Preserve rounding, denormals, exception masks and caller sticky flags.
  struct SimdScope {
    unsigned saved=_mm_getcsr();
    SimdScope(){_mm_setcsr(0x1f80);}
    ~SimdScope(){_mm_setcsr(saved);}
  };
  std::optional<SimdScope> simd;
  if(op==Op::affine_f32 && !poll)simd.emplace();
  else environment.emplace();
#else
  if(op!=Op::affine_f32 || poll || !hasNumericFrame())environment.emplace();
#endif
  if (op<=Op::pack_u8) return pack(op,first.object->values,poll);
  const auto a=byteBuffer(first.object).view();
  if (op==Op::matmul_i8) return product<false>(a,byteBuffer(second.object).view(),x,y,z,poll);
  if (op==Op::matmul_f32) return product<true>(a,byteBuffer(second.object).view(),x,y,z,poll);
  if (op==Op::i8_at || op==Op::u8_at) {
    checkIndex(x,a.size());
    return Value(op==Op::i8_at ? signedByte(a[x]) : int32_t(a[x]));
  }
  checkSize(a.size()%4==0);
  const auto length=a.size()/4;
  if (op==Op::i32_at || op==Op::f32_at) {
    checkIndex(x,length);
    if (op==Op::f32_at) return Value::floating(real(a,x));
    return Value(std::bit_cast<int32_t>(word(a,x)));
  }
  if (op==Op::top_k_f32 || op==Op::nms_f32) return scores(op,a,x,poll);
  if (op==Op::dot_f32) {
    const auto b=byteBuffer(second.object).view();
    checkSize(a.size()==b.size());
    double sum=0;
    for (size_t i=0;i<length;++i) {
      progress(i,poll);
      sum+=double(real(a,i))*double(real(b,i));
    }
    return Value::floating(sum);
  }
  if(op==Op::affine_sum_f32){
    const auto scale=checked(floatValue(x)),bias=checked(floatValue(y));
    double sum=0;
    for(size_t i=0;i<length;++i){
      progress(i,poll);
      const float product=real(a,i)*scale;
      const float term=product+bias;
      if(!std::isfinite(term))reject("E_FLOAT_RANGE","non-finite binary32");
      sum+=double(term);
    }
    return Value::floating(sum);
  }
  if (op==Op::affine_f32) {
    const auto scale=checked(floatValue(x)),bias=checked(floatValue(y));
    ByteWorkspace temporary;
    auto *pool=numericWorkspace();
    auto *recycled=pool && destination?pool->recycle(*destination,a.size()):nullptr;
    ByteWorkspace::Memory block;
    if(!recycled){
      if(destination)*destination=Value{};
      block=(pool?pool:&temporary)->acquire(a.size());
    }
    std::span<uint8_t> output(recycled?recycled:block.get(),a.size());
    // Publish only after all lanes pass. Integer masks collect non-finite results
    // without throwing inside a SIMD group. With finite scale and bias,
    // non-finite input or product also makes the sum non-finite.
    const size_t chunk=poll?4096:length;
    for (size_t base=0;base<length;base+=chunk) {
      if (base && poll) poll();
      const size_t end=std::min(length,base+chunk);
      uint32_t bad=0;
      size_t i=base;
#if defined(__clang__) || defined(__GNUC__)
      if constexpr (std::endian::native==std::endian::little) {
#if defined(__x86_64__) || defined(_M_X64)
        using F32x4 = float __attribute__((vector_size(16)));
        using U32x4 = uint32_t __attribute__((vector_size(16)));
        if(__builtin_cpu_supports("avx2")){
          auto kernel=bias!=0 && scale==-1?affineSimd<-1>:
                      bias!=0 && scale==1?affineSimd<1>:affineSimd<0>;
          i+=kernel(a.data()+4*i,output.data()+4*i,end-i,scale,bias,bad);
        }
#endif
#if !defined(__x86_64__) && !defined(_M_X64)
        auto kernel=bias!=0 && scale==-1?affineSimd<-1>:
                    bias!=0 && scale==1?affineSimd<1>:affineSimd<0>;
        i+=kernel(a.data()+4*i,output.data()+4*i,end-i,scale,bias,bad);
#else
        U32x4 invalid{};
        for (;i+4<=end;i+=4) {
          F32x4 input;
          std::memcpy(&input,a.data()+4*i,sizeof(input));
          const F32x4 product=input*scale;
          const auto bits=std::bit_cast<U32x4>(product+bias);
          const U32x4 magnitude=bits&0x7fffffffu;
          invalid|=std::bit_cast<U32x4>(magnitude>=0x7f800000u);
          const U32x4 canonical=bits&std::bit_cast<U32x4>(magnitude!=0u);
          std::memcpy(output.data()+4*i,&canonical,sizeof(canonical));
        }
        bad|=invalid[0]|invalid[1]|invalid[2]|invalid[3];
#endif
      }
#endif
      for (;i<end;++i) {
        const float product=std::bit_cast<float>(word(a,i))*scale;
        const uint32_t bits=std::bit_cast<uint32_t>(product+bias);
        bad|=uint32_t((bits & 0x7fffffffu)>=0x7f800000u);
        store(output,i,(bits<<1)==0 ? 0u : bits);
      }
      if (bad) reject("E_FLOAT_RANGE","non-finite binary32");
    }
    if(recycled)return std::move(*destination);
    return Value(bytes(ByteWorkspace::publish(std::move(block),output.size())));
  }
  throw DataError("E_INTERNAL","invalid dense operation");
}
} // namespace

Value execute(Op op,const Value &a,const Value &b,int64_t x,int64_t y,int64_t z,Poll poll) {
  try {
    if(poll) poll();
    return success(run(op,a,b,x,y,z,poll));
  } catch (const DataError &error) {
    return failure(error.code,error.message);
  }
}
// A direct unwrap of the pinned std/dense wrapper. Keep both the original
// record and its bytes immutable. The next iteration can recycle an older
// block only when its last observer has gone away.
extern "C" Handle *nex_dense_affine_unwrap_at(Handle *input,int64_t scale,int64_t bias,
                                               int64_t line,const NativeSite *site){
  return hostValue({line,site},[&]{
    auto record=readHandle(input);
    try{
      auto *pool=numericWorkspace();
      const bool reuse=pool && byteBuffer(record.object->values.at(0).object).length()<=ByteWorkspace::maximumBlock;
      auto output=reuse?pool->acquireEnvelope(*record.object):Data::make(*record.object);
      auto result=run(Op::affine_f32,record.object->values.at(0),{},scale,bias,0,{},&output->values.at(0));
      output->values.at(0)=std::move(result);
      return Value(std::move(output));
    }catch(const DataError &e){
      throw DataError("E_RESULT",e.code+": "+e.message);
    }
  });
}
} // namespace nexrt::dense

extern "C" nexrt::Handle *nex_dense_at(int64_t op,nexrt::Handle *a,nexrt::Handle *b,
    int64_t x,int64_t y,int64_t z,int64_t line,const nexrt::NativeSite *site) {
  return nexrt::hostValue({line,site},[&]{
    std::function<void()> poll;
    if(nexrt::inRequestScope()) poll=[&]{nexrt::pollHostOperation(line);};
    return nexrt::dense::execute(nexrt::dense::Op(op),nexrt::readHandle(a),
      b?nexrt::readHandle(b):nexrt::Value{},x,y,z,poll);
  });
}
