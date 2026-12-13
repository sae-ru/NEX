#pragma once
#include "nex/language.h"
#include "nex_storage_ops.h"
#include <algorithm>
#include <bit>
#include <map>
#include <set>

namespace nex::local_collections {
using Op=nexrt::storage::LocalOp;

struct Layout {
  Type item;
  bool table=false,keyRecord=false;
  int64_t width=0;
};
struct Access {
  std::string name;
  Layout layout;
  Op op;
  E key,input;
  bool strict=false,read=false;
};
struct Plan {
  std::map<const Stmt*,Layout> roots;
  std::map<const Stmt*,nexrt::storage::Kind> privateStores;
  std::map<const Expr*,Access> operations;
  std::map<const Expr*,std::pair<std::string,Op>> storageUses;
  std::set<const Stmt*> unboxed;
};

inline bool scalar(const Type &t){
  return t.kind==Type::I64 || t.kind==Type::F64 || t.kind==Type::Bool;
}
inline unsigned fields(const Program &p,const Type &type){
  if(type.kind!=Type::Record || !p.hasStructure(type.name))return 0;
  const auto &s=p.structure(type.name);
  if(s.enumeration || s.opaqueResource || s.fields.empty() || s.fields.size()>16)return 0;
  for(const auto &field:s.fields)if(!scalar(field.type))return 0;
  return unsigned(s.fields.size());
}

// Specialize only a pure identity key and exact equality on that same key.
// A changed function body must also invalidate the consumer object.
inline bool identityKey(const Program &p,const E &callback,bool equality){
  if(callback->kind!=Expr::FunctionRef && callback->kind!=Expr::Lambda)return false;
  const auto &f=p.function(callback->text);
  if(f.foreign || f.sourceRequires || f.sourceEnsures || !f.captures.empty() ||
     !f.effects.empty() || f.params.size()!=(equality?2:1) ||
     f.body.size()!=1 || f.body[0]->kind!=Stmt::Return || !f.body[0]->expr)return false;
  auto projection=[&](E e,size_t i){
    if(!equality && e->kind==Expr::Call && e->text=="$cast_i64")e=e->args[0];
    if(e->type.kind!=Type::I64)return false;
    if(e->kind==Expr::Field && e->number==0 && fields(p,e->args[0]->type)==1)
      e=e->args[0];
    return e->kind==Expr::Name && e->text==f.params[i].name;
  };
  auto e=f.body[0]->expr;
  return equality ? e->kind==Expr::Binary && e->text=="==" &&
                    projection(e->args[0],0) && projection(e->args[1],1)
                  : projection(e,0);
}
inline std::string operation(const Program &p,const E &e){
  constexpr std::string_view prefix="std::mutable::";
  if(!e || e->kind!=Expr::Call || !e->text.starts_with(prefix))return {};
  auto end=e->text.find('<');
  if(end==std::string::npos || p.hasStructure(e->text) || p.function(e->text).unit!="@std/mutable.nex")return {};
  return e->text.substr(prefix.size(),end-prefix.size());
}
// Prove lifetime from the checked source. In particular, a close, freeze,
// alias, field access, return or escape through a call rules out borrowing.
inline bool storageCall(const Program &p,const E &call){
  return call && call->kind==Expr::Call && call->text.starts_with("std::storage::") &&
         !p.hasStructure(call->text) && p.function(call->text).unit=="@std/storage.nex";
}
inline Plan analyze(const Program &p,const Function &f,bool mutableSDK,bool storageSDK){
  Plan result;
  if(f.foreign||f.closure||f.sourceRequires||f.sourceEnsures||
     !f.effects.contains("state"))return result;
  struct Use {E value,owner,outer;};
  std::map<std::string,std::vector<Use>> references;
  std::map<std::string,unsigned> declarations;
  std::vector<S> locals;
  for(const auto &param:f.params)++declarations[param.name];
  // No speculative substitution through pattern binders, handlers or captures.
  auto visit=[&](auto &&self,const E &e,const E &owner,const E &outer)->bool{
    if(!e)return true;
    if(e->kind==Expr::Match || !e->arms.empty() ||
       (e->kind==Expr::Lambda && (e->text.empty() || !p.function(e->text).captures.empty())))return false;
    if(e->kind==Expr::Name)references[e->text].push_back({e,owner,outer});
    for(auto &arg:e->args)if(!self(self,arg,e,owner))return false;
    return true;
  };
  auto walk=[&](auto &&self,const std::vector<S> &body)->bool{
    for(auto &s:body){
      if(s->kind==Stmt::Var || s->kind==Stmt::Let){
        ++declarations[s->name];
        if(s->kind==Stmt::Let)locals.push_back(s);
      }else if(s->kind!=Stmt::Assign && s->kind!=Stmt::Return &&
               s->kind!=Stmt::Expression && s->kind!=Stmt::If && s->kind!=Stmt::While)return false;
      if(!visit(visit,s->expr,{},{}) || !self(self,s->body) || !self(self,s->alternative))return false;
    }
    return true;
  };
  if(!walk(walk,f.body))return result;
  static const std::map<std::string,Op> vectorOps={
    {"length",Op::length},{"clear",Op::clear},{"push_front",Op::pushFront},
    {"push_back",Op::pushBack},{"pop_front",Op::popFront},{"pop_back",Op::popBack},
    {"at",Op::at},{"put",Op::put}};
  static const std::map<std::string,Op> mapOps={
    {"map_length",Op::length},{"map_put",Op::insert},{"map_get",Op::get},
    {"map_has",Op::has},{"map_remove",Op::erase}};
  std::set<const Expr*> inputs;
  for(const auto &s:locals){
    if(declarations[s->name]!=1 || references[s->name].empty())continue;
    if(storageSDK && s->expr->kind==Expr::Call && s->expr->text=="unwrap" &&
       storageCall(p,s->expr->args[0])){
      using Kind=nexrt::storage::Kind;
      static const std::map<std::string,Kind> constructors={
        {"std::storage::deque",Kind::Ring},{"std::storage::int_map",Kind::Map},
        {"std::storage::vector_f32",Kind::F32},{"std::storage::vector_i32",Kind::I32},
        {"std::storage::vector_i8",Kind::I8},{"std::storage::vector_u8",Kind::U8},
        {"std::storage::rows4_f32",Kind::Row4},{"std::storage::arena",Kind::Arena}};
      const auto &refs=references.at(s->name);
      auto constructor=constructors.find(s->expr->args[0]->text);
      if(constructor!=constructors.end() && s->expr->args[0]->args.size()==1 &&
         std::all_of(refs.begin(),refs.end(),[&](const Use &use){
           const auto &call=use.owner;
           if(!storageCall(p,call) || call->args.empty() || call->args[0]!=use.value)return false;
           const auto &body=p.function(call->text).body;
           if(body.size()!=1 || body[0]->kind!=Stmt::Return)return false;
           auto op=body[0]->expr;
           return op && op->kind==Expr::Call && op->text.starts_with("$storage_") &&
                  op->text!="$storage_close" && op->text!="$storage_freeze" &&
                  op->text!="$storage_open";
         })){
        result.privateStores.emplace(s.get(),constructor->second);
        for(const auto &use:refs){
          Op op=Op::clear; // An unsupported store operation cannot use stack storage.
          if(use.outer && use.outer->kind==Expr::Call && use.outer->text=="unwrap"){
            if(use.owner->text=="std::storage::push_back")op=Op::pushBack;
            if(use.owner->text=="std::storage::pop_front")op=Op::popFront;
            if(use.owner->text=="std::storage::map_set")op=Op::insert;
            if(use.owner->text=="std::storage::map_get")op=Op::get;
            if(use.owner->text=="std::storage::map_has")op=Op::has;
            if(use.owner->text=="std::storage::map_erase")op=Op::erase;
            if(use.owner->text=="std::storage::map_length")op=Op::length;
          }
          result.storageUses.emplace(use.owner.get(),std::pair{s->name,op});
        }
      }
    }
    if(!mutableSDK)continue;
    auto id=operation(p,s->expr);
    if(id!="vector" && id!="table")continue;
    const auto &types=p.structure(s->type.name).typeArguments;
    Layout layout;
    layout.table=id=="table";
    if(types.size()!=(layout.table?2:1))continue;
    if(layout.table){
      if(!identityKey(p,s->expr->args[0],false) || !identityKey(p,s->expr->args[1],true))continue;
      layout.keyRecord=types.front().kind==Type::Record;
    }
    layout.item=types.back();
    layout.width=scalar(layout.item)?-1:int64_t(fields(p,layout.item));
    if(!layout.width)continue;
    const auto &allowed=layout.table?mapOps:vectorOps;
    std::map<const Expr*,Access> ops;
    for(const auto &[value,owner,outer]:references.at(s->name)){
      auto pos=allowed.find(operation(p,owner));
      if(pos==allowed.end() || owner->args.empty() || owner->args.front()!=value)break;
      auto op=pos->second;
      bool read=op==Op::get || op==Op::at || op==Op::popFront || op==Op::popBack;
      auto expression=owner;
      bool strict=false;
      if(read || op==Op::put){
        if(!outer || outer->kind!=Expr::Call ||
           (outer->text!="unwrap" && outer->text!="is_ok"))break;
        strict=outer->text=="unwrap";
        expression=outer;
      }
      E key,input;
      if(op==Op::insert||op==Op::get||op==Op::erase||op==Op::has||op==Op::at||op==Op::put)
        key=owner->args[1];
      if(op==Op::insert||op==Op::put||op==Op::pushFront||op==Op::pushBack)
        input=owner->args.back();
      ops.emplace(expression.get(),Access{s->name,layout,op,key,input,strict,read});
    }
    if(ops.size()!=references.at(s->name).size())continue;
    result.roots.emplace(s.get(),layout);
    for(const auto &[expression,use]:ops){
      if(use.key)inputs.insert(use.key.get());
      if(use.input)inputs.insert(use.input.get());
      result.operations.emplace(expression,use);
    }
  }
  if(result.roots.empty())return result;
  // A local record may stay in words only if all observations are scalar
  // projections or copies into another proven private collection.
  for(const auto &s:locals){
    if(declarations[s->name]!=1 || !fields(p,s->type) || references[s->name].empty() ||
       s->expr->kind!=Expr::Call || (s->expr->text!=s->type.name &&
       !result.operations.contains(s->expr.get())))continue;
    auto safe=[&](const Use &use){
      return inputs.contains(use.value.get()) ||
        (use.owner && use.owner->kind==Expr::Field && scalar(use.owner->type));
    };
    const auto &uses=references.at(s->name);
    if(std::all_of(uses.begin(),uses.end(),safe))result.unboxed.insert(s.get());
  }
  return result;
}

// For a standalone entry and closed helpers, prove peak occupancy for queues and an
// upper bound on insertions for private tables. No branch is speculative.
// A failed proof leaves the full cell-backed implementation intact.
struct CollectionBound {
  int64_t width=1,live=0,peak=0,low=0,drains=0;
  bool table=false;
  std::map<int64_t,int64_t> byArgument;
  int64_t words()const{return table?1+peak/8+peak*(width+1):peak*width;}
};
using CapacityPlan=std::map<std::string,CollectionBound>;

class Bounds {
  const Program &p;
  const Plan &plan;
  CapacityPlan queues,tables;
  std::map<std::string,int64_t> exact;
  std::set<std::string> declared;
  std::set<const Expr*> owners;
  std::map<const Expr*,std::pair<std::string,Op>> uses;
  // Even if every insert creates a 16-field record with a record key,
  // 400k writes fit the standalone heap (4M nodes and 16M edges). Allow
  // at most two private packed stores, each limited to 16 MiB.
  int64_t remaining=400000;
  std::string parameter;
  int64_t argument=0;
  int64_t literal(const E &e)const{
    if(e->kind==Expr::Integer)return e->number;
    return argument && e->kind==Expr::Name && e->text==parameter?argument:-1;
  }
  bool expression(const E &e,int64_t trips){
    if(!e)return true;
    if((e->kind==Expr::Invoke && (e->args.empty() || e->args.front()->type.kind!=Type::Function ||
       !e->args.front()->type.effects.empty())) || e->kind==Expr::Match || e->kind==Expr::Propagate ||
       (e->kind==Expr::Binary && (e->text=="&&" || e->text=="||")) ||
       ((e->kind==Expr::FunctionRef || e->kind==Expr::Lambda) && !e->type.effects.empty()))return false;
    for(const auto &a:e->args)if(!expression(a,trips))return false;
    if(e->kind!=Expr::Call || owners.contains(e.get()))return true;
    if(auto it=uses.find(e.get());it!=uses.end()){
      const auto &[name,op]=it->second;
      if(op==Op::insert){
        if(tables.contains(name))tables.at(name).peak+=trips;
        if(trips>remaining)return false;
        remaining-=trips;
      }
      if(auto q=queues.find(name);q!=queues.end()){
        auto &v=q->second;
        if(op==Op::pushBack)++v.live;
        else if(op==Op::popFront)--v.live;
        else if(op!=Op::length)return false;
        if(v.live<0)return false;
        v.peak=std::max(v.peak,v.live);
        v.low=std::min(v.low,v.live);
      }
      return true;
    }
    if(e->text=="cell_new" || e->text=="cell_write"){
      if(e->args.back()->type.heap() || trips>remaining)return false;
      remaining-=trips;
      return true;
    }
    if(e->text=="cell_read" || e->text=="list" || e->text=="len" ||
       e->text=="print" || e->text=="assert" || e->text=="unwrap" ||
       e->text=="as_i64" || e->text.starts_with("$cast_") || p.hasStructure(e->text))return true;
    for(const auto &fn:p.functions)if(fn.name==e->text)
      return !fn.effects.contains("state") && !fn.foreign;
    return false;
  }
  static bool changes(const std::vector<S> &body,const std::string &name){
    for(const auto &s:body)if((s->kind==Stmt::Assign && s->name==name) ||
       changes(s->body,name) || changes(s->alternative,name))return true;
    return false;
  }
  bool loop(const S &s,int64_t trips){
    auto condition=s->expr;
    if(condition->kind!=Expr::Binary || s->body.empty())return false;
    auto index=condition->args[0],bound=condition->args[1];
    auto limit=literal(bound);
    if(limit<0 || limit>400000)return false;
    int64_t n;
    std::string counter,drain;
    if(auto access=uses.find(index.get());access!=uses.end()){
      if(access->second.second!=Op::length || condition->text!=">" || limit!=0 ||
         !queues.contains(access->second.first))return false;
      drain=access->second.first;
      n=queues.at(drain).live;
    }else{
      const bool up=condition->text=="<";
      if((!up && condition->text!=">") || index->kind!=Expr::Name ||
         !exact.contains(index->text) || index->type!=Type(Type::I64))return false;
      counter=index->text;
      S step;
      for(const auto &a:s->body)if(a->kind==Stmt::Assign && a->name==counter){
        if(step)return false;
        step=a;
      }
      if(!step)return false;
      auto rhs=step->expr;
      if(rhs->kind!=Expr::Binary ||
         rhs->text!=(up?"+":"-") || rhs->args[0]->kind!=Expr::Name ||
         rhs->args[0]->text!=counter || rhs->args[1]->kind!=Expr::Integer ||
         rhs->args[1]->number!=1)return false;
      for(auto &a:s->body)if(changes(a->body,counter))return false;
      n=up?limit-exact.at(counter):exact.at(counter)-limit;
    }
    if(n<=0 || n>400000/trips)return false;
    if(!drain.empty())++queues.at(drain).drains;
    auto before=queues;
    for(auto &[_,v]:queues)v.peak=v.low=v.live;
    auto outer=std::move(exact);
    exact.clear();
    if(!block(s->body,trips*n))return false;
    // A nested loop may only use a counter initialized inside its parent.
    exact=std::move(outer);
    std::erase_if(exact,[&](const auto &v){return changes(s->body,v.first);});
    if(!counter.empty())exact[counter]=limit;
    for(const auto &[name,old]:before){
      auto &v=queues.at(name);
      auto delta=v.live-old.live;
      if(drain==name && delta!=-1)return false;
      // A nested drain must start with the same length on every pass.
      if(v.drains!=old.drains && delta!=0)return false;
      auto shift=(n-1)*delta;
      v.peak=std::max(old.peak,v.peak+std::max<int64_t>(0,shift));
      v.low=std::min(old.low,v.low+std::min<int64_t>(0,shift));
      v.live+=shift;
      if(v.low<0 || v.peak>8192)return false;
    }
    return true;
  }
  bool block(const std::vector<S> &body,int64_t trips,bool top=false){
    for(const auto &s:body){
      if(s->kind==Stmt::While){if(!loop(s,trips))return false;continue;}
      if(s->kind==Stmt::Let || s->kind==Stmt::Var){
        if(!declared.insert(s->name).second)return false;
      }else if(s->kind==Stmt::Return){
        if(!top || s!=body.back())return false;
      }else if(s->kind!=Stmt::Assign && s->kind!=Stmt::Expression)return false;
      if(!expression(s->expr,trips))return false;
      if(s->kind==Stmt::Var || s->kind==Stmt::Assign){
        exact.erase(s->name);
        if(s->name==parameter)return false;
        auto value=literal(s->expr);
        if(value>=0 && value<=400000)exact[s->name]=value;
      }
    }
    return true;
  }
public:
  Bounds(const Program &p,const Plan &plan):p(p),plan(plan){}
  bool complete=false;
  int64_t writes()const{return 400000-remaining;}
  CapacityPlan prove(const Function &f,int64_t n=0){
    if(plan.privateStores.size()>2 || plan.roots.size()>32)return {};
    if(n){
      if(f.params.size()!=1)return {};
      parameter=f.params[0].name;argument=n;
      declared.insert(parameter);
    }else if(!f.params.empty())return {};
    for(auto &s:f.body){
      if(auto root=plan.roots.find(s.get());root!=plan.roots.end()){
        owners.insert(s->expr.get());
        auto &v=(root->second.table?tables:queues)[s->name];
        v.width=std::max<int64_t>(1,root->second.width);
        v.table=root->second.table;
      }
      if(auto st=plan.privateStores.find(s.get());st!=plan.privateStores.end()){
        auto ctor=s->expr->args[0],capacity=ctor->args[0];
        if(capacity->kind!=Expr::Integer || capacity->number<0 || capacity->number>8192)return {};
        if(st->second==nexrt::storage::Kind::Ring)queues[s->name]={};
        else if(st->second==nexrt::storage::Kind::Map)tables[s->name].table=true;
        else return {};
        owners.insert(ctor.get());
      }
    }
    if(owners.size()!=plan.roots.size()+plan.privateStores.size())return {};
    for(auto &[expr,a]:plan.operations){
      auto call=a.read || a.op==Op::put?expr->args.front().get():expr;
      uses[call]={a.name,a.op};
    }
    for(auto &[call,a]:plan.storageUses){
      if(a.second==Op::clear || (queues.contains(a.first) &&
         a.second!=Op::pushBack && a.second!=Op::popFront))return {};
      uses[call]=a;
    }
    if(!block(f.body,1,true))return {};
    size_t words=0;
    for(auto &[name,v]:queues){
      if(v.peak<=0 || v.peak>8192)return {};
      v.peak=std::bit_ceil(size_t(v.peak));
      words+=v.peak*v.width;
    }
    if(words>8192)return {};
    // Size by total insertions, including replacements. Even a sequence
    // of distinct inserts and erases always leaves an empty probe slot.
    for(auto &[name,v]:tables){
      if(v.peak==0)continue;
      v.peak=std::bit_ceil(std::max<size_t>(8,(4*v.peak+2)/3));
      // Larger bounded tables use a function-owned allocation, never
      // an unbounded dynamic alloca.
      if(words+v.words()<=8192 || (v.words()<=32768 && v.words()>8192)){
        words+=v.words();
        queues.emplace(name,v);
      }
    }
    complete=true;
    return queues;
  }
};

// An entry without loops can dispatch to private helpers with a small,
// finite set of literal sizes. Check every possible value (including the
// untaken arms of conditionals), and charge all calls against one budget.
// Unknown state effects, recursion or any indirect call disable this pass.
using HelperPlans=std::map<std::string,CapacityPlan>;
inline HelperPlans boundedHelpers(const Program &p,const Function &main,
                                  bool mutableSDK,bool storageSDK){
  if(main.test || main.sourceRequires || main.sourceEnsures || !main.effects.contains("state"))return {};
  std::map<std::string,const Function*> functions;
  for(const auto &f:p.functions)functions.emplace(f.name,&f);
  std::vector<std::pair<const Function*,E>> calls;
  std::map<std::string,std::set<int64_t>> values;
  std::set<std::string> unknown,declared;
  auto expression=[&](auto &&self,const E &e)->bool{
    if(!e)return true;
    if(e->kind==Expr::Invoke || e->kind==Expr::Match || e->kind==Expr::Lambda ||
       e->kind==Expr::FunctionRef || !e->arms.empty())return false;
    for(auto &a:e->args)if(!self(self,a))return false;
    if(e->kind!=Expr::Call || p.hasStructure(e->text))return true;
    auto fn=functions.find(e->text);
    if(fn==functions.end())return e->text=="len" || e->text=="print" || e->text=="assert" ||
                                    e->text=="unwrap" || e->text.starts_with("$cast_");
    const auto &f=*fn->second;
    if(!f.effects.contains("state"))return !f.foreign;
    if(&f==&main || f.unit!=main.unit || f.exported || f.foreign || f.closure ||
       f.sourceRequires || f.sourceEnsures || f.params.size()!=1 ||
       f.params[0].type!=Type(Type::I64) || e->args.size()!=1 || calls.size()>=32)return false;
    calls.emplace_back(&f,e->args.front());
    return true;
  };
  auto block=[&](auto &&self,const std::vector<S> &body)->bool{
    for(auto &s:body){
      if(s->kind==Stmt::Var || s->kind==Stmt::Let){
        if(!declared.insert(s->name).second)return false;
      }else if(s->kind!=Stmt::Assign && s->kind!=Stmt::If &&
               s->kind!=Stmt::Return && s->kind!=Stmt::Expression)return false;
      if(s->kind==Stmt::Assign || s->kind==Stmt::Var || s->kind==Stmt::Let){
        if(s->expr->kind!=Expr::Integer)unknown.insert(s->name);
        else values[s->name].insert(s->expr->number);
      }
      if(!expression(expression,s->expr) || !self(self,s->body) || !self(self,s->alternative))return false;
    }
    return true;
  };
  if(!block(block,main.body))return {};
  HelperPlans result;
  int64_t room=400000;
  size_t stores=0,roots=0;
  for(auto &[fn,arg]:calls){
    std::set<int64_t> sizes;
    if(arg->kind==Expr::Integer)sizes.insert(arg->number);
    else if(arg->kind==Expr::Name && !unknown.contains(arg->text))sizes=values[arg->text];
    if(sizes.empty() || sizes.size()>16 || *sizes.begin()<=0 || *sizes.rbegin()>8192)return {};
    auto analysis=analyze(p,*fn,mutableSDK,storageSDK);
    stores+=analysis.privateStores.size();
    roots+=analysis.roots.size();
    if(stores>2 || roots>32)return {};
    int64_t writes=0;
    for(auto n:sizes){
      Bounds proof(p,analysis);
      auto capacities=proof.prove(*fn,n);
      if(!proof.complete)return {};
      writes=std::max(writes,proof.writes());
      for(auto &[name,v]:capacities){
        auto &target=result[fn->name][name];
        target.width=v.width;target.table=v.table;
        target.peak=std::max(target.peak,v.peak);
        target.byArgument.emplace(n,v.peak);
      }
      if(capacities.size()!=analysis.roots.size()+analysis.privateStores.size())
        return {};
    }
    room-=writes;
    if(room<0)return {};
  }
  // Independent maxima from different calls must still fit the function's
  // total stack allowance when their storage is combined.
  for(const auto &[_,collections]:result){
    size_t stack=0;
    for(const auto &[name,v]:collections)if(v.words()<=8192)stack+=v.words();
    if(stack>8192)return {};
  }
  return result;
}
} // namespace nex::local_collections
