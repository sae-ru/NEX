#pragma once
#include "nex/language.h"

namespace nex {
// Reaching definitions for source locals. A definition stays pending only on
// paths where its value has not yet been read. The key is the lexical binding,
// never its spelling. None of this participates in executable graph identity.
class LocalUsage {
  using Def = const Stmt *;
  using Definitions = std::set<Def>;
  struct State {
    bool live=false;
    std::map<Def,Definitions> pending;
    void join(const State &other){
      if(!other.live)return;
      live=true;
      for(const auto &[key,values]:other.pending)
        pending[key].insert(values.begin(),values.end());
    }
    bool operator==(const State &)const=default;
  };
  // Keep non-local exits separate. A finally clause can read an outstanding
  // value, replace a pending return or throw an entirely different payload.
  struct Exits {
    State returned;
    std::map<std::string,State> raised;
  };
  struct Branch {State yes,no;};
  std::map<std::string,const Function*> functions;
  std::map<std::pair<std::string,size_t>,Error> issues;
  Definitions written,read,lost;
  std::map<Def,bool> unused;
  std::map<Def,Def> following;
  std::string caught="*";
  size_t steps=0;
  struct Limit {};
  void step(){if(++steps>1000000)throw Limit{};}
  void forget(State &state,Def binding){
    auto it=state.pending.find(binding);
    if(it==state.pending.end())return;
    lost.insert(it->second.begin(),it->second.end());
    state.pending.erase(it);
  }
  void finish(const State &state){
    for(const auto &[_,values]:state.pending)lost.insert(values.begin(),values.end());
  }
  Def binding(const E &e)const{
    auto it=readFrom.find(e.get());
    return it==readFrom.end()?nullptr:it->second;
  }
  void consume(State &state,Def origin){
    auto it=state.pending.find(origin);
    if(it==state.pending.end())return;
    read.insert(it->second.begin(),it->second.end());
    state.pending.erase(it);
  }
  bool mayThrow(const E &e)const{
    if(e->kind==Expr::Invoke)return e->args.front()->type.effects.contains("throw");
    if(e->kind!=Expr::Call)return false;
    auto it=functions.find(e->text);
    return it!=functions.end()&&it->second->effects.contains("throw");
  }
  Branch condition(const E &e,State input,Exits &out){
    if(!input.live)return {};
    if(!e)return {std::move(input),{}};
    if(e->kind==Expr::Boolean){
      if(e->number)return {std::move(input),{}};
      return {{},std::move(input)};
    }
    if(e->kind==Expr::Unary&&e->text=="!"){
      auto b=condition(e->args[0],std::move(input),out);
      return {std::move(b.no),std::move(b.yes)};
    }
    if(e->kind==Expr::Binary&&(e->text=="&&"||e->text=="||")){
      auto left=condition(e->args[0],std::move(input),out);
      bool both=e->text=="&&";
      auto right=condition(e->args[1],std::move(both?left.yes:left.no),out);
      if(both)right.no.join(left.no);else right.yes.join(left.yes);
      return right;
    }
    expression(e,input,out);
    return {input,input};
  }
  void expression(const E &e,State &state,Exits &out){
    if(!e||!state.live)return;
    step();
    if(e->kind==Expr::Name){consume(state,binding(e));return;}
    if(e->kind==Expr::Binary&&(e->text=="&&"||e->text=="||")){
      auto b=condition(e,std::move(state),out);state=std::move(b.yes);state.join(b.no);return;
    }
    if(e->kind==Expr::Match){
      expression(e->args[0],state,out);
      State joined;
      const auto &subject=e->args[0];
      for(const auto &arm:e->arms){
        if(!state.live)break;
        const auto &pattern=arm->pattern;
        bool literal=(pattern->kind==Pattern::Boolean&&subject->kind==Expr::Boolean)||
                     (pattern->kind==Pattern::Integer&&subject->kind==Expr::Integer);
        if(literal&&subject->number!=pattern->number)continue;
        bool covers=literal||pattern->kind==Pattern::Wildcard||pattern->kind==Pattern::Binding;
        auto next=state;
        if(arm->guard){
          auto guarded=condition(e->args[arm->guard],std::move(next),out);
          next=std::move(guarded.yes);
          if(covers)state=std::move(guarded.no);
        }else if(covers)state={};
        if(arm->value)expression(e->args[arm->value],next,out);
        else block(arm->body,next,out);
        joined.join(next);
      }
      state=std::move(joined);return;
    }
    // Lambda args are the checked snapshot captures, not the deferred body.
    for(const auto &a:e->args)expression(a,state,out);
    if(e->kind==Expr::Propagate)out.returned.join(state);
    if(mayThrow(e))out.raised["*"].join(state);
  }
  void handlers(const Stmt &s,State &state,Exits &out){
    Exits exits;
    block(s.body,state,exits);
    out.returned.join(exits.returned);
    for(auto &[type,unhandled]:exits.raised){
      for(const auto &arm:s.alternative){
        if(!unhandled.live)break;
        bool any=arm->type==Type::Unknown;
        if(!any&&type!="*"&&type!=typeName(arm->type))continue;
        auto previous=caught;
        caught=any?type:typeName(arm->type);
        auto b=condition(arm->expr,unhandled,out);
        block(arm->body,b.yes,out);
        state.join(b.yes);caught=previous;
        if(any||type!="*")unhandled=std::move(b.no);
      }
      if(unhandled.live)out.raised[type].join(unhandled);
    }
  }
  void finalizer(const Stmt &s,State &state,Exits &out){
    Exits exits;
    block(s.body,state,exits);
    block(s.alternative,state,out);
    if(exits.returned.live){
      block(s.alternative,exits.returned,out);
      out.returned.join(exits.returned);
    }
    for(auto &[key,raised]:exits.raised){
      block(s.alternative,raised,out);
      if(raised.live)out.raised[key].join(raised);
    }
  }
  void loop(const Stmt &s,State &state,Exits &out){
    State head=state;
    for(;;){
      step();
      auto b=condition(s.expr,head,out);
      block(s.body,b.yes,out);
      b.yes.join(state);
      if(head==b.yes){state=std::move(b.no);return;}
      head=std::move(b.yes);
    }
  }
  void block(const std::vector<S> &body,State &state,Exits &out){
    if(!state.live)return;
    for(size_t i=0;i<body.size()&&state.live;++i){
      step();
      const auto &s=*body[i];
      switch(s.kind){
      case Stmt::If:{
        auto b=condition(s.expr,std::move(state),out);
        block(s.body,b.yes,out);block(s.alternative,b.no,out);
        state=std::move(b.yes);state.join(b.no);break;
      }
      case Stmt::While:loop(s,state,out);break;
      case Stmt::Expression:
        if(unused.contains(&s))issue(s,s.expr->type.kind==Type::Result,false,unused.at(&s));
        expression(s.expr,state,out);break;
      case Stmt::TypedTry:handlers(s,state,out);break;
      case Stmt::Finally:finalizer(s,state,out);break;
      case Stmt::Return:expression(s.expr,state,out);out.returned.join(state);state={};break;
      case Stmt::TypedThrow:case Stmt::Throw:{
        expression(s.expr,state,out);
        auto key=s.kind==Stmt::TypedThrow?typeName(s.type):(s.expr?"#source":caught);
        out.raised[key].join(state);state={};break;
      }
      case Stmt::Let:case Stmt::Var:case Stmt::Assign:{
        expression(s.expr,state,out);
        if(!s.sourceRange.valid)break;
        auto origin=s.kind==Stmt::Assign?writtenTo.at(&s):&s;
        forget(state,origin);
        written.insert(&s);state.pending[origin].insert(&s);
        if(i+1<body.size())following[&s]=body[i+1].get();
        break;
      }
      default:expression(s.expr,state,out);break;
      }
    }
    for(const auto &s:body)if(s->kind==Stmt::Let||s->kind==Stmt::Var)forget(state,s.get());
  }
  static bool update(const E &e){
    return e->kind==Expr::Call&&(e->text=="push"||e->text=="set");
  }
  void suggest(Error &error,const Stmt &s,bool used,bool returnsResult)const{
    const auto &e=s.expr;
    if(!e||used||!e->sourceRange.valid)return;
    // Propagation is explicit and keeps effects and ordering. Never insert
    // discard, suppress a failure, or silently change a function signature.
    if(error.code=="E_UNUSED_RESULT"&&returnsResult&&s.kind==Stmt::Expression&&
       (e->kind==Expr::Call||e->kind==Expr::Invoke)&&e->type.element&&
       e->type.element->kind!=Type::Result){
      auto end=e->sourceRange.end;
      error.fixes.push_back({end,end,"?","propagate failure through the existing result return type"});
      return;
    }
    // The checked form of a "with" expression invokes a generated lambda.
    // The checker records this explicitly, so ordinary lambdas never match.
    size_t index=recordUpdates.contains(e.get())?1:0;
    if((!index&&!update(e))||e->args.size()<=index||e->args[index]->kind!=Expr::Name)return;
    auto input=e->args[index];
    auto from=binding(input);
    if(s.kind==Stmt::Expression&&from&&from->kind==Stmt::Var){
      auto begin=s.sourceRange.begin;
      error.fixes.push_back({begin,begin,from->name+" = ","retain the immutable update in its mutable input"});
    }else if(s.kind==Stmt::Let&&following.contains(&s)){
      auto next=following.at(&s);
      if(next->kind!=Stmt::Return||!next->expr||next->expr->kind!=Expr::Name||
         next->expr->text!=input->text||binding(next->expr)!=from||s.name==input->text)return;
      auto span=next->expr->sourceRange;
      if(span.valid)error.fixes.push_back({span.begin,span.end,s.name,"return the updated collection instead of its input"});
    }
  }
  void issue(const Stmt &s,bool result,bool used,bool returnsResult){
    const auto &at=s.span;
    if(!s.sourceRange.valid||at.file.starts_with("@"))return;
    std::string message;
    if(result)message="result<T> "+(s.name.empty()?std::string{}:"in '"+s.name+"' ")+
      "can be lost on a control-flow path; handle it, propagate with ?, return it or explicitly use discard:";
    else if(s.kind==Stmt::Expression)message="unused value; keep the returned value or explicitly use discard:";
    else message="value assigned to '"+s.name+"' is never read before it is overwritten or leaves scope";
    auto [it,added]=issues.try_emplace(std::make_pair(at.file,at.begin),
        result?"E_UNUSED_RESULT":"E_UNUSED_VALUE",message,at);
    if(added)suggest(it->second,s,used,returnsResult);
  }
public:
  // Filled at lexical resolution, including synthetic reads of captures.
  std::map<const Expr*,Def> readFrom;
  std::map<Def,Def> writtenTo;
  std::set<const Expr*> recordUpdates;
  void unusedExpression(const Stmt &s,bool returnsResult){
    unused.emplace(&s,returnsResult);
  }
  void run(Program &p){
    if(p.sourceLanguage!=currentSourceLanguage)return;
    for(const auto &f:p.functions)functions.emplace(f.name,&f);
    for(const auto &f:p.functions){
      if(f.unit.starts_with("@")||f.body.empty())continue;
      steps=0;written.clear();read.clear();lost.clear();following.clear();
      State state;state.live=true;Exits out;
      try{block(f.body,state,out);}
      catch(const Limit &){
        issues.try_emplace(std::make_pair(f.span.file,f.span.begin),"E_ANALYSIS_LIMIT",
                           "local usage analysis exceeded its per-function step limit",f.span);
        continue;
      }
      finish(state);finish(out.returned);
      for(const auto &[_,raised]:out.raised)finish(raised);
      for(auto s:written){
        bool result=s->type.kind==Type::Result;
        if(!read.contains(s)||(result&&lost.contains(s)))
          issue(*s,result,read.contains(s),f.result.kind==Type::Result);
      }
    }
    p.resultDiagnostics.clear();
    for(auto &[_,issue]:issues)p.resultDiagnostics.push_back(std::move(issue));
  }
};
} // namespace nex
