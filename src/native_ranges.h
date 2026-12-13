#pragma once
#include "nex/language.h"
#include "llvm/Support/MathExtras.h"
#include <algorithm>
#include <map>
#include <set>

namespace nex::native_ranges {
struct Facts {
  std::set<const Expr*> arithmetic,indices;
};
struct Range {
  int64_t lo,hi;
  bool contains(Range r)const{return lo<=r.lo && r.hi<=hi;}
  Range joined(Range r)const{return {std::min(lo,r.lo),std::max(hi,r.hi)};}
};
inline Range limits(const Type &t){
  if(t.name=="u8")return {0,UINT8_MAX};
  if(t.name=="i32")return {INT32_MIN,INT32_MAX};
  return {INT64_MIN,INT64_MAX};
}

// A proof is local to an expression in a checked function. Never use a
// speculative bound to emit code. Loop candidates must include the initial
// values and be closed under a complete pass through the body.
class Analysis {
  using Env=std::map<std::string,Range>;
  Facts facts;
  std::set<std::string> names;
  std::map<std::string,Range> types;

  bool supported(const E &e){
    if(!e)return true;
    if(e->kind==Expr::Match || !e->arms.empty())return false;
    for(const auto &arg:e->args)if(!supported(arg))return false;
    return true;
  }
  bool supported(const std::vector<S> &body){
    for(const auto &s:body){
      if(s->kind==Stmt::Var || s->kind==Stmt::Let){
        if(!names.insert(s->name).second)return false;
        if(s->type.kind==Type::I64)types.emplace(s->name,limits(s->type));
      }else if(s->kind!=Stmt::If && s->kind!=Stmt::While && s->kind!=Stmt::Assign &&
               s->kind!=Stmt::Return && s->kind!=Stmt::Expression)return false;
      if(!supported(s->expr)||!supported(s->body)||!supported(s->alternative))return false;
    }
    return true;
  }
  Range eval(const E &e,const Env &env,bool emit){
    if(!e)return {INT64_MIN,INT64_MAX};
    auto full=limits(e->type);
    if(e->kind==Expr::Integer)return {e->number,e->number};
    if(e->kind==Expr::Name && env.contains(e->text))return env.at(e->text);
    Range a=full,b=full;
    for(size_t i=0;i<e->args.size();++i){
      auto value=eval(e->args[i],env,emit);
      if(i==0)a=value;
      if(i==1)b=value;
    }
    if(e->kind==Expr::Index && e->args[0]->type.fixed() && b.lo>=0 &&
       b.hi<e->args[0]->type.extent() && emit)facts.indices.insert(e.get());
    if(e->type.kind!=Type::I64)return full;
    if(e->kind==Expr::Index && e->args[0]->type==Type::Bytes)return {0,UINT8_MAX};
    if(e->kind==Expr::Call && e->text=="len" && e->args[0]->type.fixed()){
      auto n=int64_t(e->args[0]->type.extent());
      return {n,n};
    }
    if(e->kind==Expr::Call && e->text.starts_with("$cast_") &&
       e->args[0]->type.kind==Type::I64 && full.contains(a))return a;
    if(e->kind!=Expr::Binary || (e->text!="+" && e->text!="-" && e->text!="*"))return full;
    Range result{INT64_MAX,INT64_MIN};
    for(int64_t x:{a.lo,a.hi})for(int64_t y:{b.lo,b.hi}){
      int64_t value;
      if(e->text=="+" ? llvm::AddOverflow(x,y,value) :
         e->text=="-" ? llvm::SubOverflow(x,y,value) : llvm::MulOverflow(x,y,value))return full;
      result=result.joined({value,value});
    }
    if(!full.contains(result))return full;
    if(emit)facts.arithmetic.insert(e.get());
    return result;
  }
  void refine(Env &env,const E &e,bool positive){
    if(!e || e->kind!=Expr::Binary || e->args[0]->kind!=Expr::Name ||
       !env.contains(e->args[0]->text))return;
    auto &v=env.at(e->args[0]->text);
    auto r=eval(e->args[1],env,false);
    const auto &op=e->text;
    auto next=v;
    if((positive?op=="<":op==">=") && r.hi>INT64_MIN)next.hi=std::min(v.hi,r.hi-1);
    if((positive?op==">":op=="<=") && r.lo<INT64_MAX)next.lo=std::max(v.lo,r.lo+1);
    if(positive?op=="<=":op==">")next.hi=std::min(v.hi,r.hi);
    if(positive?op==">=":op=="<")next.lo=std::max(v.lo,r.lo);
    if(next.lo<=next.hi)v=next;
  }
  void writes(const std::vector<S> &body,Env &out){
    for(const auto &s:body){
      if(s->kind==Stmt::Assign && out.contains(s->name))out.at(s->name)=types.at(s->name);
      writes(s->body,out);
      writes(s->alternative,out);
    }
  }
  // A successful byte read contributes at most 255. In a straight-line
  // counted loop we can bound the accumulator on entry to each pass,
  // even when the ordinary back-edge interval would widen to all of i64.
  static void boundByteSums(const S &loop,const Env &initial,Env &entry){
    const auto &test=loop->expr;
    if(test->kind!=Expr::Binary || test->text!="<" || test->args[0]->kind!=Expr::Name ||
       test->args[1]->kind!=Expr::Integer || test->args[1]->number<=0)return;
    const auto &counter=test->args[0]->text;
    if(!initial.contains(counter) || initial.at(counter).lo<0)return;
    std::map<std::string,E> updates;
    for(const auto &s:loop->body){
      if(s->kind==Stmt::While || s->kind==Stmt::If)return;
      if(s->kind==Stmt::Assign && !updates.emplace(s->name,s->expr).second)return;
    }
    if(!updates.contains(counter))return;
    const auto &step=updates.at(counter);
    if(step->kind!=Expr::Binary || step->text!="+" || step->args[0]->kind!=Expr::Name ||
       step->args[0]->text!=counter || step->args[1]->kind!=Expr::Integer ||
       step->args[1]->number!=1)return;
    const int64_t prior=test->args[1]->number-1;
    for(const auto &[name,rhs]:updates){
      if(name==counter || !initial.contains(name))continue;
      auto lhs=rhs;
      int64_t bytes=0;
      while(lhs->kind==Expr::Binary && lhs->text=="+" &&
            lhs->args[1]->kind==Expr::Index && lhs->args[1]->args[0]->type==Type::Bytes){
        ++bytes;
        lhs=lhs->args[0];
      }
      if(!bytes || lhs->kind!=Expr::Name || lhs->text!=name)continue;
      auto bound=initial.at(name);
      int64_t delta,high;
      if(llvm::MulOverflow(prior,bytes,delta) ||
         llvm::MulOverflow(delta,int64_t(UINT8_MAX),high) ||
         llvm::AddOverflow(bound.hi,high,delta))continue;
      entry.at(name)={bound.lo,delta};
    }
  }
  void loop(const S &s,Env &env){
    auto unknown=env;
    writes(s->body,unknown);
    auto head=unknown;
    // Try a non-negative induction variable and thresholds from guards.
    // This covers counted loops and bounded counters with conditional wrap.
    for(auto &[name,v]:head)if(env.at(name).lo>=0)v.lo=0;
    auto candidate=[&](const E &test){
      if(!test || test->kind!=Expr::Binary || test->args[0]->kind!=Expr::Name ||
         test->args[1]->kind!=Expr::Integer)return;
      const auto &name=test->args[0]->text;
      if(!head.contains(name))return;
      auto k=test->args[1]->number;
      if(test->text==">=" && k>INT64_MIN)--k;
      if(env.at(name).hi<=k)head.at(name).hi=std::min(k,head.at(name).hi);
    };
    candidate(s->expr);
    for(const auto &stmt:s->body)if(stmt->kind==Stmt::If)candidate(stmt->expr);
    // Widen failed candidates together, then recheck dependent variables.
    // Cap work even for long chains of mutually dependent assignments.
    for(int round=0;round<3;++round){
      auto back=head;
      refine(back,s->expr,true);
      block(s->body,back,false);
      bool fixed=true;
      for(auto &[name,v]:head)if(!v.contains(back.at(name))){
        v=unknown.at(name);
        fixed=false;
      }
      if(fixed)break;
      if(round==2)head=unknown;
    }
    eval(s->expr,head,true);
    auto entry=head;
    refine(entry,s->expr,true);
    boundByteSums(s,env,entry);
    block(s->body,entry,true);
    refine(head,s->expr,false);
    env=std::move(head);
  }
  void block(const std::vector<S> &body,Env &env,bool emit){
    for(const auto &s:body){
      if(s->kind==Stmt::While){
        if(emit)loop(s,env);
        else writes(s->body,env);
        continue;
      }
      auto value=eval(s->expr,env,emit);
      if(s->kind==Stmt::If){
        auto left=env,right=env;
        refine(left,s->expr,true);
        refine(right,s->expr,false);
        block(s->body,left,emit);
        block(s->alternative,right,emit);
        for(auto &[name,v]:env)v=left.at(name).joined(right.at(name));
      }else if((s->kind==Stmt::Let||s->kind==Stmt::Var||s->kind==Stmt::Assign) &&
                types.contains(s->name)){
        auto full=types.at(s->name);
        env[s->name]=full.contains(value)?value:full;
      }
    }
  }
public:
  Facts analyze(const Function &f){
    if(f.closure || f.foreign || !f.captures.empty())return {};
    Env env;
    for(const auto &param:f.params){
      names.insert(param.name);
      if(param.type.kind==Type::I64)env[param.name]=types[param.name]=limits(param.type);
    }
    if(!supported(f.body))return {};
    block(f.body,env,true);
    return std::move(facts);
  }
};
} // namespace nex::native_ranges
