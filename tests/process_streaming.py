"""Exercise the shipped streaming process provider from a native NEX program."""
import json
import os
import subprocess
import sys
import unittest

import support as harness


class StreamingProcess(harness.ToolchainCase):
    def test_binary_streams_and_process_retirement(self):
        provider = self.root / "provider"
        policy = self.root / "tools.json"
        policy.write_text(json.dumps({"schema": "nex.process-tools/1", "tools": {"CAT": "/bin/cat", "SLEEP": "/bin/sleep", "FIXTURE": sys.executable}}))
        prepare = harness.REPO / "tools/process_provider/prepare.py"
        env = {**os.environ, "NEX_RESOURCE_DIR": str(harness.REPO)}
        self.assertEqual(subprocess.run(
            [sys.executable, prepare, "--compiler", harness.NEX, "--resources", harness.REPO,
             "--policy", policy, "--output", provider], env=env, timeout=90, check=True).returncode, 0)
        project = provider / "nex.json"
        manifest = json.loads(project.read_bytes())
        manifest["entry"] = "main.nex"
        project.write_text(json.dumps(manifest))
        (provider / "main.nex").write_text("""
module process_streaming_fixture;
import "std/process.nex" as process;
import "./process_bindings.nex" as binding;
server fn verify_full_duplex(supervisor:process::Supervisor)->unit !{task,ffi,throw} {
  let script:str="import sys; o=sys.stdout.buffer; e=sys.stderr.buffer; o.write(b'A'*262144); o.flush(); e.write(b'E'*262144); e.flush(); assert len(sys.stdin.buffer.read())==262144";
  let active:process::Child=unwrap(process::start(supervisor,"FIXTURE",["-c",script]));
  let totals:list<i64>=with_tasks(2,server fn(scope:task_scope)->list<i64> !{task,ffi,throw} {
    let writer:task<unit>=task_spawn(scope,server fn()->unit !{task,ffi} {
      let payload:bytes=bytes(65536,fn(index:i64)->i64{return index%256;});
      var blocks:i64=0;
      while blocks<4 {
        var offset:i64=0;
        while offset<len(payload) {
          let amount:i64=unwrap(process::write(supervisor,active,slice(payload,offset,len(payload)-offset),3000));
          assert(amount>0);
          offset=offset+amount;
        }
        blocks=blocks+1;
      }
      assert(unwrap(process::close_input(supervisor,active,3000)));
    });
    var out:i64=0;
    var errors:i64=0;
    var done:bool=false;
    while !done {
      let chunk:process::OutputChunk=unwrap(process::read_output(supervisor,active,32768,3000));
      done=chunk.done;
      if !done {
        if chunk.stderr_stream {
          assert(chunk.data[0]==69);
          errors=errors+len(chunk.data);
        } else {
          assert(chunk.data[0]==65);
          out=out+len(chunk.data);
        }
      }
    }
    task_wait(writer);
    return [out,errors];
  });
  assert(totals==[262144,262144]);
  assert(unwrap(process::wait(supervisor,active,1000))==0);
  assert(process::close(active));
}

server fn main() -> unit !{task,ffi,io,throw} {
  let supervisor:process::Supervisor=binding::supervisor();
  let cat:process::Child=unwrap(process::start(supervisor,"CAT",[]));
  let payload:bytes=unwrap(bytes([0,255,13,10,42]));
  var written:i64=0;
  while written<len(payload) {
    let amount:i64=unwrap(process::write(supervisor,cat,slice(payload,written,len(payload)-written),1000));
    assert(amount>0);
    written=written+amount;
  }
  assert(unwrap(process::close_input(supervisor,cat,1000)));
  var read:i64=0;
  while read<len(payload) {
    let chunk:bytes=unwrap(process::read(supervisor,cat,false,2,1000));
    assert(len(chunk)>0 && chunk==slice(payload,read,len(chunk)));
    read=read+len(chunk);
  }
  assert(len(unwrap(process::read(supervisor,cat,false,2,1000)))==0);
  assert(len(unwrap(process::read(supervisor,cat,true,2,1000)))==0);
  assert(unwrap(process::wait(supervisor,cat,1000))==0);
  assert(process::close(cat));
  let slow:process::Child=unwrap(process::start(supervisor,"SLEEP",["30"]));
  with_tasks(1,server fn(scope:task_scope)->unit !{task,ffi,throw} {
    let ready:channel<bool>=channel_new<bool>(scope,0);
    let pending:task<result<bytes>>=task_spawn(scope,server fn()->result<bytes> !{task,ffi} {
      assert(task_send(ready,true));
      return process::read(supervisor,slow,false,8,3000);
    });
    assert(unwrap(task_recv(ready)));
    task_yield();
    assert(task_cancel(pending));
  });
  assert(error_code(process::wait(supervisor,slow,30))=="E_PROCESS_TIMEOUT");
  assert(unwrap(process::stop(supervisor,slow,1000))==137);
  assert(process::close(slow));
  verify_full_duplex(supervisor);
  print("PROCESS_STREAMING_OK");
}
""")
        result = self.cli("run", "--foreign", "foreign.json", cwd=provider,
                          env=env, timeout=180)
        self.assertEqual(result["stdout"], "PROCESS_STREAMING_OK\n")


if __name__ == "__main__":
    unittest.main()
