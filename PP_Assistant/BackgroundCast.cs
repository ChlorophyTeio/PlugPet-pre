using System;
using System.IO;
using System.Net;
using System.Net.WebSockets;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Media;

using System.Windows.Threading;
using Map=System.Collections.Generic.Dictionary<string,object>;

// One local playback session. No remote file paths, no media copies on disk.
sealed class BackgroundCast {
    static BackgroundCast current;
    readonly CancellationTokenSource quit=new CancellationTokenSource();
    readonly byte[] secret;
    readonly string ip, source;
    bool live { get { return source=="screen" || source=="camera"; } }
    Window indicator;
    readonly int fps,quality;
    readonly bool keyed,overlay;
    readonly int tolerance,feather;
    int keyColor;
    byte[] rgba;
    const int Prefix=4+240*240/4;
    readonly bool fill;
    readonly double zoom,x,y;
    volatile bool paused,loop,running=true;
    volatile string name="",status="等待选择来源";
    volatile int position,duration;
    int seek=-1;
    volatile string preview;
    BackgroundCast(Map b) {
        source=b.ContainsKey("source")?(string)b["source"]:"video";
        if(!live && source!="picture" && source!="video")throw new ArgumentException("未知后台来源");
        status=live?"等待 Windows 确认":"请选择本地文件";
        IPAddress addr;
        if(!IPAddress.TryParse((string)b["ip"],out addr) || addr.AddressFamily!=System.Net.Sockets.AddressFamily.InterNetwork)
            throw new ArgumentException("设备 IP 无效");
        ip=addr.ToString();
        var hex=(string)b["key"];
        if(hex==null || hex.Length!=64)throw new ArgumentException("请先 USB 配对");
        secret=new byte[32];
        for(int i=0;i<32;i++)secret[i]=Convert.ToByte(hex.Substring(i*2,2),16);
        fps=(int)Number(b,"fps",5,25);
        quality=(int)Number(b,"quality",30,90);
        zoom=Number(b,"zoom",1,12);
        x=Number(b,"x",0,1);
        y=Number(b,"y",0,1);
        fill=(bool)b["fill"];
        loop=(bool)b["loop"];
        keyed=b.ContainsKey("keying") && (bool)b["keying"];
        overlay=b.ContainsKey("overlay") && (bool)b["overlay"];
        if(keyed) {
            keyColor=(bool)b["autoKey"]?-1:Convert.ToInt32(((string)b["color"]).Substring(1),16);
            tolerance=(int)Number(b,"tolerance",0,180);
            feather=(int)Number(b,"feather",0,120);
            rgba=new byte[240*240*4];
        }
    }
    int BorderColor() {
        var bins=new int[512,4];
        int best=0;
        for(int k=0;k<240;k+=3) foreach(int step in new[]{1,240,-1,-240}) {
            int px=(Math.Abs(step)==1?k*240:k)+(step<0?-239*step:0);
            for(int d=0;d<240;d++,px+=step) {
                int i=px*4;
                if(rgba[i+3]<200) continue;
                int r=rgba[i+2],g=rgba[i+1],b=rgba[i];
                int id=(r>>5)*64+(g>>5)*8+(b>>5);
                bins[id,0]++;bins[id,1]+=r;bins[id,2]+=g;bins[id,3]+=b;
                if(bins[id,0]>bins[best,0])best=id;
                break;
            }
        }
        int count=Math.Max(1,bins[best,0]),color=0;
        for(int c=1;c<=3;c++)color=color*256+(bins[best,c]+count/2)/count;
        return color;
    }
    void WriteMask(System.Drawing.Bitmap frame,MemoryStream output) {
        var data=frame.LockBits(new System.Drawing.Rectangle(0,0,240,240),
            System.Drawing.Imaging.ImageLockMode.ReadOnly,System.Drawing.Imaging.PixelFormat.Format32bppArgb);
        try {Marshal.Copy(data.Scan0,rgba,0,rgba.Length);}
        finally {frame.UnlockBits(data);}
        if(keyColor<0)keyColor=BorderColor();
        int r=keyColor>>16,g=(keyColor>>8)&255,b=keyColor&255;
        var mask=new byte[Prefix];
        mask[0]=80;mask[1]=80;mask[2]=65;mask[3]=(byte)(overlay?'1':'0');
        for(int i=0;i<rgba.Length;i+=4) {
            int d=Math.Max(Math.Abs(rgba[i+2]-r),Math.Max(Math.Abs(rgba[i+1]-g),Math.Abs(rgba[i]-b)));
            double weight=d<=tolerance?0:d>=tolerance+feather?1:(double)(d-tolerance)/feather;
            int a=(int)(rgba[i+3]*weight/85+0.5);
            mask[4+(i>>4)]|=(byte)(a<<((i>>2&3)*2));
        }
        output.Write(mask,0,mask.Length);
    }
    static double Number(Map b,string key,double min,double max) {
        return Math.Max(min,Math.Min(max,Convert.ToDouble(b[key])));
    }
    public static bool Running { get {return current!=null && current.running;} }
    public static void Stop() {
        if(current!=null && current.running)current.quit.Cancel();
    }
    public static object Api(Map b) {
        string action=(string)b["action"];
        if(action=="start") {
            if(current!=null && current.running)throw new InvalidOperationException("已有后台播放任务");
            var job=new BackgroundCast(b);
            var thread=new Thread(job.Run){IsBackground=true};
            thread.SetApartmentState(ApartmentState.STA);
            current=job;
            thread.Start();
        }
        var c=current;
        if(c==null)return new {running=false};
        if(action=="stop")Stop();
        if(action=="pause")c.paused=(bool)b["value"];
        if(action=="loop")c.loop=(bool)b["value"];
        if(action=="seek")c.seek=(int)Number(b,"value",0,c.duration);
        return new {c.source,c.running,c.status,c.ip,c.name,c.paused,c.loop,c.duration,c.position,c.preview};
    }

    void Run() {
        var dispatcher=Dispatcher.CurrentDispatcher;
        SynchronizationContext.SetSynchronizationContext(new DispatcherSynchronizationContext(dispatcher));
        dispatcher.BeginInvoke(new Action(Play));
        Dispatcher.Run();
    }
    [DllImport("user32.dll")] static extern IntPtr GetLastActivePopup(IntPtr owner);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd,uint message,IntPtr w,IntPtr l);
    bool ChooseFile(Microsoft.Win32.OpenFileDialog picker) {
        // Give the STA picker its own taskbar entry and keep it above the browser.
        var owner=new Window {
            Title=picker.Title, Width=1, Height=1, WindowStyle=WindowStyle.None,
            WindowStartupLocation=WindowStartupLocation.CenterScreen,
            ShowInTaskbar=true, Topmost=true, Opacity=0
        };
        var timer=new DispatcherTimer { Interval=TimeSpan.FromMilliseconds(150) };
        try {
            owner.Show();
            owner.Activate();
            var handle=new System.Windows.Interop.WindowInteropHelper(owner).Handle;
            timer.Tick+=(s,e)=>{
                if(!quit.IsCancellationRequested)return;
                var dialog=GetLastActivePopup(handle);
                if(dialog!=IntPtr.Zero && dialog!=handle)
                    PostMessage(dialog,0x0010,IntPtr.Zero,IntPtr.Zero); // WM_CLOSE on our picker
            };
            timer.Start();
            return picker.ShowDialog(owner)==true;
        } finally {
            timer.Stop();
            owner.Close();
        }
    }
    byte[] Encode(System.Drawing.Bitmap src) {
        int width=src.Width,height=src.Height;
        using(var dst=new System.Drawing.Bitmap(240,240))
        using(var graphics=System.Drawing.Graphics.FromImage(dst))
        using(var ms=new MemoryStream())
        using(var options=new System.Drawing.Imaging.EncoderParameters(1)){
            var r=Area(width,height);
            if (r.Width < width) {
                // Prefilter before shrinking. Mirror edge samples to avoid a dark fringe.
                graphics.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBilinear;
                graphics.PixelOffsetMode=System.Drawing.Drawing2D.PixelOffsetMode.Half;
                using(var edges=new System.Drawing.Imaging.ImageAttributes()) {
                    edges.SetWrapMode(System.Drawing.Drawing2D.WrapMode.TileFlipXY);
                    var corners=new[] {
                        new System.Drawing.PointF((float)r.Left,(float)r.Top),
                        new System.Drawing.PointF((float)r.Right,(float)r.Top),
                        new System.Drawing.PointF((float)r.Left,(float)r.Bottom)
                    };
                    graphics.DrawImage(src,corners,new System.Drawing.RectangleF(0,0,width,height),
                        System.Drawing.GraphicsUnit.Pixel,edges);
                }
            } else graphics.DrawImage(src,(float)r.X,(float)r.Y,(float)r.Width,(float)r.Height);
            options.Param[0]=new System.Drawing.Imaging.EncoderParameter(System.Drawing.Imaging.Encoder.Quality,(long)quality);
            if(keyed) {graphics.Flush();WriteMask(dst,ms);}
            using(var encoded=new MemoryStream()) {
                dst.Save(encoded,Array.Find(System.Drawing.Imaging.ImageCodecInfo.GetImageEncoders(),c=>c.MimeType=="image/jpeg"),options);
                encoded.WriteTo(ms);
            }
            if(ms.Length>65536)throw new Exception("单帧过大，请降低画质");
            return ms.ToArray();
        }
    }

    [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    bool ConfirmCapture(string label) {
        var start=new System.Windows.Controls.Button {Content="确认共享",Margin=new Thickness(8)};
        var dialog=new Window {Title="PlugPet · 后台共享",Width=390,Height=170,
            WindowStartupLocation=WindowStartupLocation.CenterScreen,Topmost=true};
        var panel=new System.Windows.Controls.StackPanel();
        panel.Children.Add(new System.Windows.Controls.TextBlock {Margin=new Thickness(12),
            Text="将"+label+"持续发送至 "+ip+"。\n关闭浏览器后仍会共享。关闭共享窗口即可停止。"});
        panel.Children.Add(start);
        dialog.Content=panel;
        start.Click+=(s,e)=>dialog.DialogResult=true;
        var timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(200)};
        timer.Tick+=(s,e)=>{if(quit.IsCancellationRequested)dialog.Close();};
        timer.Start();
        try {if(dialog.ShowDialog()!=true || quit.IsCancellationRequested)return false;}
        finally {timer.Stop();}
        var stop=new System.Windows.Controls.Button {Content="停止共享 · "+label+" → "+ip};
        indicator=new Window {Title="PlugPet 正在共享",Width=320,Height=76,Topmost=true,
            ResizeMode=ResizeMode.CanMinimize,Content=stop};
        stop.Click+=(s,e)=>quit.Cancel();
        indicator.Closed+=(s,e)=>{indicator=null;quit.Cancel();};
        indicator.Show();
        return true;
    }

    async void Play() {
        MediaPlayer player=null;
        Video video=null;
        System.Drawing.Bitmap picture=null;
        int[] ends=null;
        int previous=-1;
        try {
            bool audio=false;
            if(live) {
                string label=source=="screen"?"整个主屏幕":"首个摄像头";
                if(!ConfirmCapture(label)) {status="已取消";return;}
                name=label;
                if(source=="camera") video=new Video(null);
                else {
                    SetThreadDpiAwarenessContext(new IntPtr(-4));
                    picture=new System.Drawing.Bitmap(GetSystemMetrics(0),GetSystemMetrics(1),System.Drawing.Imaging.PixelFormat.Format32bppRgb);
                }
            } else {
                var picker=new Microsoft.Win32.OpenFileDialog {
                    Title="PlugPet · 选择后台播放的文件",Filter=source=="picture"?
                    "图片 / GIF|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff":"视频|*.mp4;*.m4v;*.wmv;*.avi;*.mov;*.webm"
                };
                if(!ChooseFile(picker)) {status="已取消";return;}
                quit.Token.ThrowIfCancellationRequested();
                name=Path.GetFileName(picker.FileName);
                if(source=="picture") {
                    picture=new System.Drawing.Bitmap(picker.FileName);
                    if(picture.RawFormat.Guid==System.Drawing.Imaging.ImageFormat.Gif.Guid) {
                        int count=picture.GetFrameCount(System.Drawing.Imaging.FrameDimension.Time);
                        if(count>1) {
                            byte[] delays=null;
                            if(Array.IndexOf(picture.PropertyIdList,0x5100)>=0)delays=picture.GetPropertyItem(0x5100).Value;
                            ends=new int[count];
                            for(int i=0;i<count;i++) {
                                int ticks=delays!=null && delays.Length>=4*i+4?BitConverter.ToInt32(delays,i*4):10;
                                ends[i]=checked((i==0?0:ends[i-1])+Math.Max(20,ticks*10));
                            }
                            duration=ends[count-1];
                        }
                    }
                } else {
                    video=new Video(picker.FileName);
                    duration=video.duration;
                    audio=true;
                    try {
                        player=new MediaPlayer();
                        player.MediaFailed+=(s,e)=>audio=false;
                        player.Open(new Uri(picker.FileName));
                    } catch {audio=false;}
                }
            }
            status="正在连接设备";
            using(var ws=new ClientWebSocket())
            using(var aes=new Gcm(secret)) {
                ws.Options.Proxy=null;
                using(var limit=CancellationTokenSource.CreateLinkedTokenSource(quit.Token)) {
                    limit.CancelAfter(5000);
                    await ws.ConnectAsync(new Uri("ws://"+ip+"/cast"),limit.Token);
                }
                var token=await Exchange(ws,new byte[]{1},16);
                if(audio)player.Play();
                var clock=System.Diagnostics.Stopwatch.StartNew();int offset=0;
                bool held=false,first=true;
                var watch=System.Diagnostics.Stopwatch.StartNew();
                long lastPreview=-1000;
                while(!quit.IsCancellationRequested) {
                    long start=watch.ElapsedMilliseconds;
                    if(held!=paused) {
                        held=paused;
                        if(held){clock.Stop();if(audio)player.Pause();}
                        else {clock.Start();if(audio)player.Play();}
                    }
                    int target=Interlocked.Exchange(ref seek,-1);
                    if(target>=0 && duration>0){
                        offset=target;clock.Reset();if(!held)clock.Start();
                        if(video!=null)video.Seek(target);
                        if(audio)player.Position=TimeSpan.FromMilliseconds(target);
                        first=true;
                    }
                    position=offset+(int)clock.ElapsedMilliseconds;
                    // A low-fps source must not advance faster than its timestamps.
                    if(source=="video"&&!first&&!held&&video.stamp>position+15){
                        await Task.Delay(Math.Min(60,video.stamp-position),quit.Token);
                        continue;
                    }
                    bool hold=held&&!first;
                    int delay=1000/fps;
                    byte[] data;
                    if(source=="picture") {
                        if(ends!=null && position>=duration && !held) {
                            if(!loop)break;
                            offset=position%duration;position=offset;clock.Restart();
                        }
                        int frame=0;
                        if(ends!=null) {
                            frame=Array.BinarySearch(ends,Math.Min(position,duration-1)+1);
                            if(frame<0)frame=~frame;
                            delay=Math.Max(delay,Math.Min(600,ends[frame]-position));
                        } else delay=600;
                        hold=!first && previous==frame;
                        if(!hold && ends!=null)picture.SelectActiveFrame(System.Drawing.Imaging.FrameDimension.Time,frame);
                        previous=frame;
                    }
                    if(hold)data=new byte[]{1};
                    else if(source=="screen") {
                        using(var g=System.Drawing.Graphics.FromImage(picture))
                            g.CopyFromScreen(0,0,0,0,picture.Size);
                        data=Encode(picture);
                    } else if(source=="picture")data=Encode(picture);
                    else data=video.Next(live?0:position,this);
                    if(data==null){
                        if(live || !loop)break;
                        seek=0;if(audio&&!held)player.Play();continue;
                    }
                    if(!hold && start-lastPreview>=500) {
                        int jpegStart=keyed?Prefix:0;
                        preview=Convert.ToBase64String(data,jpegStart,data.Length-jpegStart);lastPreview=start;
                    }
                    var packet=aes.Seal(data,token);
                    var ack=aes.Open(await Exchange(ws,packet,45),packet);
                    Buffer.BlockCopy(ack,0,token,0,16);
                    if(ack[16]==1)throw new Exception("设备无法解码画面");
                    first=ack[16]==2;
                    status=held?"已暂停":audio?"后台播放中":"后台播放中 · 无声";
                    await Task.Delay(Math.Max(1,(held?350:delay)-(int)(watch.ElapsedMilliseconds-start)));
                }
                await Exchange(ws,aes.Seal(new byte[]{0},token),45,true);
                status=quit.IsCancellationRequested?"已停止":"播放已结束";
            }
        } catch(OperationCanceledException) {status=quit.IsCancellationRequested?"已停止":"连接超时，请检查设备";}
        catch(Exception e){status=quit.IsCancellationRequested?"已停止":"后台播放失败 · "+e.Message;}
        finally {
            if(indicator!=null)indicator.Close();
            if(picture!=null)picture.Dispose();
            if(video!=null)video.Dispose();
            if(player!=null)player.Close();
            Array.Clear(secret,0,secret.Length);
            preview=null;running=false;
            Dispatcher.CurrentDispatcher.BeginInvokeShutdown(DispatcherPriority.Background);
        }
    }
    Rect Area(double w,double h) {
        double scale=(fill?Math.Max(240/w,240/h):Math.Min(240/w,240/h))*zoom;
        w*=scale;h*=scale;
        return new Rect((240-w)*(w>240?x:.5),(240-h)*(h>240?y:.5),w,h);
    }
    // Windows Media Foundation source reader. x64 COM slots follow
    // IMFAttributes, IMFSourceReader, IMFSample and IMFMediaBuffer.
    sealed class Video:IDisposable {
        const int Stream=-4;
        IntPtr reader;
        int width,height,stride;
        public int duration,stamp=-1;
        [StructLayout(LayoutKind.Explicit,Size=24)]
        struct Variant {
            [FieldOffset(0)]public ushort type;
            [FieldOffset(8)]public long ticks;
        }
        [DllImport("mfplat")] static extern int MFStartup(int version,int flags);
        [DllImport("mfplat")] static extern int MFShutdown();
        [DllImport("mfplat")] static extern int MFCreateAttributes(out IntPtr ptr,int count);
        [DllImport("mfplat")] static extern int MFCreateMediaType(out IntPtr ptr);
        [DllImport("mfreadwrite",CharSet=CharSet.Unicode,ExactSpelling=true)]
        static extern int MFCreateSourceReaderFromURL(string path,IntPtr attrs,out IntPtr reader);
        delegate int SetInt(IntPtr p,ref Guid g,int v);
        delegate int SetGuid(IntPtr p,ref Guid g,ref Guid v);
        delegate int GetSize(IntPtr p,ref Guid g,out ulong v);
        delegate int GetStride(IntPtr p,ref Guid g,out int v);
        delegate int Select(IntPtr p,int stream,int enable);
        delegate int SetType(IntPtr p,int stream,IntPtr reserved,IntPtr type);
        delegate int GetTypeInfo(IntPtr p,int stream,out IntPtr type);
        delegate int GetDuration(IntPtr p,int stream,ref Guid key,out Variant value);
        delegate int Move(IntPtr p,ref Guid format,ref Variant time);
        delegate int Read(IntPtr p,int stream,int flags,out int actual,out int state,out long ts,out IntPtr sample);
        delegate int Buffer(IntPtr p,out IntPtr buf);
        delegate int Lock(IntPtr p,out IntPtr data,out int cap,out int size);
        delegate int Unlock(IntPtr p);
        static T Method<T>(IntPtr obj,int index) where T:class {
            var fn=Marshal.ReadIntPtr(Marshal.ReadIntPtr(obj),index*IntPtr.Size);
            return (T)(object)Marshal.GetDelegateForFunctionPointer(fn,typeof(T));
        }
        static void Check(int hr){Marshal.ThrowExceptionForHR(hr);}
        [DllImport("mf")] static extern int MFEnumDeviceSources(IntPtr attrs,out IntPtr devices,out int count);
        [DllImport("mfreadwrite")] static extern int MFCreateSourceReaderFromMediaSource(IntPtr source,IntPtr attrs,out IntPtr reader);
        delegate int Activate(IntPtr p,ref Guid iid,out IntPtr source);
        IntPtr camera;
        void OpenCamera(IntPtr attrs) {
            IntPtr filter=IntPtr.Zero,list=IntPtr.Zero;
            int count=0;
            try {
                Check(MFCreateAttributes(out filter,1));
                Guid key=new Guid("c60ac5fe-252a-478f-a0ef-bc8fa5f7cad3");
                Guid kind=new Guid("8ac3587a-4ae7-42d8-99e0-0a6013eef90f");
                Check(Method<SetGuid>(filter,24)(filter,ref key,ref kind));
                Check(MFEnumDeviceSources(filter,out list,out count));
                if(count==0)throw new Exception("未找到摄像头，请检查连接和 Windows 隐私设置");
                IntPtr device=Marshal.ReadIntPtr(list);
                Guid iid=new Guid("279a808d-aec7-40c8-9c6b-a6b492c78a66");
                Check(Method<Activate>(device,33)(device,ref iid,out camera));
                Check(MFCreateSourceReaderFromMediaSource(camera,attrs,out reader));
            } finally {
                if(list!=IntPtr.Zero) {
                    for(int i=0;i<count;i++)Marshal.Release(Marshal.ReadIntPtr(list,i*IntPtr.Size));
                    Marshal.FreeCoTaskMem(list);
                }
                if(filter!=IntPtr.Zero)Marshal.Release(filter);
            }
        }
        public Video(string path) {
            Check(MFStartup(0x20070,0));
            IntPtr attrs=IntPtr.Zero,type=IntPtr.Zero,actual=IntPtr.Zero;
            try {
                Check(MFCreateAttributes(out attrs,1));
                Guid processor=new Guid("fb394f3d-ccf1-42ee-bbb3-f9b845d5681d");
                Check(Method<SetInt>(attrs,21)(attrs,ref processor,1));
                if(path==null)OpenCamera(attrs);
                else Check(MFCreateSourceReaderFromURL(path,attrs,out reader));
                Check(Method<Select>(reader,4)(reader,-2,0));
                Check(Method<Select>(reader,4)(reader,Stream,1));
                Check(MFCreateMediaType(out type));
                Guid major=new Guid("48eba18e-f8c9-4687-bf11-0a74c9f96a8f"),video=new Guid("73646976-0000-0010-8000-00aa00389b71");
                Guid sub=new Guid("f7e34c9a-42e8-4714-b74b-cb29d72c35e5"),rgb=new Guid("00000016-0000-0010-8000-00aa00389b71");
                Check(Method<SetGuid>(type,24)(type,ref major,ref video));
                Check(Method<SetGuid>(type,24)(type,ref sub,ref rgb));
                Check(Method<SetType>(reader,7)(reader,Stream,IntPtr.Zero,type));
                Check(Method<GetTypeInfo>(reader,6)(reader,Stream,out actual));
                SetFormat(actual);
                if(path==null)return;
                Guid length=new Guid("6c990d33-bb8e-477a-8598-0d5d96fcd88a");
                Variant value;
                Check(Method<GetDuration>(reader,12)(reader,-1,ref length,out value));
                duration=checked((int)(value.ticks/10000));
            } catch {Dispose();throw;}
            finally {
                if(actual!=IntPtr.Zero)Marshal.Release(actual);
                if(type!=IntPtr.Zero)Marshal.Release(type);
                if(attrs!=IntPtr.Zero)Marshal.Release(attrs);
            }
        }
        void SetFormat(IntPtr actual) {
                Guid frame=new Guid("1652c33d-d6b2-4012-b834-72030849a37d"),pitch=new Guid("644b4e48-1e02-4516-b0eb-c01ca9d49ac6");
                ulong size;
                Check(Method<GetSize>(actual,8)(actual,ref frame,out size));
                width=(int)(size>>32);height=(int)size;
                if(width<1||height<1||width>8192||height>8192)throw new Exception("视频尺寸不支持");
                if(Method<GetStride>(actual,7)(actual,ref pitch,out stride)<0)stride=width*4;

        }
        public void Seek(int ms){
            var time=new Variant{type=20,ticks=10000L*ms};Guid format=Guid.Empty;
            Check(Method<Move>(reader,8)(reader,ref format,ref time));stamp=-1;
        }
        public byte[] Next(int target,BackgroundCast owner) {
            while(true) {
                owner.quit.Token.ThrowIfCancellationRequested();
                int index,state;long ts;IntPtr sample;
                Check(Method<Read>(reader,9)(reader,Stream,0,out index,out state,out ts,out sample));
                IntPtr buf=IntPtr.Zero;
                try {
                    if((state&2)!=0)return null;
                    if((state&1)!=0)throw new Exception("视频解码失败");
                    if((state&32)!=0){
                        IntPtr actual;
                        Check(Method<GetTypeInfo>(reader,6)(reader,Stream,out actual));
                        try{SetFormat(actual);}finally{Marshal.Release(actual);}
                    }
                    if(sample==IntPtr.Zero||ts/10000<target-20)continue;
                    stamp=(int)(ts/10000);
                    Check(Method<Buffer>(sample,41)(sample,out buf));
                    IntPtr data;int capacity,bytes;
                    Check(Method<Lock>(buf,3)(buf,out data,out capacity,out bytes));
                    try {
                        if(Math.Abs((long)stride)<width*4||Math.Abs((long)stride)*height>bytes)throw new Exception("视频帧长度异常");
                        if(stride<0)data+=(-stride)*(height-1);
                        using(var src=new System.Drawing.Bitmap(width,height,stride,System.Drawing.Imaging.PixelFormat.Format32bppRgb,data))
                            return owner.Encode(src);
                    }finally{Method<Unlock>(buf,4)(buf);}
                }finally{
                    if(buf!=IntPtr.Zero)Marshal.Release(buf);
                    if(sample!=IntPtr.Zero)Marshal.Release(sample);
                }
            }
        }
        public void Dispose(){
            if(reader!=IntPtr.Zero)Marshal.Release(reader);
            if(camera!=IntPtr.Zero) {
                Method<Unlock>(camera,12)(camera); // IMFMediaSource::Shutdown
                Marshal.Release(camera);
            }
            MFShutdown();
        }
    }
    async Task<byte[]> Exchange(ClientWebSocket ws,byte[] data,int size,bool stopping=false) {
        using(var limit=stopping?new CancellationTokenSource():CancellationTokenSource.CreateLinkedTokenSource(quit.Token)) {
            limit.CancelAfter(stopping?700:4000);
            await ws.SendAsync(new ArraySegment<byte>(data),WebSocketMessageType.Binary,true,limit.Token);
            byte[] reply=new byte[size];
            int pos=0;
            while(pos<size) {
                var r=await ws.ReceiveAsync(new ArraySegment<byte>(reply,pos,size-pos),limit.Token);
                if(r.MessageType!=WebSocketMessageType.Binary||r.Count==0||r.EndOfMessage!=(r.Count+pos==size))
                    throw new Exception("设备回包异常，请检查配对和固件版本");
                pos+=r.Count;
            }
            return reply;
        }
    }

    // .NET Framework 4.x uses Windows CNG for AES-GCM.
    sealed class Gcm:IDisposable {
        IntPtr alg,key;
        readonly RandomNumberGenerator rng=RandomNumberGenerator.Create();
        [StructLayout(LayoutKind.Sequential)]
        struct Info {
            public int size,version;
            public IntPtr nonce; public int nonceLen;
            public IntPtr aad; public int aadLen;
            public IntPtr tag; public int tagLen;
            public IntPtr mac; public int macLen,auth;
            public long count; public int flags;
        }
        [DllImport("bcrypt",CharSet=CharSet.Unicode)]static extern int BCryptOpenAlgorithmProvider(out IntPtr alg,string id,string impl,int flags);
        [DllImport("bcrypt",CharSet=CharSet.Unicode)]static extern int BCryptSetProperty(IntPtr alg,string name,byte[] data,int len,int flags);
        [DllImport("bcrypt")]static extern int BCryptGenerateSymmetricKey(IntPtr alg,out IntPtr key,IntPtr obj,int size,byte[] data,int len,int flags);
        [DllImport("bcrypt")]static extern int BCryptDestroyKey(IntPtr key);
        [DllImport("bcrypt")]static extern int BCryptCloseAlgorithmProvider(IntPtr alg,int flags);
        [DllImport("bcrypt")]static extern int BCryptEncrypt(IntPtr k,byte[] src,int len,ref Info info,IntPtr iv,int ivlen,[Out]byte[] dst,int cap,out int written,int flags);
        [DllImport("bcrypt")]static extern int BCryptDecrypt(IntPtr k,byte[] src,int len,ref Info info,IntPtr iv,int ivlen,[Out]byte[] dst,int cap,out int written,int flags);
        public Gcm(byte[] secret){
            var mode=System.Text.Encoding.Unicode.GetBytes("ChainingModeGCM\0");
            if(BCryptOpenAlgorithmProvider(out alg,"AES",null,0)!=0 ||
               BCryptSetProperty(alg,"ChainingMode",mode,mode.Length,0)!=0 ||
               BCryptGenerateSymmetricKey(alg,out key,IntPtr.Zero,0,secret,32,0)!=0) {
                Dispose();throw new CryptographicException();
            }
        }
        public void Dispose(){
            if(key!=IntPtr.Zero)BCryptDestroyKey(key);
            if(alg!=IntPtr.Zero)BCryptCloseAlgorithmProvider(alg,0);
            rng.Dispose();
        }
        byte[] Crypt(bool seal,byte[] src,byte[] packet,byte[] aad) {
            var p=GCHandle.Alloc(packet,GCHandleType.Pinned);
            var a=GCHandle.Alloc(aad,GCHandleType.Pinned);
            try {
                var info=new Info{size=Marshal.SizeOf(typeof(Info)),version=1,
                    nonce=p.AddrOfPinnedObject(),nonceLen=12,aad=a.AddrOfPinnedObject(),
                    aadLen=seal?16:12,tag=p.AddrOfPinnedObject()+12+src.Length,tagLen=16};
                int n;
                var dst=new byte[src.Length];
                int rc=seal?BCryptEncrypt(key,src,src.Length,ref info,IntPtr.Zero,0,dst,dst.Length,out n,0):
                    BCryptDecrypt(key,src,src.Length,ref info,IntPtr.Zero,0,dst,dst.Length,out n,0);
                if(rc!=0||n!=src.Length)throw new CryptographicException("投屏帧校验失败");
                return dst;
            } finally {a.Free();p.Free();}
        }
        public byte[] Seal(byte[] data,byte[] challenge){
            var packet=new byte[data.Length+28];
            var nonce=new byte[12];rng.GetBytes(nonce);
            nonce.CopyTo(packet,0);
            Crypt(true,data,packet,challenge).CopyTo(packet,12);
            return packet;
        }
        public byte[] Open(byte[] reply,byte[] request) {
            var body=new byte[17];Buffer.BlockCopy(reply,12,body,0,17);
            return Crypt(false,body,reply,request);
        }
    }
}
