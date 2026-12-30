// Included inside nexrt::dense's private namespace. The same kernels serve
// reference evaluation and compiled binaries. Never cast unaligned byte slices.
int32_t packedInt(Input a, size_t index) {
  return std::bit_cast<int32_t>(word(a,index));
}
size_t columnSize(Input a) {
  if (a.size()%4) reject("E_SHAPE","incomplete 32-bit column");
  const size_t n=a.size()/4;
  // This also proves that all partial sums of signed 32-bit inputs fit i64.
  if(n>INT32_MAX) reject("E_LIMIT","too many column elements");
  return n;
}
void fieldWidth(int64_t width) {
  if(width!=1 && width!=2 && width!=4 && width!=8)
    reject("E_RANGE","expected 1, 2, 4 or 8 bytes");
}
uint64_t reverseBytes(uint64_t v) {
  v=((v&0xff00ff00ff00ff00ULL)>>8)|((v&0x00ff00ff00ff00ffULL)<<8);
  v=((v&0xffff0000ffff0000ULL)>>16)|((v&0x0000ffff0000ffffULL)<<16);
  return (v<<32)|(v>>32);
}
Value finiteNumber(double x) {
  if(!std::isfinite(x))reject("E_FLOAT_RANGE","operation has no finite result");
  return Value::floating(x==0?0:x);
}
Value formatted(int64_t x,int64_t precision,int64_t width,bool integer) {
  if(width<0||width>256)reject("E_RANGE","invalid field width");
  char text[400];
  std::to_chars_result chars;
  if(integer){
    if(precision<2||precision>36)reject("E_RANGE","invalid base");
    chars=std::to_chars(text,text+sizeof(text),x,int(precision));
  }else{
    if(precision<0||precision>17)reject("E_RANGE","invalid precision");
    FloatEnvironment env;
    chars=std::to_chars(text,text+sizeof(text),floatValue(x),std::chars_format::fixed,int(precision));
  }
  if(chars.ec!=std::errc{})reject("E_RANGE","formatting failed");
  size_t length=size_t(chars.ptr-text);
  Output result(std::max(length,size_t(width)),' ');
  std::memcpy(result.data()+result.size()-length,text,length);
  return packed(std::move(result));
}
Value parseNumber(Input a,int64_t base,bool integer) {
  if(integer && (base<2||base>36))reject("E_RANGE","invalid base");
  if(a.empty()||a.size()>4096)reject("E_FORMAT","invalid number length");
  auto p=reinterpret_cast<const char*>(a.data()),end=p+a.size();
  if(*p=='+' && (++p==end || *p=='-' || *p=='+'))reject("E_FORMAT","invalid sign");
  if(integer){
    int64_t number;
    auto result=std::from_chars(p,end,number,int(base));
    if(result.ptr!=end || result.ec==std::errc::invalid_argument)reject("E_FORMAT","invalid integer");
    if(result.ec!=std::errc{})reject("E_RANGE","integer overflow");
    return Value(number);
  }
  for(auto s=p;s!=end;++s)
    if(!((*s>='0'&&*s<='9')||*s=='.'||*s=='-'||*s=='+'||*s=='e'||*s=='E'))
      reject("E_FORMAT","invalid decimal");
  FloatEnvironment env;
  double number=0;
  auto result=std::from_chars(p,end,number,std::chars_format::general);
  if(result.ptr!=end||result.ec==std::errc::invalid_argument)reject("E_FORMAT","invalid decimal");
  if(result.ec!=std::errc{})reject("E_FLOAT_RANGE","operation has no finite result");
  return finiteNumber(number);
}

// Discard a whole block only when none can beat the heap minimum. A later
// tie cannot displace an earlier index. The threshold can only rise.
inline bool skipBlock(const uint8_t *p,int32_t minimum){
#if defined(__aarch64__) && defined(__ARM_NEON)
  if constexpr(std::endian::native==std::endian::little){
    auto load=[](const uint8_t *q){return vreinterpretq_s32_u8(vld1q_u8(q));};
    auto v=vmaxq_s32(vmaxq_s32(load(p),load(p+16)),vmaxq_s32(load(p+32),load(p+48)));
    return vmaxvq_s32(v)<=minimum;
  }
#elif defined(__x86_64__)
  auto load=[](const uint8_t *q){return _mm_loadu_si128(reinterpret_cast<const __m128i*>(q));};
  auto m=_mm_set1_epi32(minimum);
  auto test=[&](size_t offset){return _mm_cmpgt_epi32(load(p+offset),m);};
  auto v=_mm_or_si128(_mm_or_si128(test(0),test(16)),_mm_or_si128(test(32),test(48)));
  return _mm_movemask_epi8(v)==0;
#endif
  return false;
}

// Narrow the candidate range by the most significant differing digits.
// A second scan retains original indices, including duplicate keys.
uint32_t rankIndex(Input a,size_t n,size_t k){
  int32_t low=INT32_MAX,high=INT32_MIN;
  for(size_t i=0;i<n;++i){
    const int32_t v=packedInt(a,i);
    low=std::min(low,v);
    high=std::max(high,v);
  }
  if(low==high)return uint32_t(k);
  const unsigned shift=std::max(0,int(std::bit_width(uint32_t(high)-uint32_t(low)))-10);
  auto bucket=[&](size_t i){return (uint32_t(high)-word(a,i))>>shift;};
  uint32_t counts[1024]={};
  for(size_t i=0;i<n;++i)++counts[bucket(i)];
  uint32_t chosen=0;
  while(k>=counts[chosen])k-=counts[chosen++];
  std::vector<uint32_t> ids;
  ids.reserve(counts[chosen]);
  for(size_t i=0;i<n;++i)if(bucket(i)==chosen)ids.push_back(uint32_t(i));
  if(shift)std::nth_element(ids.begin(),ids.begin()+k,ids.end(),[&](uint32_t i,uint32_t j){
    const auto l=packedInt(a,i),r=packedInt(a,j);
    return l==r?i<j:l>r;
  });
  return ids[k];
}

template<bool Cancel>
Value columnRank(Input a,int64_t position,bool nth,Poll poll) {
  const size_t n=columnSize(a);
  if(position<0 || uint64_t(position)>n || (nth&&uint64_t(position)==n))
    reject("E_RANGE","invalid rank or count");
  const auto k=size_t(position);
  if constexpr(!Cancel)if(nth && n>=4096)return Value(int64_t(rankIndex(a,n,k)));
  size_t comparisons=0;
  auto better=[&](uint32_t i,uint32_t j){
    if constexpr(Cancel)progress(comparisons++,poll);
    const auto l=packedInt(a,i),r=packedInt(a,j);
    return l==r?i<j:l>r;
  };
  std::vector<uint32_t> ids(nth?n:k);
  std::iota(ids.begin(),ids.end(),uint32_t{});
  if(nth){
    std::nth_element(ids.begin(),ids.begin()+k,ids.end(),better);
    return Value(int64_t(ids[k]));
  }
  if(k){
    std::make_heap(ids.begin(),ids.end(),better);
    int32_t least=packedInt(a,ids.front());
    for(size_t base=k;base<n;base+=16){
      if constexpr(Cancel)if(!((base-k)%4096))poll();
      if(n-base>=16 && skipBlock(a.data()+base*4,least))continue;
      for(size_t i=base;i<std::min(n,base+16);++i){
        if(packedInt(a,i)<=least)continue;
        std::pop_heap(ids.begin(),ids.end(),better);
        ids.back()=uint32_t(i);
        std::push_heap(ids.begin(),ids.end(),better);
        least=packedInt(a,ids.front());
      }
    }
    std::sort_heap(ids.begin(),ids.end(),better);
  }
  auto list=Data::make(Data::List);
  list->values.reserve(k);
  for(auto id:ids) list->values.emplace_back(int64_t(id));
  return Value(std::move(list));
}

#if defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
__attribute__((target("popcnt")))
#endif
inline int64_t countWords(const uint8_t *p,size_t n){
  int64_t total=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
  // Each lane sees at most 512 * 16 set bits before widening to 64 bits.
  while(n>=64){
    auto blocks=std::min(n/64,size_t(512));
    uint16x8_t a{},b{},c{},d{};
    for(size_t j=0;j<blocks;++j,p+=64){
      a=vpadalq_u8(a,vcntq_u8(vld1q_u8(p)));
      b=vpadalq_u8(b,vcntq_u8(vld1q_u8(p+16)));
      c=vpadalq_u8(c,vcntq_u8(vld1q_u8(p+32)));
      d=vpadalq_u8(d,vcntq_u8(vld1q_u8(p+48)));
    }
    total+=vaddlvq_u16(vaddq_u16(vaddq_u16(a,b),vaddq_u16(c,d)));
    n-=blocks*64;
  }
#endif
  while(n>=8){
    uint64_t word;
    std::memcpy(&word,p,8);
    total+=std::popcount(word);
    p+=8;n-=8;
  }
  while(n){total+=std::popcount(*p++);--n;}
  return total;
}

Value packedOperation(Op op,const Value &first,const Value &second,
                      int64_t x,int64_t y,int64_t z,Poll poll) {
  const auto a=byteBuffer(first.object).view();
  switch(op){
    case Op::x_rows_sum_i32:{
      const size_t n=columnSize(a);
      if(x<0||y<0||z<y||uint64_t(y)>n||
         (x && y && uint64_t(x-1)>(n-size_t(y))/size_t(z)))
        reject("E_SHAPE","invalid row extent or pitch");
      int64_t sum=0;
      if(!y)return Value(sum);
      for(size_t row=0;row<size_t(x);++row){
        const size_t start=row*size_t(z);
        if(poll && !(row%128))poll();
        for(size_t base=0;base<size_t(y);){
          const size_t end=poll?std::min(size_t(y),base+4096):size_t(y);
          if(base)poll();
          sum+=reduce::sum(a.data()+4*(start+base),end-base);
          base=end;
        }
      }
      return Value(sum);
    }
    case Op::x_sum_above_i32:{
      if(y<0)reject("E_RANGE","negative limit");
      const size_t n=columnSize(a);
      int64_t sum=0;
      if(x>=INT32_MAX)return Value(sum);
      if(uint64_t(y)>=n && !poll){
        sum=x<INT32_MIN?reduce::sum(a.data(),n):reduce::sum<true>(a.data(),n,int32_t(x));
      }else for(size_t i=0;i<n && y;++i){
        progress(i,poll);
        const auto v=packedInt(a,i);
        if(v>x){sum+=v;--y;}
      }
      return Value(sum);
    }
    case Op::x_top_k_i32:case Op::x_nth_i32:
      return poll ? columnRank<true>(a,x,op==Op::x_nth_i32,poll) : columnRank<false>(a,x,op==Op::x_nth_i32,poll);
    case Op::x_lower_bounds_i32:{
      const auto keys=byteBuffer(second.object).view();
      const size_t n=columnSize(a),m=columnSize(keys);
      Output out(keys.size());
      // Interleave eight independent binary searches to avoid a serial
      // chain of dependent loads per key. All lanes take the same number of steps.
      size_t i=0;
      for(;n && i+8<=m;i+=8){
        if(poll && !(i%512))poll();
        int32_t key[8];
        size_t left[8]={};
        for(size_t lane=0;lane<8;++lane)key[lane]=packedInt(keys,i+lane);
        for(size_t len=n;len>1;len-=(len/2)){
          const size_t step=len/2;
          for(size_t lane=0;lane<8;++lane){
            const size_t mid=left[lane]+step;
            left[lane]=packedInt(a,mid-1)<key[lane]?mid:left[lane];
          }
        }
        for(size_t lane=0;lane<8;++lane)
          store(out,i+lane,uint32_t(left[lane]+(packedInt(a,left[lane])<key[lane])));
      }
      for(;i<m;++i){
        progress(i,poll);
        const auto key=packedInt(keys,i);
        size_t left=0,length=n;
        while(length>0){
          const size_t step=length/2,mid=left+step;
          if(packedInt(a,mid)<key){left=mid+1;length-=step+1;}
          else length=step;
        }
        store(out,i,uint32_t(left));
      }
      return packed(std::move(out));
    }
    case Op::x_format_lines_i32:{
      const size_t n=columnSize(a);
      if(!n)return packed({});
      ByteWorkspace pool;
      auto block=pool.acquire(n*12);
      auto *firstChar=reinterpret_cast<char*>(block.get());
      char *end=firstChar;
      for(size_t i=0;i<n;++i){
        progress(i,poll);
        end=std::to_chars(end,end+11,packedInt(a,i)).ptr;
        *end++='\n';
      }
      return Value(bytes(ByteWorkspace::publish(std::move(block),end-firstChar)));
    }
    case Op::x_parse_lines_i32:{
      if(a.empty())return packed({});
      auto p=reinterpret_cast<const char*>(a.data()),end=p+a.size();
      ByteWorkspace pool;
      const size_t capacity=2*a.size()+2; // Shortest line is a digit and LF, final LF optional.
      auto block=pool.acquire(capacity);
      auto out=std::span<uint8_t>(block.get(),capacity);
      size_t i=0;
      while(p<end){
        progress(i,poll);
        if(end-p>=10){
          bool negative=*p=='-';
          auto q=p+negative;
          uint32_t v=0;
          unsigned count=0;
          while(count<9 && unsigned(q[count]-'0')<10){
            v=v*10+unsigned(q[count]-'0');++count;
          }
          if(count && q+count<end && q[count]=='\n'){
            store(out,i++,negative?0u-v:v);
            p=q+count+1;
            continue;
          }
        }
        int32_t value;
        auto r=std::from_chars(p,end,value);
        if(r.ec!=std::errc{} || (r.ptr!=end && *r.ptr!='\n'))
          reject("E_FORMAT","invalid i32 record");
        store(out,i++,uint32_t(value));
        p=r.ptr+(r.ptr!=end);
      }
      return Value(bytes(ByteWorkspace::publish(std::move(block),i*4)));
    }
    case Op::x_log1p_sum_f32:{
      FloatEnvironment env;
      double sum=0;
      const size_t n=columnSize(a);
      // All nonfinite inputs and domain errors propagate to a nonfinite
      // final sum. Preserve strict evaluation order and check once per chunk.
      for(size_t base=0;base<n;){
        if(base && poll)poll();
        size_t end=poll?std::min(n,base+4096):n;
        for(size_t i=base;i<end;++i)
          sum+=std::log1p(double(std::bit_cast<float>(word(a,i))));
        if(!std::isfinite(sum))reject("E_FLOAT_RANGE","operation has no finite result");
        base=end;
      }
      return finiteNumber(sum);
    }
    case Op::x_read_word:{
      fieldWidth(y);
      if(z!=0 && z!=1)reject("E_RANGE","invalid byte order");
      if(x<0||uint64_t(x)>a.size()||uint64_t(y)>a.size()-size_t(x))
        reject("E_BOUNDS","truncated integer field");
      uint64_t v=0;
      for(int i=0;i<y;++i)v|=uint64_t(a[size_t(x+(z?y-1-i:i))])<<(8*i);
      return Value(std::bit_cast<int64_t>(v));
    }
    case Op::x_write_word:{
      fieldWidth(y);
      if(z!=0 && z!=1)reject("E_RANGE","invalid byte order");
      if(y<8 && (x<0 || uint64_t(x)>=(uint64_t{1}<<(8*y))))reject("E_RANGE","integer does not fit");
      Output out(size_t(y),0);
      for(int i=0;i<y;++i)out[z?y-i-1:i]=uint8_t(uint64_t(x)>>(8*i));
      return packed(std::move(out));
    }
    case Op::x_popcount:return Value(std::popcount(uint64_t(x)));
    case Op::x_countl_zero:return Value(std::countl_zero(uint64_t(x)));
    case Op::x_countr_zero:return Value(std::countr_zero(uint64_t(x)));
    case Op::x_rotl:return Value(std::bit_cast<int64_t>(std::rotl(uint64_t(x),int(y%64))));
    case Op::x_byteswap:return Value(std::bit_cast<int64_t>(reverseBytes(uint64_t(x))));
    case Op::x_count_bits:{
      int64_t count=0;
      size_t i=0;
      while(i<a.size()){
        if(i && poll)poll();
        const auto n=poll?std::min(size_t{32768},a.size()-i):a.size()-i;
#if defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
        if(!__builtin_cpu_supports("popcnt")){
          for(size_t j=0;j<n;++j)count+=std::popcount(a[i+j]);
        }else
#endif
        count+=countWords(a.data()+i,n);
        i+=n;
      }
      return Value(count);
    }
    case Op::x_swap_words:{
      fieldWidth(x);
      if(a.size()%x)reject("E_SHAPE","partial word");
      Output out(a.size());
      for(size_t i=0;i<a.size();i+=x){
        if(poll && !(i%32768))poll();
        std::reverse_copy(a.begin()+i,a.begin()+i+x,out.begin()+i);
      }
      return packed(std::move(out));
    }
    case Op::x_format_f64:case Op::x_format_i64:return formatted(x,y,z,op==Op::x_format_i64);
    case Op::x_parse_f64:case Op::x_parse_i64:return parseNumber(a,x,op==Op::x_parse_i64);
    default:break;
  }
  FloatEnvironment env;
  const auto v=floatValue(x);
  switch(op){
    case Op::x_atan2:return finiteNumber(std::atan2(v,floatValue(y)));
    case Op::x_hypot:return finiteNumber(std::hypot(v,floatValue(y)));
    case Op::x_log1p:return finiteNumber(std::log1p(v));
    case Op::x_expm1:return finiteNumber(std::expm1(v));
    case Op::x_log2:return finiteNumber(std::log2(v));
    case Op::x_floor:return finiteNumber(std::floor(v));
    case Op::x_ceil:return finiteNumber(std::ceil(v));
    case Op::x_trunc:return finiteNumber(std::trunc(v));
    case Op::x_round_even:return finiteNumber(std::nearbyint(v));
    default:reject("E_INTERNAL","invalid column operation");
  }
}
