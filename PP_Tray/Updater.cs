using System;
using System.Drawing;
using System.IO;
using System.Net;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

static class DesktopSession {
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
    [DllImport("user32.dll")]
    static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr wp,IntPtr lp);
    internal static string Root;
    static Process Running(string name, bool web=false) {
        string path=Path.GetFullPath(Path.Combine(Root,name));
        int session=Process.GetCurrentProcess().SessionId;
        foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(path))) {
            try {
                if(session!=p.SessionId || !String.Equals(path,p.MainModule.FileName,StringComparison.OrdinalIgnoreCase)) {p.Dispose();continue;}
                if(name!="PlugPet.exe" || (!web && TrayWindow(p)!=IntPtr.Zero)) return p;
                if(web) {
                    try {
                        using(var m=System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(@"Local\PlugPet.WebUI."+p.Id,System.IO.MemoryMappedFiles.MemoryMappedFileRights.Read)) return p;
                    } catch(FileNotFoundException) {}
                }
            } catch(InvalidOperationException) {}
            p.Dispose();
        }
        return null;
    }
    static IntPtr TrayWindow(Process tray) {
        IntPtr window=FindWindow("PlugPetControlCenter",null);
        uint pid;
        GetWindowThreadProcessId(window,out pid);
        return tray!=null && pid==tray.Id ? window : IntPtr.Zero;
    }
    static int Stop() {
        using(var flash=Running("PlugPetFlash.exe"))
        using(var tray=Running("PlugPet.exe"))
        using(var monitor=Running("PP_Monitor/PP_Monitor.exe"))
        using(var web=Running("PlugPet.exe",true)) {
            if(flash!=null) throw new IOException("请先完成烧录并关闭烧录工具。");
            if(tray==null || TrayWindow(tray)==IntPtr.Zero) throw new IOException("请保持本目录的 PlugPet 托盘运行。");
            int resume=(monitor!=null?1:0)|(web!=null?2:0);
            // Let the tray use its normal graceful shutdown, including the
            // host's lease / casting / flashing / update checks. Never kill.
            if(!PostMessage(TrayWindow(tray),0x10,IntPtr.Zero,IntPtr.Zero) || !tray.WaitForExit(6000))
                throw new IOException("托盘未退出，请先断开设备、停止投屏并等待其他更新完成。");
            if((monitor!=null && !monitor.WaitForExit(5000)) || (web!=null && !web.WaitForExit(5000))) {
                Start(resume);
                throw new IOException("仍有程序在运行，未替换文件。");
            }
            return resume;
        }
    }
    static void Start(int resume) {
        using(var p=Process.Start(new ProcessStartInfo(Path.Combine(Root,"PlugPet.exe"),"--resume="+resume) {
            WorkingDirectory=Root, UseShellExecute=false
        })) {
            for(int i=0;i<100;i++) {
                if(p.WaitForExit(50)) break;
                if(TrayWindow(p)!=IntPtr.Zero && !p.WaitForExit(400)) return;
            }
            throw new IOException("托盘未正常启动。");
        }
    }
    internal static void Recover(DesktopInstall install) {
        using(var tray=Running("PlugPet.exe")) {
            if(tray!=null && !tray.WaitForExit(3000)) throw new IOException("请退出托盘后再恢复。");
        }
        int resume=install.Resume;
        install.Rollback();
        Start(resume);
    }
    internal static void Replace(DesktopInstall install) {
        int resume=Stop();
        try {
            install.Apply(resume);
            Start(resume);
            install.Commit();
        } catch(Exception error) {
            try {
                using(var p=Running("PlugPet.exe")) {
                    if(p!=null) Stop();
                }
                install.Rollback();
                Start(resume);
            } catch(Exception recover) {
                throw new IOException("恢复未完成，请关闭相关程序后重新运行 PlugPet.exe。"+recover.Message,error);
            }
            throw new IOException("已恢复原版本。"+error.Message,error);
        }
    }
}

sealed class UpdateForm : Form {
    readonly Label title=new Label(), summary=new Label(), detail=new Label();
    readonly ProgressBar bar=new ProgressBar();
    readonly Button primary=new Button(), cancel=new Button();
    readonly DesktopInstall install;
    CancellationTokenSource request;
    DesktopPackage candidate;
    bool busy, replacing, finished;

    internal UpdateForm(DesktopInstall target) {
        install=target;
        Text="PlugPet · 桌面更新";
        Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        Font=new Font("Microsoft YaHei UI",10);
        BackColor=Color.FromArgb(28,28,28);
        ForeColor=Color.WhiteSmoke;
        ClientSize=new Size(500,294);
        StartPosition=FormStartPosition.CenterScreen;
        FormBorderStyle=FormBorderStyle.FixedDialog;
        MaximizeBox=false;
        title.Font=new Font(Font.FontFamily,15,FontStyle.Bold);
        title.SetBounds(24,22,452,36);
        summary.SetBounds(24,66,452,50);
        summary.ForeColor=Color.FromArgb(111,209,251);
        bar.SetBounds(24,116,452,8);
        detail.SetBounds(24,141,452,80);
        detail.ForeColor=Color.Gainsboro;
        primary.SetBounds(339,231,137,39);
        cancel.SetBounds(224,231,103,39);
        primary.FlatStyle=cancel.FlatStyle=FlatStyle.Flat;
        primary.FlatAppearance.BorderSize=cancel.FlatAppearance.BorderSize=0;
        primary.BackColor=Color.FromArgb(0,112,166);
        cancel.BackColor=Color.FromArgb(56,56,56);
        Controls.AddRange(new Control[]{title,summary,bar,detail,primary,cancel});
        Shown+=delegate{Run();};
        primary.Click+=delegate{if(finished) Close();else Run();};
        cancel.Click+=delegate{Close();};
        FormClosing+=(sender,e)=>{
            if(busy) {
                e.Cancel=true;
                if(!replacing) request.Cancel();
            }
        };
    }
    async void Run() {
        if(busy) return;
        busy=true;
        request=new CancellationTokenSource();
        var token=request.Token;
        primary.Enabled=false;
        cancel.Text="取消";
        bar.Style=ProgressBarStyle.Marquee;
        bar.Visible=true;
        try {
            if(install.Pending) {
                replacing=true;
                cancel.Enabled=false;
                title.Text="正在恢复上次中断的更新";
                await Task.Run(()=>DesktopSession.Recover(install));
                title.Text="已恢复原版本";
                finished=true;
                return;
            }
            string current=install.Current;
            if(candidate==null) {
                title.Text="正在检查桌面更新";
                summary.Text="本机 "+current+"    ·    GitHub 正式版";
                detail.Text="仅在检查和安装期间运行更新器。";
                candidate=await Task.Run(()=>DesktopPackage.Latest(current,token));
                token.ThrowIfCancellationRequested();
                if(candidate==null) {
                    title.Text="暂无更新";
                    detail.Text="没有比本机更高的 Windows 正式版。";
                    finished=true;
                } else {
                    title.Text="发现新版 PlugPet";
                    summary.Text=current+"   →   "+candidate.Version+"      ·      Windows x64"+
                        (candidate.Size>0?String.Format("    {0:F1} MiB",candidate.Size/1048576.0):"");
                    detail.Text="请先保存编辑并断开设备。安装后将重启托盘并恢复正在运行的模块。\n保留设置、配对和素材，不刷写 ESP32。";
                }
                return;
            }
            title.Text="正在下载 "+candidate.Version;
            detail.Text="下载和校验期间可以取消，当前程序继续运行。";
            bar.Style=ProgressBarStyle.Continuous;
            bar.Value=0;
            var progress=new Progress<int>(percent=>{
                if(!busy || replacing || token.IsCancellationRequested) return;
                bar.Value=percent;
                summary.Text=percent+"%  ·  Windows x64";
            });
            install.Begin();
            await Task.Run(()=>candidate.Download(install.Archive,((IProgress<int>)progress).Report,token));
            title.Text="正在校验完整包和发布清单";
            await Task.Run(()=>install.Stage(candidate,token));
            token.ThrowIfCancellationRequested();
            replacing=true;
            cancel.Enabled=false;
            bar.Style=ProgressBarStyle.Marquee;
            title.Text="正在安装，请勿关闭电源";
            detail.Text="等待程序安全退出，替换程序文件并重启托盘。";
            await Task.Run(()=>DesktopSession.Replace(install));
            title.Text="桌面程序已更新";
            summary.Text="当前版本 "+candidate.Version;
            detail.Text="用户配置和素材已保留。已打开的 WebUI 页面请刷新。";
            finished=true;
        } catch(Exception e) {
            title.Text=token.IsCancellationRequested?"已取消更新":"更新未完成";
            var we=e as WebException;
            var response=we==null?null:we.Response as HttpWebResponse;
            string reason=response!=null && ((int)response.StatusCode==403 || (int)response.StatusCode==429)
                ?"GitHub 限制了请求，请稍后重试。":e.Message;
            detail.Text=token.IsCancellationRequested?"未替换程序文件。":reason;
            summary.Text="PlugPet   ·   Windows x64";
            candidate=null;
        } finally {
            try {install.Clean();} catch(IOException) {} catch(UnauthorizedAccessException) {}
            busy=replacing=false;
            request.Dispose();
            bar.Visible=false;
            primary.Enabled=cancel.Enabled=true;
            cancel.Visible=!finished;
            cancel.Text="关闭";
            primary.Text=finished?"完成":candidate!=null?"一键更新":"重试";
        }
    }
}

static class DesktopUpdater {
    [STAThread]
    internal static void Update(string[] args) {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        try {
            // Run a hash-checked shadow copy, so even PlugPet.exe can be replaced.
            const string name="PlugPet.exe";
            string self=Application.ExecutablePath;
            if(args.Length==0) {
                string root=Path.GetDirectoryName(self);
                string hash=DesktopPackage.Hash(self);
                string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                    "PlugPet","Updater",hash);
                Directory.CreateDirectory(folder);
                string shadow=Path.Combine(folder,name);
                if(!File.Exists(shadow)) File.Copy(self,shadow);
                DesktopPackage.Check(DesktopPackage.Hash(shadow)==hash,"更新器副本校验失败。");
                Process.Start(new ProcessStartInfo(shadow,"--worker"){WorkingDirectory=root,UseShellExecute=false});
                return;
            }
            if(args.Length!=1 || args[0]!="--worker") return;
            DesktopSession.Root=Environment.CurrentDirectory;
            DesktopPackage.Check(DesktopPackage.Hash(Path.Combine(DesktopSession.Root,name))==DesktopPackage.Hash(self),
                                 "请从安装目录打开更新器。");
            bool created;
            using(var mutex=new Mutex(true,@"Local\PlugPet.DesktopUpdate",out created)) {
                if(!created) throw new IOException("已有更新窗口，请勿重复启动。");
                Application.Run(new UpdateForm(new DesktopInstall(DesktopSession.Root)));
            }
        } catch(Exception ex) {
            MessageBox.Show(ex.Message,"PlugPet 更新",MessageBoxButtons.OK,MessageBoxIcon.Warning);
        }
    }
}
