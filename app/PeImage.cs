using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;

// Structural checks that let the installer work with PICO Connect builds it has no
// recorded hash for: the components are recognised by their PE layout and exports, and
// the VRChat patch site is found by its reference to the app key instead of a fixed offset.
sealed class PeImage {
    public const string DriverExport="HmdDriverFactory";
    public const string SdkExport="?Create@PICOConnectExternalInterface@ps_pico_connect@@SA?AV?$shared_ptr@VPICOConnectExternalInterface@ps_pico_connect@@@std@@PEAVPICOConnectExternalCallback@2@@Z";
    static readonly byte[] AppKey=Encoding.ASCII.GetBytes("steam.app.438100\0");
    public static readonly byte[] SetneBl={0x0f,0x95,0xc3},MovBl0Nop={0xb3,0x00,0x90};
    // Both proxies load "<name>.codex-base.dll"; no PICO file contains that text.
    static readonly byte[] MarkerWide=Encoding.Unicode.GetBytes("codex-base"),MarkerNarrow=Encoding.ASCII.GetBytes("codex-base");

    readonly byte[] data;
    readonly List<uint[]> sections=new List<uint[]>(); // virtual address, virtual size, raw offset, raw size
    uint exportRva;
    PeImage(byte[] data){this.data=data;}

    // A 64-bit Windows DLL, or null.
    public static PeImage Parse(byte[] data){
        try{
            if(data==null||data.Length<0x200||data[0]!='M'||data[1]!='Z')return null;
            int pe=BitConverter.ToInt32(data,0x3c);
            if(pe<0||pe>data.Length-0x108||BitConverter.ToUInt32(data,pe)!=0x4550)return null;
            if(BitConverter.ToUInt16(data,pe+4)!=0x8664||(BitConverter.ToUInt16(data,pe+22)&0x2000)==0)return null;
            int count=BitConverter.ToUInt16(data,pe+6),optional=pe+24,optionalSize=BitConverter.ToUInt16(data,pe+20);
            if(BitConverter.ToUInt16(data,optional)!=0x20b||optionalSize<120||count==0||count>96)return null;
            var image=new PeImage(data);image.exportRva=BitConverter.ToUInt32(data,optional+112);
            int table=optional+optionalSize;
            if(table+count*40>data.Length)return null;
            for(int i=0;i<count;i++){
                int s=table+i*40;
                uint size=BitConverter.ToUInt32(data,s+16),offset=BitConverter.ToUInt32(data,s+20);
                if((ulong)offset+size>(ulong)data.Length)return null;
                image.sections.Add(new[]{BitConverter.ToUInt32(data,s+12),BitConverter.ToUInt32(data,s+8),offset,size});
            }
            return image;
        }catch(ArgumentException){return null;}
    }
    int Offset(uint rva){
        foreach(var s in sections)if(rva>=s[0]&&rva-s[0]<s[3])return (int)(s[2]+(rva-s[0]));
        return -1;
    }
    long Rva(int offset){
        foreach(var s in sections)if(offset>=s[2]&&offset-s[2]<s[3])return s[0]+(offset-s[2]);
        return -1;
    }
    public List<string> Exports(){
        var names=new List<string>();
        try{
            int directory=exportRva==0?-1:Offset(exportRva);if(directory<0||directory+40>data.Length)return names;
            uint count=BitConverter.ToUInt32(data,directory+24);int table=Offset(BitConverter.ToUInt32(data,directory+32));
            if(table<0||count>65536)return names;
            for(uint i=0;i<count;i++){
                if(table+i*4+4>data.Length)break;
                int name=Offset(BitConverter.ToUInt32(data,(int)(table+i*4)));if(name<0)continue;
                int end=name;while(end<data.Length&&data[end]!=0&&end-name<1024)end++;
                names.Add(Encoding.ASCII.GetString(data,name,end-name));
            }
        }catch(ArgumentException){}
        return names;
    }
    static int Find(byte[] data,byte[] pattern,int start){
        for(int i=start;i<=data.Length-pattern.Length;i++){
            int j=0;while(j<pattern.Length&&data[i+j]==pattern[j])j++;
            if(j==pattern.Length)return i;
        }
        return -1;
    }
    public static bool IsOurProxy(byte[] data){return data!=null&&(Find(data,MarkerWide,0)>=0||Find(data,MarkerNarrow,0)>=0);}
    public static bool IsPicoDriver(byte[] data){var image=Parse(data);return image!=null&&!IsOurProxy(data)&&image.Exports().Contains(DriverExport);}
    // Any signature of PICOConnectExternalInterface::Create identifies the SDK.
    public static bool IsPicoSdk(byte[] data){var image=Parse(data);return image!=null&&!IsOurProxy(data)&&image.Exports().Any(n=>n.StartsWith("?Create@PICOConnectExternalInterface@",StringComparison.Ordinal));}
    // The desktop module forwards exactly one export. If PICO adds another or changes its
    // signature, PICO Connect could not load the proxy, so the SDK is then left untouched.
    public static bool SdkProxyable(byte[] data){var image=Parse(data);if(image==null||IsOurProxy(data))return false;var names=image.Exports();return names.Count==1&&names[0]==SdkExport;}

    // File offsets of `pattern` that follow, within 0x180 bytes, a RIP-relative reference
    // to the "steam.app.438100" app key. On the original driver `setne bl` matches once:
    // it turns the result of the VRChat app-key search into a flag.
    public static List<int> VrchatSites(byte[] data,byte[] pattern){
        var hits=new List<int>();var image=Parse(data);if(image==null)return hits;
        int keyOffset=Find(data,AppKey,0);if(keyOffset<0||Find(data,AppKey,keyOffset+1)>=0)return hits;
        long key=image.Rva(keyOffset);if(key<0)return hits;
        for(int site=Find(data,pattern,0);site>=0;site=Find(data,pattern,site+1)){
            long rva=image.Rva(site);if(rva<0)continue;
            for(int p=Math.Max(0,site-0x180);p<=site-4;p++){
                // An operand ending at p+4 addresses [rip+disp32] relative to the next instruction.
                if(rva-(site-(p+4))+BitConverter.ToInt32(data,p)==key){hits.Add(site);break;}
            }
        }
        return hits;
    }
}
