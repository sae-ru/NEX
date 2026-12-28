#include "nex/sdk_intrinsics.h"
#include "nex/task_ast.h"
#include "nex/task_frontend.h"
#include <algorithm>
#include "nex_source_error.h"

namespace nex {
using AV=nexrt::Value;
struct TaskAstMachine::Impl {
  const Program &program;
  uint64_t limit,used=0,sequence=0;
  size_t pending=0,maximumActions;
  unsigned outerDepth;
  TaskControlPoll controlPoll;
  nexrt::CellHeap *borrowedCells;
  bool waiting=false,done=false,failed=false;
  Span activeSpan;
  Type response;
  uint64_t ticket=0;
  AV returned;
  std::string output;
  struct MatchState {E expression;AV subject;size_t arm=0;};
  struct DeferredOutcome {AV value;std::shared_ptr<SourceException> error;};
  struct Action {
    enum Kind {Statement,Expression,Apply,Bind,Assign,Discard,Return,If,Loop,
               ShortCircuit,StartMatch,TryMatch,MatchGuard,EndMatch,PopScope,Finish,EndTry,EndCatch,Raise,CatchGuard,EndFinally,ResumeOutcome,RaiseTyped,TypedCatchGuard} kind;
    size_t nextClause=0;
    E expression;
    S statement;
    std::shared_ptr<MatchState> match;
    std::shared_ptr<DeferredOutcome> deferred;
    Action(Kind kind,E expression={},S statement={},std::shared_ptr<MatchState> match={})
      :kind(kind),expression(std::move(expression)),statement(std::move(statement)),match(std::move(match)){}
  };
  struct Handler {S statement;size_t actions,values,scopes,caught;};
  std::shared_ptr<SourceException> incomingSource;
  struct Frame {
    const Function *function;
    std::vector<std::map<std::string,AV>> scopes;
    std::vector<Action> actions;
    std::vector<AV> values;
    std::vector<Handler> handlers;
    std::vector<std::shared_ptr<SourceException>> caught;
  };
  std::vector<Frame> frames;
  std::map<std::string,const Function*> functions;

  void charge(Span span,uint64_t count=1){
    activeSpan=span;
    if(controlPoll)controlPoll(span);
    if(count>limit-used)throw Error("E_LIMIT","AST continuation step budget exceeded",span);
    used+=count;
  }
  void add(Action action){
    auto &actions=frames.back().actions;
    if(pending>=maximumActions)throw Error("E_LIMIT","AST continuation action limit exceeded",activeSpan);
    actions.push_back(std::move(action));++pending;
  }
  void evaluate(E expression){add({Action::Expression,std::move(expression)});}
  AV pop(){
    auto &values=frames.back().values;
    if(values.empty())throw Error("E_TASK_STATE","AST continuation value stack underflow",activeSpan);
    auto result=std::move(values.back());values.pop_back();return result;
  }
  AV &local(const std::string &name){
    for(auto i=frames.back().scopes.rbegin();i!=frames.back().scopes.rend();++i)
      if(auto found=i->find(name);found!=i->end())return found->second;
    throw Error("E_TASK_STATE","checked AST local is missing: "+name,activeSpan);
  }
  bool kind(const Type &type,const AV &value)const{
    if(type==Type::Unit)return value.tag==AV::Integer&&value.scalar==0;
    if(type==Type::I64)return value.tag==AV::Integer;
    if(type==Type::Bool)return value.tag==AV::Boolean&&(value.scalar==0||value.scalar==1);
    if(type==Type::F64)return value.tag==AV::Floating;
    if(!type.heap()||value.tag!=AV::Object||!value.object)return false;
    const auto actual=value.object->kind;
    switch(type.kind){
    case Type::Str:return actual==nexrt::Data::String;
    case Type::List:return actual==nexrt::Data::List;
    case Type::Record:return isExternalResource(program,type)?actual==nexrt::Data::External:actual==nexrt::Data::Record||actual==nexrt::Data::Enum;
    case Type::Result:
      if(value.object->values.size()!=1)return false;
      if(actual==nexrt::Data::Failure)return kind(Type::Str,value.object->values[0]);
      return actual==nexrt::Data::Success&&kind(*type.element,value.object->values[0]);
    case Type::Function:return actual==nexrt::Data::Closure;
    case Type::Bytes:return actual==nexrt::Data::Bytes;
    case Type::File:return actual==nexrt::Data::File;
    case Type::Cell:return borrowedCells&&actual==nexrt::Data::Cell;
    case Type::TaskScope:return actual==nexrt::Data::TaskScope;
    case Type::Task:return actual==nexrt::Data::Task;
    case Type::Channel:return actual==nexrt::Data::Channel;
    default:return false;
    }
  }
  void block(const std::vector<S> &body,bool scoped){
    if(scoped){frames.back().scopes.emplace_back();add({Action::PopScope});}
    for(auto i=body.rbegin();i!=body.rend();++i)add({Action::Statement,{},*i});
  }
  void push(const Function &function,const std::vector<AV> &args,const AV *closure=nullptr){
    if(supportsTaskFileReads(program)&&function.effects.contains("fs")&&!function.effects.contains("task")&&!taskFsHelper(program,function))
      throw Error("E_EFFECT","AST task calls require an explicitly resumable task/fs helper",function.span);
    const bool files=supportsTaskFileReads(program)&&function.realm=="server"&&
      (function.effects.contains("task")||taskFsHelper(program,function))&&function.effects.contains("fs");
    const bool foreign=supportsTaskForeignCalls(program)&&function.realm=="server"&&function.effects.contains("task")&&function.effects.contains("ffi");
    const bool storage=supportsTaskStorage(program)&&function.realm=="server";
    for(const auto &effect:function.effects)if(effect!="task"&&effect!="io"&&!(borrowedCells&&effect=="state")&&!(supportsSourceExceptionTasks(program)&&effect=="throw")&&!(files&&effect=="fs")&&!(foreign&&effect=="ffi")&&!(storage&&effect=="db"))
      throw Error("E_TASK_UNIMPLEMENTED","AST continuation has no host resource bridge",function.span);
    auto unsupported=[&](const Type &type){return !supportsTaskFileStreams(program)&&(supportsTaskForeignCalls(program)?containsFile(program,type):containsNonTaskResource(program,type));};
    if(function.foreign||unsupported(Type::function({},function.result))||
       std::any_of(function.params.begin(),function.params.end(),[&](const auto &p){return unsupported(p.type);})||
       std::any_of(function.captures.begin(),function.captures.end(),[&](const auto &p){return unsupported(p.type);}))
      throw Error("E_TASK_UNIMPLEMENTED","AST continuation cannot carry file or foreign authority",function.span);
    if(!function.typeParameters.empty()||containsParameter(function.result))
      throw Error("E_GENERIC_ENTRY","AST continuation requires concrete functions",function.span);
    if(outerDepth+frames.size()>=256)throw Error("E_LIMIT","AST continuation call depth exceeds256",function.span);
    if(args.size()!=function.params.size())throw Error("E_TASK_STATE","AST call argument count differs",function.span);
    Frame frame{&function,{{}},{},{},{},{}};
    for(size_t i=0;i<args.size();++i){
      if(!kind(function.params[i].type,args[i]))throw Error("E_TASK_TYPE","AST call argument kind differs",function.span);
      frame.scopes.back().emplace(function.params[i].name,args[i]);
    }
    if(function.closure){
      if(!closure||closure->tag!=AV::Object||!closure->object||closure->object->kind!=nexrt::Data::Closure||
         closure->object->text!=function.name||closure->object->values.size()!=function.captures.size())
        throw Error("E_FUNCTION","AST closure environment differs",function.span);
      for(size_t i=0;i<function.captures.size();++i){
        if(!kind(function.captures[i].type,closure->object->values[i]))
          throw Error("E_TASK_TYPE","AST closure capture kind differs",function.span);
        frame.scopes.back().emplace(function.captures[i].name,closure->object->values[i]);
      }
    }
    frames.push_back(std::move(frame));add({Action::Finish});block(function.body,false);
  }
  void leave(AV value){
    if(!kind(frames.back().function->result,value))throw Error("E_TASK_TYPE","AST return kind differs",activeSpan);
    auto &frame=frames.back();
    for(size_t i=frame.handlers.size();i-->0;){
      auto handler=frame.handlers[i];if(handler.statement->kind!=Stmt::Finally)continue;
      frame.handlers.resize(i);
      pending-=frame.actions.size()-handler.actions;frame.actions.erase(frame.actions.begin()+handler.actions,frame.actions.end());
      frame.values.resize(handler.values);frame.scopes.resize(handler.scopes);frame.caught.resize(handler.caught);
      Action resume{Action::ResumeOutcome};resume.deferred=std::make_shared<DeferredOutcome>(DeferredOutcome{std::move(value),{}});
      add(std::move(resume));block(handler.statement->alternative,true);return;
    }
    pending-=frames.back().actions.size();frames.pop_back();
    if(frames.empty()){returned=std::move(value);done=true;}
    else frames.back().values.push_back(std::move(value));
  }
  void typedClause(const S &chain,size_t index){
    auto &frame=frames.back();const auto &error=*frame.caught.back();
    for(;index<chain->alternative.size();++index){auto clause=chain->alternative[index];bool typed=clause->type!=Type::Unknown;
      if(typed&&(!error.payload||!error.payload->matches(clause->errorTypeKey)))continue;
      frame.scopes.emplace_back();
      if(typed)frame.scopes.back()[clause->name]=checkedSourceErrorValue(program,error,clause->type,clause->errorTypeKey,clause->span);
      else{frame.scopes.back()[clause->name]=AV(nexrt::string(error.code));frame.scopes.back()[clause->catchMessage]=AV(nexrt::string(error.message));}
      if(clause->expr){Action guard{Action::TypedCatchGuard,{},chain};guard.nextClause=index+1;add(std::move(guard));evaluate(clause->expr);}
      else{add({Action::EndCatch});block(clause->body,false);}return;
    }
    auto unmatched=error;frame.caught.pop_back();raise(std::move(unmatched));
  }
  void raise(SourceException error){
    while(!frames.empty()){
      auto &frame=frames.back();
      if(frame.handlers.empty()){pending-=frame.actions.size();frames.pop_back();continue;}
      auto handler=frame.handlers.back();frame.handlers.pop_back();
      pending-=frame.actions.size()-handler.actions;frame.actions.erase(frame.actions.begin()+handler.actions,frame.actions.end());
      frame.values.resize(handler.values);frame.scopes.resize(handler.scopes);frame.caught.resize(handler.caught);
      if(handler.statement->kind==Stmt::Finally){
        Action resume{Action::ResumeOutcome};resume.deferred=std::make_shared<DeferredOutcome>(DeferredOutcome{{},std::make_shared<SourceException>(std::move(error))});
        add(std::move(resume));block(handler.statement->alternative,true);return;
      }
      if(handler.statement->kind==Stmt::TypedTry){frame.caught.push_back(std::make_shared<SourceException>(std::move(error)));typedClause(handler.statement,0);return;}
      frame.scopes.emplace_back();
      frame.scopes.back()[handler.statement->name]=AV(nexrt::string(error.code));
      frame.scopes.back()[handler.statement->catchMessage]=AV(nexrt::string(error.message));
      frame.caught.push_back(std::make_shared<SourceException>(std::move(error)));
      if(handler.statement->expr){add({Action::CatchGuard,{},handler.statement});evaluate(handler.statement->expr);}
      else{add({Action::EndCatch});block(handler.statement->alternative,false);}return;
    }
    throw error;
  }
  bool pattern(P p,const AV &value){
    charge(p->span);
    if(p->kind==Pattern::Wildcard)return true;
    if(p->kind==Pattern::Binding){frames.back().scopes.back()[p->text]=value;return true;}
    if(p->kind==Pattern::Integer||p->kind==Pattern::Boolean)return value.scalar==p->number;
    if(p->kind==Pattern::String)return value.object->text==p->text;
    if(p->kind==Pattern::List){if(nexrt::length(value.object)!=int64_t(p->args.size()))return false;}
    else if(p->type.kind==Type::Result){if(nexrt::isSuccess(value)!=bool(p->ordinal))return false;}
    else if(program.structure(p->type.name).enumeration&&value.object->ordinal!=p->ordinal)return false;
    for(size_t i=0;i<p->args.size();++i){
      AV child;
      if(p->type.kind==Type::Result){
        if(p->ordinal)child=nexrt::unwrap(value);
        else child=i==0?AV(nexrt::string(value.object->text)):value.object->values[0];
      }else child=nexrt::get(value.object,i);
      if(!pattern(p->args[i],child))return false;
    }
    return true;
  }
  void arm(const std::shared_ptr<MatchState> &state){
    const auto &expression=state->expression;const auto &selected=expression->arms.at(state->arm);
    add({Action::EndMatch,{},{},state});
    if(expression->statementMatch)block(selected->body,false);
    else evaluate(expression->args.at(selected->value));
  }
  TaskTransition advance(){
    if(done||failed||waiting)throw Error("E_TASK_STATE","AST continuation is completed, failed or awaiting a response");
    try{
      while(!done){
        if(incomingSource){charge(activeSpan);auto error=std::move(incomingSource);raise(*error);}
        auto &frame=frames.back();
        if(frame.actions.empty())throw Error("E_TASK_STATE","AST continuation has no pending action",activeSpan);
        auto action=std::move(frame.actions.back());frame.actions.pop_back();--pending;
        auto e=action.expression;auto s=action.statement;
        charge(e?e->span:s?s->span:frame.function->span);
        switch(action.kind){
        case Action::Statement:
          switch(s->kind){
          case Stmt::TypedThrow:add({Action::RaiseTyped,{},s});evaluate(s->expr);break;
          case Stmt::TypedTry:
            frame.handlers.push_back({s,frame.actions.size(),frame.values.size(),frame.scopes.size(),frame.caught.size()});add({Action::EndTry});block(s->body,true);break;
          case Stmt::CatchClause:throw Error("E_INTERNAL","AST handler clause outside protected statement",s->span);
          case Stmt::Finally:
            frame.handlers.push_back({s,frame.actions.size(),frame.values.size(),frame.scopes.size(),frame.caught.size()});add({Action::EndFinally,{},s});block(s->body,true);break;
          case Stmt::Try:
            if(!supportsSourceExceptionTasks(program))throw Error("E_EXCEPTION_BACKEND","AST exception handlers require the private task parser",s->span);
            frame.handlers.push_back({s,frame.actions.size(),frame.values.size(),frame.scopes.size(),frame.caught.size()});add({Action::EndTry});block(s->body,true);break;
          case Stmt::Throw:
            if(!supportsSourceExceptionTasks(program))throw Error("E_EXCEPTION_BACKEND","AST throws require the private task parser",s->span);
            if(s->expr){add({Action::Raise,{},s});evaluate(s->expr->args[1]);evaluate(s->expr->args[0]);}
            else{if(frame.caught.empty())throw Error("E_TASK_STATE","AST rethrow lost its lexical handler",s->span);raise(*frame.caught.back());}break;
          case Stmt::Let:case Stmt::Var:add({Action::Bind,{},s});evaluate(s->expr);break;
          case Stmt::Assign:add({Action::Assign,{},s});evaluate(s->expr);break;
          case Stmt::Expression:case Stmt::Match:add({Action::Discard});evaluate(s->expr);break;
          case Stmt::Return:if(s->expr){add({Action::Return});evaluate(s->expr);}else leave({});break;
          case Stmt::If:add({Action::If,{},s});evaluate(s->expr);break;
          case Stmt::While:add({Action::Loop,{},s});evaluate(s->expr);break;
          }
          break;
        case Action::Expression:
          if(e->kind==Expr::Name){frame.values.push_back(local(e->text));break;}
          if(e->kind==Expr::Match){add({Action::StartMatch,e});evaluate(e->args.at(0));break;}
          if(e->kind==Expr::Binary&&(e->text=="&&"||e->text=="||")){
            add({Action::ShortCircuit,e});evaluate(e->args.at(0));break;
          }
          add({Action::Apply,e});
          for(auto i=e->args.rbegin();i!=e->args.rend();++i)evaluate(*i);
          break;
        case Action::Apply:{
          std::vector<AV> args(e->args.size());
          for(size_t i=args.size();i-->0;)args[i]=pop();
          if(e->kind==Expr::Propagate){
            if(!nexrt::isSuccess(args[0]))leave(std::move(args[0]));
            else frame.values.push_back(nexrt::unwrap(args[0]));
            break;
          }
          if(e->kind==Expr::Invoke){
            auto closure=std::move(args[0]);args.erase(args.begin());
            if(closure.tag!=AV::Object||!closure.object||closure.object->kind!=nexrt::Data::Closure)
              throw Error("E_FUNCTION","AST call requires a checked closure",e->span);
            const auto &target=program.function(closure.object->text);
            std::vector<Type> parameters;for(const auto &parameter:target.params)parameters.push_back(parameter.type);
            if(Type::function(std::move(parameters),target.result,target.realm,target.effects)!=e->args[0]->type)
              throw Error("E_FUNCTION","AST callable target differs from its checked signature",e->span);
            push(target,args,&closure);break;
          }
          const bool read=e->kind==Expr::Call&&(taskFileReadOperation(e->text)||(supportsTaskFileWrites(program)&&taskFileWriteOperation(e->text))||(supportsTaskFileStreams(program)&&taskFileStreamOperation(e->text)));
          if(read&&(!supportsTaskFileReads(program)||frame.function->realm!="server"||
             (!frame.function->effects.contains("task")&&!taskFsHelper(program,*frame.function))||!frame.function->effects.contains("fs")))
            throw Error("E_TASK_UNIMPLEMENTED","AST file reads require a language020 server task/fs function",e->span);
          if(e->kind==Expr::Call&&(taskBuiltins().contains(e->text)||read||isAsyncSql(e->text))){
            waiting=true;ticket=++sequence;response=e->type;
            TaskTransition next;next.kind=TaskTransition::Waiting;next.operation=e->text;
            next.arguments=std::move(args);next.result=e->type;next.span=e->span;
            next.ticket=ticket;next.callDepth=frames.size();next.pc=used;return next;
          }
          if(e->kind==Expr::Call&&functions.contains(e->text)){
            const auto &target=*functions.at(e->text);
            if(supportsTaskForeignCalls(program)&&target.foreign){
              if(frame.function->realm!="server"||!frame.function->effects.contains("task")||!frame.function->effects.contains("ffi"))
                throw Error("E_EFFECT","AST foreign task request requires a declared server task/ffi caller",e->span);
              waiting=true;ticket=++sequence;response=e->type;
              TaskTransition next;next.kind=TaskTransition::Waiting;next.operation=target.name;
              next.arguments=std::move(args);next.result=e->type;next.span=e->span;
              next.ticket=ticket;next.callDepth=frames.size();next.pc=used;return next;
            }
            push(*functions.at(e->text),args);break;
          }
          if(e->kind==Expr::Call&&taskFileBuiltin(e->text))
            throw Error("E_TASK_UNIMPLEMENTED","AST tasks support only whole-file text/bytes reads",e->span);
          // Only ordinary, already-evaluated atoms enter the shared primitives.
          // All AST control, user calls and suspension remain above this boundary.
          auto atom=std::make_shared<Expr>(*e);atom->args.clear();
          std::map<std::string,AV> inputs;
          for(size_t i=0;i<args.size();++i){
            auto name="$task_slot_"+std::to_string(i);auto child=std::make_shared<Expr>();
            child->kind=Expr::Name;child->text=name;child->type=e->args[i]->type;
            atom->args.push_back(child);inputs.emplace(std::move(name),std::move(args[i]));
          }
          auto result=evaluateTaskAtom(program,atom,inputs,limit-used,outerDepth+unsigned(frames.size()-1),&controlPoll,borrowedCells);
          charge(e->span,result.steps);output+=result.output;frame.values.push_back(std::move(result.value));break;
        }
        case Action::Bind:{auto value=pop();frame.scopes.back()[s->name]=std::move(value);break;}
        case Action::Assign:{auto value=pop();local(s->name)=std::move(value);break;}
        case Action::Discard:pop();break;
        case Action::Return:leave(pop());break;
        case Action::If:{auto condition=pop();block(condition.scalar?s->body:s->alternative,true);break;}
        case Action::Loop:
          if(pop().scalar){add({Action::Statement,{},s});block(s->body,true);}break;
        case Action::ShortCircuit:{
          auto left=pop();
          if((e->text=="&&"&&!left.scalar)||(e->text=="||"&&left.scalar))frame.values.push_back(std::move(left));
          else evaluate(e->args.at(1));
          break;
        }
        case Action::StartMatch:{
          auto state=std::make_shared<MatchState>(MatchState{e,pop(),0});
          add({Action::TryMatch,{},{},std::move(state)});break;
        }
        case Action::TryMatch:{
          auto state=action.match;const auto &expression=state->expression;
          if(state->arm>=expression->arms.size())throw Error("E_MATCH","no checked match arm accepted the value",expression->span);
          const auto &selected=expression->arms[state->arm];frame.scopes.emplace_back();
          if(!pattern(selected->pattern,state->subject)){
            frame.scopes.pop_back();++state->arm;add({Action::TryMatch,{},{},state});
          }else if(selected->guard){
            add({Action::MatchGuard,{},{},state});evaluate(expression->args.at(selected->guard));
          }else arm(state);
          break;
        }
        case Action::MatchGuard:{
          auto accepted=pop();auto state=action.match;
          if(accepted.scalar)arm(state);
          else{frame.scopes.pop_back();++state->arm;add({Action::TryMatch,{},{},state});}
          break;
        }
        case Action::EndMatch:
          frame.scopes.pop_back();
          if(action.match->expression->statementMatch)frame.values.emplace_back();
          break;
        case Action::EndFinally:frame.handlers.pop_back();block(s->alternative,true);break;
        case Action::ResumeOutcome:
          if(action.deferred->error)raise(*action.deferred->error);else leave(std::move(action.deferred->value));break;
        case Action::EndTry:frame.handlers.pop_back();break;
        case Action::CatchGuard:{
          if(pop().scalar){add({Action::EndCatch});block(s->alternative,false);}
          else{auto error=*frame.caught.back();frame.scopes.pop_back();frame.caught.pop_back();raise(std::move(error));}
          break;
        }
        case Action::TypedCatchGuard:
          if(pop().scalar){add({Action::EndCatch});block(s->alternative[action.nextClause-1]->body,false);}
          else{frame.scopes.pop_back();typedClause(s,action.nextClause);}break;
        case Action::RaiseTyped:{auto value=pop();auto payload=std::make_shared<const nexrt::SourceErrorPayload>(s->errorTypeKey,std::move(value));raise(SourceException(typeName(s->type),"typed source error",s->span,std::move(payload)));break;}
        case Action::EndCatch:frame.scopes.pop_back();frame.caught.pop_back();break;
        case Action::Raise:{auto message=pop();auto code=pop();
          if(code.tag!=AV::Object||message.tag!=AV::Object||code.object->kind!=nexrt::Data::String||message.object->kind!=nexrt::Data::String)throw Error("E_TASK_TYPE","source error requires two strings",s->span);
          raise(SourceException(code.object->text,message.object->text,s->span));break;
        }
        case Action::PopScope:frame.scopes.pop_back();break;
        case Action::Finish:leave({});break;
        }
      }
      TaskTransition next;next.kind=TaskTransition::Done;next.value=returned;next.pc=used;return next;
    }catch(Error &error){
      output+=error.output;error.output=output;failed=true;frames.clear();pending=0;throw;
    }catch(const nexrt::DataError &error){
      failed=true;frames.clear();pending=0;Error located(error.code,error.message,activeSpan);located.output=output;throw located;
    }catch(...){failed=true;frames.clear();pending=0;throw;}
  }
  Impl(const Program &program,const std::string &entry,const std::vector<AV> &args,uint64_t limit,
       const AV &closure,unsigned outerDepth,size_t maximumActions,TaskControlPoll controlPoll,nexrt::CellHeap *borrowedCells):program(program),limit(limit),maximumActions(maximumActions),outerDepth(outerDepth),controlPoll(std::move(controlPoll)),borrowedCells(borrowedCells){
    if(borrowedCells&&program.sourceLanguage!=SourceLanguage::References030)throw Error("E_LANGUAGE_VERSION","borrowed AST task cells require source0.30");
    if(!program.taskPrototype)throw Error("E_TASK_STATE","AST continuation requires private checked source");
    for(const auto &function:program.functions)functions.emplace(function.name,&function);
    if(maximumActions>262144)throw Error("E_LIMIT","AST action allowance exceeds262144");
    push(program.function(entry),args,closure.tag==AV::Object?&closure:nullptr);
  }
};
TaskAstMachine::TaskAstMachine(const Program &p,const std::string &entry,const std::vector<AV> &args,uint64_t limit,
    AV closure,unsigned outerDepth,size_t maximumActions,TaskControlPoll controlPoll,nexrt::CellHeap *borrowedCells)
  :impl(std::make_unique<Impl>(p,entry,args,limit,closure,outerDepth,maximumActions,std::move(controlPoll),borrowedCells)){}
TaskAstMachine::~TaskAstMachine()=default;
TaskTransition TaskAstMachine::advance(){return impl->advance();}
void TaskAstMachine::restrictBudget(uint64_t remaining){impl->limit=impl->used+std::min(remaining,impl->limit-impl->used);}
size_t TaskAstMachine::pendingActions()const{return impl->pending;}
void TaskAstMachine::resume(uint64_t ticket,AV value){
  if(!impl->waiting||ticket!=impl->ticket)throw Error("E_TASK_STATE","AST continuation response ticket differs");
  if(!impl->kind(impl->response,value))throw Error("E_TASK_TYPE","AST continuation response kind differs",impl->activeSpan);
  impl->frames.back().values.push_back(std::move(value));impl->waiting=false;
}
void TaskAstMachine::resumeSourceException(uint64_t ticket,const SourceException &error){
  if(!supportsSourceExceptionTasks(impl->program)||!impl->waiting||ticket!=impl->ticket)throw Error("E_TASK_STATE","AST source-error response ticket differs");
  impl->incomingSource=std::make_shared<SourceException>(error);impl->waiting=false;
}
bool TaskAstMachine::finished()const{return impl->done;}
uint64_t TaskAstMachine::steps()const{return impl->used;}
const std::string &TaskAstMachine::output()const{return impl->output;}
}
