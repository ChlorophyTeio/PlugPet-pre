import test from "node:test";
import assert from "node:assert/strict";
import {spawnSync} from "node:child_process";
import {mkdtempSync, mkdirSync, copyFileSync, writeFileSync, rmSync} from "node:fs";
import {join, dirname} from "node:path";
import {tmpdir} from "node:os";

test("Monitor orders exit before entry, handles idle, persist and repeated winners", {skip:process.platform!=="win32"},()=>{
  const root=mkdtempSync(join(tmpdir(),"pp-actions-"));
  const copy=file=>{
    mkdirSync(dirname(join(root,file)),{recursive:true});
    copyFileSync(new URL("../../../release/PP_Monitor/"+file,import.meta.url),join(root,file));
  };
  const plugin=(name,dll)=>{
    copy(dll);
    return {name,dll,enabled:true,cooldown_ms:10000,config:{}};
  };
  const serial=cmd=>({type:"serial",cmd});
  try {
    copy("PP_Monitor.exe");
    const cfg={
      version:3,analysis_interval_ms:5000,min_probability:50,
      monitors:[plugin("activity","M_patch/activity/m_activity.dll"),plugin("watching","M_patch/watching/m_watching.dll")],
      executors:[plugin("letter_rain","R_patch/letter_rain/letter_rain.dll"),plugin("coin_rain","R_patch/coin_rain/coin_rain.dll")],
      bindings:{typing:["letter_rain"],watching:["coin_rain"],always:[]},
      links:[{monitor:"activity",mode:"typing",exec:"letter_rain"},{monitor:"watching",mode:"watching",exec:"coin_rain"}],
      behaviors:{activity:[serial("enterA")],watching:[serial("enterB")]},
      exitBehaviors:{activity:[serial("leaveA"),{type:"delay",ms:42},{type:"wait_serial",match:"ack",timeout_ms:50},serial("doneA")],watching:[serial("leaveB")]}
    };
    for (const persist of [false,true]) {
      for(const m of cfg.monitors) m.persist=persist;
      writeFileSync(join(root,"config.json"),JSON.stringify(cfg));
      const result=spawnSync(join(root,"PP_Monitor.exe"),["--plugin-selftest"],{cwd:root,windowsHide:true,encoding:"utf8",timeout:8000});
      const log=result.stdout;
      assert.equal(result.status,0,log+result.stderr);
      const commands=Array.from(log.matchAll(/\[behavior\] serial: (\w+)/g),m=>m[1]);
      assert.deepEqual(commands,["enterA","leaveA","doneA","enterB",...persist?[]:["leaveB"]],log);
      assert.match(log,/wait serial timeout: ack/);
      assert.equal(log.includes("exit=4 enter=1"),persist,log);
    }
  } finally {rmSync(root,{recursive:true,force:true,maxRetries:3});}
});
