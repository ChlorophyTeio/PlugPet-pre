import test from "node:test";
import assert from "node:assert/strict";
import { spawn, spawnSync } from "node:child_process";
import {
  mkdtempSync,
  copyFileSync,
  mkdirSync,
  readFileSync,
  writeFileSync,
  rmSync,
} from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { once } from "node:events";
import { createServer } from "node:net";

test(
  "Windows release: local bridge, backup, stale revision and origin checks",
  { skip: process.platform !== "win32", timeout: 20000 },
  async () => {
    const server = createServer().listen(0, "127.0.0.1");
    await once(server, "listening");
    const port = String(server.address().port);
    await new Promise((r) => server.close(r));
    const root = mkdtempSync(join(tmpdir(), "plugpet-host-"));
    mkdirSync(join(root, "PP_Monitor/M_patch/activity"), { recursive: true });
    mkdirSync(join(root, "PP_Firmware"));
    for (const file of [
      "manifest.json", "PP_Firmware/firmware.bin",
      "PlugPet.exe",
      "Start_WebUI.bat",
      "PlugPetBus.dll",
      "PP_Assistant.html",
      "PP_Monitor/config.json",
      "PP_Monitor/M_patch/activity/activity_config.json",
    ])
      copyFileSync(
        new URL("../../../release/" + file, import.meta.url),
        join(root, file),
      );
    const builtins = {
      activity:"M_patch/activity/m_activity", watching:"M_patch/watching/m_watching",
      response:"R_patch/response/response", coin_rain:"R_patch/coin_rain/coin_rain",
      typewriter:"R_patch/typewriter/typewriter",
      letter_rain:"R_patch/letter_rain/letter_rain"
    };
    for (const dll of Object.values(builtins)) {
      const path="PP_Monitor/"+dll+".dll";
      mkdirSync(join(root,path,".."),{recursive:true});
      copyFileSync(new URL("../../../release/"+path,import.meta.url),join(root,path));
    }
    const cfg = join(root, "PP_Monitor", "config.json");
    // The working copy may still be using the five-plugin setup.
    const fixture=JSON.parse(readFileSync(cfg,"utf8"));
    if(!fixture.executors.some(p=>p.name==="typewriter")) {
      fixture.executors.push({name:"typewriter",dll:builtins.typewriter+".dll",enabled:false,config:{}});
      writeFileSync(cfg,JSON.stringify(fixture));
    }
    const before = readFileSync(cfg, "utf8");
    const proc = spawn(join(root, "PlugPet.exe"), ["--web"], {
      windowsHide: true,
      cwd: root,
      env: {
        ...process.env,
        WEBUI_NO_BROWSER: "1",
        WEBUI_HOST: "127.0.0.1",
        WEBUI_PORT: port,
      },
    });
    const origin = "http://127.0.0.1:" + port;
    const post = (body, site = origin, path = "/bridge") =>
      fetch(origin + path, {
        method: "POST",
        headers: {
          Origin: site,
          "Content-Type": "application/json",
          "X-PlugPet": "1",
        },
        body: JSON.stringify(body),
      });
    try {
      proc.stderr.on("data", (data) => console.error(data.toString()));
      await Promise.race([
        once(proc.stdout, "data"),
        once(proc, "exit").then(() => {
          throw Error("host exited");
        }),
      ]);
      assert.equal((await fetch(origin + "/")).status, 200);
      assert.equal(
        (await fetch(origin + "/PP_Monitor/config.json")).status,
        404,
      );
      assert.equal(
        (await post({ op: "monitor" }, "https://example.com")).status,
        403,
      );
      assert.equal((await post({op:"deviceVersion",version:"261220"})).status,200);
      assert.equal((await post({op:"deviceVersion",version:"invalid"})).status,400);
      assert.equal((await post({op:"deviceVersion",version:""})).status,200);
      const bundle = (site = origin) => post({}, site, "/bundled-firmware");
      assert.equal((await bundle("https://example.com")).status,403);
      const bin = await bundle();
      assert.equal(bin.status,200);
      assert.deepEqual(Buffer.from(await bin.arrayBuffer()),readFileSync(join(root,"PP_Firmware/firmware.bin")));
      assert.equal(JSON.parse(readFileSync(join(root,"manifest.json"),"utf8")).hostApi,7);
      mkdirSync(join(root,"sdcard/anim/a"),{recursive:true});
      writeFileSync(join(root,"sdcard/config.txt"),"# test");
      writeFileSync(join(root,"sdcard/anim/a/1.espimg"),"123456789");
      const scan = await (await post({op:"sdcardScan"})).json();
      assert.deepEqual(scan.files,[
        {path:"anim/a/1.espimg",size:9},
        {path:"config.txt",size:6},
      ]);
      const checksums = await (await post({op:"sdcardCrc",paths:["anim/a/1.espimg","config.txt"]})).json();
      assert.deepEqual(checksums.files.map(row=>[row.path,row.crc.length]),[["anim/a/1.espimg",8],["config.txt",8]]);
      assert.equal(checksums.files[0].crc,"cbf43926");
      assert.equal((await post({op:"sdcardCrc",paths:["../manifest.json"]})).status,400);
      assert.equal((await post({op:"sdcardCrc",paths:["anim/missing.espimg"]})).status,400);
      writeFileSync(join(root,"manifest.json"),'{"firmwareSha256":"bad"}');
      assert.equal((await bundle()).status,400);
      const cast = {op: "backgroundCast", action: "status"};
      assert.equal((await post({...cast, action:"start", source:"unknown"})).status,400);
      assert.equal((await post(cast, "https://example.com")).status, 403);
      assert.equal((await (await post(cast)).json()).running, false);
      assert.equal((await post({...cast, action:"start", ip:"invalid"})).status, 400);
      const pageState = await (await post({op:"webUpdate",action:"status"})).json();
      assert.equal(pageState.staged, "");
      assert.equal(pageState.canApply, true);
      assert.equal((await post({op:"webUpdate",action:"apply",version:"999999"})).status,400);
      assert.equal((await post({op:"webUpdate",action:"prepare",tag:"not-a-release"})).status,400);
      assert.equal((await post({ op: "ports" })).status, 200);
      assert.equal(
        (await post({ op: "parameters", name: "../config" })).status,
        400,
      );
      const params = await (
        await post({ op: "parameters", name: "activity" })
      ).json();
      for(const name of Object.keys(builtins)) {
        const p=await (await post({op:"parameters",name})).json();
        assert.equal(p.template,true,JSON.stringify(p));
        assert.ok(Object.keys(p.values).length>0);
        if(name==="typewriter") {
          assert.equal(p.values.anim,7);
          assert.equal(p.values.background_opacity,220);
          const saved=await post({...p,op:"update",values:{font:24,border_color:"#123ABC",background_opacity:0}});
          assert.equal(saved.status,200);
          const read=await (await post({op:"parameters",name})).json();
          assert.deepEqual(read.values,{...p.values,font:24,border_color:"#123ABC",background_opacity:0});
        }
        if(name==="response") {
          assert.equal((await post({...p,op:"update",values:{enter:""}})).status,400);
          p.values.enter="sa:3";
          assert.equal((await post({...p,op:"update"})).status,200);
          const read=await (await post({op:"parameters",name})).json();
          assert.equal(read.values.enter,"sa:3");
          assert.match(read.source,/response_config.json/);
        }
      }
      const originalConfig=JSON.parse(before);
      originalConfig.monitors.find(m=>m.name==="watching").config={prob_browser:71, flag:true};
      writeFileSync(cfg,JSON.stringify(originalConfig));
      const inline=await (await post({op:"parameters",name:"watching"})).json();
      assert.equal(inline.values.flag,true);
      assert.equal(inline.values.prob_browser,71);
      assert.equal(inline.values.prob_player,95);
      writeFileSync(cfg,before);
      assert.equal((await post({...inline,op:"update"})).status,400);
      params.values.typing_prob = 73;
      const change = { ...params, op: "update" };
      assert.equal((await post(change)).status, 200);
      assert.equal((await post(change)).status, 400);
      assert.equal(
        JSON.parse(
          readFileSync(
            join(root, "PP_Monitor/M_patch/activity/activity_config.json"),
            "utf8",
          ),
        ).typing_prob,
        73,
      );
      assert.equal(
        (await post({ op: "io", lease: "invalid", line: "" })).status,
        400,
      );
      const state = await (await post({ op: "monitor" })).json();
      assert.equal(state.running, false);
      state.showTray = !state.showTray;
      state.monitors[0].enabled = !state.monitors[0].enabled;
      state.executors[0].dll = "untrusted";
      const steps=[{type:"serial",cmd:"sa:3"},{type:"delay",ms:50},
        {type:"wait_serial",match:"bk:esp",timeout_ms:2000},{type:"log",text:"完成"}];
      for(const bad of [Array(17).fill(steps[0]),[{type:"delay",ms:-1}],[{type:"serial",cmd:"a\nb"}]])
        assert.equal((await post({...state,op:"save",behaviors:{activity:bad}})).status,400);
      assert.equal((await post({...state,op:"save",exitBehaviors:{activity:[{type:"serial",cmd:""}]}})).status,400);
      state.monitors[0].persist=!state.monitors[0].persist;
      state.exitBehaviors.activity=steps.slice().reverse();
      state.behaviors.activity=steps;
      const edit = { ...state, op: "save" };
      const saved = await post(edit);
      assert.equal(saved.status, 200, await saved.text());
      assert.equal(readFileSync(cfg + ".webui.bak", "utf8"), before);
      const next = JSON.parse(readFileSync(cfg, "utf8"));
      assert.equal(next.monitors[0].persist,state.monitors[0].persist);
      assert.deepEqual(next.exitBehaviors.activity,state.exitBehaviors.activity);
      assert.deepEqual(next.behaviors.activity,steps);
      assert.equal(next.hidden_start, !state.showTray);
      assert.equal(next.monitors[0].enabled, state.monitors[0].enabled);
      assert.deepEqual(next.executors, JSON.parse(before).executors);
      assert.deepEqual(next.behaviors, {...JSON.parse(before).behaviors,activity:steps});
      assert.equal((await post(edit)).status, 400);
      const latest = await (await post({ op: "monitor" })).json();
      assert.equal(
        (
          await post({
            ...latest,
            op: "save",
            links: [{ monitor: "unknown", exec: "bad", mode: "bad" }],
          })
        ).status,
        400,
      );
      assert.equal(
        (await post({ ...latest, op: "save", links: [] })).status,
        200,
      );
      assert.deepEqual(JSON.parse(readFileSync(cfg, "utf8")).links, []);
      const disconnected=await (await post({op:"monitor"})).json();
      assert.deepEqual(disconnected.exitBehaviors.activity,state.exitBehaviors.activity);
      disconnected.exitBehaviors.activity=[];
      const cleared=await (await post({...disconnected,op:"save"})).json();
      assert.equal(cleared.exitBehaviors.activity,undefined);
      assert.deepEqual(cleared.behaviors.activity,steps);
      const duplicate = spawnSync(join(root, "PlugPet.exe"), ["--web"], {
        windowsHide: true, timeout: 4000, encoding: "utf8",
        env: { ...process.env, WEBUI_NO_BROWSER: "1", WEBUI_PORT: port },
      });
      assert.equal(duplicate.status, 0);
      assert.match(duplicate.stdout, /already running/);
      const stopped = once(proc, "exit");
      const stop = spawnSync("cmd.exe", ["/d", "/c", "Start_WebUI.bat", "--stop"], {
        cwd: root,
        windowsHide: true, timeout: 4000,
      });
      assert.equal(stop.status, 0);
      assert.equal((await stopped)[0], 0);
      await assert.rejects(fetch(origin, { signal: AbortSignal.timeout(1500) }));
    } finally {
      if (proc.exitCode === null) {
        const exit = once(proc, "exit");
        proc.kill();
        await exit;
      }
      rmSync(root, { recursive: true, force: true, maxRetries: 3 });
    }
  },
);
