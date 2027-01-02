#include "nex/cli.h"
#include <algorithm>
#include <sstream>

namespace nex {
const std::map<std::string,std::string> &cliGuides(){
  static const std::map<std::string,std::string> files={
    {"format","docs/formatting.md"},
    {"stdlib","docs/stdlib.md"},
    {"java-long","docs/java-long.md"},
    {"quick","llm/QUICK_REFERENCE.md"},
    {"references","docs/references030.md"},
    {"reference-http","docs/reference-http.md"},
    {"reference-library","docs/reference-library-abi.md"},
    {"source-contract","docs/source-contracts.md"},
    {"source-contract-migration","docs/source-contract-migration.md"},
    {"typed-web-delivery","docs/typed-web-delivery.md"},
    {"typed-error-provider","docs/typed-error-providers.md"},
    {"typed-exception","docs/typed-exceptions-design.md"},
    {"exception-provider","docs/source-exception-providers.md"},
    {"exception","docs/exceptions.md"},
    {"exception-module-debug","docs/source-exception-module-debug.md"},
    {"exception-module-profile","docs/source-exception-module-profile.md"},
    {"exception-module-http","docs/source-exception-module-http.md"},
    {"exception-instances","docs/source-exception-instances.md"},
    {"exception-frontiers","docs/source-exception-frontiers.md"},
    {"exception-modules","docs/source-exception-modules.md"},
    {"exception-http","docs/source-exception-http.md"},
    {"exception-host","docs/source-exception-host.md"},
    {"exception-task-watch","docs/source-exception-task-watch.md"},
    {"exception-task-lldb","docs/source-exception-task-lldb.md"},
    {"exception-task-debug","docs/source-exception-task-debug.md"},
    {"exception-task-control-profile","docs/source-exception-task-control-profile.md"},
    {"exception-native-tasks","docs/source-exception-native-tasks.md"},
    {"exception-task-ir","docs/source-exception-task-ir.md"},
    {"exception-lifetimes","docs/source-exception-lifetimes.md"},
    {"exception-tasks-prototype","docs/source-exception-tasks-prototype.md"},
    {"exception-prototype","docs/source-exceptions-prototype.md"},
    {"http-stream","docs/http-streams.md"},
    {"http-client","docs/http-client.md"},
    {"dns","docs/dns-provider.md"},
    {"tcp","docs/tcp-provider.md"},
    {"task-network-host","docs/task-network-transport.md"},
    {"task-file-streams","docs/task-file-streams.md"},
    {"task-file-stream-host","docs/task-file-stream-host.md"},
    {"task-write-providers","docs/task-write-providers.md"},
    {"task-write-migration","docs/task-write-migration.md"},
    {"task-file-writes","docs/task-file-writes-prototype.md"},
    {"task-file-write-host","docs/task-file-writes-host.md"},
    {"device","docs/device.md"},
    {"task-foreign-source","docs/task-foreign-prototype.md"},
    {"task-value-retirement","docs/task-value-retirement.md"},
    {"resource-regions","docs/resource-regions.md"},
    {"resource-executor","docs/resource-executor.md"},
    {"source-resources","docs/source-resources.md"},
    {"model","docs/models.md"},
    {"gpu","docs/gpu-codegen.md"},
    {"compute","docs/compute.md"},
    {"task-provider-debug","docs/task-provider-debugging.md"},
    {"task-provider-profile","docs/task-provider-profiling.md"},
    {"task-shared-providers","docs/task-shared-providers.md"},
    {"task-providers","docs/task-providers.md"},
    {"task-debug","docs/task-debugging.md"},
    {"task-file-reads","docs/task-file-reads.md"},
    {"task-external","docs/task-external.md"},
    {"task-limits","docs/task-limits.md"},
    {"task-migration","docs/task-migration.md"},
    {"task-lifetime","docs/task-lifetimes.md"},
    {"tasks-runtime","docs/tasks-runtime-design.md"},
    {"browser-worker","docs/browser-workers.md"},
    {"result","docs/error-propagation.md"},
    {"discovery","docs/discovery.md"},
    {"bootstrap","llm/BOOTSTRAP.md"},
    {"quality","docs/quality.md"},
    {"cost","experiments/quality/llm_cost.md"},
    {"concurrency","docs/concurrency-design.md"},
    {"task-workload","docs/task-workloads.md"},
    {"server-workload","docs/server-workload.md"},
    {"server-debug","docs/server-debugging.md"},
    {"project-task","docs/project-tasks.md"},
    {"project","docs/project-build.md"},
    {"lsp","docs/lsp.md"},
    {"windows","docs/windows.md"},
    {"wasm","docs/wasm.md"},
    {"core","docs/core-debugging.md"},
    {"prompt","llm/SYSTEM_PROMPT.md"},
    {"language","docs/language.md"},
    {"grammar","docs/grammar.ebnf"},
    {"protocol","docs/protocol.md"},
    {"web","docs/web.md"},
    {"server","docs/server.md"},
    {"api","docs/api.md"},
    {"doc","docs/nexdoc.md"},
    {"stdlib-application","docs/stdlib-application.md"},
    {"debug","docs/debugging.md"},
    {"build","docs/incremental.md"},
    {"native-entry-abi","docs/native-entry-abi.md"},
    {"profile","docs/profiling.md"},
    {"memcheck","docs/memcheck.md"},
    {"verify","docs/verification.md"},
    {"runtime-contract","docs/runtime-contracts.md"},
    {"task","docs/tasks.md"},
    {"expression","docs/expressions.md"},
    {"operation","docs/operations.md"},
    {"graph","docs/graph.md"},
    {"linux","docs/linux.md"},
    {"match","docs/matching.md"},
    {"function","docs/functions.md"},
    {"files","docs/files.md"},
    {"bytes","docs/bytes.md"},
    {"resources","docs/resources.md"},
    {"ffi","docs/ffi-design.md"},
    {"diagnostic","docs/native-diagnostics.md"},
    {"history","docs/history.md"},
    {"snapshot","docs/snapshots.md"},
    {"compatibility","docs/compatibility.md"},
    {"frontend","docs/frontend-diagnostics.md"},
    {"query","docs/queries.md"},
    {"string-debug","docs/string-debug.md"},
    {"trait","docs/traits.md"},
    {"editor","docs/editor.md"},
    {"cli","docs/cli.md"},
    {"list-build","docs/list-construction.md"},
    {"text-construction","docs/text-construction.md"},
    {"bench","docs/bench.md"},
    {"fixes","docs/fixes.md"},
    {"bytes-construction","docs/bytes-construction.md"},
  };return files;
}
const std::vector<CliOption> &cliOptions(){
  static const auto options=[] {
    std::vector<CliOption> v;
    auto add=[&](const char *name,const char *value,const char *description){
      CliOption o;o.name=name;o.metavar=value;o.description=description;v.push_back(std::move(o));
    };
    add("--help","","Show bounded command help without opening a project.");
    add("--quiet","","Suppress routine NEX success status; retain results, errors and JSON.");
    add("--json","","Use the command's machine-readable JSON protocol.");
    add("--interpreter-only","","Use reference execution instead of native compilation.");
    add("--strict","","Reject unused results and discarded pure values before saving the revision.");
    add("--show-values","","Include bounded assertion values in test JSON. May reveal application data.");
    add("--repair-context","","Include bounded function source and direct callees in a JSON test assertion failure.");
    add("--library","","Build/emit a native library entry.");
    add("--standalone","","Build one release executable with static dependencies and embedded notices (native or server).");
    add("--dpkg-notices","","Include selected system package notices when packaging.");
    add("--task-debug","","Prepare task debugging for project plan/build/package.");
    add("--check","","Check formatting without writing; exit 1 if it differs.");
    add("--write","","Replace the explicitly selected source with formatted bytes.");
    add("--width","COUNT","Wrap long unquoted formatter lines to this display width.");
    add("--details","","Request analysis/3 identifier details.");
    add("--references","","Request analysis/2 symbol references.");
    add("--include-packages","","Include imported packages in checked project API documentation.");
    add("--workload","FILE","Project profile/plan workload contract.");
    add("--adapter","NAME","Project debugger adapter.");
    add("--profile-output","FILE","Project profiling report destination.");
    add("--component","NAME","Select a project component.");
    add("--configuration","NAME","Select a project build configuration.");
    add("--profile","NAME","Native optimization/debug profile.");
    add("--target","TARGET","Native target/triple or a supported adapter target.");
    add("--language-version","VERSION","Explicit source-language selection for init, migration or discovery.");
    add("--toolchain","FILE","Explicit native toolchain configuration.");
    add("--toolchains","FILE","Task replay toolchain catalogue.");
    add("--entry","NAME","Select an executable/emitted entry function.");
    add("--kind","KIND","Select the command's operation or output kind.");
    add("--revision","HASH|HEAD","Select retained graph source instead of physical files.");
    add("--steps","COUNT","Reference evaluation or expression step budget.");
    add("--task-steps","COUNT","Native/reference task step ceiling.");
    add("--task-timeout-ms","MS","Task wall deadline ceiling.");
    add("--task-workers","COUNT","Task executor worker ceiling.");
    add("--patch","FILE","Reviewed, revision-guarded graph patch.");
    add("--symbol","NAME","Select a source symbol for this operation.");
    add("--name","PACKAGE","Generated client package name.");
    add("--version","SEMVER","Generated client package version.");
    add("--registry","PATH_OR_HTTPS_URL","Local package directory or HTTPS registry root.");
    add("--sha256","HASH","Require an exact package SHA-256 on first install.");
    add("--from-trace","FILE","Prepare a task from an incident and its release manifest.");
    add("--input","PATH","Relative name of the input fixture inside each sample directory.");
    add("--output","PATH","Command-specific output destination; see its guide.");
    add("--directory","PATH","Command-specific output/project directory.");
    add("--user","USER","Token principal identifier.");
    add("--auth","FILE","Operator-selected authentication configuration.");
    add("--events","COUNT","Profiling event limit.");
    add("--binary","PATH","Run this executable under a memory monitor.");
    add("--pid","PID","Observe one running process without terminating it.");
    add("--report","FILE","Analyze an existing native profile without executing the program.");
    add("--receipt","FILE","Match a binary to a nex build JSON receipt by SHA-256.");
    add("--stress","","Repeat execution or live sampling. Side effects repeat too.");
    add("--iterations","N","Bound stress repetitions (2 to 1000, default 5).");
    add("--interval-ms","MS","Pause between samples of a running process.");
    add("--gpu","","Exercise actual GPU buffers and check their release.");
    add("--npu","","Exercise actual NPU resources and check their release.");
    add("--device-model","PATH","Local compiled model for an NPU resource check.");
    add("--timeout","SECONDS","Command-specific wall timeout.");
    add("--apply","","Write the compiler-checked candidate.");
    add("--all","","Check up to 16 successive unique fixes in the same file.");
    add("--repetitions","COUNT","Measured benchmark repetitions.");
    add("--warmup","COUNT","Unmeasured benchmark warmup runs.");
    add("--baseline","FILE","Earlier nex.bench/1 report for comparison.");
    add("--scenario","TEXT","Profiling scenario label.");
    add("--contracts","FILE","Explicit verification/runtime/intent contracts.");
    add("--solver-timeout","MS","Bounded proof solver timeout.");
    add("--resource-limit","COUNT","Bounded proof solver resource limit.");
    add("--build-directory","PATH","Native/project build directory.");
    add("--candidates","FILE","Task comparison's reviewed revision map.");
    add("--task-hash","HASH","Select an archived task identity.");
    add("--manifest","FILE","Matching command-specific manifest.");
    add("--expression","TEXT","Checked, bounded debugger expression.");
    add("--operation","ID","Select an archived local operation ID.");
    add("--site","KEY","Select a matching compiled operation site.");
    add("--offset","COUNT","Result page offset.");
    add("--limit","COUNT","Result page size, bounded by the command.");
    add("--notices","FILE","Explicit native dependency notice inventory.");
    add("--foreign","FILE","Operator-prepared foreign library catalogue.");
    add("--entity","KIND","Select a declaration/graph entity kind.");
    add("--origin","NAMESPACE","Original graph namespace for identity resolution.");
    add("--node","ID","Original local graph node identity.");
    add("--from-revision","HASH","Original revision for identity resolution.");
    add("--to","SYMBOL","Target symbol for identity-preserving rename.");
    add("--expected-revision","HASH|EMPTY","Guard graph mutation against the observed HEAD.");
    add("--log","FILE","Captured native diagnostic log.");
    add("--note","TEXT","Change-history annotation.");
    add("--actor","LABEL","Change-history actor annotation.");
    add("--query","TEXT","Graph search query.");
    add("--field","PATH","Capability field or graph search field.");
    add("--depth","COUNT","Graph traversal depth.");
    add("--direction","NAME","Graph traversal edge direction.");
    add("--edge-offset","COUNT","Graph edge page offset.");
    add("--edge-limit","COUNT","Graph edge page size.");
    add("--input-layout","LAYOUT","GPU batch input organization.");
    add("--list-capacity","COUNT","Explicit CUDA list capacity.");
    add("--byte-capacity","COUNT","Explicit CUDA byte capacity.");
    add("--text-capacity","COUNT","Enable CUDA text with an explicit byte capacity.");
    add("--candidate","FILE","Reviewed migration candidate with origin guards.");
    add("--overlay","FILE","Editor source overlay JSON.");
    add("--capsule","DIRECTORY","Inspect a retained portable core capsule.");
    add("--export","DIRECTORY","Export a core capsule to a new directory.");
    add("--thread","INDEX","Core thread index.");
    add("--frame","INDEX","Core frame index.");
    for(auto &o:v){
      if(o.name=="--help")o.aliases={"-h"};
      if(o.name=="--output")o.aliases={"-o"};
      if(o.name=="--strict"){o.restrictedCommands={"check"};o.unique=true;o.restrictionMessage="--strict requires check and may occur only once";}
      if(o.name=="--binary"||o.name=="--pid"||o.name=="--report"||o.name=="--receipt"||
         o.name=="--stress"||o.name=="--iterations"||o.name=="--interval-ms"||
         o.name=="--gpu"||o.name=="--npu"||o.name=="--device-model"){
        o.restrictedCommands={"memcheck"};o.unique=true;o.restrictionMessage=o.name+" requires memcheck and may occur only once";
      }
      if(o.name=="--show-values"){o.restrictedCommands={"test"};o.unique=true;o.restrictionMessage="--show-values requires test --json and may occur only once";}
      if(o.name=="--name"||o.name=="--version"){o.restrictedCommands={"openapi"};o.unique=true;o.restrictionMessage="--name/--version require openapi";}
      if(o.name=="--sha256"){o.restrictedCommands={"dep"};o.unique=true;o.restrictionMessage="--sha256 requires dep add";}
      if(o.name=="--registry"){o.restrictedCommands={"dep","find"};o.unique=true;o.restrictionMessage="--registry requires dep or find";}
      if(o.name=="--input"){o.restrictedCommands={"sample","prompt"};o.unique=true;o.restrictionMessage="--input requires sample or prompt and one fixture path";}
      if(o.name=="--check"||o.name=="--write"){o.restrictedCommands={"fmt"};o.unique=true;o.restrictionMessage=o.name+" requires fmt and may occur only once";}
      if(o.name=="--width"){o.restrictedCommands={"fmt"};o.unique=true;o.restrictionMessage="--width requires fmt and may occur only once";}
      if(o.name=="--task-debug"){o.restrictedCommands={"project"};o.restrictionMessage="--task-debug requires project plan/build/package";}
      if(o.name=="--candidate"){o.restrictedCommands={"migrate"};o.unique=true;o.restrictionMessage="--candidate requires migrate and one reviewed candidate file";}
      if(o.name=="--overlay"){o.restrictedCommands={"analyze"};o.restrictionMessage="--overlay requires analyze and a JSON file";}
      if(o.name=="--details"||o.name=="--references"){o.restrictedCommands={"analyze"};o.restrictionMessage=o.name+" requires analyze";}
      if(o.name=="--capsule"||o.name=="--export"){o.restrictedCommands={"core"};o.restrictionMessage="--capsule/--export require core and a directory";}
      if(o.name=="--thread"||o.name=="--frame"){o.restrictedCommands={"core"};o.restrictionMessage="--thread/--frame require core and an index";}
      if(o.name=="--apply"||o.name=="--all"){o.restrictedCommands={"fix"};o.unique=true;o.restrictionMessage=o.name+" requires fix";}
      if(o.name=="--repetitions"||o.name=="--warmup"||o.name=="--baseline"){o.restrictedCommands={"bench"};o.restrictionMessage=o.name+" requires bench";}
    }
    return v;
  }();return options;
}
const CliOption *cliOption(const std::string &name){
  for(const auto &option:cliOptions())
    if(option.name==name||std::find(option.aliases.begin(),option.aliases.end(),name)!=option.aliases.end())return &option;
  return nullptr;
}
const std::vector<CliCommand> &cliCommands(){
  static const auto commands=[] {
    std::vector<CliCommand> v;
    auto add=[&](const char *name,const char *arguments,const char *description,const char *guide,const std::string &options){
      CliCommand c;c.name=name;c.arguments=arguments;c.description=description;c.guide=guide;
      c.options={"--help","--quiet"};if(c.name!="lsp")c.options.push_back("--json");
      std::istringstream stream(options);std::string option;while(stream>>option)c.options.push_back(option);
      v.push_back(std::move(c));
    };
    const std::string native="--revision --profile --entry --target --toolchain --build-directory --task-steps --task-timeout-ms --task-workers";
    add("help","[COMMAND]","Show the command index or one bounded command contract.","cli","");
    add("completion","--kind SHELL","Print a shell completion script without installing it.","cli","--kind");
    add("complete","-- WORDS...","Query completion candidates; the last word is the current prefix.","cli","");
    add("init","[DIRECTORY]","Create a new current-language project without overwriting files.","bootstrap","--language-version");
    add("project","[DIRECTORY|nex.build.json]","Plan/build/package/run/test/debug/profile project components.","project","--kind --component --configuration --build-directory --output --workload --foreign --adapter --profile-output --events --timeout --scenario --symbol --directory --notices --dpkg-notices --task-debug");
    add("describe","[--kind full|index | --field PATH]","Discover the selected compiled capability descriptor.","discovery","--kind --field");
    add("find","TASK [--limit COUNT]","Find task-relevant SDK APIs, package imports and examples.","discovery","--limit --language-version --registry");
    add("analyze","[FILE]","Read-only editor analysis with optional overlays/references.","editor","--overlay --references --details");
    add("fmt","FILE|DIRECTORY [--check|--write] [--width N]","Format current syntax, retaining comments and graph history.","format","--check --write --width");
    add("lsp","","Run the installed language server on standard input/output.","lsp","");
    add("guide","[--kind KIND]","Read one selected source/SDK guide.","discovery","--kind");
    add("doctor","[--toolchain FILE]","Report the selected host/compiler/runtime configuration.","build","--toolchain");
    add("explain","[CODE | --kind index]","Read bounded compiled diagnostic advice or its index.","diagnostic","--kind");
    add("cost","LEDGER.json","Summarize recorded model trial costs offline.","cost","--output");
    add("toolchain","FILE","Inspect a native toolchain configuration.","build","");
    add("check","[FILE]","Check current source and synchronize the semantic graph.","language","--revision --note --actor --strict");
    add("eval","[FILE]","Evaluate with the reference engine; preserve source stdout.","language","--revision --entry --steps --task-steps --task-timeout-ms --task-workers --foreign");
    add("build","[FILE]","Build a native application/library or a supported adapter target.","build",native+" --output --directory --library --standalone");
    add("run","[FILE] [-- PROGRAM_ARGS...]","Compile and run a native program.","build",native+" --foreign");
    add("prompt","[TASK] [--input PATH --output PATH] [-- SDK_SELECTORS...] | --from-trace FILE [--manifest FILE]","Prepare an agent task with project context and its first edit and check. Reads omitted task from stdin for ordinary tasks.","cli","--input --output --from-trace --manifest");
    add("bindgen","CONFIG.json --directory REGISTRY","Build a native package from selected C or C++ functions with Clang.","cli","--directory --output");
    add("model","inspect|import|verify FILE [--manifest FILE] [--output PATH]","Inspect graph ports, prepare models or compare inference with a reference.","cli","--manifest --output");
    add("openapi","SPEC.json --name PACKAGE --version SEMVER --directory REGISTRY","Generate a NEX client package from a local OpenAPI description.","api","--directory --name --version");
    add("dep","add NAME@VERSION | restore | verify | host NAME[,NAME...]","Install, verify or explicitly grant pinned package exports.","cli","--kind --registry --directory --sha256");
    add("sample","[FILE] --input PATH --output PATH","Build once and check file examples from JSON pairs on stdin.","cli","--input --output");
    add("test","[FILE]","Run checked source tests.","language",native+" --foreign --interpreter-only --symbol --repair-context --show-values");
    add("emit","[FILE]","Emit checked MLIR/LLVM/TypeScript/Metal/CUDA source.","gpu",native+" --kind --output --directory --library --input-layout --list-capacity --byte-capacity --text-capacity");
    add("package","[FILE] --directory NEW","Build/package a native application with its notices.","build",native+" --directory --notices --dpkg-notices --foreign");
    add("memcheck","[FILE] [-- PROGRAM_ARGS...]","Check live allocations, process memory or accelerator buffers.","memcheck",
        "--binary --pid --report --receipt --stress --iterations --interval-ms --gpu --npu --device-model --component --configuration --workload --entry --revision --foreign --timeout --output");
    add("profile","[FILE]","Profile actual native work with a bounded event budget.","profile",native+" --foreign --events --timeout --scenario --output");
    add("bench","[FILE]","Measure repeated native runtime of one checked program.","bench",native+" --kind --repetitions --warmup --baseline --output");
    add("fix","[FILE]","Preview or apply compiler-checked diagnostic fixes.","fixes","--apply --all");
    add("debug","[FILE] [-- DEBUGGER_ARGS...]","Launch native LLDB/DAP debugging with matching source metadata.","debug",native+" --kind --foreign");
    add("contract","[FILE]","Generate proof/runtime/intent contracts or executable source boundary tests.","verify","--kind --revision --symbol --output --contracts --directory");
    add("verify","[FILE] --contracts FILE","Check explicitly supplied bounded proof contracts.","verify","--revision --contracts --symbol --solver-timeout --resource-limit --timeout --output");
    add("ffi","[FILE] --symbol NAME","Describe the selected checked foreign signature.","ffi","--revision --symbol");
    add("foreign","FILE","Inspect an operator-selected foreign catalogue.","ffi","");
    add("snapshot","--directory NEW","Save retained graph history to a new snapshot.","snapshot","--directory --timeout");
    add("recover","SNAPSHOT --directory NEW","Recover retained graph history to a new project.","snapshot","--directory --timeout");
    add("graph","","Read the semantic graph projection.","graph","--revision");
    add("history","","Read stored revision history.","history","");
    add("search","--query TEXT","Search retained graph declarations.","query","--query --entity --field --revision --offset --limit --output");
    add("subgraph","--symbol NAME","Read bounded graph dependencies/dependents.","query","--symbol --entity --direction --depth --revision --offset --limit --edge-offset --edge-limit --output");
    add("context","--symbol NAME | --operation ID | --site KEY | [FILE] --kind brief --symbol NAME","Read symbol context. Brief mode returns function source, callee signatures and direct tests.","query","--kind --symbol --operation --site --entity --revision --offset --limit");
    add("operations","--symbol NAME","Read operation identities/source ranges for one function.","operation","--symbol --revision --offset --limit");
    add("declarations","[FILE]","Read module/type/trait/implementation declarations.","graph","--entity --symbol --revision --offset --limit");
    add("identities","[FILE]","Read/reconcile/resolve/rename retained graph local identities.","graph","--kind --entity --symbol --output --manifest --expected-revision --revision --origin --from-revision --node --to");
    add("changes","","Read graph change history.","history","--offset --limit --output");
    add("restore","--revision HASH --expected-revision HASH|EMPTY","Restore a revision under an explicit HEAD guard.","history","--revision --expected-revision --note --actor");
    add("apply","--patch FILE","Apply a reviewed graph patch with revision/source guards.","protocol","--patch --note --actor");
    add("export","[--revision HASH|HEAD]","Export archived graph JSON or materialize source.","graph","--revision --output --directory");
    add("import","FILE","Import an integrity-checked archived graph.","graph","--note --actor");
    add("migrate","[GRAPH.json]","Plan/apply an explicit history-preserving language migration.","source-contract-migration","--kind --revision --candidate --expected-revision --note --actor --language-version");
    add("lock","[FILE]","Explicitly update reviewed dependency source pins.","build","--output");
    add("ui","starter|oidc|CONFIG.json --directory NEW","Generate typed React bindings or an Ant Design application.","web","--directory");
    add("web","[FILE] --directory PATH","Generate the browser adapter from checked reachable code.","web","--revision --directory --output");
    add("api","[FILE]","Describe or generate checked HTTP API code.","api","--revision --directory");
    add("doc","[FILE]","Generate Markdown or JSON API documentation from checked declarations and /// comments.","doc","--kind --revision --symbol --output --include-packages");
    add("token","--user USER --auth FILE","Create a token using operator-selected authentication data.","server","--user --auth");
    add("core","[CORE_FILE]","Inspect a matching native core or retained capsule.","core","--manifest --capsule --export --expression --thread --frame --timeout");
    add("diagnose","[FILE] --manifest FILE --log FILE","Attribute captured native diagnostics to retained source.","diagnostic","--revision --manifest --log");
    add("inspect","[FRAME.json] --manifest FILE --expression TEXT","Inspect a retained debugger frame without target evaluation.","expression","--manifest --expression --kind --steps");
    add("inspect-private-task","FRAME.json","Inspect an explicitly selected private task experiment.","exception-task-watch","--manifest --expression --kind --steps");
    add("task","FILE","Initialize/check/run/replay or inspect a bounded task contract.","task","--kind --task-hash --revision --candidates --directory --toolchains --foreign --output --component --configuration");
    for(auto &c:v){
      for(const auto &name:c.options){
        if(!cliOption(name))throw Error("E_INTERNAL","CLI catalogue references unknown option "+name);
        if(name=="--profile")c.choices[name]={"debug","profile","release"};
        if(name=="--target")c.choices[name]={"native","server","wasm","web"};
        if(name=="--input-layout")c.choices[name]={"rows","columns"};
        if(name=="--direction")c.choices[name]={"dependencies","dependents","both"};
        if(name=="--entity")c.choices[name]={"all","module","type","trait","impl","function","endpoint","operation"};
      }
      if(c.name=="help")for(const auto &entry:v)if(entry.name!="inspect-private-task"&&entry.name!="complete")c.choices["positional"].push_back(entry.name);
      if(c.name=="guide")for(const auto &[name,path]:cliGuides()){(void)path;c.choices["--kind"].push_back(name);}
      if(c.name=="describe")c.choices["--kind"]={"full","index"};
      if(c.name=="dep"){c.choices["positional"]={"add","restore","verify","host"};c.choices["--kind"]=c.choices["positional"];}
      if(c.name=="doc")c.choices["--kind"]={"project","stdlib"};
      if(c.name=="explain")c.choices["--kind"]={"index"};
      if(c.name=="completion")c.choices["--kind"]={"bash","zsh","fish","powershell"};
      if(c.name=="emit")c.choices["--kind"]={"mlir","llvm","typescript","metal","cuda","opencl"};
      if(c.name=="debug")c.choices["--kind"]={"lldb","dap","nex-dap"};
      if(c.name=="project")c.choices["--kind"]={"plan","build","package","run","test","build-test","debug","profile"};
      if(c.name=="migrate")c.choices["--kind"]={"plan","apply"};
      if(c.name=="init"||c.name=="migrate"||c.name=="find")c.choices["--language-version"]={"0.30"};
      if(c.name=="contract")c.choices["--kind"]={"runtime","intent","template","boundaries"};
      if(c.name=="task")c.choices["--kind"]={"init","notices","check","run","history","replay"};
      if(c.name=="inspect"||c.name=="inspect-private-task")c.choices["--kind"]={"plan","demand","value"};
      if(c.name=="identities")c.choices["--kind"]={"reconcile","resolve"};
      if(c.name=="search")c.choices["--field"]={"symbol","source","any"};
      if(c.name=="declarations")c.choices["--entity"]={"module","type","trait","impl"};
      if(c.name=="context")c.choices["--entity"]={"module","type","trait","impl","function","endpoint"};
      if(c.name=="context")c.choices["--kind"]={"brief"};
      if(c.name=="search")c.choices["--entity"]={"all","module","type","trait","impl","function","endpoint"};
      if(c.name=="subgraph")c.choices["--entity"]={"module","type","trait","impl","function","endpoint"};
      if(c.name=="profile"){
        c.choices["--profile"]={"profile"};c.choices["--target"]={"native"};
      }
      if(c.name=="run"||c.name=="package"||c.name=="debug")c.choices["--target"]={"native","server"};
      if(c.name=="test"){
        c.options.erase(std::remove(c.options.begin(),c.options.end(),"--entry"),c.options.end());
        c.choices["--target"]={"native","web"};
      }
      c.quietStatus=c.name=="check"||c.name=="init"||c.name=="lock"||c.name=="build"||c.name=="package";
      c.applicationArguments=c.name=="memcheck"||c.name=="run"||c.name=="debug"||c.name=="project";
      c.hidden=c.name=="inspect-private-task"||c.name=="complete";
    }
    return v;
  }();return commands;
}
const CliCommand *cliCommand(const std::string &name){
  for(const auto &command:cliCommands())if(command.name==name)return &command;return nullptr;
}
}
