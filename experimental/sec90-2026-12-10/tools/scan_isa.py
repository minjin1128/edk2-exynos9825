"""Count instruction-family encodings in the six identified ARM64 Windows inputs."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import uuid

ROW = re.compile(r'^\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*?)\s*$')


def u16(data, offset):
    return struct.unpack_from('<H', data, offset)[0]


def u32(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


class PE:
    def __init__(self, data):
        self.raw = data
        pe = u32(self.raw, 60)
        if self.raw[pe:pe+6] != b'PE\0\0\x64\xaa':
            raise ValueError('Expected a little-endian ARM64 PE image')
        self.opt = pe + 24
        self.base = struct.unpack_from('<Q', self.raw, self.opt+24)[0]
        self.sections = []
        for i in range(u16(self.raw, pe+6)):
            at = self.opt + u16(self.raw, pe+20) + i*40
            size, rva, raw_size, offset = struct.unpack_from('<4I', self.raw, at+8)
            flags = u32(self.raw, at+36)
            name = self.raw[at:at+8].rstrip(b'\0').decode('ascii')
            self.sections.append((name, rva, min(size,raw_size), offset, flags))
        self.code = [s for s in self.sections if s[4] & 0x20000000]

    def directory(self, idx):
        return struct.unpack_from('<II', self.raw, self.opt+112+8*idx)

    def offset(self, rva):
        for _, start, size, off, _ in self.sections:
            if start <= rva < start + size:
                return off + rva - start
        raise ValueError(f'Unmapped RVA {rva:#x}')

    def word(self, rva):
        return u32(self.raw, self.offset(rva))

    def rsds(self):
        rva,size = self.directory(6)
        off = self.offset(rva)
        for at in range(off,off+size,28):
            if u32(self.raw,at+12)==2:
                pos=u32(self.raw,at+24)
                assert self.raw[pos:pos+4] == b'RSDS'
                return (str(uuid.UUID(bytes_le=self.raw[pos+4:pos+20])),u32(self.raw,pos+20),self.raw[pos+24:].split(b'\0',1)[0].decode())
        raise ValueError('RSDS missing')

MATTR = "+v8.9a,+rcpc,+rcpc-immo,+rcpc3,+sve2,+sme,+mte,+ls64,+bf16,+i8mm,+sha3,+sm4,+tme,+rand"
EXPECTED = {
    "28000.3231": ["c84657c276501cd119a448247896540ed3e66241b84dff2a75d2af2ecfa28906",
                   "f18f12c940713fbcd464c07f973c87cb924736e382f9a31f17f1ef1e8fc556fd"],
    "22621.7699": ["4be4780ef7a80673c7dfc7c1336d500a56dcaed7d5954032594f1ed0b6b2a9b6",
                   "fefae8894f4995875d9447dd6486c41827a01fb137ae4c0c19b1515f7e5c4244"],
    "26100.10247": ["24efd3f5c542206c2c437724b5183e1a615936c2583d699a3bf08e2c77392517",
                    "71ba892a59b6b54b27138b0b2ad0822b01a1b102ef9a4907eee35dc4caba1148"],
}
# Exact-mnemonic rules, plus the operand-dependent rules in family().
FAMILIES = {
    "RCpc_base": "ldapr ldaprb ldaprh",
    "RCpc_unscaled_load": "ldapur ldapurb ldapurh ldapursb ldapursh ldapursw",
    "RCpc_unscaled_store": "stlur stlurb stlurh",
    "RCpc3_pair": "ldiapp stilp",
    "RCpc3_SIMD_struct": "ldap1 stl1",
    "SHA512": "sha512h sha512h2 sha512su0 sha512su1",
    "SHA3": "eor3 rax1 xar bcax",
    "SM3": "sm3partw1 sm3partw2 sm3ss1 sm3tt1a sm3tt1b sm3tt2a sm3tt2b",
    "SM4": "sm4e sm4ekey",
    "FHM": "fmlal fmlal2 fmlsl fmlsl2",
    "JSCVT": "fjcvtzs",
    "FCMA": "fcadd fcmla",
    "FlagM": "cfinv rmif setf8 setf16",
    "FlagM2": "axflag xaflag",
    "FRINTTS": "frint32x frint32z frint64x frint64z",
    "SB": "sb",
    "I8MM": "smmla ummla usmmla usdot sudot",
    "DGH_hint": "dgh",
    "BTI_hint": "bti",
    "LS64": "ld64b st64b st64bv st64bv0",
    "TME": "tstart tcommit tcancel ttest",
    "MTE": "addg subg gmi irg stg st2g stzg stz2g stgp ldg stgm stzgm ldgm subp subps cmpp",
    "PAuth_hint": "pacia1716 pacib1716 autia1716 autib1716 paciaz paciasp pacibz pacibsp autiaz autiasp autibz autibsp xpaclri",
    "PAuth_nonhint_ISAR2_unknown": "pacia pacib pacda pacdb paciza pacizb pacdza pacdzb pacga autia autib autda autdb autiza autizb autdza autdzb xpaci xpacd braa brab braaz brabz blraa blrab blraaz blrabz retaa retab eretaa eretab ldraa ldrab",
    "SVE_SME_register_or_scalar": "rdvl addvl addpl rdsvl addsvl smstart smstop setffr cntb cnth cntw cntd",
}
LOOKUP = {mn: group for group, names in FAMILIES.items() for mn in names.split()}
SCALABLE = re.compile(r'\b(?:z(?:[0-9]|[12][0-9]|3[01])|p(?:[0-9]|1[0-5])|za[0-9]*[hv]?|zt0|ffr)\b')


def family(mn, ops):
    if mn == "ldapr" and "]," in ops: return "RCpc3_postindex_ldapr"
    if mn == "stlr" and "]!" in ops: return "RCpc3_preindex_stlr"
    # These overlaps are counted once. A scalable register is sufficient to
    # exclude these encodings on this target even if their operation is shared.
    if SCALABLE.search(ops): return "SVE_SME_register_or_scalar"
    if mn in LOOKUP: return LOOKUP[mn]
    if mn.startswith("bf") and mn != "bfi" and mn != "bfxil" and mn != "bfm":
        if mn.startswith(("bfadd","bfsub","bfcvt","bfdot","bfml","bfmml","bfmax","bfmin","bfmul","bfclamp")):
            return "BF16"
    if mn == "dc" and ops.startswith("cvadp,"): return "DPB2"
    if mn == "mrs" and ("rndr" in ops or "s3_3_c2_c4_0" in ops or "s3_3_c2_c4_1" in ops): return "RNG"
    if mn in ("mrs", "msr") and "dit" in ops: return "DIT"
    if mn in ("mrs", "msr") and "ssbs" in ops: return "SSBS"
    if mn == "tlbi":
        op = ops.split(",")[0].strip()
        if op.startswith(("rva","ripa","rpal","rvmall")): return "TLBIRANGE"
        if op.endswith("os"): return "TLBIOS"
    if mn in ("cfp","dvp","cpp") and ops.startswith("rctx,"): return "SPECRES"
    return None


def dvrt(pe):
    """Describe load-config DVRT directory, not dynamic runtime patch state."""
    addr, size = pe.directory(10)
    if not addr or not size: return {"present": False, "load_config_size": size}
    cfg = pe.offset(addr)
    size = min(size, struct.unpack_from("<I", pe.raw, cfg)[0])
    va = struct.unpack_from("<Q", pe.raw, cfg+192)[0] if size >= 200 else 0
    if size >= 230:
        offset, index = struct.unpack_from("<IH", pe.raw, cfg+224)
    else: offset, index = 0, 0
    if index:
        if index > len(pe.sections): raise ValueError("Bad DVRT section")
        _, base, span, _, _ = pe.sections[index-1]
        if offset >= span: raise ValueError("DVRT offset outside section")
        rva = base + offset
        if va and va-pe.base != rva: raise ValueError("Conflicting DVRT pointers")
    elif va: rva = va-pe.base
    else: return {"present": False, "load_config_size": size}
    start = pe.offset(rva)
    ver, length = struct.unpack_from("<II", pe.raw, start)
    pe.offset(rva+7+length)
    info = {"present":True,"load_config_size":size,"rva":hex(rva),"version":ver,"bytes":length}
    if ver == 1:
        at, end, records = start+8, start+8+length, []
        while at < end:
            if at+12 > end: raise ValueError("Truncated DVRT record")
            sym, n = struct.unpack_from("<QI",pe.raw,at)
            at += 12+n
            if at > end: raise ValueError("DVRT record overruns table")
            records.append({"symbol":sym,"bytes":n})
        info["records"] = records
    return info


def scan(path, version, expected, llvm):
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if digest != expected:
        raise ValueError(f"Input digest mismatch for {path.name}")
    pe = PE(raw)
    raw_count, sections, detail = 0, [], {}
    for name, start, size, off, _ in pe.code:
        counts = Counter()
        if size >= 4:
            args=[llvm,"-D","-z","--mattr="+MATTR,"-j",name,
                  f"--start-address={pe.base+start:#x}",f"--stop-address={pe.base+start+size//4*4:#x}",str(path)]
            kept = 0
            with subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as proc:
                for line in proc.stdout:
                    row = ROW.match(line)
                    if not row: continue
                    va, hx, mn, ops = row.groups()
                    rva = int(va,16)-pe.base
                    if rva < start or rva >= start+size//4*4: continue
                    if rva != start+kept*4: raise ValueError(f"Unexpected RVA order {rva:#x}")
                    if int(hx,16) != struct.unpack_from('<I',pe.raw,off+kept*4)[0]: raise ValueError("Decoder bytes mismatch")
                    kept += 1
                    if mn == "<unknown>": counts["unknown"] += 1; continue
                    group = family(mn, ops.lower())
                    if group:
                        counts[group] += 1
                        detail.setdefault(group,Counter())[mn] += 1
                err=proc.stderr.read()
                if proc.wait() or err: raise ValueError(err or "Decoder error")
            if kept != size//4: raise ValueError(f"Wrong word count {path} {name} {kept}")
            raw_count += kept
        sections.append({"name":name,"rva":hex(start),"count":size//4,"selected":dict(sorted(counts.items()))})
    totals=Counter()
    for s in sections: totals.update(s['selected'])
    return {"file":path.name,"version":version,
            "bytes":len(pe.raw),"sha256":digest,"rsds":pe.rsds(),"dvrt":dvrt(pe),"words":raw_count,
            "sections":sections,"counts":dict(sorted(totals.items())),"mnemonics":detail}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", choices=EXPECTED)
    parser.add_argument("directory", type=Path, help="contains ntoskrnl.exe and storport.sys")
    parser.add_argument("--objdump", help="Apple llvm-objdump; defaults to xcrun lookup")
    args = parser.parse_args()
    llvm = args.objdump or subprocess.check_output(
        ["xcrun", "--find", "llvm-objdump"], text=True
    ).strip()
    results = [
        scan(args.directory / name, args.version, expected, llvm)
        for name, expected in zip(("ntoskrnl.exe", "storport.sys"), EXPECTED[args.version])
    ]
    print(json.dumps({"decoder": subprocess.check_output([llvm, "--version"], text=True).splitlines()[0],
                      "files": results}, indent=2))


if __name__ == "__main__":
    main()
