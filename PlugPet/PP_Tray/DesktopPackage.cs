// Desktop update engine. Only the Windows release asset from the official
// repository is accepted. Never extract an archive-provided path to disk.
using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Security.Cryptography;
using System.Web.Script.Serialization;
using System.Collections.Generic;

sealed class DesktopPackage {
    internal const string Repo = "yukModule/PlugPet";
    internal const int Limit = 256 * 1024 * 1024;
    internal string Version, Url, Digest;
    internal int Size;

    internal sealed class Asset {
        public string name {get;set;}
        public int size {get;set;}
        public string digest {get;set;}
        public string browser_download_url {get;set;}
    }
    internal sealed class Release {
        public bool draft {get;set;}
        public bool prerelease {get;set;}
        public string tag_name {get;set;}
        public Asset[] assets {get;set;}
    }
    internal static string Hash(string file) {
        using (var stream=File.OpenRead(file))
        using (var sha=SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","").ToLowerInvariant();
    }
    internal static void Check(bool ok,string message) {
        if(!ok) throw new InvalidDataException(message);
    }
    internal static bool Valid(string v) {
        return Regex.IsMatch(v??"", @"^[0-9]{2}(0[1-9]|1[0-2])(0[1-9]|[1-9][0-9])\z");
    }
    internal static DesktopPackage Parse(string json,string current) {
        var release=new JavaScriptSerializer().Deserialize<Release>(json);
        const string prefix="firmware-main-";
        Check(release!=null && !release.draft && !release.prerelease &&
              (release.tag_name??"").StartsWith(prefix,StringComparison.Ordinal),"未找到正式版发布。");
        string version=release.tag_name.Substring(prefix.Length);
        Check(Valid(current) && Valid(version),"版本编号无效。");
        if(String.CompareOrdinal(version,current)<=0) return null;
        string name="PlugPet-Windows-x64-"+version+".zip";
        string url="https://github.com/"+Repo+"/releases/download/"+release.tag_name+"/"+name;
        var asset=(release.assets??new Asset[0]).SingleOrDefault(a=>a.name==name);
        Check(asset!=null && asset.browser_download_url==url,"此版本未提供匹配的 Windows x64 完整包。");
        Check(asset.size>0 && asset.size<=Limit && Regex.IsMatch(asset.digest??"",@"^sha256:[a-f0-9]{64}\z"),
              "完整包缺少有效的 SHA-256 或大小异常，已停止更新。");
        return new DesktopPackage {Version=version,Url=url,Size=asset.size,Digest=asset.digest.Substring(7)};
    }
    static void Fetch(string url,Stream target,int limit,Action<int> progress,CancellationToken cancel) {
        var req=(HttpWebRequest)WebRequest.Create(url);
        req.UserAgent="PlugPet-Desktop-Updater";
        req.Timeout=20000;
        req.ReadWriteTimeout=20000;
        req.MaximumAutomaticRedirections=6;
        req.CachePolicy=new System.Net.Cache.RequestCachePolicy(System.Net.Cache.RequestCacheLevel.NoCacheNoStore);
        using(cancel.Register(req.Abort))
        using(var response=(HttpWebResponse)req.GetResponse())
        using(var input=response.GetResponseStream()) {
            Check(response.ResponseUri.Scheme=="https" && response.StatusCode==HttpStatusCode.OK,"发布服务响应异常。");
            Check(response.ContentLength<=limit,"发布文件超过大小限制。");
            long expected=response.ContentLength>0 ? response.ContentLength : limit;
            byte[] buffer=new byte[65536];
            int total=0, read, last=-1;
            while((read=input.Read(buffer,0,buffer.Length))>0) {
                cancel.ThrowIfCancellationRequested();
                Check(read<=limit-total,"下载内容超出预期大小。");
                target.Write(buffer,0,read);
                total+=read;
                int percent=(int)(100L*total/expected);
                if(progress!=null && percent!=last) progress(last=percent);
            }
        }
    }
    // Shared networks sometimes exhaust the API quota. Only accept the
    // official Latest redirect and its exact, named asset's digest.
    static DesktopPackage PublicRelease(string current,CancellationToken cancel) {
        const string repo="https://github.com/"+Repo+"/releases/";
        var req=(HttpWebRequest)WebRequest.Create(repo+"latest");
        req.UserAgent="PlugPet-Desktop-Updater";
        req.Method="HEAD";
        req.AllowAutoRedirect=false;
        req.Timeout=15000;
        string tag;
        using(cancel.Register(req.Abort))
        using(var response=(HttpWebResponse)req.GetResponse()) {
            string url=response.Headers["Location"]??"";
            Check((int)response.StatusCode==302 && url.StartsWith(repo+"tag/firmware-main-",StringComparison.Ordinal),
                  "无法确认正式发布地址。");
            tag=url.Substring((repo+"tag/").Length);
        }
        string version=tag.Substring("firmware-main-".Length);
        Check(Valid(current) && Valid(version),"版本编号无效。");
        if(String.CompareOrdinal(version,current)<=0) return null;
        string name="PlugPet-Windows-x64-"+version+".zip";
        string download=repo+"download/"+tag+"/"+name;
        using(var bytes=new MemoryStream()) {
            Fetch(repo+"expanded_assets/"+tag,bytes,2000000,null,cancel);
            string html=Encoding.UTF8.GetString(bytes.ToArray());
            var matches=Regex.Matches(html,"<clipboard-copy [^>]*aria-label=\"Copy to clipboard digest for "+
                Regex.Escape(name)+"\"[^>]*value=\"sha256:([0-9a-f]{64})\"",RegexOptions.CultureInvariant,TimeSpan.FromSeconds(1));
            Check(html.Contains("href=\""+new Uri(download).AbsolutePath+"\"") && matches.Count==1,
                "发布页未提供可验证的 Windows 安装包，请稍后重试。");
            return new DesktopPackage {Version=version,Url=download,Digest=matches[0].Groups[1].Value};
        }
    }
    internal static DesktopPackage Latest(string current,CancellationToken cancel) {
        ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
        using(var bytes=new MemoryStream()) {
            try {Fetch("https://api.github.com/repos/"+Repo+"/releases/latest",bytes,2000000,null,cancel);}
            catch(WebException ex) {
                using(var res=ex.Response as HttpWebResponse) {
                    if(res!=null && (int)res.StatusCode!=403 && (int)res.StatusCode!=429 && (int)res.StatusCode<500) throw;
                }
                cancel.ThrowIfCancellationRequested();
                return PublicRelease(current,cancel);
            }
            return Parse(Encoding.UTF8.GetString(bytes.ToArray()),current);
        }
    }
    // The desktop package is also the source for the matching HTML and bundled BIN.
    internal static DesktopPackage Stable(CancellationToken cancel) {
        return Latest("000101",cancel);
    }
    internal void Download(string path,Action<int> progress,CancellationToken cancel) {
        using(var output=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None))
            Fetch(Url,output,Size>0?Size:Limit,progress,cancel);
    }
}

sealed class DesktopInstall {
    // No config, scripts, user plug-ins, browser data or TF assets. Update
    // the bundled image together with the manifest. No device access here.
    const string Typewriter = "PP_Monitor/R_patch/typewriter/typewriter.dll";
    internal static readonly string[] Files={
        "PlugPet.exe","PlugPetBus.dll","PlugPetFlash.exe",
        "PP_Monitor/PP_Monitor.exe",
        "PP_Monitor/M_patch/activity/m_activity.dll",
        "PP_Monitor/M_patch/watching/m_watching.dll",
        "PP_Monitor/R_patch/coin_rain/coin_rain.dll",
        "PP_Monitor/R_patch/letter_rain/letter_rain.dll",
        "PP_Monitor/R_patch/response/response.dll", Typewriter,
        "PP_Assistant.html","PP_Firmware/firmware.bin","manifest.json"
    };
    readonly string root, work, journal;
    internal DesktopInstall(string path) {
        root=Path.GetFullPath(path);
        work=Path.Combine(root,".plugpet-update");
        journal=Path.Combine(work,"pending");
        ValidatePaths();
    }
    internal string Archive {get{return Path.Combine(work,"package.tmp");}}
    internal string HtmlVersion {
        get {
            string path=Target("PP_Assistant.html");
            if(!File.Exists(path)) return "";
            using(var file=File.OpenText(path)) {
                var buf=new char[8192];
                return Regex.Match(new string(buf,0,file.ReadBlock(buf,0,buf.Length)),
                    "name=\\\"plugpet-version\\\" content=\\\"([0-9]{6})\\\"").Groups[1].Value;
            }
        }
    }
    internal string FirmwareVersion {
        get {
            string path=Target("PP_Firmware/firmware.bin");
            if(!File.Exists(path)) return "";
            using(var file=File.OpenRead(path)) {
                var buf=new byte[32];
                file.Position=48;
                if(file.Read(buf,0,buf.Length)!=buf.Length) return "";
                return Regex.Match(Encoding.ASCII.GetString(buf),"^ppnet-([0-9]{6})\\x00").Groups[1].Value;
            }
        }
    }
    internal static string Compare(string current,string latest) {
        if(!DesktopPackage.Valid(current)) return "未读取";
        if(!DesktopPackage.Valid(latest)) return current;
        int order=String.CompareOrdinal(current,latest);
        return current+(order<0 ? "  →  "+latest : order>0 ? "  高于正式版" : "  已是最新");
    }
    internal bool Pending {get{return File.Exists(journal);}}
    internal int Resume {get{return int.Parse(File.ReadAllText(journal));}}
    static void Check(bool ok,string message) {DesktopPackage.Check(ok,message);}
    string Target(string name) {return Path.Combine(root,name);}
    string Slot(string name,string ext) {return Path.Combine(work,name.Replace('/','_')+ext);}
    static void Plain(string path) {
        try {Check((File.GetAttributes(path)&FileAttributes.ReparsePoint)==0,"更新路径中包含链接，已停止。");}
        catch(FileNotFoundException) {}
        catch(DirectoryNotFoundException) {}
    }
    void ValidatePaths() {
        Plain(work);
        Plain(journal);
        Plain(Archive);
        foreach(var name in Files) {
            string p=root;
            foreach(string part in name.Split('/')) {p=Path.Combine(p,part);Plain(p);}
            Plain(Slot(name,".new"));
            Plain(Slot(name,".old"));
        }
    }
    static Dictionary<string,string> Manifest(string file) {
        Check(File.Exists(file) && new FileInfo(file).Length<=65536,"缺少有效的 manifest.json，请使用完整发布包。");
        var data=new JavaScriptSerializer().Deserialize<Dictionary<string,string>>(File.ReadAllText(file));
        Check(data!=null && data.ContainsKey("version") && DesktopPackage.Valid(data["version"]),"发布编号无效。");
        return data;
    }
    internal string Current {get{return Manifest(Target("manifest.json"))["version"];}}
    internal void Clean() {
        if(Pending) return;
        ValidatePaths();
        if(!Directory.Exists(work)) return;
        foreach(var name in Files) {
            File.Delete(Slot(name,".new"));
            File.Delete(Slot(name,".old"));
        }
        File.Delete(Archive);
        if(!Directory.EnumerateFileSystemEntries(work).Any()) Directory.Delete(work);
    }
    internal void Begin() {
        Check(!Pending,"上次更新尚未恢复。");
        Clean();
        Directory.CreateDirectory(work);
    }
    internal void Stage(DesktopPackage pkg,CancellationToken cancel) {
        Check(String.CompareOrdinal(pkg.Version,Current)>0,"本地版本已变化，请重新检查。");
        Check((pkg.Size==0 || new FileInfo(Archive).Length==pkg.Size) && DesktopPackage.Hash(Archive)==pkg.Digest,
              "完整包校验失败，请重新下载。");
        using(var stream=File.OpenRead(Archive))
        using(var zip=new ZipArchive(stream,ZipArchiveMode.Read)) {
            string prefix=zip.Entries.Any(e=>String.Equals(e.FullName.Replace('\\','/'),"release/manifest.json",StringComparison.OrdinalIgnoreCase))?"release/":"";
            var entries=new Dictionary<string,ZipArchiveEntry>(StringComparer.OrdinalIgnoreCase);
            foreach(var e in zip.Entries) {
                string path=e.FullName.Replace('\\','/');
                if(!path.StartsWith(prefix,StringComparison.OrdinalIgnoreCase)) continue;
                string name=path.Substring(prefix.Length);
                if(!Files.Contains(name,StringComparer.OrdinalIgnoreCase)) continue;
                Check(!entries.ContainsKey(name),"压缩包内程序文件重复。");
                entries.Add(name,e);
            }
            long remaining=DesktopPackage.Limit;
            byte[] buffer=new byte[65536];
            foreach(string name in Files) {
                ZipArchiveEntry entry;
                Check(entries.TryGetValue(name,out entry),"完整包缺少 "+name);
                Check(entry.Length>0 && entry.Length<=remaining,"安装文件大小异常。");
                remaining-=entry.Length;
                using(var input=entry.Open())
                using(var output=new FileStream(Slot(name,".new"),FileMode.CreateNew,FileAccess.Write)) {
                    int read;
                    while((read=input.Read(buffer,0,buffer.Length))>0) {
                        cancel.ThrowIfCancellationRequested();
                        Check(output.Length+read<=entry.Length,"解压大小超出预期。");
                        output.Write(buffer,0,read);
                    }
                    Check(output.Length==entry.Length,"安装文件不完整。");
                }
            }
        }
        var info=Manifest(Slot("manifest.json",".new"));
        Check(info["version"]==pkg.Version && info["hostSha256"]==DesktopPackage.Hash(Slot("PlugPet.exe",".new"))
              && info["htmlSha256"]==DesktopPackage.Hash(Slot("PP_Assistant.html",".new"))
              && info["firmwareSha256"]==DesktopPackage.Hash(Slot("PP_Firmware/firmware.bin",".new")),
              "发布清单与安装文件不一致。");
        File.Delete(Archive);
    }
    // Each replacement records the original on the same volume. Never
    // generate a backup ZIP or enumerate/delete user directories.
    internal void Apply(int resume) {
        ValidatePaths();
        Check(!Pending,"已有更新操作。");
        // Older installations have no typewriter directory or binding. Update
        // existing binaries only, without installing or enabling a new plugin.
        var installed=Files.Where(name=>name!=Typewriter || File.Exists(Target(name))).ToArray();
        foreach(var name in installed)
            Check(File.Exists(Target(name)) && File.Exists(Slot(name,".new")) && !File.Exists(Slot(name,".old")),
                  "安装不完整，请重新解压完整包。缺少或冲突的文件："+name);
        using(var marker=new FileStream(journal,FileMode.CreateNew,FileAccess.Write)) {
            marker.WriteByte((byte)('0'+resume));
            marker.Flush(true);
        }
        foreach(var name in installed)
            File.Replace(Slot(name,".new"),Target(name),Slot(name,".old"));
    }
    internal void Rollback() {
        if(!Pending) return;
        ValidatePaths();
        foreach(var name in Files.Reverse()) {
            string old=Slot(name,".old");
            if(!File.Exists(old)) continue;
            if(File.Exists(Target(name))) File.Replace(old,Target(name),null);
            else File.Move(old,Target(name));
        }
        Commit();
    }
    internal void Commit() {File.Delete(journal);}
}
