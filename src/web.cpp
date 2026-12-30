#include "nex/web.h"
#include "nex/backend.h"
#include "nex/managed_references.h"
#include "nex/task_frontend.h"
#include "nex/task_process.h"
#include "nex_task_limits.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/Program.h"
#include <algorithm>
#include <filesystem>
#include <regex>
#include <cstdlib>

namespace nex {
namespace {
// Node's ESM file URLs reject literal backslashes in POSIX paths. Vite also
// normalizes them as separators. Keep the generated project at its real path,
// but execute identical files from an owned temporary directory when needed.
class ToolDirectory {
  std::filesystem::path original,temporary;
public:
  explicit ToolDirectory(const std::filesystem::path &directory):original(std::filesystem::absolute(directory)){
#ifndef _WIN32
    namespace fs=std::filesystem;
    if(fs::weakly_canonical(original).string().find('\\')==std::string::npos)return;
    auto base=fs::canonical(fs::temp_directory_path());
    if(base.string().find('\\')!=std::string::npos)base=fs::canonical("/tmp");
    temporary=createTemporaryDirectory("nex-web",base.string());
#endif
  }
  ToolDirectory(const ToolDirectory&)=delete;
  ToolDirectory& operator=(const ToolDirectory&)=delete;
  ~ToolDirectory(){if(!temporary.empty()){std::error_code ignored;std::filesystem::remove_all(temporary,ignored);}}
  const std::filesystem::path &path()const{return temporary.empty()?original:temporary;}
  bool relocated()const{return !temporary.empty();}
  void retain(const std::string &name){
    if(!relocated())return;
    namespace fs=std::filesystem;
    fs::remove_all(original/name);
    std::error_code error;fs::rename(temporary/name,original/name,error);
    if(error){fs::copy(temporary/name,original/name,fs::copy_options::recursive|fs::copy_options::copy_symlinks);}
  }
};
void requireFunction(const Function &f,const std::vector<Type> &params,const Type &result,bool taskWorker=false,bool sourceErrors=false,bool application=false){
  if(f.effects.contains("task")&&!taskWorker&&!application)throw Error("E_TASK_UNIMPLEMENTED","the synchronous web application adapter cannot invoke task functions",f.span);
  bool effects=f.effects.empty()||(application&&std::all_of(f.effects.begin(),f.effects.end(),[](const auto &effect){return effect=="state"||effect=="task"||effect=="throw";}))||(taskWorker&&std::all_of(f.effects.begin(),f.effects.end(),[&](const auto &effect){return effect=="task"||(sourceErrors&&effect=="throw");}));
  bool valid=!f.test&&f.realm!="server"&&effects&&f.result==result&&f.params.size()==params.size();
  if(valid)for(size_t i=0;i<params.size();++i)if(f.params[i].type!=params[i])valid=false;
  if(!valid)throw Error("E_WEB_SIGNATURE","invalid web application contract for "+f.name+"; see docs/web.md",f.span);
}
void requireStructure(const Program &p,const std::string &name,const std::vector<std::pair<std::string,Type>> &fields){
  if(!p.hasStructure(name))throw Error("E_WEB_SIGNATURE","web application requires type "+name);
  const auto &s=p.structure(name);bool valid=s.fields.size()==fields.size();
  if(valid)for(size_t i=0;i<fields.size();++i)if(s.fields[i].name!=fields[i].first||s.fields[i].type!=fields[i].second)valid=false;
  if(!valid)throw Error("E_WEB_SIGNATURE","incompatible web library type "+name,s.span);
}
struct Project {std::map<std::string,std::string> files;llvm::json::Value metadata;};
std::string webProjectFile(const std::filesystem::path &path,size_t limit){
  namespace fs=std::filesystem;
  if(!fs::is_regular_file(fs::symlink_status(path))||fs::file_size(path)>limit)
    throw Error("E_WEB_BINDING","invalid, missing or oversized web project file: "+path.filename().string());
  return readFile(path.string());
}
llvm::json::Value webBindingJSON(const std::string &source,const std::string &name){
  auto parsed=llvm::json::parse(source);
  if(!parsed){
    llvm::consumeError(parsed.takeError());
    throw Error("E_WEB_BINDING","invalid JSON in "+name);
  }
  if(!parsed->getAsObject())throw Error("E_WEB_BINDING",name+" must be a JSON object");
  return std::move(*parsed);
}
void projectBrowserBindings(const std::filesystem::path &root,std::map<std::string,std::string> &files){
  namespace fs=std::filesystem;
  auto directory=root/"web",manifest=directory/"npm.json";
  if(!fs::exists(fs::symlink_status(manifest)))return;
  if(fs::is_symlink(fs::symlink_status(directory)))throw Error("E_WEB_BINDING","web project directory may not be a symlink");
  auto raw=webProjectFile(manifest,65536);
  auto spec=webBindingJSON(raw,"npm.json");
  const auto &settings=*spec.getAsObject();
  const auto *bindings=settings.getArray("bindings");
  if(settings.getString("schema")!="nex.web-npm/1"||!bindings||bindings->size()>32)
    throw Error("E_WEB_BINDING","expected nex.web-npm/1 with at most 32 bindings");
  static const std::regex packageName(R"((@[a-z0-9][a-z0-9_.-]*/)?[a-z0-9][a-z0-9_.-]*)");
  static const std::regex version(R"([0-9]+\.[0-9]+\.[0-9]+(-[a-zA-Z0-9.-]+)?)");
  static const std::regex tag(R"(binding-[a-z][a-z0-9-]{0,42})");
  static const std::regex signal(R"([a-z][a-z0-9-]{0,35})");
  static const std::regex identifier(R"([_a-zA-Z][_a-zA-Z0-9]{0,63})");
  static const std::regex sourceName(R"([a-zA-Z0-9][a-zA-Z0-9_-]{0,70}\.(ts|tsx|js|jsx))");
  auto package=webBindingJSON(files.at("package.json"),"SDK package.json");
  for(auto field:{"dependencies","devDependencies"}){
    const auto *extras=settings.getObject(field);
    if(settings.get(field)&&!extras)throw Error("E_WEB_BINDING",std::string(field)+" must be an object");
    if(!extras)continue;
    for(const auto &[key,value]:*extras){
      auto name=key.str();
      auto pin=value.getAsString();
      if(!pin||pin->size()>60||name.size()>110||!std::regex_match(name,packageName)||
         !std::regex_match(pin->str(),version)||package.getAsObject()->getObject("dependencies")->get(name)||
         package.getAsObject()->getObject("devDependencies")->get(name))
        throw Error("E_WEB_BINDING","npm extension requires a unique package with an exact version: "+name);
      (*package.getAsObject()->getObject(field))[name]=pin->str();
    }
  }
  auto lockText=webProjectFile(directory/"package-lock.json",2*1024*1024);
  auto baseline=webBindingJSON(files.at("package-lock.json"),"SDK package-lock.json");
  auto locked=webBindingJSON(lockText,"project package-lock.json");
  const auto *packages=locked.getAsObject()->getObject("packages");
  const auto *basePackages=baseline.getAsObject()->getObject("packages");
  auto *lockedRoot=packages?packages->getObject(""):nullptr;
  if(!lockedRoot||locked.getAsObject()->getInteger("lockfileVersion")!=3||
     lockedRoot->getString("name")!=package.getAsObject()->getString("name"))
    throw Error("E_WEB_BINDING","expected an npm v3 lock generated from the SDK web project");
  for(auto key:{"dependencies","devDependencies"}){
    if(!lockedRoot->get(key)||*lockedRoot->get(key)!=*package.getAsObject()->get(key))
      throw Error("E_WEB_BINDING","web package-lock.json must match declared dependencies");
  }
  for(const auto &[location,original]:*basePackages){
    if(location.str().empty())continue;
    const auto *originalPackage=original.getAsObject(),*replacement=packages->getObject(location.str());
    if(!originalPackage||!replacement)throw Error("E_WEB_BINDING","lock must retain SDK packages");
    for(auto key:{"version","resolved","integrity"})
      if(originalPackage->getString(key)!=replacement->getString(key))
        throw Error("E_WEB_BINDING","lock changed an SDK package: "+location.str());
  }
  for(const auto &[location,dependency]:*packages){
    if(location.str().empty())continue;
    const auto *item=dependency.getAsObject();
    if(location.str().find("..")!=std::string::npos||!item||item->getBoolean("link").value_or(false)||
       !item->getString("integrity")||!item->getString("resolved")||
       !item->getString("resolved")->starts_with("https://"))
      throw Error("E_WEB_BINDING","npm lock requires integrity-pinned HTTPS packages");
  }
  auto sourceRoot=directory/"bindings";
  if(!bindings->empty()&&!fs::is_directory(fs::symlink_status(sourceRoot)))
    throw Error("E_WEB_BINDING","expected a regular web/bindings directory");
  size_t sourceBytes=0,sourceCount=0;
  if(fs::is_directory(fs::symlink_status(sourceRoot)))for(const auto &entry:fs::directory_iterator(sourceRoot)){
    const auto name=entry.path().filename().string();
    if(!std::regex_match(name,sourceName)||++sourceCount>64)
      throw Error("E_WEB_BINDING","invalid source or too many web binding files: "+name);
    auto source=webProjectFile(entry.path(),262144);
    sourceBytes+=source.size();
    if(sourceBytes>1048576)throw Error("E_WEB_BINDING","web binding sources exceed 1 MiB");
    files["src/bindings/"+name]=std::move(source);
  }
  std::string code="import type { BrowserBindings } from './binding-contract.ts';\n";
  std::string exports="export const bindings: BrowserBindings = {\n";
  std::set<std::string> tags;
  for(const auto &entry:*bindings){
    const auto *item=entry.getAsObject();
    if(!item)throw Error("E_WEB_BINDING","binding must be an object");
    auto name=item->getString("tag").value_or("").str();
    auto source=item->getString("source").value_or("").str();
    auto exportName=item->getString("export").value_or("").str();
    auto *events=item->getArray("events");
    if(!std::regex_match(name,tag)||!tags.insert(name).second||
       !std::regex_match(source,sourceName)||!files.contains("src/bindings/"+source)||
       !std::regex_match(exportName,identifier)||!events||events->size()>16)
      throw Error("E_WEB_BINDING","invalid browser binding declaration for "+name);
    std::set<std::string> unique;
    for(const auto &value:*events){
      auto event=value.getAsString();
      if(!event||!std::regex_match(event->str(),signal)||!unique.insert(event->str()).second)
        throw Error("E_WEB_BINDING","invalid or repeated event for "+name);
    }
    auto local="component"+std::to_string(tags.size());
    code+="import { "+exportName+" as "+local+" } from './bindings/"+source+"';\n";
    exports+="  \""+name+"\": { component: "+local+", events: "+json(llvm::json::Value(llvm::json::Array(*events)),false)+" },\n";
  }
  files["src/browser-bindings.ts"]=code+exports+"};\n";
  files["package.json"]=json(package)+"\n";
  files["package-lock.json"]=std::move(lockText);
  files["nex-browser-bindings.json"]=std::move(raw);
  files["public/THIRD_PARTY_NOTICES.txt"]+="\n"+webProjectFile(directory/"npm-notices.txt",1048576);
}
Project prepare(const Program &p){
  auto attribute=Type::record("std::web::Attribute"),binding=Type::record("std::web::Binding"),event=Type::record("std::web::Event"),view=Type::record("std::web::View");
  requireStructure(p,attribute.name,{{"name",Type::Str},{"value",Type::Str}});
  requireStructure(p,binding.name,{{"event",Type::Str},{"action",Type::Str}});
  requireStructure(p,event.name,{{"name",Type::Str},{"value",Type::Str},{"path",Type::Str}});
  requireStructure(p,view.name,{{"tag",Type::Str},{"text",Type::Str},{"attributes",Type::list(attribute)},{"events",Type::list(binding)},{"children",Type::list(view)}});
  const auto &initial=p.function("initial"),&update=p.function("update"),&render=p.function("view"),&title=p.function("title");
  if(initial.result==Type::Unit)throw Error("E_WEB_SIGNATURE","initial() must return application state",initial.span);
  auto state=initial.result;
  std::map<std::string,std::string> entries={{"initial",initial.name},{"update",update.name},{"view",render.name},{"title",title.name}};
  const Function *commands=nullptr,*workerCompute=nullptr,*workerCommands=nullptr;
  for(const auto &f:p.functions)if(f.owner==p.module){
    if(f.localName=="commands")commands=&f;
    if(f.localName=="worker_compute")workerCompute=&f;
    if(f.localName=="worker_commands")workerCommands=&f;
  }
  // A new nominal command type opts into this host contract. Old applications
  // may already use either name for an ordinary helper; keep those valid.
  bool workerContract=workerCommands&&workerCommands->result.kind==Type::List&&workerCommands->result.element->kind==Type::Record&&p.structure(workerCommands->result.element->name).templateName=="std::worker::Command";
  if(!workerContract){workerCompute=nullptr;workerCommands=nullptr;}
  else if(!workerCompute)throw Error("E_WEB_SIGNATURE","typed worker_commands requires worker_compute");
  std::set<std::string> applicationRoots={initial.name,update.name,render.name,title.name};
  if(commands)applicationRoots.insert(commands->name);
  if(workerContract)applicationRoots.insert(workerCommands->name);
  bool owned=p.sourceLanguage==SourceLanguage::References030&&usesManagedReferences(p,applicationRoots);
  if(p.sourceLanguage==SourceLanguage::References030)for(const auto &name:applicationRoots)owned|=usesTaskEffects(p,name);
  requireFunction(initial,{},state,false,false,owned);requireFunction(update,{state,event},state,false,false,owned);
  requireFunction(render,{state},view,false,false,owned);requireFunction(title,{},Type::Str,false,false,owned);
  llvm::json::Value workerInput=nullptr,workerOutput=nullptr;
  if(workerCompute){
    if(workerCompute->params.size()!=1)throw Error("E_WEB_SIGNATURE","worker_compute requires one wire input",workerCompute->span);
    const auto &input=workerCompute->params[0].type;
    requireFunction(*workerCompute,{input},workerCompute->result,true,isPublicSourceExceptionLanguage(p.sourceLanguage));
    try{workerInput=wireSchema(p,input);workerOutput=wireSchema(p,workerCompute->result);}
    catch(const Error &e){throw Error("E_WEB_SIGNATURE",std::string("worker_compute requires wire input/output: ")+e.message,workerCompute->span);}
    if(workerCommands->result.kind!=Type::List||workerCommands->result.element->kind!=Type::Record)throw Error("E_WEB_SIGNATURE","worker_commands must return list<worker::Command<Input>>",workerCommands->span);
    auto command=*workerCommands->result.element;const auto &s=p.structure(command.name);
    if(s.templateName!="std::worker::Command"||s.typeArguments!=std::vector<Type>{input})throw Error("E_WEB_SIGNATURE","worker command input must match worker_compute",workerCommands->span);
    requireStructure(p,command.name,{{"kind",Type::Str},{"id",Type::Str},{"input",Type::result(input)},{"action",Type::Str},{"timeout_ms",Type::I64}});
    requireFunction(*workerCommands,{state,state,event},Type::list(command),false,false,owned);entries["worker_commands"]=workerCommands->name;
  }
  if(commands){
    auto command=Type::record("std::net::Command");
    requireStructure(p,command.name,{{"kind",Type::Str},{"id",Type::Str},{"method",Type::Str},{"path",Type::Str},{"body",Type::Str},{"token",Type::Str},{"action",Type::Str},{"timeout_ms",Type::I64}});
    requireStructure(p,"std::net::Response",{{"id",Type::Str},{"status",Type::I64},{"body",Type::result(Type::Str)}});
    requireFunction(*commands,{state,state,event},Type::list(command),false,false,owned);entries["commands"]=commands->name;
  }
  auto module=owned?emitManagedApplicationTypeScript(p,entries):emitTypeScriptDelivery(p,entries);
  if(module.asynchronous&&!owned)throw Error("E_TASK_UNIMPLEMENTED","the synchronous web application adapter cannot retain reachable task callables");
  auto wireAppend=[&](std::string text){
    if(owned){size_t at=0;while((at=text.find("nex.",at))!=std::string::npos){text.replace(at,4,"host.");at+=5;}}
    module.source+=text;
  };
  // Names used by the renderer are explicit aliases; the source retains qualified nominal identities.
  if(!owned){
  module.source+="\nexport type State = ReturnType<typeof "+nativeSymbol(initial.name)+">;\nexport type View = ReturnType<typeof "+nativeSymbol(render.name)+">;\nexport type Event = Parameters<typeof "+nativeSymbol(update.name)+">[1];\n";
  module.source+="export function makeEvent(name: string, value: string, path: string): Event {\n  return nex.record<Event>('std::web::Event', [['name', nex.string(name)], ['value', nex.string(value)], ['path', nex.string(path)]]);\n}\n";
  if(commands)module.source+="export type Command = ReturnType<typeof "+nativeSymbol(commands->name)+">[number];\n";
  else module.source+="export type Command = nex.RecordValue & { readonly kind: string; readonly id: string; readonly method: string; readonly path: string; readonly body: string; readonly token: string; readonly action: string; readonly timeout_ms: bigint };\nexport function commands(_before: State, _after: State, _event: Event): ReadonlyArray<Command> { return nex.list<Command>([]); }\n";
  }
  wireAppend("export function makeResponseEvent(action: string, id: string, status: number, body: string, code: string, message: string, path: string): Event {\n  const payload = (content: nex.Result<string>) => nex.record('std::net::Response', [['id', nex.string(id)], ['status', nex.checked(BigInt(status))], ['body', content]]);\n  let encoded: string;\n  try { encoded = nex.encodeJSON(payload(code ? nex.err<string>(nex.string(code), nex.string(message)) : nex.ok(nex.string(body)))); }\n  catch (error) {\n    if (!(error instanceof nex.NexError) || error.code !== 'E_JSON') throw error;\n    encoded = nex.encodeJSON(payload(nex.err<string>('E_LIMIT', 'Response envelope exceeds wire limits')));\n  }\n  return makeEvent(action, encoded, path);\n}\n");
  std::map<std::string,std::string> files;
  module.source+="\nexport const workerEnabled = "+std::string(workerCompute?"true":"false")+";\n";
  if(workerCompute){
    if(!owned)module.source+="export type WorkerCommand = ReturnType<typeof "+nativeSymbol(workerCommands->name)+">[number];\n";
    auto worker=emitTypeScriptDelivery(p,{{"compute",workerCompute->name}});
    // Each dedicated worker owns one root scheduler. Only wire values cross
    // the host boundary; scopes/futures/channels remain inside that scheduler.
    auto compute=nativeSymbol(workerCompute->name);
    auto execution=worker.asynchronous?(isTypedSourceErrorLanguage(p.sourceLanguage)?"task.runTypedSourceErrors(task.call(() => "+compute+"(input)), sourceErrorContracts)":worker.privateSourceExceptions?"task.runSourceErrors(task.call(() => "+compute+"(input)), error => sourceException.details(error) !== undefined)":"task.run(task.call(() => "+compute+"(input)))"):compute+"(input)";
    if(worker.privateSourceExceptions)
      worker.source+="\nexport async function execute(input: Parameters<typeof "+compute+">[0]) { try { return await "+execution+"; } catch (error) { if (sourceException.details(error) !== undefined) throw new nex.NexError('E_SOURCE_EXCEPTION', 'Uncaught NEX source exception'); throw error; } }\n";
    else worker.source+="\nexport function execute(input: Parameters<typeof "+compute+">[0]) { return "+execution+"; }\n";
    if(worker.asynchronous||worker.privateSourceExceptions){
      files["src/nex-task-runtime.ts"]=readFile(resourceFile("web/nex-task-runtime.ts"));
      files["src/nex-source-exception-runtime.ts"]=readFile(resourceFile("web/nex-source-exception-runtime.ts"));
    }
    files["src/worker-program.ts"]=worker.source;
    files["nex-worker-map.json"]=json(worker.mapping)+"\n";
    files["src/worker-contract.ts"]="import type { Schema } from './nex-runtime.ts';\nexport const inputSchema: Schema = "+json(workerInput,false)+";\nexport const outputSchema: Schema = "+json(workerOutput,false)+";\n";
    files["src/workers.ts"]=readFile(resourceFile("web/workers.ts"));
    files["src/worker-entry.ts"]=readFile(resourceFile("web/worker-entry.ts"));
  }else{
    if(!owned)module.source+="export type WorkerCommand = nex.RecordValue & { readonly kind: string; readonly id: string; readonly input: nex.Result<nex.Value>; readonly action: string; readonly timeout_ms: bigint };\nexport function worker_commands(_before: State, _after: State, _event: Event): ReadonlyArray<WorkerCommand> { return []; }\n";
    files["src/workers.ts"]="import type { WorkerCommand } from './program.ts';\nexport class WorkerRunner { constructor(_deliver: (action: string, id: string, body: string, code: string, message: string) => void) {} validate(_commands: ReadonlyArray<WorkerCommand>): void {} run(_commands: ReadonlyArray<WorkerCommand>): void {} close(): void {} }\n";
  }
  if(workerCompute)module.source+="import { outputSchema as workerOutputSchema } from './worker-contract.ts';\n";
  wireAppend("export function makeWorkerResponseEvent(action: string, id: string, body: string, code: string, message: string, path: string): Event {\n  const value: nex.Result<nex.Value> = "+std::string(workerCompute?"code ? nex.err(code, message) : nex.decodeJSON<nex.Value>(body, workerOutputSchema)":"nex.err('E_WORKER', 'No worker handler configured')")+";\n");
  // Wire input is already checked by the runner. Encode the response envelope
  // without parsing numeric wire strings into JavaScript Number values.
  wireAppend("  let encoded: string;\n  try { encoded = nex.encodeJSON(nex.record('std::worker::Response', [['id', id], ['value', value]])); }\n  catch (error) {\n    if (!(error instanceof nex.NexError) || error.code !== 'E_JSON') throw error;\n    encoded = nex.encodeJSON(nex.record('std::worker::Response', [['id', id], ['value', nex.err('E_LIMIT', 'Worker response envelope exceeds wire limits')]]));\n  }\n  return makeEvent(action, encoded, path);\n}\n");
  files["src/program.ts"]=module.source;
  files["src/nex-runtime.ts"]=readFile(resourceFile("web/nex-runtime.ts"));
  files["src/nex-bytes.ts"]=readFile(resourceFile("web/nex-bytes.ts"));
  if(module.privateSourceExceptions||module.asynchronous){
    files["src/nex-task-runtime.ts"]=readFile(resourceFile("web/nex-task-runtime.ts"));
    files["src/nex-source-exception-runtime.ts"]=readFile(resourceFile("web/nex-source-exception-runtime.ts"));
  }
  if(owned)for(const auto *name:{"nex-managed-heap.ts","nex-managed-context.ts","nex-managed-runtime.ts","nex-managed-task-runtime.ts","nex-managed-application.ts"})files["src/"+std::string(name)]=readFile(resourceFile("web/"+std::string(name)));
  files["nex-map.json"]=json(module.mapping)+"\n";
  const std::vector<std::string> rootFiles={"package.json","package-lock.json","tsconfig.json","vite.config.js","playwright.config.js","index.html"};
  for(const auto &file:rootFiles)files[file]=readFile(resourceFile("web/"+file));
  files["src/app.tsx"]=readFile(resourceFile(owned?"web/managed-app.tsx":"web/app.tsx"));
  for(const auto &file:{"renderer.tsx","components.tsx","net.ts","urls.ts","app.css","vite-env.d.ts"})files["src/"+std::string(file)]=readFile(resourceFile("web/"+std::string(file)));
  if(!p.path.empty()){
    auto base=std::filesystem::path(p.path);
    auto root=base.has_parent_path()?base.parent_path():std::filesystem::current_path();
    auto customIndex=root/"web"/"index.html";
    if(std::filesystem::is_regular_file(customIndex)){
      auto html=readFile(customIndex.string());
      if(html.size()>262144)throw Error("E_UI","application index.html exceeds 262144 bytes");
      files["index.html"]=std::move(html);
    }
    auto customComponents=root/"web"/"components.tsx";
    if(std::filesystem::is_regular_file(customComponents)){
      auto source=readFile(customComponents.string());
      if(source.size()>262144)throw Error("E_UI","application components exceed 262144 bytes");
      files["src/components.tsx"]=std::move(source);
    }
    auto custom=root/"web"/"app.css";
    if(std::filesystem::is_regular_file(custom)){
      auto css=readFile(custom.string());
      if(css.size()>262144)throw Error("E_UI","application stylesheet exceeds 262144 bytes");
      files["src/app.css"]=std::move(css);
    }
    auto publicRoot=root/"web"/"public";
    if(std::filesystem::is_symlink(std::filesystem::symlink_status(publicRoot)))
      throw Error("E_UI","application public directory may not be a symlink");
    if(std::filesystem::is_directory(publicRoot)){
      size_t count=0,total=0;
      for(const auto &entry:std::filesystem::recursive_directory_iterator(publicRoot)){
        auto status=entry.symlink_status();
        if(std::filesystem::is_symlink(status))throw Error("E_UI","application asset may not be a symlink");
        if(!std::filesystem::is_regular_file(status))continue;
        if(++count>256)throw Error("E_UI","application asset count exceeds 256");
        auto relative=entry.path().lexically_relative(publicRoot).generic_string();
        if(relative.empty()||relative.find("..")!=std::string::npos)throw Error("E_UI","invalid application asset path");
        auto name="public/"+relative;
        if(files.contains(name)||name=="public/THIRD_PARTY_NOTICES.txt")throw Error("E_UI","application asset collides with a generated file");
        auto bytes=readFile(entry.path().string());
        if(bytes.size()>1048576||total+bytes.size()>4194304)throw Error("E_UI","application assets exceed their size limit");
        total+=bytes.size();files[name]=std::move(bytes);
      }
    }
  }
  files["tests/smoke.spec.js"]=readFile(resourceFile("web/smoke.spec.js"));
  files["public/THIRD_PARTY_NOTICES.txt"]=readFile(resourceFile("web/THIRD_PARTY_NOTICES.txt"));
  files["src/binding-contract.ts"]=readFile(resourceFile("web/binding-contract.ts"));
  files["src/browser-bindings.ts"]="import type { BrowserBindings } from './binding-contract.ts';\nexport const bindings: BrowserBindings = {};\n";
  if(!p.path.empty()){
    auto entry=std::filesystem::path(p.path);
    projectBrowserBindings(entry.has_parent_path()?entry.parent_path():std::filesystem::current_path(),files);
  }
  files["README.md"]="# Generated NEX web application\n\nEdit NEX sources and regenerate this directory.\n\nRun `npm ci --ignore-scripts`, `npm run build`, then `npm run preview`.\nThe `dist` directory contains the client application; configure SPA route fallback to index.html.\nNo NEX compiler or model is needed to serve/run the result.\n\nOptional pure commands(before, after, event) describes bounded same-origin /api/ requests and cancellation using std/net.nex. Responses return as typed JSON in ordinary web events. Configure credentials at runtime; no token is bundled by NEX. Serve this dist with the native HTTP server's --static option for a same-origin API. See the installed web/server guides for contracts and limits.\n";
  llvm::json::Object hashes;for(const auto &[name,text]:files)hashes[name]=hash(text);
  llvm::json::Value fileHashes=std::move(hashes);auto key=hash(json(fileHashes,false));
  llvm::json::Value metadata=llvm::json::Object{{"schema",isTypedSourceErrorLanguage(p.sourceLanguage)?"nex.web/2":"nex.web/1"},{"language",programLanguage(p)},{"revision",revision(p)},{"key",key},{"files",std::move(fileHashes)}};
  return {std::move(files),std::move(metadata)};
}
void materialize(const Project &project,const std::filesystem::path &directory){
  for(const auto &[name,text]:project.files)writeFile((directory/name).string(),text);
  writeFile((directory/"nex-web.json").string(),json(project.metadata)+"\n");
}
llvm::json::Value distHashes(const std::filesystem::path &directory){
  namespace fs=std::filesystem;
  llvm::json::Object result;
  if(!fs::is_directory(fs::symlink_status(directory))||
     !fs::is_regular_file(fs::symlink_status(directory/"index.html")))return nullptr;
  for(const auto &file:fs::recursive_directory_iterator(directory)){
    auto status=file.symlink_status();
    if(fs::is_directory(status))continue;
    if(!fs::is_regular_file(status))return nullptr;
    result[file.path().lexically_relative(directory).generic_string()]=hash(readFile(file.path().string()));
  }
  return result;
}
}
ProcessResult runTypeScriptTest(const WebModule &module,const std::string &directory,unsigned timeout,const nexrt::TaskExecutionLimits *limits){
  const auto *managedMap=module.mapping.getAsObject();
  if(module.managedReferences&&(!managedMap||managedMap->getString("schema")!=(module.asynchronous?"nex.typescript-map/4":"nex.typescript-map/3")||!managedMap->getObject("host_entry_contracts")))throw Error("E_CELL_BACKEND","private managed modules use their dedicated main evaluation envelope, not the public entry test adapter");
  namespace fs=std::filesystem;
  if(limits&&!nexrt::validTaskExecutionLimits(*limits))throw Error("E_OPTION","invalid TypeScript task execution limits");
  std::string taskOptions;
  if(limits)taskOptions=", {steps: "+std::to_string(limits->steps)+", timeoutMs: "+std::to_string(limits->timeoutMs)+", workers: "+std::to_string(limits->workers)+"}";
  auto folder=fs::absolute(directory);writeWebModule(module,folder.string());
  writeFile((folder/"package.json").string(),"{\"type\":\"module\"}\n");
  const bool typed=module.mapping.getAsObject()&&isTypedSourceErrorVersion(module.mapping.getAsObject()->getString("language").value_or(""));
  const std::string sourceRunner=typed?"import { sourceErrorContracts } from './program.ts';\nawait task.runTypedSourceErrors(task.call(() => entry()), sourceErrorContracts":
    "import * as sourceException from './nex-source-exception-runtime.ts';\nawait task.runSourceErrors(task.call(() => entry()), error => sourceException.details(error) !== undefined";
  const auto managedRunner="import { entry } from './program.ts';\nawait entry("+(taskOptions.empty()?std::string{}:taskOptions.substr(2))+");\n";
  writeFile((folder/"test.ts").string(),module.managedReferences&&module.asynchronous?managedRunner:module.asynchronous?
    "import { entry } from './program.ts';\nimport * as task from './nex-task-runtime.ts';\n"+std::string(module.privateSourceExceptions?sourceRunner:"await task.run(task.call(() => entry())")+taskOptions+");\n":
    "import { entry } from './program.ts';\nentry();\n");
  ToolDirectory runner(folder);
  if(runner.relocated())for(const auto *name:{"program.ts","nex-runtime.ts","nex-bytes.ts","nex-map.json","package.json","test.ts"})
    fs::copy_file(folder/name,runner.path()/name);
  if(runner.relocated()&&module.managedReferences){
    for(const auto *name:{"nex-managed-heap.ts","nex-managed-context.ts","nex-managed-runtime.ts"})fs::copy_file(folder/name,runner.path()/name);
    if(module.asynchronous)for(const auto *name:{"nex-managed-task-runtime.ts","nex-task-runtime.ts","nex-source-exception-runtime.ts"})fs::copy_file(folder/name,runner.path()/name);
  }else if(runner.relocated()&&(module.asynchronous||module.privateSourceExceptions))for(const auto *name:{"nex-task-runtime.ts","nex-source-exception-runtime.ts"})fs::copy_file(folder/name,runner.path()/name);
  const char *node=std::getenv("NEX_NODE");
  return capture({node?node:"node","--experimental-strip-types","--no-warnings",(runner.path()/"test.ts").string()},timeout);
}
llvm::json::Value previewWebApp(const std::string &directory,const std::vector<std::string> &arguments,unsigned timeout,bool machine){
  namespace fs=std::filesystem;
  if(!fs::is_regular_file(fs::path(directory)/"dist/index.html"))throw Error("E_WEB_TOOL","preview requires a completed web distribution");
  ToolDirectory runner(directory);
  if(runner.relocated())fs::copy(directory,runner.path(),fs::copy_options::recursive|fs::copy_options::copy_symlinks);
  const char *npm=std::getenv("NEX_NPM");
  std::vector<std::string> command{npm?npm:"npm","--prefix",runner.path().string(),"run","preview","--","--host","127.0.0.1"};
  command.insert(command.end(),arguments.begin(),arguments.end());
  if(!machine){auto code=execute(command);return llvm::json::Object{{"exit_code",code},{"ok",code==0}};}
  auto logs=createTemporaryDirectory("nex-web-preview");
  try{
    auto child=runTaskProcess(command,runner.path().string(),{},timeout,logs);fs::remove_all(logs);
    auto code=child.timedOut?124:child.outputLimit?125:child.process.code;
    return llvm::json::Object{{"ok",code==0},{"exit_code",code},{"stdout",child.process.output},{"stderr",child.process.errors},
      {"timed_out",child.timedOut},{"output_limit",child.outputLimit},{"interrupted",child.interrupted}};
  }catch(...){fs::remove_all(logs);throw;}
}
llvm::json::Value inspectWebApp(const Program &p){return prepare(p).metadata;}
llvm::json::Value generateWebApp(const Program &p,const std::string &directory){
  namespace fs=std::filesystem;
  auto project=prepare(p);fs::path output=fs::absolute(directory);
  if(fs::exists(output)&&(!fs::is_directory(output)||!fs::is_empty(output)))throw Error("E_EXISTS","web generation requires a new or empty directory");
  materialize(project,output);(*project.metadata.getAsObject())["directory"]=output.string();return std::move(project.metadata);
}
llvm::json::Value buildWebApp(const Program &p,const std::string &directory,const std::string &profile){
  namespace fs=std::filesystem;
  if(profile!="debug"&&profile!="profile"&&profile!="release")throw Error("E_OPTION","profile must be debug, profile or release");
  auto project=prepare(p);
  const char *nodeOverride=std::getenv("NEX_NODE"),*npmOverride=std::getenv("NEX_NPM"),*cacheOverride=std::getenv("NEX_NPM_CACHE");
  std::string node=nodeOverride?nodeOverride:"node",npm=npmOverride?npmOverride:"npm";
  std::vector<std::string> npmCommand{npm};
#ifdef _WIN32
  // npm.cmd is a shell launcher, not a PE executable. Invoke the installed
  // JavaScript CLI through Node with literal arguments and no shell quoting.
  if(!llvm::StringRef(fs::path(npm).extension().string()).equals_insensitive(".exe")){
    auto found=llvm::sys::findProgramByName(node);if(!found)throw Error("E_WEB_TOOL","cannot locate Windows Node.js");
    auto selected=llvm::sys::findProgramByName(npm);
    auto cli=npmOverride?fs::absolute(selected?*selected:npm):fs::path(*found).parent_path()/"node_modules/npm/bin/npm-cli.js";
    if(llvm::StringRef(cli.filename().string()).equals_insensitive("npm")||
       llvm::StringRef(cli.extension().string()).equals_insensitive(".cmd")||
       llvm::StringRef(cli.extension().string()).equals_insensitive(".bat"))cli=cli.parent_path()/"node_modules/npm/bin/npm-cli.js";
    if(!fs::is_regular_file(cli))throw Error("E_WEB_TOOL","Windows npm requires its installed npm-cli.js or an explicit NEX_NPM JavaScript/native executable path");
    npmCommand={node,cli.string()};
  }
#endif
  auto npmArgs=[&](std::initializer_list<std::string> arguments){auto selected=npmCommand;selected.insert(selected.end(),arguments);return selected;};
  auto nodeVersion=capture({node,"--version"}),npmVersion=capture(npmArgs({"--version"}));
  if(nodeVersion.code||npmVersion.code)throw Error("E_WEB_TOOL","cannot identify Node.js/npm");
  const char *relative=std::getenv("NEX_WEB_RELATIVE_ASSETS");
  const bool localAssets=relative && std::string_view(relative)=="1";
  auto key=hash(project.metadata.getAsObject()->getString("key")->str()+profile+nodeVersion.output+npmVersion.output+
                (localAssets?":relative-assets":""));
  auto folder=fs::absolute(fs::path(directory)/key/"web"),dist=folder/"dist",marker=folder/"complete-web.json";
  bool cached=false;
  if(fs::is_regular_file(marker)){
    auto parsed=llvm::json::parse(readFile(marker.string()));
    if(parsed&&parsed->getAsObject()&&parsed->getAsObject()->getString("key")==key&&parsed->getAsObject()->get("dist")){
      auto actual=distHashes(dist);cached=!actual.getAsNull()&&actual==*parsed->getAsObject()->get("dist");
    }else if(!parsed)llvm::consumeError(parsed.takeError());
  }
  if(!cached){
    fs::remove_all(folder/"public");
    fs::remove_all(dist);
    materialize(project,folder);
    ToolDirectory runner(folder);
    if(runner.relocated())materialize(project,runner.path());
    auto cache=cacheOverride?std::string(cacheOverride):(fs::absolute(directory)/"npm-cache").string();
    auto install=capture(npmArgs({"--prefix",runner.path().string(),"ci","--ignore-scripts","--no-audit","--no-fund","--cache",cache}),180);
    if(install.code)throw Error("E_WEB_TOOL","npm ci failed:\n"+install.output+install.errors);
    auto command=npmArgs({"--prefix",runner.path().string(),"run","build"});
    if(profile!="release")command.insert(command.end(),{"--","--mode","nex-"+profile});
    auto built=capture(command,180);if(built.code)throw Error("E_WEB_TOOL","TypeScript/Vite build failed:\n"+built.output+built.errors);
    runner.retain("dist");runner.retain("node_modules");
    auto hashes=distHashes(dist);if(hashes.getAsNull())throw Error("E_WEB_TOOL","Vite did not produce dist/index.html");
    writeFile(marker.string(),json(llvm::json::Object{{"key",key},{"dist",std::move(hashes)}})+"\n");
  }
  return llvm::json::Object{{"schema","nex.web-build/1"},{"ok",true},{"directory",folder.string()},{"dist",dist.string()},{"revision",revision(p)},{"build_key",key},{"profile",profile},{"cached",cached},{"node",nodeVersion.output},{"npm",npmVersion.output}};
}
}
