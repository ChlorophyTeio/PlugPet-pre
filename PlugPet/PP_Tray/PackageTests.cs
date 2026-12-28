// Run with test_update.bat. The fixture never operates on a user installation.
using System;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Linq;
using System.Threading;
using System.Collections.Generic;
using System.Web.Script.Serialization;

static class PackageTests {
    static void Assert(bool ok) {if(!ok) throw new Exception("assertion failed");}
    static void Reject(Action f) {
        try {f();} catch(InvalidDataException) {return;}
        throw new Exception("expected rejection");
    }
    static string root;
    static string PathFor(string file) {return Path.Combine(root,file);}
    static string[] Keep={
        "PlugPet.ini","webui.port","PP_Monitor/config.json","PP_Monitor/wireless.dat",
        "PP_Monitor/R_patch/typewriter/typewriter_config.json",
        "PP_Monitor/M_patch/activity/activity_config.json","PP_Monitor/R_patch/custom/custom.dll",
        "sdcard/config.txt","sdcard/anim/user/a.espimg","sdcard/ui/web0.txt","PP_Assistant.html.bak"
    };
    static string Original(string path) {
        return path=="manifest.json"?"{\"version\":\"261217\"}":"old:"+path;
    }
    static void Verify(bool updated) {
        foreach(var file in Keep) Assert(File.ReadAllText(PathFor(file))==Original(file));
        foreach(var file in DesktopInstall.Files) {
            if(updated && file=="manifest.json") continue;
            Assert(File.ReadAllText(PathFor(file))==(updated?"new:"+file:Original(file)));
        }
        Assert(!File.Exists(PathFor("foreign")));
    }
    static void Entry(ZipArchive zip,string file,string content) {
        using(var writer=new StreamWriter(zip.CreateEntry(file).Open())) writer.Write(content);
    }
    static DesktopPackage Fixture(DesktopInstall install,string prefix,bool badManifest=false) {
        install.Begin();
        var hashes=new Dictionary<string,string>();
        using(var output=File.Create(install.Archive))
        using(var zip=new ZipArchive(output,ZipArchiveMode.Create)) {
            foreach(string name in DesktopInstall.Files) {
                if(name=="manifest.json") continue;
                Entry(zip,prefix+name,"new:"+name);
                File.WriteAllText(PathFor("hash.tmp"),"new:"+name);
                hashes[name]=DesktopPackage.Hash(PathFor("hash.tmp"));
            }
            foreach(string name in Keep) Entry(zip,prefix+name,"must not install");
            Entry(zip,prefix+"sdcard/../foreign","bad path");
            Entry(zip,prefix+"manifest.json",new JavaScriptSerializer().Serialize(new {
                version="261218",htmlSha256=hashes["PP_Assistant.html"],
                hostSha256=badManifest?"no":hashes["PlugPet.exe"],
                firmwareSha256=hashes["PP_Firmware/firmware.bin"]
            }));
        }
        string url="https://github.com/yukModule/PlugPet/releases/download/firmware-main-261218/PlugPet-Windows-x64-261218.zip";
        string json=new JavaScriptSerializer().Serialize(new {draft=false,prerelease=false,tag_name="firmware-main-261218",
            assets=new[]{new {name="PlugPet-Windows-x64-261218.zip",browser_download_url=url,
                size=new FileInfo(install.Archive).Length,digest="sha256:"+DesktopPackage.Hash(install.Archive)}}
        });
        Assert(DesktopPackage.Parse(json,"261218")==null && DesktopPackage.Parse(json,"270101")==null);
        Reject(()=>DesktopPackage.Parse(json.Replace("github.com","other.example"),install.Current));
        Reject(()=>DesktopPackage.Parse(json.Replace("firmware-main","firmware-pre"),install.Current));
        return DesktopPackage.Parse(json,install.Current);
    }
    // Use a synthetic older installation and only the shipped binaries.
    // No program or plug-in in the archive is executed by this test.
    static void ReleaseTest(DesktopInstall target,string folder) {
        var source=new DesktopInstall(folder);
        Assert(source.HtmlVersion==source.Current && source.FirmwareVersion==source.Current);
        var pkg=new DesktopPackage {Version=source.Current};
        File.WriteAllText(PathFor("manifest.json"),"{\"version\":\"200101\"}");
        target.Begin();
        using(var output=File.Create(target.Archive))
        using(var zip=new ZipArchive(output,ZipArchiveMode.Create)) {
            foreach(string f in DesktopInstall.Files)
                using(var input=File.OpenRead(Path.Combine(folder,f)))
                using(var item=zip.CreateEntry("release/"+f,CompressionLevel.NoCompression).Open()) input.CopyTo(item);
        }
        pkg.Digest=DesktopPackage.Hash(target.Archive);
        pkg.Size=(int)new FileInfo(target.Archive).Length;
        target.Stage(pkg,CancellationToken.None);
        target.Apply(0);
        target.Commit();
        target.Clean();
        foreach(string f in DesktopInstall.Files)
            Assert(DesktopPackage.Hash(PathFor(f))==DesktopPackage.Hash(Path.Combine(folder,f)));
        foreach(string file in Keep) Assert(File.ReadAllText(PathFor(file))==Original(file));
        Console.WriteLine("PASS release "+target.Current+" binaries and assets");
    }
    static void Main(string[] args) {
        root=Path.Combine(Path.GetTempPath(),"PlugPet 测试 "+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try {
            foreach(string file in DesktopInstall.Files.Concat(Keep)) {
                Directory.CreateDirectory(Path.GetDirectoryName(PathFor(file)));
                File.WriteAllText(PathFor(file),Original(file));
            }
            Assert(DesktopInstall.Compare("261220","261221").Contains("→"));
            Assert(DesktopInstall.Compare("261221","261221").Contains("已是最新"));
            Assert(DesktopInstall.Compare("261222","261221").Contains("高于正式版"));
            Assert(DesktopInstall.Compare("","261221")=="未读取");
            var target=new DesktopInstall(root);
            var pkg=Fixture(target,"release/");
            try {target.Stage(pkg,new CancellationToken(true));throw new Exception("cancellation ignored");}
            catch(OperationCanceledException) {}
            Verify(false);
            pkg.Digest=new string('0',64);
            Reject(()=>target.Stage(pkg,CancellationToken.None));
            pkg=Fixture(target,"",true);
            Reject(()=>target.Stage(pkg,CancellationToken.None));
            Verify(false);
            Console.WriteLine("PASS release selection, asset URL, SHA-256 and manifest rejection");
            pkg=Fixture(target,"release/");
            target.Stage(pkg,CancellationToken.None);
            using(File.Open(PathFor("PP_Monitor/PP_Monitor.exe"),FileMode.Open,FileAccess.Read,FileShare.Read)) {
                try {target.Apply(3);throw new Exception("locked file accepted");}
                catch(IOException) {Assert(target.Pending);}
                Assert(File.ReadAllText(PathFor("PlugPet.exe"))=="new:PlugPet.exe");
            }
            new DesktopInstall(root).Rollback();
            Verify(false);
            Console.WriteLine("PASS locked program rollback");
            pkg=Fixture(target,"");
            target.Stage(pkg,CancellationToken.None);
            target.Apply(2);
            var recovered=new DesktopInstall(root);
            Assert(recovered.Pending && recovered.Resume==2);
            recovered.Rollback();
            Verify(false);
            Console.WriteLine("PASS interrupted installation recovery");
            const string typing="PP_Monitor/R_patch/typewriter/typewriter.dll";
            File.Delete(PathFor(typing));
            pkg=Fixture(target,"release/");
            target.Stage(pkg,CancellationToken.None);
            target.Apply(3);
            Assert(!File.Exists(PathFor(typing)) && target.Current=="261218");
            target.Rollback();
            File.WriteAllText(PathFor(typing),Original(typing));
            Verify(false);
            Console.WriteLine("PASS legacy installation without typewriter");
            pkg=Fixture(target,"release/");
            target.Stage(pkg,CancellationToken.None);
            target.Apply(3);
            target.Commit();
            target.Clean();
            Assert(target.Current=="261218" && !target.Pending);
            Verify(true);
            Console.WriteLine("PASS install, all settings, custom plug-in and TF assets retained");
            if(args.Length==2 && args[0]=="release") ReleaseTest(target,args[1]);
            if(args.Length>0 && args[0]=="online") {
                if(args.Length>1) WebRequest.DefaultWebProxy=new WebProxy(args[1]);
                var release=DesktopPackage.Latest("200101",CancellationToken.None);
                target.Begin();
                release.Download(target.Archive,null,CancellationToken.None);
                Assert((release.Size==0 || new FileInfo(target.Archive).Length==release.Size) && DesktopPackage.Hash(target.Archive)==release.Digest);
                Console.WriteLine("PASS GitHub production ZIP digest:  "+release.Version+" "+new FileInfo(target.Archive).Length);
            }
        } catch(Exception e) {Console.Error.WriteLine(e.GetType().Name+" "+e.Message+" "+e.StackTrace);Environment.ExitCode=1;}
        finally {Directory.Delete(root,true);}
    }
}
