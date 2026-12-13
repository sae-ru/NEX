#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>

// Private native implementation of the pinned std/nms.nex operations.
// Inputs have already been checked by NEX, but their list lengths and
// narrowing conversions still need validation in source evaluation order.
namespace nexrt::nms {
struct Key {
  double score;
  std::size_t index;
};
struct Box {
  double left, top, right, bottom, area;
};

inline bool narrow(double value,double &result){
  // Outside this conservative interval the source function decides whether
  // rounding succeeds or reports E_FLOAT_RANGE at the original operation.
  if(!(std::abs(value)<0x1.ffffffp+127))return false;
  if(std::abs(value)>std::numeric_limits<float>::max()){
    result=std::copysign(double(std::numeric_limits<float>::max()),value);
    return true;
  }
  result=static_cast<double>(static_cast<float>(value));
  return true;
}

template<bool alreadyF32>
inline bool prepare(const double (&xyxy)[4],Box &box){
  if constexpr(alreadyF32){
    box={xyxy[0],xyxy[1],xyxy[2],xyxy[3],0.0};
  }else if(!narrow(xyxy[0],box.left) || !narrow(xyxy[1],box.top) ||
           !narrow(xyxy[2],box.right) || !narrow(xyxy[3],box.bottom))return false;
  double width,height;
  if(!narrow(box.right-box.left,width) || !narrow(box.bottom-box.top,height))return false;
  box.area=std::max(0.0,width)*std::max(0.0,height);
  return true;
}

struct UncheckedPoll { void operator()() const noexcept {} };

template<class Poll>
inline bool suppressed(const Box *kept,std::size_t count,const Box &box,double threshold,const Poll &poll){
#ifdef __clang__
#pragma clang fp contract(off)
#endif
  // Finite binary32 coordinates bound the nonzero area products between
  // 2^-298 and 2^258. Addition, subtraction and the ratio fit in binary64.
  // Do not turn division into a threshold product: equality is observable.
  if(threshold<=0.0)return count!=0;
  for(std::size_t i=0;i<count;++i){
    if((i & 255)==255)poll();
    const auto &prev=kept[i];
    double w=std::min(box.right,prev.right)-std::max(box.left,prev.left);
    if(w<=0.0)continue;
    double h=std::min(box.bottom,prev.bottom)-std::max(box.top,prev.top);
    if(h<=0.0)continue;
    double intersection=w*h;
    double combined=(box.area+prev.area)-intersection;
    if(combined>0.0 && intersection/combined>=threshold)return true;
  }
  return false;
}

// Sort only the keys. The original index breaks ties without the temporary
// buffer of stable_sort. Each retained rectangle is prepared exactly once.
template<bool alreadyF32=false,class Score,class Read,class Keep,class Poll=UncheckedPoll>
bool select(std::size_t count,double threshold,Score score,Read read,Keep keep,Poll poll={}){
  poll();
  constexpr std::size_t local=64;
  std::array<Key,local> keys;
  std::array<Box,local> boxes;
  std::unique_ptr<Key[]> largeKeys;
  std::unique_ptr<Box[]> largeBoxes;
  if(count>local){
    largeKeys=std::make_unique_for_overwrite<Key[]>(count);
    largeBoxes=std::make_unique_for_overwrite<Box[]>(count);
  }
  auto *order=count>local?largeKeys.get():keys.data();
  auto *kept=count>local?largeBoxes.get():boxes.data();
  for(std::size_t i=0;i<count;++i){
    if((i & 255)==255)poll();
    order[i]={score(i),i};
  }
  std::size_t comparisons=0;
  std::sort(order,order+count,[&](const Key &a,const Key &b){
    if((++comparisons & 255)==0)poll();
    return a.score==b.score?a.index<b.index:a.score>b.score;
  });
  std::size_t size=0;
  for(std::size_t i=0;i<count;++i){
    if((i & 15)==15)poll();
    auto index=order[i].index;
    double xyxy[4];
    Box box;
    if(!read(index,xyxy) || !prepare<alreadyF32>(xyxy,box))return false;
    if(!suppressed(kept,size,box,threshold,poll)){
      kept[size++]=box;
      keep(index);
    }
  }
  return true;
}
} // namespace nexrt::nms
