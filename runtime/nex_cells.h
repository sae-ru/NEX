#pragma once
// Compiler-private managed-reference foundation. No public source type/ABI is enabled.
#include "nex_value.h"
#include <cstddef>

namespace nexrt {
struct CellHeapState;
namespace storage {struct Cursor;}
int64_t storageScalar(storage::Cursor *cursor,int64_t op,int64_t a,int64_t b,int64_t c,int64_t d);
int64_t localOperation(storage::Cursor *rows,int64_t op,int64_t key,int64_t *words,bool strict);
struct CellHeapLimits {
  size_t maximumCells=1048576;
  size_t maximumNodes=4194304;
  size_t maximumEdges=16777216;
};
struct CellHeapStats {size_t cells=0,nodes=0,edges=0,collections=0;};
struct CellCollection {size_t beforeCells=0,afterCells=0,reclaimedCells=0,reclaimedNodes=0;};

// One heap belongs to one execution context. Mutation/collection are thread
// affine. close() tears down the context and invalidates outstanding cells.
// Immutable payload graphs are captured by ownership, not deep copied. Native
// callers must not mutate Data::values of an adopted immutable payload.
// Genuine file/external owners retain their independent resource authority.
// Cleanup callbacks cannot reenter operations; closing an active heap defers
// registry teardown until that operation unwinds. Close on the owner thread.
class CellHeap {
  std::shared_ptr<CellHeapState> state;
public:
  explicit CellHeap(CellHeapLimits limits={});
  ~CellHeap();
  CellHeap(const CellHeap&)=delete;
  CellHeap&operator=(const CellHeap&)=delete;
  Value create(Value initial);
  Value read(const Value &cell)const;
  void write(const Value &cell,Value value);
  storage::Cursor *borrowStorage(const Value &value);
  storage::Cursor *localRows(const Value &root,int64_t width,bool table,bool keyRecord);
  Value collection(int64_t op,const Value &cell,int64_t key,Value input);
  Value storageOperation(int64_t operation,const Value &cell,int64_t a,int64_t b,int64_t c,int64_t d,
                         bool directScalar=false);
  Value byteStorage(int64_t operation,const Value &cell,int64_t argument,int64_t byte);
  CellCollection collect();
  CellHeapStats stats()const;
  void close()noexcept;
};
}
