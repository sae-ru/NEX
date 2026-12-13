#include "nex_cells.h"
#include "nex_storage.h"
#include <algorithm>
#include <limits>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace nexrt {
// A compiler-private view of a non-escaping, reference-free collection.
// The source cell owns this storage and keeps the same invocation lifetime.
struct LocalRows : storage::Cursor {
  CellHeapState *owner;
  size_t width, nodesPerRow, edgesPerRow;
  bool table;
  size_t occupied=0;
  // Cache the slot, never a payload pointer across a resize. Revalidate
  // it on updates and removals after a lookup of the same key.
  size_t recent=SIZE_MAX;
  std::unique_ptr<int64_t[]> rows;
  std::vector<uint8_t> flags; // empty, live, erased
  LocalRows(CellHeapState *owner,size_t width,bool table,bool record,bool keyRecord)
      :owner(owner),width(width),nodesPerRow(storage::rowCost(width,table,record,keyRecord).nodes),
       edgesPerRow(storage::rowCost(width,table,record,keyRecord).edges),table(table){}
  size_t stride()const{return width+size_t(table);}
  int64_t *row(size_t i){return rows.get()+i*stride();}
  void copy(int64_t *dst,const int64_t *src)const{
    // Common scalar and short struct copies never need a dynamic memmove.
    switch(width){
      case 1:*dst=*src;break;
      case 2:std::copy_n(src,2,dst);break;
      case 3:std::copy_n(src,3,dst);break;
      case 4:std::copy_n(src,4,dst);break;
      default:std::copy_n(src,width,dst);
    }
  }
  size_t probe(int64_t key)const{return Cursor::probe(key,stride());}
  void resize(size_t n);
  void admit();
  void adjust(size_t count,size_t reserved);
  int64_t apply(storage::LocalOp op,int64_t key,int64_t *payload,bool strict);
};
struct CollectionState {
  explicit CollectionState(bool table):table(table){}
  const bool table;
  size_t count=0,head=0;
  std::unordered_map<int64_t,size_t> index;
  std::vector<int64_t> keys;
};
struct CellData final : Data {
  std::unique_ptr<CollectionState> collection;
  std::unique_ptr<LocalRows> local;
  const std::weak_ptr<CellHeapState> heap;
  std::unique_ptr<std::vector<uint8_t>> byteStorage;
  std::unique_ptr<storage::Store> store;
  CellData(const std::shared_ptr<CellHeapState> &owner,int64_t identity,Value initial)
      :Data(Cell,sizeof(CellData)),heap(owner){ordinal=identity;values.push_back(std::move(initial));}
};

struct CellHeapState : storage::RowQuota {
  const CellHeapLimits limits;
  const std::thread::id owner=std::this_thread::get_id();
  mutable std::recursive_mutex mutex;
  bool closed=false,busy=false;
  uint64_t nextIdentity=1;
  size_t cells=0,edges=0,collections=0,nextCollection=256,bufferBytes=0;
  void retireBuffer(CellData &cell){
    if(cell.local){cell.local->adjust(0,0);cell.local.reset();}
    cell.collection.reset();
    if(cell.store){bufferBytes-=cell.store->charge();cell.store.reset();}
    if(cell.byteStorage){bufferBytes-=cell.byteStorage->size();cell.byteStorage.reset();}
  }
  // Immutable children precede parents. Mutable cell edges are detached before
  // reclamation; reverse order then releases even long graphs without recursion.
  std::vector<nexrt::ValueOwner<Data>> nodes;
  std::unordered_map<const Data*,size_t> index;
  explicit CellHeapState(CellHeapLimits selected):limits(selected){
    if(!limits.maximumCells||!limits.maximumNodes||!limits.maximumEdges)
      throw DataError("E_CELL_LIMIT","managed heap limits must be positive");
    nextCollection=std::min(nextCollection,limits.maximumNodes);
  }
  void available()const {
    if(closed)throw DataError("E_CELL_CLOSED","managed heap is closed");
    if(owner!=std::this_thread::get_id())throw DataError("E_CELL_THREAD","managed heap belongs to another thread");
  }
  void retire()noexcept {
    busy=true;
    for(const auto &node:nodes)if(node->kind==Data::Cell){
      retireBuffer(static_cast<CellData &>(*node));
      node->values.clear();
    }
    while(!nodes.empty()){index.erase(nodes.back().get());nodes.pop_back();}
    cells=0;edges=0;busy=false;
  }
  struct Operation {
    CellHeapState &state;
    explicit Operation(CellHeapState &state):state(state){
      state.available();
      if(state.busy)throw DataError("E_CELL_REENTRY","managed heap operation cannot reenter cleanup or collection");
      state.busy=true;
    }
    ~Operation(){
      state.busy=false;
      if(state.closed)state.retire();
      // The regular heap can only change inside an Operation. Refresh the
      // room available to *all* local cursors, including after collection.
      state.nodeCapacity=state.limits.maximumNodes-state.nodes.size();
      state.edgeCapacity=state.limits.maximumEdges-state.edges;
    }
  };
  CellData &cell(const Value &value)const {
    if(value.tag!=Value::Object||!value.object||value.object->kind!=Data::Cell)
      throw DataError("E_CELL_TYPE","expected a managed cell");
    auto &result=static_cast<CellData&>(*value.object);
    if(result.heap.lock().get()!=this)throw DataError("E_CELL_HEAP","cell belongs to another heap");
    if(!index.contains(&result)||result.values.empty()||(!result.collection&&result.values.size()!=1))throw DataError("E_CELL_CLOSED","managed cell is no longer live");
    return result;
  }
  void payloadKind(const nexrt::ValueOwner<Data> &value)const {
    if(!value)throw DataError("E_CELL_VALUE","managed payload contains a missing object");
    if(value->kind==Data::Cell){(void)cell(Value(value));return;}
    switch(value->kind){
    case Data::String:case Data::List:case Data::Record:case Data::Success:
    case Data::Failure:case Data::Enum:case Data::Closure:case Data::Bytes:return;
    case Data::File:{
      const auto &file=static_cast<const FileData&>(*value);
      if(file.diagnosticIdentity||!file.resource.identity()||!file.values.empty())
        throw DataError("E_CELL_VALUE","managed payload requires a genuine leaf file owner");
      return;
    }
    case Data::External:
      if(!externalResource(value).identity()||!value->values.empty())
        throw DataError("E_CELL_VALUE","managed payload requires a genuine leaf external owner");
      return;
    default:throw DataError("E_CELL_VALUE","task capabilities cannot enter a managed reference graph");
    }
  }
  std::vector<nexrt::ValueOwner<Data>> pending(const Value &root)const {
    std::vector<nexrt::ValueOwner<Data>> result;
    if(root.tag!=Value::Object)return result;
    if(root.object && (root.object->kind==Data::Record ||
       (root.object->kind==Data::List && root.object->values.empty())) &&
       std::all_of(root.object->values.begin(),root.object->values.end(),
                   [](const Value &v){return v.tag!=Value::Object;})){
      payloadKind(root.object);
      if(!index.contains(root.object.get())){
        if(root.object->values.size()>limits.maximumEdges)
          throw DataError("E_CELL_LIMIT","managed payload edge limit exceeded");
        result.push_back(root.object);
      }
      return result;
    }
    struct Frame {nexrt::ValueOwner<Data> value;size_t next=0;};
    std::vector<Frame> stack;std::unordered_map<const Data*,bool> visited;size_t edges=0;
    auto enter=[&](const nexrt::ValueOwner<Data> &value){
      payloadKind(value);if(index.contains(value.get()))return;
      auto [found,inserted]=visited.emplace(value.get(),false);
      if(!inserted){if(!found->second)throw DataError("E_CELL_GRAPH","immutable payload has a cycle outside managed cells");return;}
      if(visited.size()>limits.maximumNodes)throw DataError("E_CELL_LIMIT","managed payload node limit exceeded");
      stack.push_back({value,0});
    };
    enter(root.object);
    while(!stack.empty()){
      auto &frame=stack.back();
      if(frame.next<frame.value->values.size()){
        if(edges++>=limits.maximumEdges)throw DataError("E_CELL_LIMIT","managed payload edge limit exceeded");
        const auto &child=frame.value->values[frame.next++];
        if(child.tag==Value::Object)enter(child.object);
      }else{
        visited.at(frame.value.get())=true;result.push_back(std::move(frame.value));stack.pop_back();
      }
    }
    return result;
  }
  void append(const nexrt::ValueOwner<Data> &value){
    auto [where,inserted]=index.emplace(value.get(),nodes.size());
    if(!inserted)throw DataError("E_CELL_GRAPH","managed node registered twice");
    try{nodes.push_back(value);}catch(...){index.erase(where);throw;}
    edges+=value->values.size();
  }
  void rollback(size_t begin)noexcept {
    while(nodes.size()>begin){edges-=nodes.back()->values.size();index.erase(nodes.back().get());nodes.pop_back();}
  }
  CellCollection collect(){
    const auto count=nodes.size();CellCollection report;report.beforeCells=cells;
    std::vector<size_t> incoming(count,0),ready;std::vector<unsigned char> marked(count,0);ready.reserve(count);
    size_t observedEdges=0;
    for(const auto &node:nodes){
      if(node->values.size()>limits.maximumEdges-observedEdges)throw DataError("E_CELL_GRAPH","managed payload was modified outside its heap");
      observedEdges+=node->values.size();
      for(const auto &value:node->values)if(value.tag==Value::Object){
        auto found=index.find(value.object.get());
        if(found==index.end())throw DataError("E_CELL_GRAPH","managed payload was modified outside its heap");
        ++incoming[found->second];
      }
    }
    if(observedEdges!=edges)throw DataError("E_CELL_GRAPH","managed payload was modified outside its heap");
    // Exactly one owner per node belongs to this registry. Other owners not
    // explained by managed graph edges are actual source/host value roots.
    for(size_t i=0;i<count;++i)if(uint64_t(nodes[i].use_count())>incoming[i]+1){marked[i]=1;ready.push_back(i);}
    while(!ready.empty()){
      auto current=ready.back();ready.pop_back();
      for(const auto &value:nodes[current]->values)if(value.tag==Value::Object){
        auto child=index.at(value.object.get());if(!marked[child]){marked[child]=1;ready.push_back(child);}
      }
    }
    for(size_t i=0;i<count;++i)if(!marked[i]&&nodes[i]->kind==Data::Cell){retireBuffer(static_cast<CellData &>(*nodes[i]));edges-=nodes[i]->values.size();nodes[i]->values.clear();}
    for(size_t i=count;i>0;){--i;if(!marked[i]){
      if(nodes[i]->kind==Data::Cell){--cells;++report.reclaimedCells;}
      edges-=nodes[i]->values.size();index.erase(nodes[i].get());nodes[i].reset();++report.reclaimedNodes;
    }}
    size_t output=0;
    for(size_t i=0;i<count;++i)if(nodes[i]){
      if(output!=i)nodes[output]=std::move(nodes[i]);
      index.at(nodes[output].get())=output;++output;
    }
    nodes.resize(output);++collections;
    const auto doubled=nodes.size()>limits.maximumNodes/2?limits.maximumNodes:nodes.size()*2;
    nextCollection=std::min(limits.maximumNodes,std::max(size_t(256),doubled));
    report.afterCells=cells;return report;
  }
  std::vector<nexrt::ValueOwner<Data>> prepare(const Value &value,size_t extra,size_t extraNodes=0){
    if(nodes.size()>=nextCollection){collect();available();}
    auto additions=pending(value);
    auto fits=[&]{
      if(extraNodes>limits.maximumNodes||additions.size()>limits.maximumNodes-extraNodes||nodes.size()+rowNodes>limits.maximumNodes-extraNodes-additions.size())return false;
      if(extra>limits.maximumEdges||edges+rowEdges>limits.maximumEdges-extra)return false;
      auto remaining=limits.maximumEdges-extra-edges-rowEdges;
      for(const auto &node:additions){if(node->values.size()>remaining)return false;remaining-=node->values.size();}
      return true;
    };
    if(!fits()){
      collect();available();additions=pending(value);
      if(!fits())throw DataError("E_CELL_LIMIT","managed heap node or edge limit exceeded");
    }
    return additions;
  }
};

// Account for the equivalent number of live source payloads and ring slots.
// No hidden pointers to managed objects exist in these words.
void LocalRows::adjust(size_t count,size_t reserved){
  owner->rowNodes=owner->rowNodes-size*nodesPerRow+count*nodesPerRow;
  owner->rowEdges=owner->rowEdges-(slots+size*edgesPerRow)+(reserved+count*edgesPerRow);
  size=count;
  slots=reserved;
}
void LocalRows::admit(){
  size_t extra=edgesPerRow+(size==slots?std::max<size_t>(1,slots):0);
  if(owner->nodes.size()+owner->rowNodes+nodesPerRow>owner->limits.maximumNodes ||
     owner->edges+owner->rowEdges+extra>owner->limits.maximumEdges){
    CellHeapState::Operation guard(*owner);
    owner->prepare(Value{},extra,nodesPerRow);
  }
}
void LocalRows::resize(size_t n){
  // Probes can read the key together with the tag. A ring only reads
  // initialized elements, so its unused slots need no zero fill.
  auto next=table?std::make_unique<int64_t[]>(n*stride()):
                  std::make_unique_for_overwrite<int64_t[]>(n*stride());
  std::vector<uint8_t> marks(table?n:0);
  if(!table){
    if(size){
      auto first=std::min(size,capacity-head);
      std::copy_n(row(head),first*width,next.get());
      std::copy_n(row(0),(size-first)*width,next.get()+first*width);
    }
    head=0;
    capacity=n;
    rows.swap(next);
    words=rows.get();
    return;
  }
  rows.swap(next);
  flags.swap(marks);
  capacity=n;
  words=rows.get();
  this->marks=flags.data();
  shift=64-std::countr_zero(n);
  occupied=size;
  for(size_t i=0;i<marks.size();++i)if(marks[i]==1){
    auto *previous=next.get()+i*stride();
    const size_t pos=probe(*previous);
    flags[pos]=1;
    std::copy_n(previous,stride(),row(pos));
  }
}
int64_t LocalRows::apply(storage::LocalOp op,int64_t key,int64_t *payload,bool strict){
  using Op=storage::LocalOp;
  if(op==Op::length)return int64_t(size);
  auto absent=[&](const char *message)->int64_t{
    if(strict)throw DataError("E_RESULT",message);
    return 0;
  };
  if(table){
    const bool hit=(op==Op::insert || op==Op::erase) && recent<capacity &&
                   flags[recent]==1 && *row(recent)==key;
    size_t i=hit?recent:capacity?probe(key):0;
    bool found=capacity && flags[i]==1;
    if(op==Op::has)return found;
    if(op==Op::erase){
      if(found){flags[i]=2;adjust(size-1,slots);}
      return found;
    }
    if(op==Op::get){
      if(!found)return absent("E_NOT_FOUND: hash map key not found");
      recent=i;
      copy(payload,row(i)+1);
      return 1;
    }
    if(op!=Op::insert)throw DataError("E_STORAGE_TYPE","invalid local map operation");
    if(!found){
      admit();
      if(!capacity || occupied*4>=capacity*3){
        resize(!capacity?16:size*2>=capacity?capacity*2:capacity);
        i=probe(key);
      }
      if(!flags[i])++occupied;
      flags[i]=1;
      row(i)[0]=key;
      adjust(size+1,size==slots?std::max<size_t>(1,slots*2):slots);
    }
    copy(row(i)+1,payload);
    return 1;
  }
  switch(op){
    case Op::clear:
      adjust(0,0);head=0;capacity=0;words=nullptr;
      rows.reset();
      return 1;
    case Op::pushFront:case Op::pushBack:{
      admit();
      if(size==capacity)resize(capacity?capacity*2:8);
      if(op==Op::pushFront)head=(head+capacity-1)&(capacity-1);
      copy(row(op==Op::pushFront?head:(head+size)&(capacity-1)),payload);
      adjust(size+1,size==slots?std::max<size_t>(1,slots*2):slots);
      return 1;
    }
    case Op::popFront:case Op::popBack:{
      if(!size)return absent("E_EMPTY: sequence is empty");
      copy(payload,row(op==Op::popFront?head:(head+size-1)&(capacity-1)));
      if(op==Op::popFront)head=(head+1)&(capacity-1);
      adjust(size-1,slots);
      return 1;
    }
    case Op::at:case Op::put:{
      if(key<0||uint64_t(key)>=size)return absent("E_BOUNDS: sequence index is outside its bounds");
      auto *target=row((head+size_t(key))&(capacity-1));
      if(op==Op::put)copy(target,payload);
      else copy(payload,target);
      return 1;
    }
    default: throw DataError("E_STORAGE_TYPE","invalid local deque operation");
  }
}

storage::Cursor *CellHeap::localRows(const Value &root,int64_t width,bool table,bool keyRecord){
  auto owner=state;
  std::lock_guard lock(owner->mutex);
  CellHeapState::Operation access(*owner);
  auto &cell=owner->cell(root);
  if(width==0 || width < -1 || width>16 || cell.local || cell.collection ||
     cell.byteStorage || cell.store || !cell.values[0].object ||
     cell.values[0].object->kind!=Data::List || !cell.values[0].object->values.empty())
    throw DataError("E_STORAGE_TYPE","invalid private collection binding");
  cell.local=std::make_unique<LocalRows>(owner.get(),width<0?1:size_t(width),table,width>0,keyRecord);
  cell.local->quota=owner.get();
  return cell.local.get();
}
int64_t localOperation(storage::Cursor *rows,int64_t op,int64_t key,int64_t *words,bool strict){
  return static_cast<LocalRows*>(rows)->apply(storage::LocalOp(op),key,words,strict);
}

storage::Cursor *CellHeap::borrowStorage(const Value &value){
  auto owner=state;
  std::lock_guard lock(owner->mutex);
  CellHeapState::Operation access(*owner);
  auto &cell=owner->cell(value);
  if(!cell.store)throw DataError("E_BUFFER_CLOSED","storage is closed");
  cell.store->quota=owner.get();
  return cell.store.get();
}

// Shared handles, freeze and close stay on the regular cell API. A proven
// private store only needs a heap operation if growth triggers collection.
int64_t storageScalar(storage::Cursor *view,int64_t op,int64_t a,int64_t b,int64_t c,int64_t d){
  auto &store=*static_cast<storage::Store*>(view);
  auto &owner=*static_cast<CellHeapState*>(view->quota);
  try{
    const auto kind=storage::Op(op);
    if(kind==storage::Op::open || kind==storage::Op::close || kind==storage::Op::freeze)
      throw DataError("E_STORAGE_TYPE","storage lifetime operation on a borrowed cursor");
    return store.apply(kind,a,b,c,d,owner.bufferBytes,[&]{
      CellHeapState::Operation guard(owner);
      owner.collect();
      owner.available();
    }).scalar;
  }catch(const DataError &error){
    throw DataError("E_RESULT",error.code+": "+error.message);
  }
}

CellHeap::CellHeap(CellHeapLimits limits):state(std::make_shared<CellHeapState>(limits)){}
CellHeap::~CellHeap(){close();}
Value CellHeap::create(Value initial){
  // Resource destruction can synchronously end/delete the owning context.
  // Pin state and never read this after admitting cleanup callbacks.
  auto owner=state;std::lock_guard lock(owner->mutex);CellHeapState::Operation operation(*owner);
  if(owner->cells>=owner->limits.maximumCells){owner->collect();owner->available();}
  if(owner->cells>=owner->limits.maximumCells)throw DataError("E_CELL_LIMIT","managed cell limit exceeded");
  if(owner->nextIdentity>uint64_t(std::numeric_limits<int64_t>::max()))throw DataError("E_CELL_LIMIT","managed cell identities exhausted");
  auto additions=owner->prepare(initial,1,1);const auto begin=owner->nodes.size();
  try{
    for(const auto &node:additions)owner->append(node);
    auto created=nexrt::makeValueOwner<CellData>(owner,int64_t(owner->nextIdentity),std::move(initial));owner->append(created);
    ++owner->cells;++owner->nextIdentity;return Value(std::move(created));
  }catch(...){owner->rollback(begin);throw;}
}
Value CellHeap::read(const Value &value)const{
  auto owner=state;std::lock_guard lock(owner->mutex);CellHeapState::Operation operation(*owner);return owner->cell(value).values[0];
}
void CellHeap::write(const Value &value,Value next){
  auto owner=state;std::lock_guard lock(owner->mutex);CellHeapState::Operation operation(*owner);auto receiver=value;auto &target=owner->cell(receiver);
  auto additions=owner->prepare(next,0);const auto begin=owner->nodes.size();
  try{for(const auto &node:additions)owner->append(node);}catch(...){owner->rollback(begin);throw;}
  target.values[0]=std::move(next);
}
Value CellHeap::byteStorage(int64_t operation,const Value &value,int64_t argument,int64_t byte){
  constexpr size_t singleLimit=16*1024*1024,totalLimit=64*1024*1024;
  auto owner=state;
  std::lock_guard lock(owner->mutex);
  CellHeapState::Operation access(*owner);
  auto &cell=owner->cell(value);
  if(operation==0){
    if(argument<0||uint64_t(argument)>singleLimit)return failure("E_BUFFER_LIMIT","buffer length exceeds 16 MiB");
    const auto length=static_cast<size_t>(argument);
    if(length>totalLimit-owner->bufferBytes)owner->collect();
    if(length>totalLimit-owner->bufferBytes)return failure("E_BUFFER_LIMIT","execution context has 64 MiB of live mutable buffers");
    if(cell.byteStorage||cell.store)return failure("E_INTERNAL","buffer cell is already initialized");
    cell.byteStorage=std::make_unique<std::vector<uint8_t>>(length);
    owner->bufferBytes+=length;
    return success(Value(1,true));
  }
  if(!cell.byteStorage)return failure("E_BUFFER_CLOSED","mutable buffer is closed");
  auto &storage=*cell.byteStorage;
  if(operation==3){
    auto detached=std::move(cell.byteStorage);
    owner->bufferBytes-=detached->size();
    return success(Value(bytes(ByteBuffer::take(std::move(*detached)))));
  }
  if(operation==4){
    owner->retireBuffer(cell);
    return success(Value(1,true));
  }
  if(argument<0||uint64_t(argument)>=storage.size())return failure("E_BOUNDS","buffer index is outside its bounds");
  const auto index=static_cast<size_t>(argument);
  if(operation==1)return success(Value(storage[index]));
  if(byte<0||byte>255)return failure("E_RANGE","byte value must be between 0 and 255");
  storage[index]=static_cast<uint8_t>(byte);
  return success(Value(1,true));
}
// Slot zero is the cell's typed identity payload. The other slots are
// visible to the existing graph collector, including cycles back to this cell.
// No payload is retained by a side table outside ownership accounting.
Value CellHeap::collection(int64_t op,const Value &handle,int64_t key,Value input){
  auto owner=state;
  std::lock_guard lock(owner->mutex);
  CellHeapState::Operation access(*owner);
  auto &cell=owner->cell(handle);
  const bool table=op>=9;
  if(!cell.collection)cell.collection=std::make_unique<CollectionState>(table);
  auto &state=*cell.collection;
  if(state.table!=table)return failure("E_STORAGE_TYPE","wrong collection kind");
  auto &slots=cell.values;
  auto &n=state.count;
  auto flag=[](bool b){return success(Value(b,true));};
  auto at=[&](size_t i)->Value& {return slots[1+(state.head+i)%(slots.size()-1)];};
  auto found=table?state.index.find(key):state.index.end();
  const bool insert=op==1||op==2||(op==10&&found==state.index.end());
  if(op==0)return success(Value(int64_t(n)));
  if((op==5||op==6)&&(key<0||uint64_t(key)>=n))return failure("E_BOUNDS","sequence index is outside its bounds");
  if(op==5)return success(at(size_t(key)));
  if(op==3||op==4){
    if(!n)return failure("E_EMPTY","sequence is empty");
    auto &item=at(op==3?0:n-1);
    auto result=success(item);
    item=Value();
    if(op==3)state.head=(state.head+1)%(slots.size()-1);
    --n;
    return result;
  }
  if(op==7||op==12){
    auto out=Data::make(Data::List);
    out->values.reserve(n);
    for(size_t i=0;i<n;++i)out->values.push_back(at(i));
    return success(Value(std::move(out)));
  }
  if(op==8){
    std::vector<Value> empty{slots.front()};
    owner->edges-=slots.size()-1;
    slots.swap(empty);
    n=state.head=0;
    return flag(true);
  }
  if(op==9){
    if(found==state.index.end())return failure("E_NOT_FOUND","missing hash bucket");
    return success(at(found->second));
  }
  if(op==11){
    if(found==state.index.end())return flag(false);
    const size_t pos=found->second;
    if(pos!=n-1){
      at(pos)=std::move(at(n-1));
      state.keys[pos]=state.keys.back();
      state.index.at(state.keys[pos])=pos;
    }
    at(n-1)=Value();state.keys.pop_back();state.index.erase(found);--n;
    return flag(true);
  }
  if(!insert&&op!=6&&op!=10)throw DataError("E_INTERNAL","unknown collection operation");
  const auto cap=slots.size()-1;
  const size_t extra=insert&&n==cap?std::max<size_t>(1,cap):0;
  auto additions=owner->prepare(input,extra);
  owner->available();
  const auto begin=owner->nodes.size();
  try{
    for(const auto &node:additions)owner->append(node);
    if(extra){
      if(state.head)std::rotate(slots.begin()+1,slots.begin()+1+state.head,slots.end());
      state.head=0;
      slots.resize(1+cap+extra);
      owner->edges+=extra;
    }
    if(!insert)at(op==6?size_t(key):found->second)=std::move(input);
    else{
      if(table){
        state.keys.push_back(key);
        try{state.index.emplace(key,n);}catch(...){state.keys.pop_back();throw;}
      }
      if(op==2)state.head=(state.head+slots.size()-2)%(slots.size()-1);
      at(op==2?0:n)=std::move(input);++n;
    }
  }catch(...){owner->rollback(begin);throw;}
  return flag(true);
}
Value CellHeap::storageOperation(int64_t operation,const Value &value,int64_t a,int64_t b,int64_t c,int64_t d,
                                 bool directScalar){
  auto owner=state;
  std::lock_guard lock(owner->mutex);
  CellHeapState::Operation access(*owner);
  auto &cell=owner->cell(value);
  const auto op=storage::Op(operation);
  auto collect=[&]{owner->collect();owner->available();};
  try{
    if(op==storage::Op::open){
      if(cell.byteStorage||cell.store||a<0||a>int64_t(storage::Kind::Ring))
        return failure("E_STORAGE_TYPE","wrong storage kind");
      if(b<0)storage::Store::limit();
      auto store=std::make_unique<storage::Store>(storage::Kind(a));
      store->reserve(size_t(b),owner->bufferBytes,collect,true);
      cell.store=std::move(store);
      if(directScalar)return Value(1,true);
      return success(Value(1,true));
    }
    if(!cell.store)return failure("E_BUFFER_CLOSED","storage is closed");
    if(op==storage::Op::close){
      owner->retireBuffer(cell);return success(Value(1,true));
    }
    auto result=cell.store->apply(op,a,b,c,d,owner->bufferBytes,collect);
    if(op==storage::Op::freeze)owner->retireBuffer(cell);
    // Only the immediate-unwrap bridge requests an unboxed scalar. Errors
    // keep the original result so unwrap can report its exact code and text.
    if(directScalar)return result;
    return success(std::move(result));
  }catch(const DataError &error){return failure(error.code,error.message);}
}
CellCollection CellHeap::collect(){
  auto owner=state;std::lock_guard lock(owner->mutex);CellHeapState::Operation operation(*owner);
  auto result=owner->collect();owner->available();return result;
}
CellHeapStats CellHeap::stats()const{
  auto owner=state;std::lock_guard lock(owner->mutex);
  if(owner->busy)throw DataError("E_CELL_REENTRY","managed heap statistics are unavailable during cleanup or collection");
  return {owner->cells,owner->nodes.size()+owner->rowNodes,owner->edges+owner->rowEdges,owner->collections};
}
void CellHeap::close()noexcept{
  auto owner=state;std::lock_guard lock(owner->mutex);if(owner->closed)return;owner->closed=true;
  if(!owner->busy)owner->retire();
}
}
