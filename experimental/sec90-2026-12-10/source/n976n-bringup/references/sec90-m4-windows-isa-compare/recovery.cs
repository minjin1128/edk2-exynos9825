// Restore a single locally held, empty-baseline Windows update payload.
// All file I/O is restricted by the caller to the input or host-owned staging directory.
using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;

class DeltaRestore {
    [StructLayout(LayoutKind.Sequential)]
    struct Input {
        public IntPtr Address;
        public UIntPtr Length;
        public int Editable;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Output {
        public IntPtr Address;
        public UIntPtr Length;
    }
    [DllImport("msdelta.dll", EntryPoint="ApplyDeltaB", SetLastError=true)]
    static extern bool ApplyLegacy(long flags, Input baseline, Input delta, out Output output);
    [DllImport("msdelta.dll", EntryPoint="DeltaFree", SetLastError=true)]
    static extern bool FreeLegacy(IntPtr ptr);
    [DllImport("UpdateCompression.dll", EntryPoint="ApplyDeltaB", SetLastError=true)]
    static extern bool ApplyServicing(long flags, Input baseline, Input delta, out Output output);
    [DllImport("UpdateCompression.dll", EntryPoint="DeltaFree", SetLastError=true)]
    static extern bool FreeServicing(IntPtr ptr);

    static void Main(string[] args) {
        byte[] packed=File.ReadAllBytes(args[0]);
        int expectedLength=Int32.Parse(args[2]);
        bool servicing = packed[0]=='P' && packed[1]=='A' && packed[2]=='3' && packed[3]=='1';
        if (!servicing && !(packed[0]=='P' && packed[1]=='A' && packed[2]=='3' && packed[3]=='0'))
            throw new InvalidDataException("Unexpected delta magic");
        var pin=GCHandle.Alloc(packed,GCHandleType.Pinned);
        try {
            var source=new Input();
            var delta=new Input { Address=pin.AddrOfPinnedObject(), Length=(UIntPtr)packed.Length };
            Output result;
            bool ok=servicing ? ApplyServicing(0,source,delta,out result) : ApplyLegacy(0,source,delta,out result);
            if (!ok) throw new Win32Exception(Marshal.GetLastWin32Error(), "ApplyDeltaB failed");
            try {
                if (result.Length.ToUInt64()!=(ulong)expectedLength) throw new InvalidDataException("CIX target length mismatch");
                byte[] pe=new byte[expectedLength];
                Marshal.Copy(result.Address,pe,0,pe.Length);
                using (var dst=new FileStream(args[1],FileMode.CreateNew,FileAccess.Write,FileShare.None))
                    dst.Write(pe,0,pe.Length);
            } finally {
                if (!(servicing ? FreeServicing(result.Address) : FreeLegacy(result.Address)))
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "DeltaFree failed");
            }
        } finally { pin.Free(); }
        Console.WriteLine(servicing ? "UpdateCompression.dll ApplyDeltaB OK" : "msdelta.dll ApplyDeltaB OK");
    }
}
