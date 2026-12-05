using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

// The desktop quality module (Temporal AQ / max QP, 1.2–1.3.4) was removed in 1.4.0.
// This class only removes files that an older install left in the PICO Streaming
// Service directory. Nothing is ever deleted unless it is byte-for-byte ours.
static class LegacyQuality {
    public const string DllName="nvEncodeAPI64.dll",MapName="codex-desktop-quality.ini";
    // quality-module.dll as published in 1.3.4, 1.3.3, 1.3.2 and 1.2.
    static readonly HashSet<string> Published=new HashSet<string>(new[]{
        "1097166bf1c2c901c93d773532a2e14176adbf86ff68bd46c55d0a4f9f12ac2c",
        "41f138decf05e50150cecc854caf25d74e2a50bc990ce1ffddaf16725da5571d",
        "da19fdf17e01518066ff18f84856c7e50f74c804b102f268a41c7722ddc6162e",
        "a5493a058b8f02ecad711ddfa22f35b8616fbbec98acc3b61eb6910b0dcfe2bd"});
    public static string DefaultRoot {get{return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"PICO Streaming Service");}}
    public static byte[] Mapping(string picoRoot){
        string config=Path.Combine(AppPaths.DriverDirectory(picoRoot),"codex-controls.ini");
        var preamble=Encoding.Unicode.GetPreamble();var body=Encoding.Unicode.GetBytes("[Quality]\r\nConfigPath="+config+"\r\n");
        var result=new byte[preamble.Length+body.Length];Buffer.BlockCopy(preamble,0,result,0,preamble.Length);Buffer.BlockCopy(body,0,result,preamble.Length,body.Length);return result;
    }
    static string Root(InstallState state,bool testing){
        if(state==null||String.IsNullOrEmpty(state.QualityRoot))return null;
        // Only the real service folder is ever touched outside of self-tests.
        if(!testing&&!String.Equals(AppPaths.Canonical(state.QualityRoot),AppPaths.Canonical(DefaultRoot),StringComparison.OrdinalIgnoreCase))return null;
        if(!Directory.Exists(state.QualityRoot))return null;
        AppPaths.RejectLinks(state.QualityRoot);return state.QualityRoot;
    }
    // Files from the record that are still present and still ours.
    public static List<string> Leftovers(InstallState state,bool testing){
        var files=new List<string>();string root=Root(state,testing);if(root==null)return files;
        string dll=AppPaths.Within(root,DllName),map=AppPaths.Within(root,MapName);
        if(File.Exists(dll)){string hash=Payload.FileHash(dll);if(hash==state.QualityHash||Published.Contains(hash))files.Add(dll);}
        if(File.Exists(map)&&Payload.FileHash(map)==Payload.Hash(Mapping(state.PicoRoot)))files.Add(map);
        return files;
    }
    // A recorded file that exists but is no longer ours (e.g. replaced by a vendor DLL).
    public static bool HasForeign(InstallState state,bool testing){
        string root=Root(state,testing);if(root==null)return false;
        var ours=Leftovers(state,testing);
        foreach(var name in new[]{DllName,MapName}){string file=AppPaths.Within(root,name);if(File.Exists(file)&&!ours.Contains(file))return true;}
        return false;
    }
    public static int Remove(FileTransaction transaction,InstallState state,bool testing){
        var files=Leftovers(state,testing);foreach(var file in files)transaction.Write(file,null);return files.Count;
    }
}
