// SPDX-License-Identifier: MIT
using Microsoft.Win32;
using System.Security.Cryptography.X509Certificates;
using System.Security.Cryptography;
using System.IO;
using System;
using System.Runtime.InteropServices;
using System.ComponentModel;
using Microsoft.Win32.SafeHandles;
public static class FreshVolume {
  [StructLayout(LayoutKind.Sequential)] struct Storage { public uint Device; public Guid Vendor; }
  [StructLayout(LayoutKind.Sequential)] struct V2 {
    public Guid Unique; public ulong Capacity; public uint Block, Logical, Physical;
    public IntPtr Parent, Source; public uint OpenFlags;
    public Storage ParentType, SourceType; public Guid Resiliency;
  }
  [StructLayout(LayoutKind.Explicit)] struct Parameters {
    [FieldOffset(0)] public uint Version;
    [FieldOffset(8)] public V2 Settings;
  }
  [DllImport("virtdisk.dll", CharSet=CharSet.Unicode)]
  static extern uint CreateVirtualDisk(ref Storage type, string path, uint access, IntPtr acl,
      uint flags, uint provider, ref Parameters parameters, IntPtr overlapped, out SafeFileHandle disk);
  public static void Create(string path, ulong capacity) {
    Storage type=new Storage {Device=3,Vendor=new Guid("EC984AEC-A0F9-47e9-901F-71415A66345B")};
    Parameters p=new Parameters {Version=2,Settings=new V2 {
      Unique=Guid.NewGuid(),Capacity=capacity,Block=33554432,Logical=4096,Physical=4096}};
    SafeFileHandle handle;
    uint result=CreateVirtualDisk(ref type,path,0,IntPtr.Zero,0,0,ref p,IntPtr.Zero,out handle);
    if(result!=0)throw new Win32Exception((int)result); using(handle){}
  }
}

public static class Offline23Cert {
    [DllImport("crypt32.dll", SetLastError=true)] static extern IntPtr CertOpenStore(IntPtr p, uint enc, IntPtr prov, uint flags, IntPtr key);
    [DllImport("crypt32.dll", SetLastError=true)] static extern bool CertCloseStore(IntPtr store, uint flags);
    public static bool CheckOrAdd(string mount, string name, byte[] der, bool add) {
        if (!mount.StartsWith("N976n23H2_") || (name!="ROOT" && name!="TrustedPublisher")) throw new ArgumentException();
        string path=mount+@"\Microsoft\SystemCertificates\"+name;
        using (RegistryKey k=add?Registry.LocalMachine.CreateSubKey(path):Registry.LocalMachine.OpenSubKey(path)) {
            if (k==null) return false;
            IntPtr h=CertOpenStore(new IntPtr(4),0,IntPtr.Zero,0x4000u|(add?0u:0x8000u),k.Handle.DangerousGetHandle());
            if(h==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
            try {
                using (var store=new X509Store(h)) using(var cert=new X509Certificate2(der)) {
                    var hits=store.Certificates.Find(X509FindType.FindByThumbprint,cert.Thumbprint,false);
                    if(hits.Count==0 && add){store.Add(cert); hits=store.Certificates.Find(X509FindType.FindByThumbprint,cert.Thumbprint,false);}
                    return hits.Count==1 && Convert.ToBase64String(hits[0].RawData)==Convert.ToBase64String(der);
                }
            } finally {CertCloseStore(h,0);}
        }
    }
}
public static class ServicedPartitionExport
{
    const int Chunk = 1024 * 1024;
    const long Length = 64L << 30;
    const long ExpectedOffset = 9162457088L;
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security,
                                           uint mode, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool SetFilePointerEx(SafeFileHandle h, long distance, out long position, uint origin);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool ReadFile(SafeFileHandle h, [Out] byte[] data, int count, out int read, IntPtr overlapped);

    const int Unit = 64 * 1024;
    const long SparseLimit = 32L << 30;
    const uint SetSparse = 0x900c4; // FSCTL_SET_SPARSE
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool DeviceIoControl(SafeFileHandle file, uint code, IntPtr input, uint inputBytes,
                                      IntPtr output, uint outputBytes, out uint returned, IntPtr overlapped);
    [StructLayout(LayoutKind.Sequential)]
    struct CompressionInfo {
        public long StoredBytes;
        public ushort Format;
        public byte UnitShift, ChunkShift, ClusterShift, Reserved0, Reserved1, Reserved2;
    }
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool GetFileInformationByHandleEx(SafeFileHandle file, int kind,
                                                    out CompressionInfo info, uint size);
    [DllImport("msvcrt.dll", CallingConvention=CallingConvention.Cdecl)]
    static extern int memcmp(IntPtr first, [In] byte[] second, UIntPtr count);

    // The caller resolves a read-only, newly attached file-backed VHDX.
    // The two sectors alone are sufficient for the storage build.
    public static string Copy(int number, string output, bool sectorsOnly)
    {
        return Copy(number,output,sectorsOnly,false);
    }
    public static string Copy(int number, string output, bool sectorsOnly, bool sparse)
    {
        if(number < 0 || (sectorsOnly && sparse)) throw new ArgumentException();
        using (var disk = CreateFile(@"\\.\PhysicalDrive" + number, 0x80000000, 3,
                                     IntPtr.Zero, 3, 0, IntPtr.Zero))
        {
            if (disk.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
            long position;
            var bytes = new byte[Chunk];
            if (sectorsOnly)
            {
                foreach (bool last in new bool[] {false,true})
                {
                    long pos = ExpectedOffset + (last ? Length - 4096 : 0);
                    if (!SetFilePointerEx(disk,pos,out position,0) || position != pos)
                        throw new IOException("Cannot seek to the virtual NTFS boot record");
                    ReadExactly(disk,bytes,4096);
                    if(System.Text.Encoding.ASCII.GetString(bytes,3,8)!="NTFS    " ||
                       BitConverter.ToUInt16(bytes,11)!=4096 || bytes[13]!=1 ||
                       BitConverter.ToInt64(bytes,40)!=16777215L ||
                       BitConverter.ToUInt32(bytes,28)!=0x222200 ||
                       bytes[510]!=85 || bytes[511]!=170)
                        throw new IOException("Unexpected NTFS BPB or sector signature");
                    using(var file=new FileStream(Path.Combine(output,last?"ntfs-backup.bin":"ntfs-primary.bin"),
                                                  FileMode.CreateNew,FileAccess.Write))
                        file.Write(bytes,0,4096);
                }
                return null;
            }
            if(!SetFilePointerEx(disk,ExpectedOffset,out position,0) || position!=ExpectedOffset)
                throw new IOException("Cannot seek to the virtual NTFS volume");
            using(var whole=SHA256.Create())
            using(var file=new FileStream(output,FileMode.CreateNew,
                    sparse ? FileAccess.ReadWrite : FileAccess.Write,FileShare.None,Chunk))
            {
                long written=0;
                var zeros=new byte[Unit];
                var pin=new GCHandle();
                if(sparse)
                {
                    // Apply the control only to the newly created, exclusive output file.
                    uint returned;
                    if(!DeviceIoControl(file.SafeFileHandle,SetSparse,IntPtr.Zero,0,
                                        IntPtr.Zero,0,out returned,IntPtr.Zero))
                        throw new Win32Exception(Marshal.GetLastWin32Error());
                    file.SetLength(Length);
                    pin=GCHandle.Alloc(bytes,GCHandleType.Pinned);
                }
                try
                {
                    for(long at=0;at<Length;at+=Chunk)
                    {
                        ReadExactly(disk,bytes,Chunk);
                        whole.TransformBlock(bytes,0,Chunk,bytes,0);
                        if(!sparse) {file.Write(bytes,0,Chunk);continue;}
                        // Preserve every 64 KiB unit containing even one nonzero byte.
                        int begin=-1;
                        for(int i=0;i<=Chunk;i+=Unit)
                        {
                            if(i<Chunk && memcmp(IntPtr.Add(pin.AddrOfPinnedObject(),i),zeros,
                                                new UIntPtr((uint)Unit))!=0)
                            {
                                if(begin<0)begin=i;
                            }
                            else if(begin>=0)
                            {
                                written+=i-begin;
                                if(written>SparseLimit)
                                    throw new IOException("Sparse export exceeds 32 GiB. Use full export.");
                                if(file.Position!=at+begin)file.Position=at+begin;
                                file.Write(bytes,begin,i-begin);
                                begin=-1;
                            }
                        }
                    }
                }
                finally {if(pin.IsAllocated)pin.Free();}
                whole.TransformFinalBlock(new byte[0],0,0);
                file.Flush(true);
                if(sparse)
                {
                    CompressionInfo info;
                    if(!GetFileInformationByHandleEx(file.SafeFileHandle,8,out info,
                                                      (uint)Marshal.SizeOf(typeof(CompressionInfo))))
                        throw new Win32Exception(Marshal.GetLastWin32Error());
                    if(info.StoredBytes<0 || info.StoredBytes>SparseLimit)
                        throw new IOException("NTFS sparse allocation exceeds 32 GiB");
                }
                return BitConverter.ToString(whole.Hash).Replace("-","").ToLowerInvariant();
            }
        }
    }
    static void ReadExactly(SafeFileHandle disk,byte[] data,int size)
    {
        int count;
        if(!ReadFile(disk,data,size,out count,IntPtr.Zero))
            throw new Win32Exception(Marshal.GetLastWin32Error());
        if(count!=size)throw new EndOfStreamException("Short VHDX read");
    }
}
