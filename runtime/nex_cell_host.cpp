#include "nex_cell_host.h"
#include "nex_cells.h"
#include "nex_storage_ops.h"
#include <algorithm>
#include <bit>
#include <limits>

namespace {
using namespace nexrt;
void *create(void *argument){return new CellHeap(argument?*static_cast<CellHeapLimits*>(argument):CellHeapLimits{});}
void destroy(void *value)noexcept{delete static_cast<CellHeap*>(value);}
Value checked(Value value,SourceLocation location){pollHostOperation(location);return value;}
CellHeap &heap(SourceLocation location){pollHostOperation(location);return *static_cast<CellHeap*>(managedReferenceContext(create,nullptr,destroy));}
void configure(int64_t cells,int64_t nodes,int64_t edges,SourceLocation location){
  pollHostOperation(location);
  for(auto value:{cells,nodes,edges})if(value<=0||uint64_t(value)>uint64_t(std::numeric_limits<size_t>::max()))throw DataError("E_CELL_LIMIT","native managed heap limits must be positive and representable");
  CellHeapLimits limits{size_t(cells),size_t(nodes),size_t(edges)};
  (void)managedReferenceContext(create,&limits,destroy,true);
  pollHostOperation(location);
}
Value scalar(int64_t value,int64_t tag){
  auto result=Value::taggedScalar(value,tag);
  if(result.tag==Value::Boolean&&(value<0||value>1))throw DataError("E_CELL_TYPE","cell boolean scalar must be zero or one");
  return result;
}
Value read(Handle *cell,SourceLocation location){return checked(heap(location).read(readHandle(cell)),location);}
int64_t readScalar(Handle *cell,int64_t tag,SourceLocation location){
  auto result=read(cell,location);auto expected=tag==0?Value::Integer:tag==1?Value::Boolean:tag==2?Value::Floating:Value::Object;
  if(expected==Value::Object||result.tag!=expected)throw DataError("E_CELL_TYPE","cell payload scalar kind differs from its checked type");return result.scalar;
}
Handle *readHeap(Handle *cell,SourceLocation location){auto result=read(cell,location);if(result.tag!=Value::Object)throw DataError("E_CELL_TYPE","cell payload is not a checked heap value");return makeHandle(result);}
}
#ifdef NEX_ASYNC_TASKS
namespace nexrt {
void configureManagedCellHeap(CellHeapLimits limits){
  hostOperation({},[&]{pollHostOperation(0);(void)managedReferenceContext(create,&limits,destroy,true);pollHostOperation(0);});
}
CellHeapStats managedCellHeapStats(){return hostOperation({},[]{return heap({}).stats();});}
CellCollection collectManagedCells(){return hostOperation({},[]{return heap({}).collect();});}
TaskOwnerExecution managedTaskOwnerExecution(){
  return {[](const Value &value,void *context){(void)static_cast<CellHeap*>(context)->read(value);},
    [](void *context){(void)static_cast<CellHeap*>(context)->collect();},&heap({})};
}
}
#endif
extern "C" {
// Bounded local tables use [live count, bucket states, key/payload rows].
// The compiler caps total insertions at 3/4 capacity, so a probe through
// tombstones always terminates. Only occupied rows have initialized words.
void nex_small_table_init_at(int64_t *base,int64_t capacity,const nexrt::NativeSite *){
  std::fill_n(base,1+size_t(capacity)/8,0);
}
int64_t nex_small_table_op_at(int64_t *base,int64_t capacity,int64_t width,int64_t operation,
                             int64_t key,int64_t *payload,int64_t strict,int64_t line,
                             const nexrt::NativeSite *site){
  using Op=nexrt::storage::LocalOp;
  const auto op=Op(operation);
  if(op==Op::length)return base[0];
  nexrt::storage::Cursor view;
  view.capacity=size_t(capacity);
  view.shift=64-std::countr_zero(view.capacity);
  view.marks=reinterpret_cast<uint8_t*>(base+1);
  view.words=base+1+capacity/8;
  const size_t at=view.probe(key,size_t(width)+1);
  const bool found=view.marks[at]==1;
  auto row=view.words+at*(width+1);
  if(op==Op::insert){
    if(!found){++base[0];view.marks[at]=1;row[0]=key;}
    std::copy_n(payload,width,row+1);
    return !found;
  }
  if(!found && strict)return nexrt::hostOperation({line,site},[&]()->int64_t{
    throw nexrt::DataError("E_RESULT",strict==2?"E_NOT_FOUND: missing integer key":"E_NOT_FOUND: hash map key not found");
  });
  if(found && op==Op::erase){--base[0];view.marks[at]=2;}
  if(found && op==Op::get)std::copy_n(row+1,width,payload);
  return found;
}
// The non-escaping handle needs only its backing cell. A table also
// retains its count cell to preserve cell identities and heap limits.
nexrt::Handle *nex_local_init_at(int64_t table,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostValue(location,[&]{
    auto &context=heap(location);
    auto root=context.create(nexrt::Value(nexrt::Data::make(nexrt::Data::List)));
    if(!table)return root;
    auto pair=nexrt::Data::make(nexrt::Data::Record);
    pair->values.reserve(2);
    pair->values.push_back(std::move(root));
    pair->values.push_back(context.create(nexrt::Value(int64_t(0))));
    return nexrt::Value(std::move(pair));
  });
}
nexrt::storage::Cursor *nex_local_rows_at(nexrt::Handle *container,int64_t width,int64_t kind,
                                    int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostOperation(location,[&]{
    auto value=readHandle(container);
    return heap(location).localRows(kind?value.object->values.at(0):value,width,kind!=0,kind==2);
  });
}
int64_t nex_local_op_at(nexrt::storage::Cursor *rows,int64_t op,int64_t key,int64_t *words,
                        int64_t strict,int64_t line,const nexrt::NativeSite *site){
  return nexrt::hostOperation({line,site},[&]{return nexrt::localOperation(rows,op,key,words,strict!=0);});
}
nexrt::Handle *nex_collection_op_at(int64_t op,nexrt::Handle *cell,int64_t key,nexrt::Handle *object,int64_t bits,int64_t tag,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostValue(location,[&]{
    auto input=object?readHandle(object):scalar(bits,tag);
    return checked(heap(location).collection(op,readHandle(cell),key,std::move(input)),location);
  });
}
// A pinned SDK constructor consumed immediately by unwrap. Keep the actual
// backing cell and one-field record for ordinary calls on the private owner.
nexrt::Handle *nex_storage_init_at(int64_t kind,int64_t capacity,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostValue(location,[&]{
    auto &context=heap(location);
    auto cell=context.create(nexrt::Value(int64_t(0)));
    auto opened=context.storageOperation(int64_t(nexrt::storage::Op::open),cell,kind,capacity,0,0,true);
    if(opened.object)(void)nexrt::unwrap(opened);
    auto wrapper=nexrt::Data::make(nexrt::Data::Record);
    wrapper->values.push_back(std::move(cell));
    return nexrt::Value(std::move(wrapper));
  });
}
nexrt::storage::Cursor *nex_storage_view_at(nexrt::Handle *container,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostOperation(location,[&]{
    auto root=readHandle(container);
    return heap(location).borrowStorage(root.object->values.at(0));
  });
}
int64_t nex_storage_fast_at(int64_t operation,nexrt::storage::Cursor *view,int64_t a,int64_t b,
                            int64_t c,int64_t d,int64_t line,const nexrt::NativeSite *site){
  return nexrt::hostOperation({line,site},[&]{return nexrt::storageScalar(view,operation,a,b,c,d);});
}
int64_t nex_storage_scalar_at(int64_t operation,nexrt::Handle *container,int64_t a,int64_t b,
                              int64_t c,int64_t d,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostOperation(location,[&]{
    auto root=readHandle(container);
    auto result=checked(heap(location).storageOperation(operation,root.object->values.at(0),a,b,c,d,true),location);
    return result.object?nexrt::unwrap(result).scalar:result.scalar;
  });
}
nexrt::Handle *nex_storage_at(int64_t operation,nexrt::Handle *cell,int64_t a,int64_t b,int64_t c,int64_t d,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostValue(location,[&]{
    return checked(heap(location).storageOperation(operation,readHandle(cell),a,b,c,d),location);
  });
}
nexrt::Handle *nex_buffer_at(int64_t operation,nexrt::Handle *cell,int64_t operand,int64_t byte,int64_t line,const nexrt::NativeSite *site){
  const nexrt::SourceLocation location{line,site};
  return nexrt::hostValue(location,[&]{
    return checked(heap(location).byteStorage(operation,readHandle(cell),operand,byte),location);
  });
}
nexrt::Handle *nex_buffer(int64_t operation,nexrt::Handle *cell,int64_t operand,int64_t byte,int64_t line){
  return nex_buffer_at(operation,cell,operand,byte,line,nullptr);
}
void nex_cell_request_enter(int64_t line){nexrt::hostOperation({line},[&]{if(!nexrt::inRequestScope())throw nexrt::DataError("E_CELL_CONTEXT","request entry requires a live RequestScope");nex_poll(line);});}
void nex_cell_request_enter_at(int64_t line,const nexrt::NativeSite *site){nexrt::hostOperation({line,site},[&]{if(!nexrt::inRequestScope())throw nexrt::DataError("E_CELL_CONTEXT","request entry requires a live RequestScope");nex_poll(line);});}
void nex_cell_context_limits(int64_t cells,int64_t nodes,int64_t edges,int64_t line){nexrt::hostOperation({line},[&]{configure(cells,nodes,edges,{line});});}
void nex_cell_context_limits_at(int64_t cells,int64_t nodes,int64_t edges,int64_t line,const nexrt::NativeSite *site){nexrt::hostOperation({line,site},[&]{configure(cells,nodes,edges,{line,site});});}
nexrt::Handle *nex_cell_new_i64(int64_t value,int64_t tag,int64_t line){return nexrt::hostValue({line},[&]{return checked(heap({line}).create(scalar(value,tag)),{line});});}
nexrt::Handle *nex_cell_new_i64_at(int64_t value,int64_t tag,int64_t line,const nexrt::NativeSite *site){return nexrt::hostValue({line,site},[&]{return checked(heap({line,site}).create(scalar(value,tag)),{line,site});});}
nexrt::Handle *nex_cell_new_heap(nexrt::Handle *value,int64_t line){return nexrt::hostValue({line},[&]{return checked(heap({line}).create(nexrt::readHandle(value)),{line});});}
nexrt::Handle *nex_cell_new_heap_at(nexrt::Handle *value,int64_t line,const nexrt::NativeSite *site){return nexrt::hostValue({line,site},[&]{return checked(heap({line,site}).create(nexrt::readHandle(value)),{line,site});});}
int64_t nex_cell_read_i64(nexrt::Handle *cell,int64_t tag,int64_t line){return nexrt::hostOperation({line},[&]{return readScalar(cell,tag,{line});});}
int64_t nex_cell_read_i64_at(nexrt::Handle *cell,int64_t tag,int64_t line,const nexrt::NativeSite *site){return nexrt::hostOperation({line,site},[&]{return readScalar(cell,tag,{line,site});});}
nexrt::Handle *nex_cell_read_heap(nexrt::Handle *cell,int64_t line){return nexrt::hostOperation({line},[&]{return readHeap(cell,{line});});}
nexrt::Handle *nex_cell_read_heap_at(nexrt::Handle *cell,int64_t line,const nexrt::NativeSite *site){return nexrt::hostOperation({line,site},[&]{return readHeap(cell,{line,site});});}
void nex_cell_write_i64(nexrt::Handle *cell,int64_t value,int64_t tag,int64_t line){nexrt::hostOperation({line},[&]{heap({line}).write(nexrt::readHandle(cell),scalar(value,tag));nexrt::pollHostOperation(line);});}
void nex_cell_write_i64_at(nexrt::Handle *cell,int64_t value,int64_t tag,int64_t line,const nexrt::NativeSite *site){nexrt::hostOperation({line,site},[&]{heap({line,site}).write(nexrt::readHandle(cell),scalar(value,tag));nexrt::pollHostOperation(line);});}
void nex_cell_write_heap(nexrt::Handle *cell,nexrt::Handle *value,int64_t line){nexrt::hostOperation({line},[&]{heap({line}).write(nexrt::readHandle(cell),nexrt::readHandle(value));nexrt::pollHostOperation(line);});}
void nex_cell_write_heap_at(nexrt::Handle *cell,nexrt::Handle *value,int64_t line,const nexrt::NativeSite *site){nexrt::hostOperation({line,site},[&]{heap({line,site}).write(nexrt::readHandle(cell),nexrt::readHandle(value));nexrt::pollHostOperation(line);});}
void nex_cell_collect(int64_t line){nexrt::hostOperation({line},[&]{heap({line}).collect();nexrt::pollHostOperation(line);});}
void nex_cell_collect_at(int64_t line,const nexrt::NativeSite *site){nexrt::hostOperation({line,site},[&]{heap({line,site}).collect();nexrt::pollHostOperation(line);});}
}
