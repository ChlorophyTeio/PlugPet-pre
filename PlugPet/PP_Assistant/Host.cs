// .NET Framework 4.x; no runtime downloads or persistent service.
using System;
using System.IO;
using System.IO.Ports;
using System.Diagnostics;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Web.Script.Serialization;
using Map = System.Collections.Generic.Dictionary<string,object>;

class Host {
    const string Bus = "PlugPetBus.dll";
    [DllImport(Bus,ExactSpelling=true,CharSet=CharSet.Unicode)] static extern int active(string port);
    [DllImport(Bus,ExactSpelling=true,CharSet=CharSet.Unicode)] static extern int attach(string port);
    [DllImport(Bus)] static extern void detach();
    [DllImport(Bus)] static extern int exchange([Out] byte[] rx,int capacity,byte[] tx,int count);
    [DllImport(Bus)] static extern int tray(int pid,int quit);

    static readonly string root = AppDomain.CurrentDomain.BaseDirectory;
    static readonly string dir = Path.GetFullPath(Path.Combine(root,"PP_Monitor"));
    static readonly string exe = Path.Combine(dir,"PP_Monitor.exe");
    static readonly string config = Path.Combine(dir,"config.json");
    static readonly JavaScriptSerializer json = new JavaScriptSerializer();
    static readonly UTF8Encoding utf = new UTF8Encoding(false,true);
    static readonly byte[] rx = new byte[32768];
    static string lease, origin;
    static DateTime last;
    static bool native;

    static string Revision(byte[] bytes) {
        using(var sha=SHA256.Create()) return Convert.ToBase64String(sha.ComputeHash(bytes));
    }
    static Process MonitorProcess() {
        int session=Process.GetCurrentProcess().SessionId;
        // Still allow a running legacy copy to be stopped during upgrades.
        foreach(var candidate in new[]{exe,Path.Combine(dir,"main.exe")})
        foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(candidate))) {
            try {
                if(p.SessionId==session && String.Equals(p.MainModule.FileName,candidate,StringComparison.OrdinalIgnoreCase)) return p;
            } catch(System.ComponentModel.Win32Exception) {} catch(InvalidOperationException) {}
            p.Dispose();
        }
        return null;
    }
    static Map[] Items(Map cfg,string key) {
        return cfg.ContainsKey(key) ? ((object[])cfg[key]).Cast<Map>().ToArray() : new Map[0];
    }
    static string Name(Map m) {return (string)m["name"];}
    static string[] Modes(Map cfg) {
        return ((Map)cfg["bindings"]).Keys.Concat(Items(cfg,"links").Select(l=>(string)l["mode"]))
            .Where(s=>s!="always").Distinct().ToArray();
    }
    static void Require(bool ok,string msg) { if(!ok) throw new InvalidDataException(msg); }
    static Map Behaviors(Map cfg,string key) {
        var source=cfg.ContainsKey(key)?(Map)cfg[key]:new Map();
        return Items(cfg,"monitors").Where(m=>source.ContainsKey(Name(m)))
            .ToDictionary(Name,m=>source[Name(m)]);
    }
    static void CheckAction(Map a) {
        string type=(string)a["type"];
        Require(new[]{"serial","delay","wait_serial","log"}.Contains(type),"无效的连线动作");
        if(type=="delay" || type=="wait_serial") {
            int ms=(int)a[type=="delay"?"ms":"timeout_ms"];
            Require(ms>=0 && ms<=600000,"时间范围 0–600000 ms");
        }
        if(type=="delay") return;
        string text=(string)a[type=="serial"?"cmd":type=="log"?"text":"match"];
        Require(!String.IsNullOrWhiteSpace(text) && text.IndexOfAny(new[]{'\r','\n','\0'})<0 &&
            utf.GetByteCount(text)<(type=="wait_serial"?128:256),"指令或文本为空、过长或包含换行");
    }
    static void Save(Map cfg,Map body,string revision) {
        Require((string)body["revision"]==revision,"配置已变更，请刷新后再编辑");
        foreach(string group in new[]{"monitors","executors"}) {
            foreach(var item in Items(cfg,group)) {
                var edit=Items(body,group).Single(i=>Name(i)==Name(item));
                item["enabled"]=(bool)edit["enabled"];
                if(group=="monitors" && edit.ContainsKey("persist") && (item.ContainsKey("persist") || (bool)edit["persist"]))
                    item["persist"]=(bool)edit["persist"];
                if(group=="monitors" && item.ContainsKey("cooldown_ms")) {
                    int delay=(int)edit["cooldown_ms"];
                    Require(delay>=0 && delay<=3600000,"冷却时间范围 0–3600000 ms");
                    item["cooldown_ms"]=delay;
                }
            }
        }
        if(body.ContainsKey("showTray")) cfg["hidden_start"]=!(bool)body["showTray"];
        var bindings=(Map)cfg["bindings"];
        Require(cfg.ContainsKey("links") && bindings.ContainsKey("always"),"需要 v3 配置");
        var modes=Modes(cfg);
        var monitors=Items(cfg,"monitors").Select(Name);
        var executors=Items(cfg,"executors").Select(Name);
        var previous=Items(cfg,"links");
        var links=Items(body,"links").Select(l=>{
            string m=(string)l["monitor"],mode=(string)l["mode"],r=(string)l["exec"];
            Require(monitors.Contains(m) && modes.Contains(mode) && executors.Contains(r),"无效的插件连线");
            return previous.FirstOrDefault(old=>(string)old["monitor"]==m && (string)old["mode"]==mode && (string)old["exec"]==r)
                ?? new Map{{"monitor",m},{"mode",mode},{"exec",r}};
        }).ToArray();
        var always=((object[])body["always"]).Cast<string>().Distinct().ToArray();
        Require(links.Length<=32 && always.Length<=8 && always.All(executors.Contains),"连线或常驻插件超限");
        bindings["always"]=always;
        cfg["links"]=links;
        foreach(var group in new[]{"behaviors","exitBehaviors"}) {
            if(!body.ContainsKey(group)) continue;
            var source=cfg.ContainsKey(group)?(Map)cfg[group]:new Map();
            foreach(var pair in (Map)body[group]) {
                Require(monitors.Contains(pair.Key),"未知识别插件");
                if(source.ContainsKey(pair.Key) && json.Serialize(source[pair.Key])==json.Serialize(pair.Value)) continue;
                var actions=(object[])pair.Value;
                Require(actions.Length<=16,"最多 16 个动作");
                foreach(Map action in actions) CheckAction(action);
                if(actions.Length==0) source.Remove(pair.Key);
                else source[pair.Key]=actions;
            }
            if(source.Count>0) cfg[group]=source;
        }
        foreach(var mode in modes) {
            if(previous.Where(l=>(string)l["mode"]==mode).SequenceEqual(links.Where(l=>(string)l["mode"]==mode))) continue;
            var targets=links.Where(l=>(string)l["mode"]==mode).Select(l=>(string)l["exec"]).Distinct().ToArray();
            Require(targets.Length<=8,"每种模式最多 8 个响应");
            if(bindings.ContainsKey(mode)) bindings[mode]=targets;
        }
        ReplaceConfig(config,cfg,revision);
    }
    static void ReplaceConfig(string path,Map cfg,string revision) {
        string tmp=path+"."+Guid.NewGuid()+".tmp";
        try {
            File.WriteAllText(tmp,json.Serialize(cfg),utf);
            Require(Revision(File.ReadAllBytes(path))==revision,"配置已变更，请重新读取");
            File.Replace(tmp,path,path+".webui.bak");
        } finally { if(File.Exists(tmp)) File.Delete(tmp); }
    }
    // Map as data only. Opening the editor must never run plugin code or resolve its imports.
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string path,IntPtr file,uint flags);
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern IntPtr FindResource(IntPtr module,string name,IntPtr type);
    [DllImport("kernel32")] static extern int SizeofResource(IntPtr module,IntPtr resource);
    [DllImport("kernel32")] static extern IntPtr LoadResource(IntPtr module,IntPtr resource);
    [DllImport("kernel32")] static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr module);
    static Map Defaults(string path) {
        if(!File.Exists(path)) return new Map();
        var module=LoadLibraryEx(path,IntPtr.Zero,2); // LOAD_LIBRARY_AS_DATAFILE
        if(module==IntPtr.Zero) return new Map();
        try {
            var resource=FindResource(module,"PP_CONFIG",new IntPtr(10)); // RT_RCDATA
            if(resource==IntPtr.Zero) return new Map();
            int size=SizeofResource(module,resource);
            Require(size>0 && size<=65536,"插件参数模板大小异常");
            var data=LockResource(LoadResource(module,resource));
            Require(data!=IntPtr.Zero,"无法读取插件参数模板");
            var bytes=new byte[size];
            Marshal.Copy(data,bytes,0,size);
            return (Map)json.DeserializeObject(utf.GetString(bytes).TrimStart('\uFEFF'));
        } finally { FreeLibrary(module); }
    }
    static object Parameters(Map body,bool write) {
        var cfg=(Map)json.DeserializeObject(File.ReadAllText(config,utf));
        var plugin=Items(cfg,"monitors").Concat(Items(cfg,"executors")).Single(m=>Name(m)==(string)body["name"]);
        string name=Name(plugin);
        Require(System.Text.RegularExpressions.Regex.IsMatch(name,@"^[a-zA-Z0-9_-]+$"),"无效插件名");
        string dll=(string)plugin["dll"];
        string full=Path.GetFullPath(Path.Combine(dir,dll));
        Require(full.StartsWith(dir+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase)
            && full.EndsWith(".dll",StringComparison.OrdinalIgnoreCase),"仅支持发布目录内插件");
        string path=Path.Combine(Path.GetDirectoryName(full),name+"_config.json");
        string legacy=Path.Combine(dir,name+"_config.json");
        if(!File.Exists(path) && File.Exists(legacy)) path=legacy;
        bool exists=File.Exists(path);
        var values=Defaults(full);
        bool template=values.Count>0;
        var bytes=exists?File.ReadAllBytes(path):null;
        string fileRevision=exists?Revision(bytes):"";
        var current=exists?(Map)json.DeserializeObject(utf.GetString(bytes).TrimStart('\uFEFF')):
            plugin.ContainsKey("config")?plugin["config"] as Map:null;
        if(current!=null) foreach(var entry in current) values[entry.Key]=entry.Value;
        string source=exists?path.Substring(dir.Length+1):current!=null && current.Count>0?"config.json · 内联配置":template?"DLL 默认值":"无参数模板";
        string revision=Revision(utf.GetBytes(dll+"\n"+source+"\n"+fileRevision+"\n"+json.Serialize(values)));
        var editable=values.Where(k=>k.Value is int || k.Value is string || k.Value is bool).ToDictionary(k=>k.Key,k=>k.Value);
        if(write) {
            var updates=(Map)body["values"];
            foreach(var item in updates) {
                Require(editable.ContainsKey(item.Key) && item.Value!=null && item.Value.GetType()==editable[item.Key].GetType(),"未知参数或类型不匹配");
                if(item.Value is int) {
                    int number=(int)item.Value;
                    Require(number>=0 && number<=(item.Key.Contains("prob")?100:3600000),"参数超出范围");
                }
                if(item.Value is string) {
                    var value=(string)item.Value;
                    Require(value.Length<=1024 && value.IndexOfAny(new[]{'\r','\n','\0'})<0,"请使用单行文本");
                }
                values[item.Key]=item.Value;
            }
            Require((string)body["revision"]==revision,"参数已变更，请重新读取");
            if(name=="response") {
                Require(values.ContainsKey("enter") && !String.IsNullOrWhiteSpace(values["enter"] as string),"通用响应需要进入指令");
                foreach(string key in new[]{"enter","after","exit"}) {
                    if(!values.ContainsKey(key)) continue;
                    string command=values[key] as string;
                    Require(command!=null && utf.GetByteCount(command)<256 && !command.Any(Char.IsControl),"响应指令须为最多 255 字节的单行文本");
                }
            }
            Require(utf.GetByteCount(json.Serialize(values))<768,"插件配置须小于 768 字节");
            if(exists) ReplaceConfig(path,values,fileRevision);
            else {
                Require(editable.Count>0 && Directory.Exists(Path.GetDirectoryName(path)),"插件目录或参数缺失");
                string tmp=path+"."+Guid.NewGuid()+".tmp";
                try {
                    File.WriteAllText(tmp,json.Serialize(values),utf);
                    File.Move(tmp,path);
                } finally { if(File.Exists(tmp)) File.Delete(tmp); }
            }
            return Parameters(body,false);
        }
        return new {name,dll,source,template,revision,values=editable};
    }
    static object MonitorApi(Map body,string op) {
        using(var proc=MonitorProcess()) {
            if(op=="start" && proc==null) {
                using(var child=Process.Start(new ProcessStartInfo(exe){ WorkingDirectory=dir,UseShellExecute=false,CreateNoWindow=true })) {}
            }
            if(op=="stop" || op=="reload") {
                Require(native && proc!=null && tray(proc.Id,op=="stop"?1:0)!=0,"未找到同权限的托盘实例");
                if(op=="stop") proc.WaitForExit(1500);
            }
        }
        byte[] raw=File.ReadAllBytes(config);
        var cfg=(Map)json.DeserializeObject(utf.GetString(raw).TrimStart('\uFEFF'));
        if(op=="save") {
            Save(cfg,body,Revision(raw));
            return MonitorApi(body,"monitor");
        }
        using(var p=MonitorProcess()) return new {
            behaviors=Behaviors(cfg,"behaviors"), exitBehaviors=Behaviors(cfg,"exitBehaviors"), running=p!=null, showTray=!(cfg.ContainsKey("hidden_start") && (bool)cfg["hidden_start"]), revision=Revision(raw), modes=Modes(cfg),
            monitors=Items(cfg,"monitors").Select(m=>new {name=Name(m),enabled=m["enabled"],persist=m.ContainsKey("persist") && (bool)m["persist"],cooldown_ms=m.ContainsKey("cooldown_ms")?m["cooldown_ms"]:null}),
            executors=Items(cfg,"executors").Select(m=>new {name=Name(m),enabled=m["enabled"]}),
            links=Items(cfg,"links").Select(l=>new {monitor=l["monitor"],mode=l["mode"],exec=l["exec"]}),
            always=((Map)cfg["bindings"])["always"]
        };
    }
    static void Close() { if(native) detach(); lease=null; }
    static object Discover() {
        var devices = new Dictionary<string,string>();
        using(var udp=new UdpClient(0)) {
            udp.EnableBroadcast=true;
            byte[] query=Encoding.ASCII.GetBytes("PlugPet discover v2");
            var targets=new HashSet<IPAddress>{IPAddress.Broadcast};
            foreach(var nic in System.Net.NetworkInformation.NetworkInterface.GetAllNetworkInterfaces()) {
                if(nic.OperationalStatus!=System.Net.NetworkInformation.OperationalStatus.Up)
                    continue;
                foreach(var uni in nic.GetIPProperties().UnicastAddresses) {
                    if(uni.Address.AddressFamily!=AddressFamily.InterNetwork || uni.IPv4Mask==null)
                        continue;
                    byte[] ip=uni.Address.GetAddressBytes(), mask=uni.IPv4Mask.GetAddressBytes();
                    for(int i=0;i<4;i++) ip[i]|=(byte)~mask[i];
                    targets.Add(new IPAddress(ip));
                }
            }
            foreach(var target in targets) {
                try { udp.Send(query,query.Length,new IPEndPoint(target,38765)); }
                catch(SocketException) {}
            }
            var clock=Stopwatch.StartNew();
            while(clock.ElapsedMilliseconds<1600 && devices.Count<32) {
                if(!udp.Client.Poll(50000,SelectMode.SelectRead)) continue;
                IPEndPoint peer=new IPEndPoint(IPAddress.Any,0);
                string reply=Encoding.ASCII.GetString(udp.Receive(ref peer));
                if(peer.Port==38765 && System.Text.RegularExpressions.Regex.IsMatch(reply,@"^PlugPet v2 [0-9A-F]{6}$"))
                    devices[peer.Address.ToString()]=reply.Substring(11);
            }
        }
        return devices.Select(d=>new {ip=d.Key,id=d.Value}).ToArray();
    }

    static volatile string flashState = "";
    static void ValidateFirmware(byte[] data) {
        Require(data.Length>=256 &&
                data[0]==0xe9 && data[12]==9 && data[13]==0 && data[23]==1 &&
                Encoding.ASCII.GetString(data,48,6)=="ppnet-" &&
                Encoding.ASCII.GetString(data,80,13)=="esp_desk_sys\0",
                "请选择 PlugPet ESP32-S3 的 ppnet 应用 firmware.bin");
        using(var sha=SHA256.Create())
            Require(sha.ComputeHash(data,0,data.Length-32).SequenceEqual(data.Skip(data.Length-32)),
                    "固件校验失败，请重新获取 BIN");
    }
    static object Flash(HttpListenerRequest req) {
        string port=req.QueryString["port"];
        Require(flashState!="running" && lease==null,"请先断开串口或等待烧录结束");
        byte[] data;
        using(var reader=new BinaryReader(req.InputStream)) {
            data=reader.ReadBytes((int)req.ContentLength64);
        }
        Require(data.Length==req.ContentLength64,"文件传输不完整");
        ValidateFirmware(data);
        Require(native && port!=null && System.Text.RegularExpressions.Regex.IsMatch(port,@"^COM[1-9][0-9]{0,4}$")
            && SerialPort.GetPortNames().Contains(port),"未找到所选串口");
        Require(active(port)==0,"请退出 PP_Monitor 并释放串口");
        string tool=Path.Combine(root,"PlugPetFlash.exe");
        Require(File.Exists(tool),"缺少 PlugPetFlash.exe，请完整解压发布包");
        flashState="running";
        new System.Threading.Thread(()=>{
            string work=Path.Combine(Path.GetTempPath(),"PlugPet-"+Guid.NewGuid().ToString("N"));
            try {
                string fw=Directory.CreateDirectory(Path.Combine(work,"PP_Firmware")).FullName;
                string bin=Path.Combine(work,"PlugPetFlash.exe");
                File.Copy(tool,bin);
                File.WriteAllBytes(Path.Combine(fw,"firmware.bin"),data);
                using(var child=Process.Start(new ProcessStartInfo(bin,port){WorkingDirectory=work,UseShellExecute=true})) {
                    child.WaitForExit();
                    flashState=child.ExitCode==0?"ok":"烧录失败，请释放串口并按 BOOT + RESET 后重试";
                }
            } catch(Exception e) { flashState="无法烧录："+e.Message; }
            finally {
                try { Directory.Delete(work,true); } catch(Exception e) { Console.WriteLine(e.Message); }
            }
        }).Start();
        return new {state=flashState};
    }
    static readonly string htmlPath=Path.Combine(root,"PP_Assistant.html");
    static System.Threading.Tasks.Task<byte[]> download;
    static bool downloadOnly;
    static string downloadTag, stagingTag, stagingVersion;
    static byte[] stagingPage;
    static string requested;
    static DateTime deadline;
    static bool SafeToReplace() {
        return lease==null && flashState!="running" && !BackgroundCast.Running;
    }
    static byte[] Fetch(string url,int limit) {
        var req=(HttpWebRequest)WebRequest.Create(url);
        req.UserAgent="PlugPet-WebUI";
        req.Timeout=15000;
        req.ReadWriteTimeout=15000;
        using(var res=req.GetResponse())
        using(var stream=res.GetResponseStream())
        using(var buf=new MemoryStream()) {
            byte[] block=new byte[16384];
            int n;
            while((n=stream.Read(block,0,block.Length))>0) {
                Require(buf.Length+n<=limit,"文件超出大小限制");
                buf.Write(block,0,n);
            }
            return buf.ToArray();
        }
    }
    static string Digest(byte[] data) {
        using(var sha=SHA256.Create()) return BitConverter.ToString(sha.ComputeHash(data)).Replace("-","").ToLowerInvariant();
    }
    static readonly uint[] crcTable=Enumerable.Range(0,256).Select(n=>{
        uint v=(uint)n;
        for(int i=0;i<8;i++) v=(v&1)!=0 ? 0xedb88320u^(v>>1) : v>>1;
        return v;
    }).ToArray();
    static string Crc32(string path) {
        uint crc=0xffffffffu;
        using(var stream=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite)) {
            var block=new byte[32768];
            int n;
            while((n=stream.Read(block,0,block.Length))>0)
                for(int i=0;i<n;i++) crc=crcTable[(crc^block[i])&0xff]^(crc>>8);
        }
        return (~crc).ToString("x8");
    }
    static string CardRoot() {
        string card=Path.GetFullPath(Path.Combine(root,"sdcard"));
        Require(Directory.Exists(card),"未找到本地 sdcard 文件夹");
        return card;
    }
    static string CardFile(string card,string relative) {
        Require(!String.IsNullOrEmpty(relative) && relative.Length<=400 &&
            relative.IndexOfAny(new[]{'\\',':','\0','*','?','"','<','>','|'})<0 &&
            relative.Split('/').All(part=>part.Length>0 && part!="." && part!=".."),"无效素材路径");
        string path=Path.GetFullPath(Path.Combine(card,relative.Replace('/',Path.DirectorySeparatorChar)));
        Require(path.StartsWith(card+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase),"无效素材路径");
        Require(File.Exists(path),"文件不存在");
        return path;
    }
    static object SdcardFiles(string action,Map b) {
        string card=CardRoot();
        if(action=="sdcardScan") {
            string margin=card+Path.DirectorySeparatorChar;
            var files=Directory.GetFiles(card,"*",SearchOption.AllDirectories)
                .Select(path=>new {path=path.Substring(margin.Length).Replace('\\','/'),size=new FileInfo(path).Length})
                .OrderBy(item=>item.path,StringComparer.OrdinalIgnoreCase).ToArray();
            return new {files};
        }
        Require(action=="sdcardCrc","未知储存操作");
        var requested=b.ContainsKey("paths") ? b["paths"] as object[] : null;
        Require(requested!=null && requested.Length<=1024,"素材列表无效");
        var rows=new List<object>();
        var seen=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach(var item in requested) {
            string relative=item as string;
            Require(relative!=null && seen.Add(relative),"素材路径无效或重复");
            string path=CardFile(card,relative);
            rows.Add(new {path=relative,crc=Crc32(path)});
        }
        return new {files=rows.ToArray()};
    }
    static byte[] PublishedPage(string tag) {
        const string repo="yukModule/PlugPet";
        var parser=new JavaScriptSerializer();
        var release=(Map)parser.DeserializeObject(utf.GetString(Fetch("https://api.github.com/repos/"+repo+"/releases/tags/"+tag,1048576)));
        Require(!(bool)release["draft"] && (string)release["tag_name"]==tag &&
            (bool)release["prerelease"]==tag.StartsWith("firmware-pre-"),"发布通道不匹配");
        string url="https://raw.githubusercontent.com/"+repo+"/"+tag+"/release/";
        byte[] manifest=Fetch(url+"manifest.json",16384);
        bool verified=false;
        foreach(Map asset in (object[])release["assets"])
            if((string)asset["name"]=="manifest.json" && (string)asset["digest"]=="sha256:"+Digest(manifest)) verified=true;
        Require(verified,"发布清单校验失败");
        var info=(Map)parser.DeserializeObject(utf.GetString(manifest));
        int hostApi=(int)info["hostApi"];
        Require((string)info["version"]==tag.Substring(tag.Length-6),"发布版本与清单不一致");
        Require(hostApi==7,"需要更新桌面程序，请打开「检查所有更新」。");
        byte[] html=Fetch(url+"PP_Assistant.html",8388608);
        Require(Digest(html)==(string)info["htmlSha256"] && utf.GetString(html).Contains("name=\"plugpet-version\" content=\""+info["version"]+"\""),"页面校验失败");
        return html;
    }
    static void RestorePage() {
        File.Replace(htmlPath+".bak",htmlPath,null);
        requested=null;
    }
    static void CheckPage() {
        if(requested==null || DateTime.UtcNow<=deadline) return;
        try { RestorePage(); }
        catch(IOException e) { Console.Error.WriteLine(e.Message); deadline=DateTime.UtcNow.AddSeconds(30); }
        catch(UnauthorizedAccessException e) { Console.Error.WriteLine(e.Message); deadline=DateTime.UtcNow.AddSeconds(30); }
    }
    static void InstallPage(byte[] page,string version) {
        string temp=htmlPath+"."+Guid.NewGuid().ToString("N");
        try {
            File.WriteAllBytes(temp,page);
            File.Replace(temp,htmlPath,htmlPath+".bak");
        } finally {File.Delete(temp);}
        requested=version;
        deadline=DateTime.UtcNow.AddSeconds(45);
        stagingPage=null;
        stagingTag=null;
        stagingVersion=null;
    }
    static object PageState() {
        return new {backup=File.Exists(htmlPath+".bak"),staged=stagingVersion??"",
            tag=stagingTag??"",busy=(download!=null&&!download.IsCompleted)||requested!=null,
            canApply=SafeToReplace()};
    }
    static object UpdatePage(Map b) {
        string action=(string)b["action"];
        if(action=="ready") {
            if(requested==(string)b["version"]) requested=null;
            return PageState();
        }
        if(action=="status") return PageState();
        if(action!="prepare" && action!="poll")
            Require(SafeToReplace(),"请先断开串口，停止投屏并等待烧录完成");
        if(action=="rollback") {
            Require((download==null || download.IsCompleted) && File.Exists(htmlPath+".bak"),"没有可恢复的备份");
            download=null;
            stagingPage=null;
            stagingTag=null;
            stagingVersion=null;
            RestorePage();
            return new {done=true};
        }
        if(action=="discard") {
            Require(download==null || download.IsCompleted,"正在更新");
            stagingPage=null;
            stagingTag=null;
            stagingVersion=null;
            return new {done=true};
        }
        if(action=="apply") {
            Require(requested==null && (download==null || download.IsCompleted),"正在更新");
            string version=(string)b["version"];
            Require(stagingPage!=null && stagingVersion==version && stagingTag!=null,"没有已校验的更新");
            InstallPage(stagingPage,version);
            return new {done=true};
        }
        if(action=="start" || action=="prepare") {
            Require(requested==null && (download==null || download.IsCompleted),"正在更新");
            string tag=(string)b["tag"];
            Require(System.Text.RegularExpressions.Regex.IsMatch(tag,@"^firmware-(main|pre)-[0-9]{6}\z"),"无效发布编号");
            string version=tag.Substring(tag.Length-6);
            if(action=="prepare" && stagingVersion==version && stagingTag==tag) return new {done=true};
            ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
            downloadOnly=action=="prepare";
            downloadTag=tag;
            download=System.Threading.Tasks.Task.Factory.StartNew(()=>PublishedPage(tag));
            return new {done=false};
        }
        Require(action=="poll" && download!=null,"更新任务已结束");
        if(!download.IsCompleted) return new {done=false};
        var job=download;
        if(!downloadOnly) Require(SafeToReplace(),"请先断开串口，停止投屏并等待烧录完成");
        download=null;
        bool only=downloadOnly;
        string doneTag=downloadTag;
        downloadTag=null;
        if(job.IsFaulted) throw job.Exception.GetBaseException();
        var page=job.Result;
        string doneVersion=System.Text.RegularExpressions.Regex.Match(utf.GetString(page),"name=\"plugpet-version\" content=\"([0-9]{6})\"").Groups[1].Value;
        Require(doneVersion==(string)b["version"],"更新版本已变化");
        if(only) {
            stagingPage=page;
            stagingTag=doneTag;
            stagingVersion=doneVersion;
            return new {done=true,staged=true};
        }
        InstallPage(page,doneVersion);
        return new {done=true};
    }
    static object Api(Map b) {
        string op=(string)b["op"];
        if(op=="deviceVersion") {
            string v=(string)b["version"];
            Require(v=="" || DesktopPackage.Valid(v),"设备版本无效");
            endpoint.Write(8,v=="" ? 0 : Int32.Parse(v));
            return new {ok=true};
        }
        if(op=="desktopUpdate") {
            using(var child=Process.Start(new ProcessStartInfo(Path.Combine(root,"PlugPet.exe"),"--update"){
                WorkingDirectory=root,UseShellExecute=false,CreateNoWindow=true})) {}
            return new {ok=true};
        }
        if(op=="webUpdate") return UpdatePage(b);
        if(op=="backgroundCast")return BackgroundCast.Api(b);
        if(op=="sdcardScan" || op=="sdcardCrc") return SdcardFiles(op,b);
        if(op=="wifiProfile") {
            string path=Path.Combine(dir,"wireless.dat");
            if(b.ContainsKey("enable")) {
                if((bool)b["enable"]) {
                    IPAddress ip;
                    Require(IPAddress.TryParse((string)b["ip"],out ip) && ip.AddressFamily==AddressFamily.InterNetwork,"请输入 IPv4 地址");
                    string hex=(string)b["key"];
                    Require(System.Text.RegularExpressions.Regex.IsMatch(hex,@"^[a-f0-9]{64}$"),"请重新 USB 配对");
                    byte[] raw=ip.GetAddressBytes().Concat(Enumerable.Range(0,32).Select(i=>Convert.ToByte(hex.Substring(i*2,2),16))).ToArray();
                    byte[] protectedBytes=ProtectedData.Protect(raw,null,DataProtectionScope.CurrentUser);
                    string temp=path+"."+Guid.NewGuid().ToString("N");
                    File.WriteAllBytes(temp,protectedBytes);
                    if(File.Exists(path)) File.Replace(temp,path,null); else File.Move(temp,path);
                } else File.Delete(path);
            }
            return new {enabled=File.Exists(path)};
        }
        if(op=="discover") return Discover();
        if(op=="parameters" || op=="update") return Parameters(b,op=="update");
        if(new[]{"monitor","start","stop","save","reload"}.Contains(op)) return MonitorApi(b,op);
        Require(native,"共享串口组件不可用");
        var names=(op=="ports"||op=="open")?SerialPort.GetPortNames().Where(n=>System.Text.RegularExpressions.Regex.IsMatch(n,@"^COM[0-9]{1,5}$")).ToArray():null;
        if(op=="ports") return new {ports=names.Select(n=>new {name=n,shared=active(n)!=0})};
        if(op=="flashStatus") return new {state=flashState};
        if(op=="open") {
            Require(flashState!="running","有线烧录中，请稍后连接");
            Require(lease==null,"另一个页面正在使用串口");
            string port=(string)b["port"];
            Require(names.Contains(port) && attach(port)!=0,"无法打开串口，请关闭旧版上位机");
            last=DateTime.UtcNow; lease=Guid.NewGuid().ToString();
            return new {lease};
        }
        Require(lease!=null && lease==(string)b["lease"],"连接已失效，请重新连接");
        if(op=="close") {Close();return new {closed=true};}
        Require(op=="io","未知操作");
        string line=(string)b["line"];
        Require(line.IndexOfAny(new[]{'\r','\n','\0'})<0,"仅允许单行文本");
        byte[] tx=utf.GetBytes(line.Length==0?"":line+"\n");
        Require(tx.Length<=1024,"指令过长");
        last=DateTime.UtcNow;
        int received=exchange(rx,rx.Length,tx,tx.Length);
        if(received<0){Close();throw new IOException("设备已断开");}
        return new {data=Convert.ToBase64String(rx,0,received)};
    }
    static void Serve(HttpListenerContext ctx,byte[] page) {
        var req=ctx.Request;
        using(var res=ctx.Response) {
            res.Headers["Cache-Control"]="no-store";
            res.Headers["X-Frame-Options"]="DENY";
            res.Headers["X-Content-Type-Options"]="nosniff";
            byte[] payload=page;
            bool flash=req.Url.AbsolutePath=="/flash";
            bool bundled=req.Url.AbsolutePath=="/bundled-firmware";
            if(flash || bundled || req.Url.AbsolutePath=="/bridge") {
                if(!IPAddress.IsLoopback(req.RemoteEndPoint.Address) ||
                   "http://"+req.UserHostName!=origin || req.Headers["Origin"]!=origin ||
                   req.HttpMethod!="POST" || req.Headers["X-PlugPet"]!="1" ||
                   req.ContentLength64<1 || req.ContentLength64>(flash?0x1f0000:65536)) {res.StatusCode=403;return;}
                res.ContentType="application/json; charset=utf-8";
                try {
                    if(bundled) {
                        var data=File.ReadAllBytes(Path.Combine(root,"PP_Firmware","firmware.bin"));
                        Require(data.Length<=0x1f0000,"随包固件过大");
                        ValidateFirmware(data);
                        var info=(Map)json.DeserializeObject(File.ReadAllText(Path.Combine(root,"manifest.json")));
                        Require(Digest(data)==(string)info["firmwareSha256"],"随包固件与清单不一致");
                        res.ContentType="application/octet-stream";
                        payload=data;
                    } else if(flash) payload=utf.GetBytes(json.Serialize(Flash(req)));
                    else using(var r=new StreamReader(req.InputStream,utf))
                        payload=utf.GetBytes(json.Serialize(Api((Map)json.DeserializeObject(r.ReadToEnd()))));
                } catch(Exception e) {res.StatusCode=400;payload=utf.GetBytes(json.Serialize(new {error=e.Message}));}
            } else {
                if((req.Url.AbsolutePath!="/" && req.Url.AbsolutePath!="/index.html") ||
                    (req.HttpMethod!="GET" && req.HttpMethod!="HEAD")) {res.StatusCode=404;return;}
                payload=File.ReadAllBytes(htmlPath);
                res.ContentType="text/html; charset=utf-8";
            }
            res.ContentLength64=payload.Length;
            if(req.HttpMethod!="HEAD") res.OutputStream.Write(payload,0,payload.Length);
        }
    }
    [System.Runtime.InteropServices.DllImport("PlugPetBus.dll", EntryPoint="pp_tray")]
    static extern int Tray(string resume);
    [STAThread]
    static int Main(string[] args) {
        if (args.Length==0 || args[0].StartsWith("--resume="))
            return Tray(args.Length==0 ? "" : args[0]);
        if(args[0]=="--worker" || args[0]=="--update") {
            DesktopUpdater.Update(args[0]=="--worker" ? args : new string[0]);
            return 0;
        }
        try {
            int port=int.Parse(Environment.GetEnvironmentVariable("WEBUI_PORT")??"8765");
            string host=Environment.GetEnvironmentVariable("WEBUI_HOST")??"127.0.0.1";
            bool stopRequested=false;
            for(int i=0;i<args.Length;i++) {
                if(args[i]=="--stop") stopRequested=true;
                else if(args[i]=="--port" && i+1<args.Length) port=int.Parse(args[++i]);
                else if(args[i]=="--host" && i+1<args.Length) host=args[++i];
            }
            Require(port>0 && port<=65535 && (host=="127.0.0.1" || host=="0.0.0.0"),"Invalid WEBUI_HOST or WEBUI_PORT");
            origin="http://127.0.0.1:"+port;
            string id;
            using(var sha=SHA256.Create())
                id="PlugPet.Web."+BitConverter.ToString(sha.ComputeHash(Encoding.UTF8.GetBytes(root.ToUpperInvariant()))).Replace("-","");
            bool created;
            using(var stop=new System.Threading.EventWaitHandle(false,System.Threading.EventResetMode.ManualReset,id,out created)) {
            if(stopRequested) {
                if(created) { Console.WriteLine("No WebUI running from this directory."); return 0; }
                stop.Set();
                Console.WriteLine("Stopping PlugPet WebUI and releasing serial port.");
                return 0;
            }
            if(!created) {
                Console.WriteLine("WebUI already running from this folder. Close the original server window before changing ports.");
                if(String.IsNullOrEmpty(Environment.GetEnvironmentVariable("WEBUI_NO_BROWSER"))) Process.Start(origin+"/");
                return 0;
            }
            byte[] page=File.ReadAllBytes(Path.Combine(root,"PP_Assistant.html"));
            try {detach();native=true;}catch(Exception e){Console.WriteLine(e.Message);}
            using(var server=new HttpListener()) {
                server.Prefixes.Add(host=="0.0.0.0"?"http://+:"+port+"/":origin+"/");
                try { server.Start(); }
                catch(HttpListenerException ex) {
                    if(ex.ErrorCode!=5 || host!="0.0.0.0") throw;
                    Console.WriteLine("LAN access denied. Retrying local access only.");
                    return RunLocal(page,stop);
                }
                return Listen(server,stop,page,host,port);
            }
            }
        } catch(Exception e) {Console.Error.WriteLine(e.Message);return 1;}
        finally {BackgroundCast.Stop();Close();}
    }
    static int RunLocal(byte[] page,System.Threading.EventWaitHandle stop) {
        using(var server=new HttpListener()) {
            server.Prefixes.Add(origin+"/");
            server.Start();
            return Listen(server,stop,page,"127.0.0.1",new Uri(origin).Port);
        }
    }
    static System.IO.MemoryMappedFiles.MemoryMappedViewAccessor endpoint;
    static int Listen(HttpListener server,System.Threading.EventWaitHandle stop,byte[] page,string host,int port) {
        // A per-process endpoint for the native tray. Never expose a control URL.
        string name="Local\\PlugPet.WebUI."+Process.GetCurrentProcess().Id;
        using(var close=new System.Threading.EventWaitHandle(false,System.Threading.EventResetMode.AutoReset,name+".stop"))
        using(var map=System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(name,16))
        using(var state=map.CreateViewAccessor())
        using(var updates=System.IO.MemoryMappedFiles.MemoryMappedFile.CreateNew(DesktopSession.StatusName(root),16))
        using(var status=updates.CreateViewAccessor()) {
            endpoint=status;
            status.Write(8,0);
            status.Write(0,port);
            state.Write(4,host=="0.0.0.0"?1:0);
            state.Write(0,port);
            return ServeLoop(server,stop,page,host,port,close);
        }
    }
    static int ServeLoop(HttpListener server,System.Threading.EventWaitHandle stop,byte[] page,string host,int port,System.Threading.EventWaitHandle close) {
        Console.WriteLine("PlugPet WebUI: "+origin+"/");
        if(host=="0.0.0.0") foreach(var ip in Dns.GetHostAddresses(Dns.GetHostName()))
            if(ip.AddressFamily==AddressFamily.InterNetwork)Console.WriteLine("LAN editor: http://"+ip+":"+port+"/");
        if(String.IsNullOrEmpty(Environment.GetEnvironmentVariable("WEBUI_NO_BROWSER")))
            try {Process.Start(origin+"/");}catch(Exception e){Console.WriteLine(e.Message);}
        while(server.IsListening) {
            CheckPage();
            var task=server.GetContextAsync();
            while(!task.Wait(500)) {
                CheckPage();
                if(stop.WaitOne(0) || (close.WaitOne(0) && SafeToReplace() && requested==null && (download==null || download.IsCompleted))) return 0;
                if(lease!=null && (DateTime.UtcNow-last).TotalSeconds>90) Close();
            }
            if(stop.WaitOne(0) || (close.WaitOne(0) && SafeToReplace() && requested==null && (download==null || download.IsCompleted))) return 0;
            try {Serve(task.Result,page);} catch(HttpListenerException) {} catch(IOException) {}
        }
        return 0;
    }
}
