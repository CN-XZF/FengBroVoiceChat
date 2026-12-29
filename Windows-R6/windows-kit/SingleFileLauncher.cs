using System;
using System.IO;
using System.IO.Compression;
using System.Diagnostics;
using System.Threading;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;
[assembly:AssemblyTitle("Feng Bro Voice Chat")]
[assembly:AssemblyProduct("Feng Bro Voice Chat")]
[assembly:AssemblyCompany("Feng Bro")]
[assembly:AssemblyVersion("1.7.0.0")]
[assembly:AssemblyCopyright("Based on Mumble. Copyright The Mumble Developers. See LICENSE.txt.")]
class Launcher {
 static string Hash(Stream s) {
  using(var h=new SHA256CryptoServiceProvider())return BitConverter.ToString(h.ComputeHash(s)).Replace("-","");
 }
 static string Target(string root, string name) {
  string path=Path.GetFullPath(Path.Combine(root,name));
  if(!path.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new InvalidDataException();
  return path;
 }
 static void Install(ZipArchive zip,string root) {
  Directory.CreateDirectory(root);
  using(var reader=new StreamReader(zip.GetEntry("manifest.sha256").Open())) {
   string line;
   while((line=reader.ReadLine())!=null){
    string name=line.Substring(65), dest=Target(root,name);
    string digest=line.Substring(0,64);
    if(File.Exists(dest))using(var f=new FileStream(dest,FileMode.Open,FileAccess.Read,FileShare.Read,65536,FileOptions.SequentialScan))if(Hash(f)==digest)continue;
    Directory.CreateDirectory(Path.GetDirectoryName(dest));
    string temp=dest+"."+Guid.NewGuid().ToString("N")+".tmp";
    try {
     using(var f=File.Create(temp))
     using(var src=zip.GetEntry(name).Open()) {
      src.CopyTo(f); f.Position=0;
      if(Hash(f)!=digest)throw new InvalidDataException(name);
     }
     if(File.Exists(dest))File.Replace(temp,dest,null);else File.Move(temp,dest);
    } finally { if(File.Exists(temp))File.Delete(temp); }
   }
  }
 }
 [STAThread] static int Main(){
  try {
   string root;
   using(var data=Assembly.GetExecutingAssembly().GetManifestResourceStream("runtime.zip")){
   using(var z=new ZipArchive(data,ZipArchiveMode.Read)){
    // The manifest covers all runtime bytes and names, independent of ZIP metadata.
    string version;
    using(var manifest=z.GetEntry("manifest.sha256").Open())version=Hash(manifest).Substring(0,20);
    root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"FengBroVoiceChat","Runtime",version);
    using(var gate=new Mutex(false,"Local\\FengBroVoiceChat-"+version)){
     try{if(!gate.WaitOne(60000))throw new TimeoutException();}catch(AbandonedMutexException){}
     try{Install(z,root);}
     finally{gate.ReleaseMutex();}
    }
   }
   }
   var start=new ProcessStartInfo(Path.Combine(root,"FengBroVoiceChat.exe"));
   start.WorkingDirectory=root;start.UseShellExecute=false;
   Process.Start(start);
   return 0;
  }catch(Exception e){
   MessageBox.Show("启动失败，请关闭正在运行的客户端后重试。\r\n"+e.Message,"Feng Bro Voice Chat",MessageBoxButtons.OK,MessageBoxIcon.Error);
   return 1;
  }
 }
}
