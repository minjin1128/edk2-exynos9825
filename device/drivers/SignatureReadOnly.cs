using System;
using System.Security.Cryptography.Pkcs;
using System.Security.Cryptography.X509Certificates;
using System.IO;
using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class SignatureReadOnly {
 [StructLayout(LayoutKind.Sequential,Pack=8)] struct Blob {public uint cbData;public IntPtr pbData;}
 [StructLayout(LayoutKind.Sequential,Pack=8)] struct Attr {public IntPtr oid;public Blob value;}
 [StructLayout(LayoutKind.Sequential,Pack=8)] struct Indirect {public Attr data,algorithm;public Blob digest;}
 [StructLayout(LayoutKind.Sequential,Pack=8)] struct Member {
  public uint size;public IntPtr tag,file;public Guid subject;public uint flags;public IntPtr indirect;
  public uint version,reserved;public IntPtr handle;public Blob encoded,info;
 }
 [DllImport("wintrust.dll",ExactSpelling=true,CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr CryptCATOpen(string file,uint flags,UIntPtr provider,uint version,uint encoding);
 [DllImport("wintrust.dll",ExactSpelling=true,SetLastError=true)] [return:MarshalAs(UnmanagedType.Bool)] static extern bool CryptCATClose(IntPtr cat);
 [DllImport("wintrust.dll",ExactSpelling=true,SetLastError=true)] static extern IntPtr CryptCATEnumerateMember(IntPtr cat,IntPtr prior);
 [DllImport("wintrust.dll",ExactSpelling=true,CharSet=CharSet.Unicode,SetLastError=true)] [return:MarshalAs(UnmanagedType.Bool)] static extern bool CryptCATAdminAcquireContext2(out IntPtr admin,IntPtr subsystem,string algorithm,IntPtr policy,uint flags);
 [DllImport("wintrust.dll",ExactSpelling=true,SetLastError=true)] [return:MarshalAs(UnmanagedType.Bool)] static extern bool CryptCATAdminCalcHashFromFileHandle2(IntPtr admin,SafeFileHandle file,ref uint count,[Out]byte[] hash,uint flags);
 [DllImport("wintrust.dll",ExactSpelling=true,SetLastError=true)] [return:MarshalAs(UnmanagedType.Bool)] static extern bool CryptCATAdminReleaseContext(IntPtr admin,uint flags);
 [DllImport("crypt32.dll",ExactSpelling=true,CharSet=CharSet.Ansi,SetLastError=true)] [return:MarshalAs(UnmanagedType.Bool)] static extern bool CryptDecodeObjectEx(uint encoding,string type,IntPtr data,uint size,uint flags,IntPtr parameters,out IntPtr result,ref uint resultSize);
 [DllImport("kernel32.dll",ExactSpelling=true)] static extern IntPtr LocalFree(IntPtr p);
 static Exception Err(string s){return new Win32Exception(Marshal.GetLastWin32Error(),s);}
 static string Hex(byte[] b){return BitConverter.ToString(b).Replace("-","");}
 public sealed class Result {public string Tag,DataOid,DigestOid,NativeInfHash,MemberDigest;public Guid SubjectType;public int MembersVisited;}
 static byte[] Hash(FileStream f){
  IntPtr a;if(!CryptCATAdminAcquireContext2(out a,IntPtr.Zero,"SHA256",IntPtr.Zero,0))throw Err("Context");
  try{uint n=0;f.Position=0;bool ok=CryptCATAdminCalcHashFromFileHandle2(a,f.SafeFileHandle,ref n,null,0);int e=Marshal.GetLastWin32Error();
   if(!ok&&e!=122)throw new Win32Exception(e,"Hash size");if(n!=32)throw new InvalidDataException("SHA256 size");
   byte[] b=new byte[32];f.Position=0;if(!CryptCATAdminCalcHashFromFileHandle2(a,f.SafeFileHandle,ref n,b,0))throw Err("Hash");
   if(n!=32)throw new InvalidDataException("SHA256 returned size");return b;
  }finally{if(!CryptCATAdminReleaseContext(a,0))throw Err("Release");}
 }
 public static Result Verify(string catPath,string infPath){
  int ms=Marshal.SizeOf(typeof(Member)),ds=Marshal.SizeOf(typeof(Indirect));
  if(ms!=(IntPtr.Size==8?104:64)||ds!=(IntPtr.Size==8?64:32))throw new InvalidOperationException("Native layout");
  using(var guard=new FileStream(catPath,FileMode.Open,FileAccess.Read,FileShare.Read))
  using(var file=new FileStream(infPath,FileMode.Open,FileAccess.Read,FileShare.Read)){
   string wanted=Hex(Hash(file));IntPtr cat=CryptCATOpen(catPath,4,UIntPtr.Zero,0,0x10001);
   if(cat==IntPtr.Zero||cat==new IntPtr(-1))throw Err("Open existing CAT");
   try{IntPtr prev=IntPtr.Zero;int visited=0;
    for(;;){IntPtr ptr=CryptCATEnumerateMember(cat,prev);if(ptr==IntPtr.Zero)break;prev=ptr;
     if(++visited>4096)throw new InvalidDataException("Member bound");Member m=(Member)Marshal.PtrToStructure(ptr,typeof(Member));
     if(m.size!=ms)throw new InvalidDataException("Member layout");IntPtr owned=IntPtr.Zero;
     try{IntPtr ip=m.indirect;
      if(ip==IntPtr.Zero){if(m.encoded.pbData==IntPtr.Zero||m.encoded.cbData==0||m.encoded.cbData>1048576)throw new InvalidDataException("Encoded bounds");
       uint size=0;if(!CryptDecodeObjectEx(0x10001,"1.3.6.1.4.1.311.2.1.4",m.encoded.pbData,m.encoded.cbData,0x8000,IntPtr.Zero,out owned,ref size))throw Err("Decode");
       if(owned==IntPtr.Zero||size<ds)throw new InvalidDataException("Decoded bounds");ip=owned;
      }
      Indirect d=(Indirect)Marshal.PtrToStructure(ip,typeof(Indirect));string oid=Marshal.PtrToStringAnsi(d.algorithm.oid);
      if(oid!="2.16.840.1.101.3.4.2.1")continue;
      if(d.digest.cbData!=32||d.digest.pbData==IntPtr.Zero)throw new InvalidDataException("Member SHA256 extent");
      byte[] b=new byte[32];Marshal.Copy(d.digest.pbData,b,0,32);string actual=Hex(b);if(actual!=wanted)continue;
      return new Result{Tag=Marshal.PtrToStringUni(m.tag),SubjectType=m.subject,DataOid=Marshal.PtrToStringAnsi(d.data.oid),DigestOid=oid,NativeInfHash=wanted,MemberDigest=actual,MembersVisited=visited};
     }finally{if(owned!=IntPtr.Zero&&LocalFree(owned)!=IntPtr.Zero)throw new InvalidOperationException("Free decoded");}
    }throw new InvalidDataException("No SHA256 CAT member matches native INF hash");
   }finally{if(!CryptCATClose(cat))throw Err("Close CAT");}
  }
 }

 [DllImport("crypt32.dll",ExactSpelling=true,CharSet=CharSet.Unicode,SetLastError=true)]
 [return:MarshalAs(UnmanagedType.Bool)] static extern bool CryptSIPRetrieveSubjectGuid(string file,SafeFileHandle handle,out Guid subject);
 public static Result VerifyMember(string cat,string file,string dataOid){
  Result r=Verify(cat,file);Guid subject;
  if(dataOid=="1.3.6.1.4.1.311.2.1.25"){
   // The generated INF uses this catalog subject, as observed in the
   // preserved MQ1 native INF receipt. RetrieveSubjectGuid does not recognize
   // this text INF; pin its exact expected format rather than accepting any GUID.
   if(!file.EndsWith(".inf",StringComparison.OrdinalIgnoreCase))throw new InvalidDataException("INF extension");
   subject=new Guid("de351a42-8e59-11d0-8c47-00c04fc295ee");
  }else using(var f=new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.Read)){
   if(!CryptSIPRetrieveSubjectGuid(file,f.SafeFileHandle,out subject))throw Err("SIP subject");
  }
  if(r.SubjectType!=subject||r.DataOid!=dataOid)throw new InvalidDataException("Member subject/OID");
  return r;
 }
 public static byte[] CheckCms(string file,string thumb,string oid){
  byte[] data=File.ReadAllBytes(file);var cms=new SignedCms();cms.Decode(data);
  if(cms.Detached||cms.ContentInfo.ContentType.Value!=oid||cms.SignerInfos.Count!=1)throw new InvalidDataException("CMS shape");
  var signer=cms.SignerInfos[0];
  if(signer.Certificate==null||signer.Certificate.Thumbprint!=thumb||signer.CounterSignerInfos.Count!=0||signer.UnsignedAttributes.Count!=0)
   throw new InvalidDataException("CMS signer");
  cms.CheckSignature(true);return cms.ContentInfo.Content;
 }
 public static string CheckEmbedded(string cmsPath,string sys,string thumb){
  byte[] content=CheckCms(cmsPath,thumb,"1.3.6.1.4.1.311.2.1.4");
  IntPtr input=Marshal.AllocHGlobal(content.Length),decoded=IntPtr.Zero;
  try{
   Marshal.Copy(content,0,input,content.Length);uint size=0;
   if(!CryptDecodeObjectEx(0x10001,"1.3.6.1.4.1.311.2.1.4",input,(uint)content.Length,0x8000,IntPtr.Zero,out decoded,ref size))throw Err("Decode embedded");
   if(decoded==IntPtr.Zero||size<Marshal.SizeOf(typeof(Indirect)))throw new InvalidDataException("Embedded extent");
   var d=(Indirect)Marshal.PtrToStructure(decoded,typeof(Indirect));
   if(Marshal.PtrToStringAnsi(d.data.oid)!="1.3.6.1.4.1.311.2.1.15"||Marshal.PtrToStringAnsi(d.algorithm.oid)!="2.16.840.1.101.3.4.2.1"||d.digest.cbData!=32||d.digest.pbData==IntPtr.Zero)
    throw new InvalidDataException("Embedded SHA256/OID");
   byte[] digest=new byte[32];Marshal.Copy(d.digest.pbData,digest,0,32);
   using(var f=new FileStream(sys,FileMode.Open,FileAccess.Read,FileShare.Read)){
    if(Hex(digest)!=Hex(Hash(f)))throw new InvalidDataException("Embedded image digest mismatch");
   }
   return Hex(digest);
  }finally{Marshal.FreeHGlobal(input);if(decoded!=IntPtr.Zero&&LocalFree(decoded)!=IntPtr.Zero)throw new InvalidOperationException("Free embedded");}
 }
}
