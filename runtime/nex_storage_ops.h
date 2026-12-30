#pragma once
#include <array>
#include <cstddef>
#include <type_traits>
#include <cstdint>
#include <string_view>

namespace nexrt::storage {
// Only a proven non-escaping, synchronous local may expose this internal
// cursor. The owner remains rooted until its last use. Generated loads use
// offsetof on these standard-layout records, never the layout of a vector.
struct RowQuota {
  size_t rowNodes=0,rowEdges=0,nodeCapacity=0,edgeCapacity=0;
};
// Keep inline table erasure and the runtime's allocation path in sync.
struct RowCost {size_t nodes,edges;};
constexpr RowCost rowCost(size_t width,bool table,bool record,bool keyRecord){
  return {size_t(record)+(table?2+keyRecord:0), (record?width:0)+(table?3+keyRecord:0)};
}
inline constexpr uint64_t hashMultiplier=UINT64_C(11400714819323198485);
struct Cursor {
  int64_t *words=nullptr;
  size_t size=0,head=0,capacity=0,slots=0;
  RowQuota *quota=nullptr;
  uint8_t *marks=nullptr;
  size_t shift=0;

  // Capacity is a power of two. Growth always leaves an empty bucket.
  // Look past tombstones before reusing the first one on insertion.
  size_t probe(int64_t key,size_t stride)const{
    size_t pos=(uint64_t(key)*hashMultiplier)>>shift;
    size_t erased=capacity;
    while(marks[pos]){
      if(marks[pos]==1 && words[pos*stride]==key)return pos;
      if(marks[pos]==2 && erased==capacity)erased=pos;
      pos=(pos+1)&(capacity-1);
    }
    return erased==capacity?pos:erased;
  }
};
static_assert(std::is_standard_layout_v<Cursor> && std::is_standard_layout_v<RowQuota>);

// A managed cell is the first operand. Remaining scalars cross the compiler
// bridge as bits. The operation and allocation kind are checked separately.
// Private native operations for proven invocation-local, non-escaping values.
enum class LocalOp : int64_t {
  length, clear, pushFront, pushBack, popFront, popBack, at, put, insert, get, has, erase
};
enum class Kind : int64_t { F32, I32, U8, I8, Row4, Arena, Map, Ring };
enum class Op : int64_t {
  open,
  reserve,
  length,
  capacity,
  reset,
  close,
  freeze,
  push_f32,
  push_i32,
  push_u8,
  push_i8,
  push4,
  get_f32,
  get_i32,
  get_u8,
  get_i8,
  put_f32,
  put_i32,
  put_u8,
  put_i8,
  arena_alloc,
  arena_put,
  arena_get,
  map_set,
  map_get,
  map_erase,
  map_has,
  push_back,
  push_front,
  pop_back,
  pop_front,
  front,
  back,
  get4,
  arena_epoch,
  arena_fill_i32,
  arena_fill_f32,
  arena_i32,
  arena_f32,
  arena_sum_i32,
};
struct Signature { std::string_view name, operands; char result; };
inline constexpr std::array signatures{
  Signature{"storage_open", "ii", '?'},
  Signature{"storage_reserve", "i", '?'},
  Signature{"storage_length", "", 'i'},
  Signature{"storage_capacity", "", 'i'},
  Signature{"storage_reset", "", '?'},
  Signature{"storage_close", "", '?'},
  Signature{"storage_freeze", "i", 'b'},
  Signature{"storage_push_f32", "f", 'i'},
  Signature{"storage_push_i32", "i", 'i'},
  Signature{"storage_push_u8", "i", 'i'},
  Signature{"storage_push_i8", "i", 'i'},
  Signature{"storage_push4", "ffff", 'i'},
  Signature{"storage_get_f32", "i", 'f'},
  Signature{"storage_get_i32", "i", 'i'},
  Signature{"storage_get_u8", "i", 'i'},
  Signature{"storage_get_i8", "i", 'i'},
  Signature{"storage_put_f32", "if", '?'},
  Signature{"storage_put_i32", "ii", '?'},
  Signature{"storage_put_u8", "ii", '?'},
  Signature{"storage_put_i8", "ii", '?'},
  Signature{"storage_arena_alloc", "ii", 'i'},
  Signature{"storage_arena_put", "ii", '?'},
  Signature{"storage_arena_get", "i", 'i'},
  Signature{"storage_map_set", "ii", '?'},
  Signature{"storage_map_get", "i", 'i'},
  Signature{"storage_map_erase", "i", '?'},
  Signature{"storage_map_has", "i", '?'},
  Signature{"storage_push_back", "i", '?'},
  Signature{"storage_push_front", "i", '?'},
  Signature{"storage_pop_back", "", 'i'},
  Signature{"storage_pop_front", "", 'i'},
  Signature{"storage_front", "", 'i'},
  Signature{"storage_back", "", 'i'},
  Signature{"storage_get4", "ii", 'f'},
  Signature{"storage_arena_epoch", "", 'i'},
  Signature{"storage_arena_fill_i32", "iiii", '?'},
  Signature{"storage_arena_fill_f32", "iiif", '?'},
  Signature{"storage_arena_i32", "ii", 'i'},
  Signature{"storage_arena_f32", "ii", 'f'},
  Signature{"storage_arena_sum_i32", "iii", 'i'},

};
} // namespace nexrt::storage
