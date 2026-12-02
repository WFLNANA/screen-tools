using System;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Diagnostics;
using System.Security.Cryptography;
using System.Threading;
using System.Windows.Forms;
[assembly: AssemblyTitle("简助手")]
[assembly: AssemblyProduct("简助手")]
internal static class Launcher {
    private static string Digest(Stream s) {
        using (SHA256 sha = SHA256.Create()) return BitConverter.ToString(sha.ComputeHash(s)).Replace("-", "").ToLowerInvariant();
    }
    [STAThread]
    private static int Main(string[] args) {
        try {
            var app = Assembly.GetExecutingAssembly();
            string manifest; using(var r=new StreamReader(app.GetManifestResourceStream("manifest"))) manifest=r.ReadToEnd();
            string key; using(var s=app.GetManifestResourceStream("manifest")) key=Digest(s);
            string root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"DeskTools","Runtime",key);
            using(var gate=new Mutex(false,@"Local\DeskTools.Extract."+key)){
                try{if(!gate.WaitOne(TimeSpan.FromMinutes(2)))throw new IOException("组件正忙，请稍后重试。");}catch(AbandonedMutexException){}
                try{
                    Directory.CreateDirectory(root);
                    using(var stream=app.GetManifestResourceStream("payload"))
                    using(var zip=new ZipArchive(stream,ZipArchiveMode.Read)){
                        foreach(string line in manifest.Split(new[]{'\n'},StringSplitOptions.RemoveEmptyEntries)){
                            string expected=line.Substring(0,64), name=line.Substring(65).TrimEnd('\r');
                            string dest=Path.GetFullPath(Path.Combine(root,name));
                            if(!dest.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new IOException("组件路径无效");
                            if(File.Exists(dest)){using(var s=File.OpenRead(dest)){if(Digest(s)==expected)continue;}}
                            Directory.CreateDirectory(Path.GetDirectoryName(dest));string tmp=dest+"."+Guid.NewGuid().ToString("N")+".tmp";
                            try{
                                using(var input=zip.GetEntry(name).Open())using(var output=new FileStream(tmp,FileMode.CreateNew))input.CopyTo(output);
                                using(var s=File.OpenRead(tmp)){if(Digest(s)!=expected)throw new IOException("组件校验失败");}
                                if(File.Exists(dest))File.Replace(tmp,dest,null);else File.Move(tmp,dest);
                            }finally{if(File.Exists(tmp))File.Delete(tmp);}
                        }
                    }
                }finally{gate.ReleaseMutex();}
            }
            var start=new ProcessStartInfo(Path.Combine(root,"简助手.exe"));start.UseShellExecute=false;start.WorkingDirectory=root;
            start.EnvironmentVariables.Remove("QT_QPA_PLATFORM");start.EnvironmentVariables.Remove("QT_PLUGIN_PATH");start.EnvironmentVariables.Remove("QT_QPA_PLATFORM_PLUGIN_PATH");
            start.EnvironmentVariables.Remove("DESKTOOLS_INSTALLED");
            start.EnvironmentVariables.Remove("DESKTOOLS_RELEASE_HELPER");
            string helper = Path.Combine(root, "UpdateHelper.exe");
            if (File.Exists(helper) && File.Exists(Path.Combine(root, "release-trust.json"))) {
                start.EnvironmentVariables["DESKTOOLS_PORTABLE"] = "1";
                start.EnvironmentVariables["DESKTOOLS_RELEASE_HELPER"] = helper;
            }
            start.EnvironmentVariables["DESKTOOLS_LAUNCHER_PATH"]=app.Location;
            if(Array.IndexOf(args,"--startup")>=0)start.Arguments="--startup";
            Process.Start(start);return 0;
        }catch(Exception e){MessageBox.Show("无法启动简助手。\n"+e.Message,"简助手",MessageBoxButtons.OK,MessageBoxIcon.Error);return 1;}
    }
}
