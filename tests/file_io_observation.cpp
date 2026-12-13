#include "nex_files.h"
#include "nex_task_file_stream.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
using namespace nexrt;
namespace fs=std::filesystem;
namespace {
void require(bool value,const char *message){if(!value)throw std::runtime_error(message);}
template<class F>void rejects(const std::string &code,F action){try{action();}catch(const DataError &e){require(e.code==code,"unexpected file host diagnostic");return;}throw std::runtime_error("file host operation unexpectedly succeeded");}
std::string read(const fs::path &p){std::ifstream stream(p,std::ios::binary);return {std::istreambuf_iterator<char>(stream),{}};}
void write(const fs::path &p,const std::string &text){std::ofstream stream(p,std::ios::binary);stream<<text;}
}
int main(){try{
 auto root=fs::canonical(fs::temp_directory_path())/("nex-file-observation-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));require(fs::create_directory(root),"cannot create file observer fixture");
 struct Cleanup {fs::path root;~Cleanup(){fs::remove_all(root);}} cleanup{root};write(root/"input","abcdef");write(root/"output","original");size_t cases=0;
 {
  auto original=nexrt::string("slice-🙂");
  auto view=ByteData::utf8View(original);
  require(view.view().data()==reinterpret_cast<const uint8_t*>(original->text.data()),"UTF-8 view copied string");
  original.reset();
  require(view.slice(6,4).at(0)==240,"UTF-8 view lost storage");
  TextFiles files(root.string(),true);
  write(root/"pages",std::string(196609,'x'));
  require(files.mapReadOnly("pages",-1,1).object->text=="E_BOUNDS","negative mapping offset");
  require(files.mapReadOnly("pages",196609,1).object->text=="E_BOUNDS","mapping beyond end");
  require(files.mapReadOnly("pages",0,1048577).object->text=="LIMIT","oversize mapping");
  require(files.mapReadOnly("pages",196609,0).object->kind==Data::Success,"empty EOF mapping");
#ifndef _WIN32
  require(files.mapReadOnly("pages",7,32).object->text=="E_MAP_MUTABLE","mapped a truncatable file");
#ifdef __APPLE__
  TextFiles system("/usr/bin",false);
  auto rom=system.mapReadOnly("true",29,64);
  if(rom.object->kind==Data::Success){
    auto retained=byteBuffer(rom.object->values[0].object).slice(31,33);
    rom=Value();
    require(retained.at(0)==uint8_t(read("/usr/bin/true").at(60)),"mapped slice lost its owner");
  }else require(rom.object->text=="E_MAP_MUTABLE","unexpected mapping failure");
#endif
#else
  {
    auto mapped=files.mapReadOnly("pages",7,32);
    require(mapped.object->kind==Data::Success,"file view creation failed");
    require(byteBuffer(mapped.object->values[0].object).at(31)=='x',"unaligned mapped byte");
  }
#endif
  auto result=files.readBytes("pages");
  require(result.object->kind==Data::Success,"mapped read failed");
  auto window=byteBuffer(result.object->values.at(0).object).slice(65535,131074);
  result=Value();
  write(root/"pages","now shorter");
  require(window.at(0)=='x'&&window.at(131073)=='x',"file edits changed a retained slice");
  require(window.set(0,33).at(0)==33 && window.at(0)=='x',"mapped slice mutation leaked");
  write(root/"pages",std::string(196609,'y'));
  auto stream=files.open("pages",FileMode::Read);
  stream.seek(1);
  auto part=stream.read(131072);
  stream.close();write(root/"pages","");
  require(part.length()==131072&&part.at(131071)=='y',"stream view failed after close");
  ++cases;
 }
 {
  TextFiles files(root.string(),true);auto f=files.open("input",FileMode::Read);auto bytes=f.read(3);require(std::string(reinterpret_cast<const char*>(bytes.view().data()),bytes.view().size())=="abc","default observer changed read");require(f.close()&&!f.close(),"default observer changed close");++cases;
 }
 {
  std::optional<FileResource> f;bool observed=false;TextFiles files(root.string(),true,[&](const FileIOEvent &event){if(event.operation==FileIOOperation::Read&&event.phase==FileIOPhase::After){observed=true;require(event.result==3&&event.error==0,"read observer lacks actual syscall result");require(f->close(),"reentrant close failed");}});
  auto domain=files.resourceScope(1);f=files.openIn(domain,"input",FileMode::Read);rejects("E_RESOURCE_CLOSED",[&]{f->read(3);});require(observed&&domain.used()==0,"reentrant close did not retire physical lease");++cases;
 }
 {
  ResourceDomain *selected=nullptr;bool after=false;TextFiles files(root.string(),true,[&](const FileIOEvent &event){if(event.operation!=FileIOOperation::Write)return;if(event.phase==FileIOPhase::Before)selected->revoke();else after=true;});
  auto domain=files.resourceScope(1);selected=&domain;auto f=files.openIn(domain,"output",FileMode::Append);rejects("E_RESOURCE_SCOPE",[&]{f.write(ByteBuffer::copy(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>("!"),1)));});require(!after&&read(root/"output")=="original"&&domain.used()==0,"revoked before-write observer allowed IO");++cases;
 }
 {
  ResourceDomain *selected=nullptr;TextFiles files(root.string(),true,[&](const FileIOEvent &event){if(event.operation==FileIOOperation::OpenWrite&&event.phase==FileIOPhase::Before)selected->revoke();});
  auto domain=files.resourceScope(1);selected=&domain;rejects("E_RESOURCE_SCOPE",[&]{files.openIn(domain,"output",FileMode::WriteTruncate);});require(read(root/"output")=="original"&&domain.used()==0,"revoked before-open observer allowed truncation");++cases;
 }
 {
  TextFiles a(root.string(),true),b(root.string(),true);auto unrelated=b.resourceScope(1);FileScope valid(a);
  rejects("CAPABILITY",[&]{FileScope invalid(a,unrelated);});auto grant=captureFileReadGrant(false);require(grant.lease("input").read().size()==6,"wrong-scope refusal corrupted lexical grant");++cases;
 }
 {
  TextFiles files(root.string(),true);auto domain=files.resourceScope(1);FileScope scope(files,domain);auto f=fileOpen("input",FileMode::Read,false);
  rejects("E_RESOURCE_LIMIT",[&]{fileOpen("input",FileMode::Read,false);});require(domain.used()==1&&f.close()&&domain.used()==0,"explicit domain quota differs");auto next=fileOpen("input",FileMode::Read,false);require(next.close(),"settled quota not reusable");++cases;
 }
 {
  TextFiles files(root.string(),true);auto domain=files.resourceScope(1);FileScope scope(files,domain);auto grant=captureFileReadGrant(false);domain.revoke();rejects("E_RESOURCE_SCOPE",[&]{grant.check();});require(domain.used()==0,"revoked captured grant acquired quota");++cases;
 }
 {
  size_t events=0;TextFiles files(root.string(),false,[&](const FileIOEvent &){++events;});auto domain=files.resourceScope(1);FileScope scope(files,domain);
  rejects("CAPABILITY",[&]{fileOpen("output",FileMode::WriteTruncate,false);});require(events==0&&domain.used()==0&&read(root/"output")=="original","scoped observer upgraded readonly grant");++cases;
 }
 {
  bool observed=false;TextFiles files(root.string(),true,[&](const FileIOEvent &event){if(event.operation==FileIOOperation::Read&&event.phase==FileIOPhase::After){observed=true;throw std::runtime_error("explicit trusted observer failure");}});auto domain=files.resourceScope(1);auto f=files.openIn(domain,"input",FileMode::Read);
  rejects("E_TASK_HOST",[&]{f.read(3);});
  require(observed&&f.close()&&domain.used()==0,"observer exception retained the physical file");++cases;
 }
 {
  ResourceDomain *selected=nullptr;TextFiles files(root.string(),true,[&](const FileIOEvent &event){if(event.operation==FileIOOperation::Read&&event.phase==FileIOPhase::After)selected->revoke();});auto domain=files.resourceScope(1);selected=&domain;auto f=files.openIn(domain,"input",FileMode::Read);
  {auto prepared=PreparedTaskFileStream::read(f,3);TaskExternalResult raw;bool failed=false;
   try{prepared.operation()->run(TaskExternalControl{});}catch(const DataError &e){failed=true;require(e.code=="E_RESOURCE_SCOPE","physical read lost revocation");raw.errorCode=e.code;raw.errorMessage=e.what();}
   require(failed,"revoked physical read succeeded");rejects("E_RESOURCE_SCOPE",[&]{prepared.admit(raw);});rejects("E_TASK_STATE",[&]{prepared.admit(raw);});
  }
  require(domain.used()==0,"failed stream admission retained its physical quota");++cases;
 }
 {
  ResourceDomain *selected=nullptr;TextFiles files(root.string(),true,[&](const FileIOEvent &event){if(event.operation==FileIOOperation::OpenRead&&event.phase==FileIOPhase::After)selected->revoke();});auto domain=files.resourceScope(1);selected=&domain;auto cleanup=std::make_shared<ResourceExecutor>();
  {FileScope scope(files,domain);auto grant=captureFileReadGrant(false);PreparedTaskFileOpen prepared(grant.openRead("input"),{},cleanup);TaskExternalResult raw;bool failed=false;
   try{prepared.operation()->run(TaskExternalControl{});}catch(const DataError &e){failed=true;require(e.code=="E_RESOURCE_SCOPE","physical open lost revocation");raw.errorCode=e.code;raw.errorMessage=e.what();}
   require(failed,"revoked physical open succeeded");rejects("E_RESOURCE_SCOPE",[&]{prepared.admit(raw);});rejects("E_TASK_STATE",[&]{prepared.admit(raw);});
  }
  cleanup->drain();require(domain.used()==0&&cleanup->stats().resources==0,"failed open admission retained cleanup/quota");cleanup->finish();++cases;
 }
 std::cout<<"{\"ok\":true,\"file_observer_cases\":"<<cases<<",\"no_authority_reconstruction\":true,\"reentrant_callbacks_outside_cursor_locks\":true}\n";return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
