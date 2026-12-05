using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

sealed class SetupWindow : Form {
    readonly TextBox path=new TextBox(),log=new TextBox();
    readonly Label compatibility=new Label();
    readonly Button install=new Button(),remove=new Button(),open=new Button(),detect=new Button(),browse=new Button();
    readonly bool testing;
    readonly string autoAction;
    bool working;
    public SetupWindow(string root=null,bool test=false,string action=null){
        testing=test;autoAction=action;Text=AppPaths.Name+" · 安装管理";ClientSize=new Size(820,650);MinimumSize=new Size(820,650);
        StartPosition=FormStartPosition.CenterScreen;Font=new Font("Microsoft YaHei UI",10);BackColor=Color.FromArgb(243,246,249);AutoScaleMode=AutoScaleMode.Dpi;
        var header=new Panel{Dock=DockStyle.Top,Height=112,BackColor=Color.FromArgb(23,43,60)};
        header.Controls.Add(new Label{Text="PICO 手势与串流增强",Font=new Font(Font.FontFamily,22,FontStyle.Bold),ForeColor=Color.White,Location=new Point(25,18),AutoSize=true});
        header.Controls.Add(new Label{Text="v"+Payload.AppVersion+"  ·  Windows 64 位  ·  适配 PICO 互联 "+Payload.PicoVersion,ForeColor=Color.FromArgb(187,212,225),Location=new Point(29,72),AutoSize=true});Controls.Add(header);
        var content=new Panel{Dock=DockStyle.Fill,Padding=new Padding(25)};Controls.Add(content);content.BringToFront();
        content.Controls.Add(new Label{Text="PICO 互联安装目录",Font=new Font(Font.FontFamily,11,FontStyle.Bold),Location=new Point(25,19),AutoSize=true});
        path.SetBounds(25,52,548,30);path.Anchor=AnchorStyles.Top|AnchorStyles.Left|AnchorStyles.Right;content.Controls.Add(path);
        Make(browse,"选择目录",587,49,94);Make(detect,"检测",693,49,98);browse.Anchor=detect.Anchor=AnchorStyles.Top|AnchorStyles.Right;
        content.Controls.AddRange(new Control[]{browse,detect});browse.Click+=(s,e)=>{using(var d=new FolderBrowserDialog{Description="选择 PICO 互联安装目录",SelectedPath=path.Text})if(d.ShowDialog(this)==DialogResult.OK){path.Text=d.SelectedPath;Inspect();}};detect.Click+=(s,e)=>Inspect();
        compatibility.SetBounds(25,94,765,48);compatibility.Anchor=AnchorStyles.Top|AnchorStyles.Left|AnchorStyles.Right;compatibility.ForeColor=Color.FromArgb(16,119,128);content.Controls.Add(compatibility);
        content.Controls.Add(new Label{Text="包含的功能",Font=new Font(Font.FontFamily,11,FontStyle.Bold),Location=new Point(25,150),AutoSize=true});
        content.Controls.Add(new Label{Text="• 手势与射线：左手掌心朝上捏合打开 Dashboard；右手捏合扳机（防偏移）、握拳抓取；屏蔽 PICO 自带模拟按键\n• 整手自适应防抖：平滑左右手位置与朝向，保留原始手指骨骼\n• 桌面串流：每个桌面目标码率 5–300 Mbps\n• 安装前备份原始组件，可一键卸载恢复；VRChat 中手势可正常交互",Location=new Point(25,182),Size=new Size(762,103)});
        log.SetBounds(25,298,766,130);log.Anchor=AnchorStyles.Top|AnchorStyles.Bottom|AnchorStyles.Left|AnchorStyles.Right;log.Multiline=true;log.ReadOnly=true;log.ScrollBars=ScrollBars.Vertical;log.BackColor=Color.White;content.Controls.Add(log);
        Make(install,"安装 / 修复",25,444,150);install.BackColor=Color.FromArgb(16,119,128);install.ForeColor=Color.White;
        Make(open,"打开控制面板",190,444,158);Make(remove,"卸载并恢复原版",365,444,172);
        foreach(var b in new[]{install,open,remove}){b.Anchor=AnchorStyles.Left|AnchorStyles.Bottom;content.Controls.Add(b);}
        var help=new Button();Make(help,"使用说明与许可",555,444,210);help.Anchor=AnchorStyles.Left|AnchorStyles.Bottom;content.Controls.Add(help);
        help.Click+=(s,e)=>{using(var dialog=new Form{Text="使用说明与许可",Size=new Size(850,700),StartPosition=FormStartPosition.CenterParent,Font=Font}){
            var tabs=new TabControl{Dock=DockStyle.Fill};dialog.Controls.Add(tabs);
            foreach(var item in new[]{new[]{"使用说明","release-readme.txt"},new[]{"第三方许可","third-party.txt"}}){
                var page=new TabPage(item[0]);var text=new TextBox{Dock=DockStyle.Fill,Multiline=true,ReadOnly=true,ScrollBars=ScrollBars.Vertical,BackColor=Color.White};
                using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(item[1]))using(var reader=new StreamReader(stream,Encoding.UTF8))text.Text=reader.ReadToEnd();page.Controls.Add(text);tabs.TabPages.Add(page);
            }dialog.ShowDialog(this);
        }};
        var hint=new Label{Text="安装或卸载前，请退出 PICO 互联与 SteamVR。开源社区工具，与 PICO 官方无关，使用风险自负。",Location=new Point(25,493),Size=new Size(765,25),ForeColor=Color.FromArgb(94,111,128),Anchor=AnchorStyles.Bottom|AnchorStyles.Left};content.Controls.Add(hint);
        install.Click+=async(s,e)=>await Operate(false);remove.Click+=async(s,e)=>await Operate(true);
        open.Click+=(s,e)=>{
            if(testing)return;
            try{var state=Installer.ReadState(AppPaths.State);if(state==null)throw new IOException("请先安装增强组件。");if(!(Owner is ControlPanel))Program.LaunchInstalled("");Close();}catch(Exception ex){Append(ex.Message);}
        };
        if(root==null)root=Detection.Candidates().FirstOrDefault();path.Text=root??"";
        Shown+=async(s,e)=>{Inspect();if(autoAction=="install")await Operate(false);else if(autoAction=="uninstall")await Operate(true);};
        FormClosing+=(s,e)=>{if(working)e.Cancel=true;};
    }
    static void Make(Button b,string text,int x,int y,int w){b.Text=text;b.SetBounds(x,y,w,36);b.FlatStyle=FlatStyle.Flat;b.FlatAppearance.BorderSize=0;b.BackColor=Color.FromArgb(225,233,239);b.Cursor=Cursors.Hand;}
    void Append(string text){if(IsDisposed)return;if(InvokeRequired){try{BeginInvoke(new Action<string>(Append),text);}catch(InvalidOperationException){}return;}log.AppendText(text+Environment.NewLine);}
    void Inspect(){
        try{var info=Detection.Inspect(path.Text);compatibility.Text=info.Summary+"\n检测版本："+info.Version;install.Enabled=true;}
        catch(Exception ex){compatibility.Text=ex.Message;install.Enabled=false;}
        remove.Enabled=File.Exists(AppPaths.State);open.Enabled=File.Exists(AppPaths.State);
    }
    async Task Operate(bool uninstall){
        if(testing||working)return;
        if(!Program.IsAdmin){try{Program.Elevate(uninstall?"uninstall":"install",path.Text);Close();}catch(Exception ex){Append("Windows 管理员确认未完成："+ex.Message);}return;}
        working=true;foreach(var b in new[]{install,remove,open,detect,browse})b.Enabled=false;path.Enabled=false;
        string selected=path.Text;
        try{
            await Task.Run(()=>{var engine=new Installer(AppPaths.Home);if(uninstall)engine.Uninstall(Append);else engine.Install(selected,Append);});
            if(uninstall){Program.ScheduleCleanup();working=false;Application.Exit();return;}
            Append("可点击“打开控制面板”。首次安装时，自定义桌面码率默认关闭。");
        }catch(Exception ex){Append(ex.Message);Program.Log(ex);}
        finally{working=false;if(!IsDisposed){path.Enabled=true;detect.Enabled=browse.Enabled=true;Inspect();}}
    }
    public void Render(string file){Show();Application.DoEvents();Inspect();Append("预览：先检测安装目录，再安装增强组件。已有设置会保留。");Application.DoEvents();using(var bitmap=new Bitmap(Width,Height)){DrawToBitmap(bitmap,new Rectangle(Point.Empty,Size));bitmap.Save(file);}Close();}
}
static class Program {
    public static bool IsAdmin {get{return new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator);}}
    public static void Log(Exception error){try{Directory.CreateDirectory(AppPaths.UserData);File.AppendAllText(Path.Combine(AppPaths.UserData,"application-error.log"),DateTime.Now.ToString("s")+" "+error+Environment.NewLine);}catch{}}
    public static void Elevate(string action,string root){
        string encoded=Convert.ToBase64String(Encoding.UTF8.GetBytes(root??""));
        Process.Start(new ProcessStartInfo(Assembly.GetExecutingAssembly().Location,"--"+action+" --root64 "+encoded+" --wait-parent "+Process.GetCurrentProcess().Id){UseShellExecute=true,Verb="runas"});
    }
    public static void LaunchInstalled(string args){Process.Start(new ProcessStartInfo(AppPaths.Exe,args+" --wait-parent "+Process.GetCurrentProcess().Id){UseShellExecute=true});}
    public static void ScheduleCleanup(){
        string own=Assembly.GetExecutingAssembly().Location;
        if(!String.Equals(AppPaths.Canonical(own),AppPaths.Canonical(AppPaths.Exe),StringComparison.OrdinalIgnoreCase))return;
        string helper=Path.Combine(Path.GetTempPath(),"PicoEnhancements-cleanup-"+Guid.NewGuid().ToString("N")+".exe");File.Copy(own,helper);
        Process.Start(new ProcessStartInfo(helper,"--cleanup "+Process.GetCurrentProcess().Id+" "+Payload.FileHash(own)){UseShellExecute=false,CreateNoWindow=true,WindowStyle=ProcessWindowStyle.Hidden});
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]static extern bool MoveFileEx(string source,string destination,int flags);
    static int Cleanup(string[] args){
        if(args.Length!=3||!IsAdmin||Path.GetFileName(Assembly.GetExecutingAssembly().Location).IndexOf("PicoEnhancements-cleanup-",StringComparison.Ordinal)!=0)return 2;
        int pid;if(!Int32.TryParse(args[1],out pid))return 2;
        try{using(var p=Process.GetProcessById(pid))if(!p.WaitForExit(30000))return 3;}catch(ArgumentException){}
        if(File.Exists(AppPaths.State))return 4;
        AppPaths.RejectLinks(AppPaths.Home);
        if(File.Exists(AppPaths.Exe)&&Payload.FileHash(AppPaths.Exe)==args[2])File.Delete(AppPaths.Exe);
        foreach(var item in new[]{new[]{"backups/driver.original",Payload.OriginalDriverHash},new[]{"backups/sdk.original",Payload.OriginalSdkHash}}){string file=AppPaths.Within(AppPaths.Home,item[0]);if(File.Exists(file)&&Payload.FileHash(file)==item[1])File.Delete(file);}
        string backup=AppPaths.Within(AppPaths.Home,"backups");if(Directory.Exists(backup)&&!Directory.EnumerateFileSystemEntries(backup).Any())Directory.Delete(backup);
        if(Directory.Exists(AppPaths.Home)&&!Directory.EnumerateFileSystemEntries(AppPaths.Home).Any())Directory.Delete(AppPaths.Home);
        MoveFileEx(Assembly.GetExecutingAssembly().Location,null,4);return 0;
    }
    [STAThread]static int Main(string[] args){
        try{
            if(args.Length>0&&args[0]=="--cleanup")return Cleanup(args);
            int waitIndex=Array.IndexOf(args,"--wait-parent"),parentId;
            if(waitIndex>=0&&waitIndex+1<args.Length&&Int32.TryParse(args[waitIndex+1],out parentId))try{using(var parent=Process.GetProcessById(parentId))if(!parent.WaitForExit(15000))throw new IOException("旧窗口尚未退出，请关闭后重新打开。");}catch(ArgumentException){}
            Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
            if(args.Length>=4&&args.Length<=5&&args[0]=="--self-test")return PackageTests.Run(args[1],args[2],args[3],args.Length==5?args[4]:null);
            bool created;using(var mutex=new Mutex(true,"Local\\PicoEnhancementsApplication",out created)){
                if(!created){MessageBox.Show("PICO 增强应用已经打开，请从任务栏切换到该窗口。",AppPaths.Name);return 0;}
                string root=null;int rootIndex=Array.IndexOf(args,"--root64");if(rootIndex>=0&&rootIndex+1<args.Length)root=Encoding.UTF8.GetString(Convert.FromBase64String(args[rootIndex+1]));
                string action=args.Contains("--install")?"install":args.Contains("--uninstall")?"uninstall":null;
                var state=Installer.ReadState(AppPaths.State);
                if(action!=null||args.Contains("--manage")||state==null){Application.Run(new SetupWindow(root??(state==null?null:state.PicoRoot),false,action));return 0;}
                try{Detection.Inspect(state.PicoRoot);}catch{Application.Run(new SetupWindow(state.PicoRoot));return 0;}
                if(!IsAdmin){Elevate("panel",state.PicoRoot);return 0;}
                Application.Run(new ControlPanel(AppPaths.DriverDirectory(state.PicoRoot),false,args.Contains("--desktop")));return 0;
            }
        }catch(Exception ex){Log(ex);if(args.Contains("--self-test")){return 1;}MessageBox.Show(ex.Message,AppPaths.Name,MessageBoxButtons.OK,MessageBoxIcon.Error);return 1;}
    }
}
