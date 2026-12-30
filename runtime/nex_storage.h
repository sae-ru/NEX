#pragma once
#include <cstring>
#include "nex_storage_ops.h"
#include "nex_reduce.h"
#include "nex_value.h"
#include <bit>
#include <cmath>
#include <algorithm>

namespace nexrt::storage {
constexpr size_t singleLimit=16u<<20, totalLimit=64u<<20;
constexpr size_t widths[]={4,4,1,1,16,1,64,8};

// Open addressing with a separate status byte keeps the full signed key
// domain available. The logical capacity is still charged at 64 bytes per
// entry. At load <= 3/4, even rounding to a power of two fits this budget.
struct Index : Cursor {
  std::vector<int64_t> entries;
  std::vector<uint8_t> state;
  size_t occupied=0;

  void clear(){
    std::fill(state.begin(),state.end(),0);
    occupied=size=0;
  }
  void reserve(size_t requested){
    const size_t n=std::bit_ceil(std::max<size_t>(2,(4*requested+2)/3));
    if(n<=capacity && (occupied+1)*4<=capacity*3)return;
    const size_t target=std::max(n,capacity);
    std::vector<int64_t> next(target*2);
    std::vector<uint8_t> live(target);
    entries.swap(next);
    state.swap(live);
    words=entries.data();
    marks=state.data();
    capacity=target;
    shift=64-std::countr_zero(target);
    occupied=size;
    for(size_t i=0;i<live.size();++i)if(live[i]==1){
      const auto slot=probe(next[i*2],2);
      marks[slot]=1;
      words[2*slot]=next[2*i];
      words[2*slot+1]=next[2*i+1];
    }
  }
};

struct Store : Cursor {
  const Kind kind;
  int64_t epoch=0;
  // A typed fill already knows the exact sum of its writes. Keep one
  // aggregate per arena, maintaining it for individual element updates.
  int64_t sumStart=0,sumLength=0,sumValue=0;
  std::vector<uint8_t> data;
  std::unique_ptr<int64_t[]> ring;
  std::unique_ptr<Index> index;

  explicit Store(Kind k):kind(k){
    if(kind==Kind::Map)index=std::make_unique<Index>();
  }
  size_t width() const {return widths[size_t(kind)];}
  size_t charge() const {return capacity*width();}
  static void limit(){throw DataError("E_BUFFER_LIMIT","storage capacity exceeds owner budget");}
  void require(Kind expected) const {
    if(kind!=expected)throw DataError("E_STORAGE_TYPE","wrong storage kind");
  }
  void check(int64_t at) const {
    if(at<0 || uint64_t(at)>=size)throw DataError("E_BOUNDS","invalid storage index");
  }
  template<typename Collect>
  void reserve(size_t n,size_t &used,Collect collect,bool exact=false){
    if(n<=capacity)return;
    const size_t max=singleLimit/width();
    if(n>max)limit();
    size_t target=exact?n:std::max(n,std::min(max,std::max<size_t>(8,capacity*2)));
    if((target-capacity)*width()>totalLimit-used)collect();
    if((target-capacity)*width()>totalLimit-used)target=n;
    if((target-capacity)*width()>totalLimit-used)limit();
    if(kind==Kind::Ring){
      auto next=std::make_unique_for_overwrite<int64_t[]>(target);
      if(size){
        auto first=std::min(size,capacity-head);
        std::copy_n(ring.get()+head,first,next.get());
        std::copy_n(ring.get(),size-first,next.get()+first);
      }
      ring.swap(next);
      words=ring.get();
      head=0;
    }else if(index)index->reserve(target);
    else data.reserve(target*width());
    used+=(target-capacity)*width();
    capacity=target;
  }
  static uint32_t binary32(int64_t bits){
    const double value=floatValue(bits);
    if(!(std::abs(value)<0x1.ffffffp+127))throw DataError("E_FLOAT_RANGE","non-finite binary32");
    const float f=std::abs(value)>std::numeric_limits<float>::max()
       ? std::copysign(std::numeric_limits<float>::max(),value<0?-1.0f:1.0f)
       : float(value);
    return std::bit_cast<uint32_t>(f==0?0.0f:f);
  }
  static uint32_t narrow(Kind type,int64_t v){
    if(type==Kind::F32){ FloatEnvironment env; return binary32(v); }
    if((type==Kind::I32&&(v<INT32_MIN||v>INT32_MAX)) ||
       (type==Kind::I8&&(v<INT8_MIN||v>INT8_MAX)) ||
       ((type==Kind::U8||type==Kind::Arena)&&(v<0||v>UINT8_MAX)))
      throw DataError("E_RANGE","integer outside element range");
    return uint32_t(v);
  }
  void write(size_t offset,uint32_t v,size_t length){
    for(size_t i=0;i<length;++i)data[offset+i]=uint8_t(v>>(i*8));
  }
  Value read(size_t offset) const {
    if(width()==1)return Value(kind==Kind::I8 && data[offset]>=128 ? int(data[offset])-256 : int(data[offset]));
    uint32_t bits=0;
    for(size_t i=0;i<4;++i)bits|=uint32_t(data[offset+i])<<(8*i);
    if(kind==Kind::I32)return Value(std::bit_cast<int32_t>(bits));
    FloatEnvironment env;
    return Value::floating(std::bit_cast<float>(bits));
  }

  template<typename Collect>
  Value apply(Op op,int64_t a,int64_t b,int64_t c,int64_t d,size_t &used,Collect collect){
    auto flag=[](bool value){return Value(value,true);};
    switch(op){
      case Op::reserve:
        if(a<0)limit();
        reserve(size_t(a),used,collect,true);
        return flag(true);
      case Op::length:return Value(size);
      case Op::capacity:return Value(capacity);
      case Op::arena_epoch:require(Kind::Arena);return Value(epoch);
      case Op::arena_fill_i32:case Op::arena_fill_f32:
      case Op::arena_i32:case Op::arena_f32:case Op::arena_sum_i32:{
        require(Kind::Arena);
        if(a!=epoch)throw DataError("E_STALE","arena view expired");
        const bool get=op==Op::arena_i32 || op==Op::arena_f32;
        const int64_t count=get?1:c;
        if(b<0 || (b%4)!=0 || uint64_t(b)>size || count<0 || uint64_t(count)>(size-uint64_t(b))/4)
          throw DataError("E_BOUNDS","invalid arena view");
        auto bits=[&](size_t pos){
          const auto *p=data.data()+pos;
          if constexpr(std::endian::native==std::endian::little){
            uint32_t word;
            std::memcpy(&word,p,4);
            return word;
          }
          return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
        };
        if(op==Op::arena_i32)return Value(std::bit_cast<int32_t>(bits(b)));
        if(op==Op::arena_f32){
          FloatEnvironment env;
          auto f=std::bit_cast<float>(bits(b));
          if(!std::isfinite(f))throw DataError("E_FLOAT_RANGE","non-finite binary32");
          return Value::floating(f==0?0:f);
        }
        if(op==Op::arena_sum_i32){
          if(sumLength && b==sumStart && count==sumLength)return Value(sumValue);
          sumStart=b;sumLength=count;
          sumValue=count?reduce::sum(data.data()+b,size_t(count)):int64_t{};
          return Value(sumValue);
        }
        auto value=narrow(op==Op::arena_fill_f32?Kind::F32:Kind::I32,d);
        if(count==1 && b>=sumStart && b<sumStart+4*sumLength){
          sumValue+=int64_t(std::bit_cast<int32_t>(value))-std::bit_cast<int32_t>(bits(b));
        }else if(count){
          sumStart=b;sumLength=count;
          sumValue=count*int64_t(std::bit_cast<int32_t>(value));
        }
        if constexpr(std::endian::native==std::endian::little){
          auto *base=data.data();
          for(int64_t i=0;i<count;++i)std::memcpy(base+b+i*4,&value,4);
        }else for(int64_t i=0;i<count;++i)write(b+i*4,value,4);
        return flag(true);
      }
      case Op::reset:
        if(kind==Kind::Arena){
          if(epoch==INT64_MAX)limit();
          ++epoch;sumLength=0;
        }
        if(index)index->clear();
        data.clear();
        size=head=0;
        return flag(true);
      case Op::freeze:
        if(a<0 || a>int64_t(Kind::Arena))throw DataError("E_STORAGE_TYPE","wrong storage kind");
        require(Kind(a));
        return Value(bytes(ByteBuffer::take(std::move(data))));
      case Op::push4:{
        require(Kind::Row4);
        FloatEnvironment env;
        const uint32_t row[]={binary32(a),binary32(b),binary32(c),binary32(d)};
        reserve(size+1,used,collect);
        data.resize((size+1)*16);
        for(size_t i=0;i<4;++i)write(size*16+i*4,row[i],4);
        return Value(size++);
      }
      case Op::get4:
        require(Kind::Row4);check(a);
        if(b<0||b>=4)throw DataError("E_BOUNDS","invalid row column");
        return read(size_t(a)*16+size_t(b)*4);
      case Op::push_f32:case Op::push_i32:case Op::push_u8:case Op::push_i8:{
        require(Kind(int64_t(op)-int64_t(Op::push_f32)));
        const auto value=narrow(kind,a);
        reserve(size+1,used,collect);
        data.resize((size+1)*width());
        write(size*width(),value,width());
        return Value(size++);
      }
      case Op::get_f32:case Op::get_i32:case Op::get_u8:case Op::get_i8:case Op::arena_get:
        require(op==Op::arena_get?Kind::Arena:Kind(int64_t(op)-int64_t(Op::get_f32)));
        check(a);return read(size_t(a)*width());
      case Op::put_f32:case Op::put_i32:case Op::put_u8:case Op::put_i8:case Op::arena_put:
        require(op==Op::arena_put?Kind::Arena:Kind(int64_t(op)-int64_t(Op::put_f32)));
        check(a);sumLength=0;write(size_t(a)*width(),narrow(kind,b),width());return flag(true);
      case Op::arena_alloc:{
        require(Kind::Arena);
        if(a<0 || b<1 || b>4096 || (b&(b-1)))throw DataError("E_RANGE","invalid arena size or alignment");
        const size_t offset=(size+size_t(b)-1)&~(size_t(b)-1);
        if(offset>singleLimit || uint64_t(a)>singleLimit-offset)limit();
        reserve(offset+size_t(a),used,collect);
        data.resize(offset+size_t(a),0);
        size=data.size();
        return Value(offset);
      }
      case Op::map_set:case Op::map_get:case Op::map_erase:case Op::map_has:{
        require(Kind::Map);
        auto &m=*index;
        auto pos=m.capacity?m.probe(a,2):0;
        const bool found=m.capacity && m.marks[pos]==1;
        if(op==Op::map_has)return flag(found);
        if(op==Op::map_set){
          if(found){m.words[pos*2+1]=b;return flag(false);}
          if(size==capacity || (m.occupied+1)*4>m.capacity*3){
            if(size==capacity)reserve(size+1,used,collect);
            else m.reserve(capacity);
            pos=m.probe(a,2);
          }
          if(!m.marks[pos])++m.occupied;
          m.marks[pos]=1;
          m.words[pos*2]=a;m.words[pos*2+1]=b;
          ++size;++m.size;return flag(true);
        }
        if(op==Op::map_erase){
          if(!found)return flag(false);
          m.marks[pos]=2;--size;--m.size;return flag(true);
        }
        if(!found)throw DataError("E_NOT_FOUND","missing integer key");
        return Value(m.words[pos*2+1]);
      }
      case Op::push_back:case Op::push_front:
        require(Kind::Ring);
        reserve(size+1,used,collect);
        if(op==Op::push_front)head=(head+capacity-1)%capacity;
        ring[op==Op::push_front?head:(head+size)%capacity]=a;
        ++size;return flag(true);
      case Op::pop_front:case Op::pop_back:case Op::front:case Op::back:{
        require(Kind::Ring);
        if(!size)throw DataError("E_EMPTY","empty deque");
        const bool front=op==Op::front||op==Op::pop_front;
        auto result=ring[front?head:(head+size-1)%capacity];
        if(op==Op::pop_front)head=(head+1)%capacity;
        if(op==Op::pop_front || op==Op::pop_back)--size;
        return Value(result);
      }
      default:throw DataError("E_INTERNAL","invalid storage operation");
    }
  }
};
} // namespace nexrt::storage
