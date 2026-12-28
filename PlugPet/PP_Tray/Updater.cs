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
    internal static string StatusName(string folder) {
        string path=Path.GetFullPath(folder).TrimEnd('\\','/').ToUpperInvariant();
        using(var sha=System.Security.Cryptography.SHA256.Create())
            return @"Local\PlugPet.UpdateStatus."+BitConverter.ToString(sha.ComputeHash(System.Text.Encoding.UTF8.GetBytes(path))).Replace("-","");
    }
    internal static int WebState(int offset) {
        try {
            using(var m=System.IO.MemoryMappedFiles.MemoryMappedFile.OpenExisting(StatusName(Root),System.IO.MemoryMappedFiles.MemoryMappedFileRights.Read))
            using(var view=m.CreateViewAccessor(0,16,System.IO.MemoryMappedFiles.MemoryMappedFileAccess.Read))
                return view.ReadInt32(offset);
        } catch(IOException) {return 0;} catch(UnauthorizedAccessException) {return 0;}
    }
    internal static void OpenPage(bool firmware) {
        int port=WebState(0);
        if(port>0 && port<=65535) {
            Process.Start("http://127.0.0.1:"+port+(firmware?"/#firmware":"/#updates"));
            return;
        }
        using(var tray=Running("PlugPet.exe")) {
            // WM_COMMAND identifiers FirmwarePage and Updates in main.cpp.
            if(tray==null || !PostMessage(TrayWindow(tray),0x111,new IntPtr(firmware?21:17),IntPtr.Zero))
                throw new IOException("请先启动本目录的 PlugPet 托盘。");
        }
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
        // A user may enter from the standalone WebUI without a running tray.
        using(var tray=Running("PlugPet.exe")) {
            if(tray==null) {
                if(FindWindow("PlugPetControlCenter",null)!=IntPtr.Zero)
                    throw new IOException("请先退出另一目录的 PlugPet 托盘。");
                Start(0);
            }
        }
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

    readonly Label[] rows={new Label(),new Label(),new Label(),new Label()};
    readonly Button refresh=new Button(), firmware=new Button(), web=new Button(), releases=new Button(), local=new Button();
    string zipPath;
    void Versions(string latest) {
        int device=DesktopSession.WebState(8);
        string[] versions={install.Current,install.HtmlVersion,install.FirmwareVersion,device>0?device.ToString("D6"):""};
        for(int i=0;i<rows.Length;i++) {
            rows[i].Text=DesktopInstall.Compare(versions[i],latest);
            rows[i].ForeColor=rows[i].Text.Contains("→")?Color.FromArgb(111,209,251):Color.Gainsboro;
        }
    }
    void Page(bool device) {
        try {DesktopSession.OpenPage(device);}
        catch(Exception ex){detail.Text=ex.Message;}
    }
    internal UpdateForm(DesktopInstall target) {
        install=target;
        Text="PlugPet · 更新中心";
        Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        Font=new Font("Microsoft YaHei UI",10);
        BackColor=Color.FromArgb(28,28,28);
        ForeColor=Color.WhiteSmoke;
        ClientSize=new Size(552,436);
        StartPosition=FormStartPosition.CenterScreen;
        FormBorderStyle=FormBorderStyle.FixedDialog;
        MaximizeBox=false;
        title.Font=new Font(Font.FontFamily,15,FontStyle.Bold);
        title.SetBounds(24,18,504,34);
        summary.SetBounds(24,58,376,28);
        summary.ForeColor=Color.FromArgb(111,209,251);
        string[] labels={"桌面程序与插件","WebUI 页面","随包固件","ESP32 最近上报"};
        for(int i=0;i<4;i++) {
            int y=100+i*36;
            var label=new Label { Text=labels[i] };
            label.SetBounds(24,y,145,28);
            rows[i].SetBounds(174,y,235,28);
            Controls.AddRange(new Control[]{label,rows[i]});
        }
        refresh.SetBounds(412,47,116,31);refresh.Text="重新检查";
        refresh.Click+=delegate{candidate=null;Run();};
        web.SetBounds(412,129,116,31);web.Text="页面更新";
        firmware.SetBounds(412,201,116,31);firmware.Text="固件升级";
        web.Click+=delegate{Page(false);};
        firmware.Click+=delegate{Page(true);};
        bar.SetBounds(24,246,504,6);
        detail.SetBounds(24,270,504,96);
        detail.ForeColor=Color.Gainsboro;
        detail.AutoEllipsis=true;
        releases.SetBounds(24,376,106,38);releases.Text="发布页";
        releases.Click+=delegate{
            try {Process.Start("https://github.com/"+DesktopPackage.Repo+"/releases/latest");}
            catch(Exception e){detail.Text=e.Message;}
        };
        local.SetBounds(139,376,120,38);local.Text="选择本地包";
        local.Click+=delegate{
            if(candidate==null || busy) return;
            using(var pick=new OpenFileDialog {Filter="PlugPet Windows x64 (*.zip)|*.zip",Title="选择正式版 "+candidate.Version+" 完整包"}) {
                if(pick.ShowDialog(this)==DialogResult.OK) {zipPath=pick.FileName;Run();}
            }
        };
        foreach(var button in new[]{refresh,web,firmware,releases,local}) {
            button.FlatStyle=FlatStyle.Flat;
            button.FlatAppearance.BorderSize=0;
            button.BackColor=Color.FromArgb(49,52,54);
            Controls.Add(button);
        }
        primary.SetBounds(386,376,142,38);
        cancel.SetBounds(277,376,100,38);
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
        if(candidate!=null && MessageBox.Show(this,"安装 "+candidate.Version+" 并重启程序？请先保存编辑、断开设备并停止投屏。用户配置与素材将保留，ESP32 不会自动刷写。","确认安装",MessageBoxButtons.OKCancel,MessageBoxIcon.Information)!=DialogResult.OK){zipPath=null;return;}
        busy=true;
        refresh.Visible=false;
        local.Visible=false;
        web.Enabled=firmware.Enabled=candidate==null && !install.Pending;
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
                title.Text="正在检查所有更新";
                summary.Text="正在查询 GitHub 正式版…";
                detail.Text="只检查版本，不会自动安装或占用设备串口。";
                Versions("");
                var latest=await Task.Run(()=>DesktopPackage.Stable(token));
                token.ThrowIfCancellationRequested();
                Versions(latest.Version);
                summary.Text="正式版 "+latest.Version+"     ·     检查时间 "+DateTime.Now.ToString("HH:mm:ss");
                candidate=String.CompareOrdinal(latest.Version,current)>0?latest:null;
                title.Text=candidate==null?"检查完成":"发现桌面更新";
                detail.Text=(candidate==null?"桌面程序无需升级。":"桌面更新包含插件、WebUI 和随包固件，保留个人配置及素材。")+
                    "\nESP32 需单独升级。未读取时，请在 WebUI 连接设备后重新检查。";
                return;
            }
            title.Text=(zipPath==null?"正在下载 ":"正在读取本地包 ")+candidate.Version;
            detail.Text="下载和校验期间可以取消，当前程序继续运行。";
            bar.Style=ProgressBarStyle.Continuous;
            bar.Value=0;
            var progress=new Progress<int>(percent=>{
                if(!busy || replacing || token.IsCancellationRequested) return;
                bar.Value=percent;
                summary.Text=percent+"%  ·  Windows x64";
            });
            install.Begin();
            if(zipPath==null) await Task.Run(()=>candidate.Download(install.Archive,((IProgress<int>)progress).Report,token));
            else await Task.Run(()=>{
                var size=new FileInfo(zipPath).Length;
                DesktopPackage.Check(size>0 && size<=DesktopPackage.Limit && (candidate.Size==0 || size==candidate.Size),"请选择 "+candidate.Version+" 的 Windows 完整包。");
                File.Copy(zipPath,install.Archive);
            });
            title.Text="正在校验完整包和发布清单";
            await Task.Run(()=>install.Stage(candidate,token));
            token.ThrowIfCancellationRequested();
            replacing=true;
            cancel.Enabled=false;
            bar.Style=ProgressBarStyle.Marquee;
            title.Text="正在安装，请勿关闭电源";
            detail.Text="等待程序安全退出，替换程序文件并重启托盘。";
            await Task.Run(()=>DesktopSession.Replace(install));
            Versions(candidate.Version);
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
            if(we!=null && response==null && !token.IsCancellationRequested)
                reason="连接 GitHub 失败，请检查 Windows 系统代理、网络和系统时间。"+we.Message;
            detail.Text=token.IsCancellationRequested?"未替换程序文件。":reason;
            summary.Text=candidate==null?"PlugPet   ·   Windows x64":"目标版本 "+candidate.Version;
            if(candidate!=null && !replacing && !token.IsCancellationRequested && (we!=null || zipPath!=null))
                detail.Text+="\n可从发布页下载 "+candidate.Version+" 的 ZIP，点击「选择本地包」校验安装。";
            else candidate=null;
        } finally {
            try {install.Clean();} catch(IOException) {} catch(UnauthorizedAccessException) {}
            busy=replacing=false;
            request.Dispose();
            bar.Visible=false;
            primary.Enabled=cancel.Enabled=true;
            cancel.Visible=!finished;
            cancel.Text="关闭";
            zipPath=null;
            refresh.Visible=local.Visible=candidate!=null && !finished;
            web.Enabled=firmware.Enabled=!install.Pending;
            primary.Text=finished?"完成":candidate!=null?"一键更新":"重新检查";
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
