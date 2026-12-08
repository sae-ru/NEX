#include "nex/documentation.h"
#include "nex/backend.h"
#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string_view>

namespace nex {
namespace {
using llvm::json::Array;
using llvm::json::Object;
using llvm::json::Value;

std::string_view trim(std::string_view text) {
  const auto start=text.find_first_not_of(" \t\r\n");
  if(start==text.npos)return {};
  return text.substr(start,text.find_last_not_of(" \t\r\n")-start+1);
}

std::vector<std::string_view> docLines(const SourceUnit &unit,size_t begin) {
  std::string_view source=unit.source;
  if(begin==0||begin>source.size())return {};
  auto newline=source.rfind('\n',begin-1);
  if(newline==source.npos||!trim(source.substr(newline+1,begin-newline-1)).empty())return {};
  std::vector<std::string_view> lines;
  size_t end=newline;
  for(;;) {
    const auto prior=end==0?source.npos:source.rfind('\n',end-1);
    const size_t start=prior==source.npos?0:prior+1;
    auto line=source.substr(start,end-start);
    const auto indent=line.find_first_not_of(" \t");
    if(indent==line.npos)break;
    line.remove_prefix(indent);
    if(!line.starts_with("///")||line.starts_with("////"))break;
    line.remove_prefix(3);
    if(line.starts_with(' '))line.remove_prefix(1);
    if(line.ends_with('\r'))line.remove_suffix(1);
    lines.push_back(line);
    if(prior==source.npos)break;
    end=prior;
  }
  std::reverse(lines.begin(),lines.end());
  return lines;
}

struct DocTag { std::string kind,name,description; };

Object comment(const SourceUnit &unit,const Span &span,const std::vector<Param> &parameters={}) {
  std::string description;
  std::vector<DocTag> tags;
  std::set<std::string> argumentNames;
  bool returns=false;
  const auto lines=docLines(unit,span.begin);
  auto invalid=[&](const std::string &message,size_t index){
    auto where=span;
    where.line-=static_cast<unsigned>(lines.size()-index);
    where.column=1;
    where.begin=static_cast<size_t>(lines[index].data()-unit.source.data());
    where.end=where.begin+lines[index].size();
    throw Error("E_DOC_TAG",message,where);
  };
  auto append=[](std::string &destination,std::string_view line){
    if(!destination.empty())destination+='\n';
    destination+=line;
  };
  bool fenced=false;
  for(size_t index=0;index<lines.size();++index) {
    auto line=lines[index];
    if(!fenced&&line.starts_with('@')) {
      auto end=line.find_first_of(" \t");
      auto tag=line.substr(1,end==line.npos?end:end-1);
      auto body=end==line.npos?std::string_view{}:trim(line.substr(end));
      DocTag item{std::string(tag),{},{}};
      if(tag=="param"||tag=="error") {
        const auto separator=body.find_first_of(" \t");
        item.name=body.substr(0,separator);
        body=separator==body.npos?std::string_view{}:trim(body.substr(separator));
        if(item.name.empty())invalid("@"+item.kind+" requires a name",index);
        if(tag=="param") {
          if(std::none_of(parameters.begin(),parameters.end(),[&](const Param &parameter){return parameter.name==item.name;}))
            invalid("unknown parameter '"+item.name+"' in @param",index);
          if(!argumentNames.insert(item.name).second)invalid("duplicate @param for '"+item.name+"'",index);
        }
      } else if(tag=="returns") {
        if(returns)invalid("duplicate @returns",index);
        returns=true;
      } else if(tag!="example"&&tag!="see"&&tag!="deprecated") {
        invalid("unknown documentation tag @"+item.kind,index);
      }
      item.description=body;
      if(body.starts_with("\x60\x60\x60")||body.starts_with("~~~"))fenced=true;
      tags.push_back(std::move(item));
      continue;
    }
    if(trim(line).starts_with("\x60\x60\x60")||trim(line).starts_with("~~~"))fenced=!fenced;
    append(tags.empty()?description:tags.back().description,line);
  }
  Array records;
  for(auto &tag:tags)records.push_back(Object{
    {"kind",tag.kind},{"name",tag.name},{"text",std::string(trim(tag.description))}
  });
  return Object{{"description",std::string(trim(description))},{"tags",std::move(records)}};
}

std::string header(const std::vector<SourceToken> &tokens,const Span &span) {
  auto first=std::lower_bound(tokens.begin(),tokens.end(),span.begin,[](const SourceToken &t,size_t offset){
    return t.span.begin<offset;
  });
  int angle=0,parens=0,brace=0;
  std::string result,previous;
  size_t end=span.begin;
  for(auto token=first;token!=tokens.end()&&token->span.begin<span.end;++token) {
    const auto &value=token->text;
    const bool top=angle==0&&parens==0&&brace==0;
    if(top&&(value==";"||value=="="||(value=="{"&&previous!="!")))break;
    if(!result.empty()&&token->span.begin>end)result+=' ';
    result+=value;
    end=token->span.end;
    previous=value;
    if(value=="<")++angle;
    if((value==">"||value==">=")&&angle>0)--angle;
    if(value=="(")++parens;
    if(value==")")--parens;
    if(value=="{")++brace;
    if(value=="}")--brace;
  }
  return result;
}

Object location(const Span &span){return Object{{"file",span.file},{"line",int64_t(span.line)}};}

Array parameterList(const std::vector<Param> &parameters) {
  Array result;
  for(const auto &parameter:parameters)result.push_back(Object{{"name",parameter.name},{"type",typeName(parameter.type)}});
  return result;
}

struct Declaration {
  std::string name,local,kind;
  Span span;
  std::vector<Param> parameters;
  Object extra;
};

Object documentDeclaration(const Declaration &d,const SourceUnit &unit,const std::vector<SourceToken> &tokens) {
  auto result=d.extra;
  result["name"]=d.name;
  result["kind"]=d.kind;
  result["signature"]=header(tokens,d.span);
  result["location"]=location(d.span);
  result["doc"]=comment(unit,d.span,d.parameters);
  return result;
}

std::string text(const Object &object,const char *name){return object.getString(name).value().str();}

void markdownComment(std::string &out,const Object &body) {
  if(auto prose=body.getString("description");prose&&!prose->empty())out+=prose->str()+"\n\n";
  for(const auto &record:*body.getArray("tags")) {
    const auto &tag=*record.getAsObject();
    const auto kind=text(tag,"kind");
    const auto name=text(tag,"name");
    const auto description=text(tag,"text");
    if(kind=="example"){
      out+="**Example**\n\n"+description+"\n\n";
      continue;
    }
    std::string label;
    if(kind=="param")label="Parameter";
    if(kind=="returns")label="Returns";
    if(kind=="error")label="Error";
    if(kind=="see")label="See also";
    if(kind=="deprecated")label="Deprecated";
    if(!name.empty())label+=" \x60"+name+"\x60";
    out+="**"+label+"** "+description+"\n\n";
  }
}

void markdownDeclaration(std::string &out,const Object &item,int level,bool sdk) {
  out+=std::string(level,'#')+" \x60"+text(item,"name")+"\x60\n\n";
  const auto &where=*item.getObject("location");
  out+="\x60\x60\x60nex\n"+text(item,"signature")+"\n\x60\x60\x60\n\n";
  markdownComment(out,*item.getObject("doc"));
  const auto file=text(where,"file");
  const auto line=std::to_string(*where.getInteger("line"));
  if(sdk&&file.starts_with("@std/"))out+="[Source \x60"+file+":"+line+"\x60](../lib/"+file.substr(5)+"#L"+line+")\n\n";
  else out+="Source \x60"+file+":"+line+"\x60\n\n";
  if(auto members=item.getArray("members"))for(const auto &member:*members)
    markdownDeclaration(out,*member.getAsObject(),level+1,sdk);
}
}

Value documentApi(const Program &p,bool sdk,const std::string &symbol,bool includePackages) {
  std::map<std::string,std::map<std::string,Declaration>> declarations;
  auto add=[&](const std::string &unit,Declaration value){
    if(p.units.contains(unit)) {
      auto name=value.name;
      declarations[unit].try_emplace(std::move(name),std::move(value));
    }
  };
  auto addFunction=[&](const Function &function){
    if(!function.exported||function.test||function.closure||function.traitSignature||!function.templateName.empty())return;
    Array effects;
    for(const auto &effect:function.effects)effects.push_back(effect);
    auto declaration=function.span;
    if(function.sourceContractClauses.valid)declaration.end=function.sourceContractClauses.begin;
    add(function.unit,{function.name,function.localName,"function",declaration,function.params,
      Object{{"realm",function.realm},{"effects",std::move(effects)},{"parameters",parameterList(function.params)},
             {"returns",typeName(function.result)}}});
  };
  for(const auto &function:p.functions)addFunction(function);
  for(const auto &[_,function]:p.functionTemplates)addFunction(function);

  auto addStructure=[&](const Structure &type){
    if(!type.exported||!type.templateName.empty())return;
    add(type.unit,{type.name,type.localName,type.opaqueResource?"resource":type.enumeration?"enum":"struct",
      type.span,type.fields,Object{}});
  };
  for(const auto &type:p.structures)addStructure(type);
  for(const auto &[_,type]:p.structureTemplates)addStructure(type);
  for(const auto &trait:p.traits)if(trait.exported)
    add(trait.unit,{trait.name,trait.localName,"trait",trait.span,{},Object{}});
  for(const auto &impl:p.implementations)if(impl.exported)
    add(impl.unit,{impl.name,impl.localName,"implementation",impl.span,{},Object{{"trait",impl.trait},{"self",typeName(impl.self)}}});
  for(const auto &endpoint:p.endpoints)
    add(endpoint.unit,{endpoint.name,endpoint.localName,"endpoint",endpoint.span,{},
      Object{{"method",endpoint.method},{"path",endpoint.path},{"success_status",endpoint.successStatus}}});

  std::set<std::string> shortMatches;
  bool exact=false;
  for(const auto &[key,unit]:p.units) {
    if(key==p.entryUnit&&sdk)continue;
    if(!symbol.empty()&&unit.module==symbol)exact=true;
    for(const auto &[name,row]:declarations[key]){
      if(name==symbol)exact=true;
      else if(row.local==symbol&&(sdk||!key.starts_with('@')))shortMatches.insert(name);
    }
  }
  if(!symbol.empty()&&!exact&&shortMatches.size()!=1)
    throw Error("E_DOC_SYMBOL",shortMatches.empty()?"public documentation symbol not found: "+symbol:
      "ambiguous documentation symbol; give its qualified name: "+symbol);
  const auto selected=exact||shortMatches.empty()?symbol:*shortMatches.begin();

  std::map<std::string,Object> modules;
  for(const auto &[key,unit]:p.units) {
    if(sdk&&key==p.entryUnit)continue;
    if(selected.empty()&&!sdk&&key.starts_with('@')&&!(includePackages&&key.starts_with("@pkg/")))continue;
    const bool wholeModule=selected.empty()||selected==unit.module;
    if(!wholeModule&&!declarations[key].contains(selected))continue;
    auto tokens=sourceTokens(unit.source,key);
    if(tokens.empty())continue;
    Array entries;
    for(const auto &[name,declaration]:declarations[key]) {
      if(!wholeModule&&selected!=name)continue;
      auto record=documentDeclaration(declaration,unit,tokens);
      Array members;
      auto member=[&](const std::string &local,const std::string &kind,const Span &span,const std::vector<Param> &params,
                      const std::string &signature) {
        Object row{{"name",name+"::"+local},{"kind",kind},{"signature",signature},{"location",location(span)},
                   {"doc",comment(unit,span,params)}};
        members.push_back(std::move(row));
      };
      auto addFields=[&](const Structure &structure){
        for(const auto &field:structure.fields)member(field.name,"field",field.span,{},field.name+": "+typeName(field.type));
        for(const auto &variant:structure.variants) {
          std::string signature=variant.name+"(";
          for(const auto &field:variant.fields) {
            if(signature.back()!='(')signature+=", ";
            signature+=field.name+": "+typeName(field.type);
          }
          member(variant.name,"variant",variant.span,variant.fields,signature+")");
        }
      };
      if(declaration.kind=="struct"||declaration.kind=="enum"){
        if(const auto found=p.structureTemplates.find(name);found!=p.structureTemplates.end())addFields(found->second);
        else for(const auto &structure:p.structures)if(structure.name==name&&structure.templateName.empty()){addFields(structure);break;}
      }
      if(declaration.kind=="trait")for(const auto &trait:p.traits)if(trait.name==name){
        for(const auto &method:trait.methods){
          const auto local=method.name.substr(method.name.rfind("::")+2);
          member(local,"method",method.span,method.params,header(tokens,method.span));
        }
        break;
      }
      if(!members.empty())record["members"]=std::move(members);
      entries.push_back(std::move(record));
    }
    modules.emplace(unit.module,Object{{"name",unit.module},{"file",key},
      {"doc",wholeModule?comment(unit,tokens.front().span):Object{{"description",""},{"tags",Array{}}}},
      {"declarations",std::move(entries)}});
  }
  Array result;
  for(auto &[_,module]:modules)result.push_back(std::move(module));
  Value moduleValue(std::move(result));
  const std::string docsHash=hash(json(moduleValue,false));
  return Object{{"schema","nex.documentation/1"},{"ok",true},{"kind",sdk?"stdlib":"project"},
    {"language",programLanguage(p)},{"revision",revision(p)},{"documentation_hash",docsHash},{"modules",std::move(moduleValue)}};
}

Value documentSdkApi(const std::string &symbol) {
  namespace fs=std::filesystem;
  const auto directory=fs::path(resourceFile("lib/text.nex")).parent_path();
  std::map<std::string,std::string> libraries;
  for(const auto &entry:fs::directory_iterator(directory)){
    if(!entry.is_regular_file()||entry.path().extension()!=".nex")continue;
    const auto filename=entry.path().filename().generic_string();
    const auto source=readFile(entry.path().string());
    const auto tokens=sourceTokens(source,filename);
    if(tokens.empty()||tokens.front().text!="module")throw Error("E_DOC_SYMBOL","invalid SDK module: "+filename);
    std::string name;
    for(size_t i=1;i<tokens.size()&&tokens[i].text!=";";++i)name+=tokens[i].text;
    if(!libraries.emplace(name,filename).second)throw Error("E_DOC_SYMBOL","duplicate SDK module: "+name);
  }
  const bool shortName=!symbol.empty()&&symbol.find("::")==std::string::npos;
  const auto selectedModule=[&] {
    if(symbol.empty()||shortName)return std::string{};
    if(libraries.contains(symbol))return symbol;
    auto split=symbol.rfind("::");
    return symbol.substr(0,split);
  }();
  if(!selectedModule.empty()&&!libraries.contains(selectedModule))
    throw Error("E_DOC_SYMBOL","SDK module not found: "+selectedModule);
  struct TempRoot {
    fs::path path;
    ~TempRoot(){std::error_code ignored;fs::remove_all(path,ignored);}
  } temp{createTemporaryDirectory("nexdoc")};
  const auto entry=(fs::weakly_canonical(temp.path)/"stdlib.nex").string();

  Array modules;
  Value semanticRevision=nullptr;
  for(const auto &[name,file]:libraries){
    if(!selectedModule.empty()&&name!=selectedModule)continue;
    const auto source="module nex_sdk_documentation;\nimport "+json(Value("std/"+file),false)+" as library;\n";
    const auto checked=loadVersionedProgram(entry,temp.path.string(),SourceLanguage::References030,
                                           false,{{entry,source}});
    auto projection=documentApi(checked,true,selectedModule.empty()?name:symbol);
    auto &module=projection.getAsObject()->getArray("modules")->front();
    if(shortName){
      auto entries=module.getAsObject()->getArray("declarations");
      auto matched=std::find_if(entries->begin(),entries->end(),[&](const Value &item){
        return item.getAsObject()->getString("name")==name+"::"+symbol;
      });
      if(matched==entries->end())continue;
      if(!modules.empty())throw Error("E_DOC_SYMBOL","ambiguous SDK symbol; give its qualified name: "+symbol);
      Array only;
      only.push_back(std::move(*matched));
      (*module.getAsObject())["declarations"]=std::move(only);
      (*module.getAsObject())["doc"]=Object{{"description",""},{"tags",Array{}}};
    }
    if(!symbol.empty())semanticRevision=*projection.getAsObject()->get("revision");
    modules.push_back(std::move(module));
  }
  if(modules.empty()&&!symbol.empty())throw Error("E_DOC_SYMBOL","public SDK symbol not found: "+symbol);
  Value moduleValue(std::move(modules));
  auto docsHash=hash(json(moduleValue,false));
  return Object{{"schema","nex.documentation/1"},{"ok",true},{"kind","stdlib"},
    {"language",developmentLanguageVersion},{"revision",std::move(semanticRevision)},
    {"documentation_hash",docsHash},{"modules",std::move(moduleValue)}};
}

std::string documentationMarkdown(const Value &document) {
  const auto &root=*document.getAsObject();
  const bool sdk=root.getString("kind")=="stdlib";
  std::string output=sdk?"# NEX standard library API\n\n":"# NEX API reference\n\n";
  if(sdk)output+="Generated from checked SDK sources with \x60nex doc --kind stdlib\x60. "
                 "See [NEXDoc](nexdoc.md) for the source comment format and [library guides](stdlib.md) for behavior and examples.\n\n";
  const auto &modules=*root.getArray("modules");
  if(sdk&&modules.size()>1) {
    output+="## Modules\n\n";
    for(const auto &value:modules){
      auto name=text(*value.getAsObject(),"name");
      auto anchor=name;
      std::erase(anchor,':');
      output+="- [\x60"+name+"\x60](#"+anchor+")\n";
    }
    output+='\n';
  }
  for(const auto &value:modules){
    const auto &module=*value.getAsObject();
    output+="## \x60"+text(module,"name")+"\x60\n\n";
    markdownComment(output,*module.getObject("doc"));
    const auto file=text(module,"file");
    if(file.starts_with("@std/"))
      output+="Import from \x60std/"+file.substr(5)+"\x60.\n\n";
    for(const auto &entry:*module.getArray("declarations"))
      markdownDeclaration(output,*entry.getAsObject(),3,sdk);
  }
  while(output.ends_with("\n\n"))output.pop_back();
  return output;
}
}
