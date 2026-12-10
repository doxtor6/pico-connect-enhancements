"""Locate every PICO-version-specific value this package uses.

Since 1.6.0 the installer and the SDK proxy find these places themselves on builds
they have no recorded values for (app/PeImage.cs, isSendJsonEventTable in
sdk/desktop_proxy.cpp). Use this script to check a new build by hand and to
register it as verified by copying the printed values into:
  app/InstallerCore.cs  Payload.OriginalDriverHash / PatchedDriverHash / OriginalSdkHash / VrchatPatchOffset
  sdk/desktop_proxy.cpp ExpectedHash, vtable RVA, slot-2 method RVA

Requires: pip install capstone pefile
Usage:    python -I tools/locate_offsets.py ["C:\\Program Files\\PICO Connect TMP"]
"""
import sys, re, struct, hashlib
import pefile, capstone

PICO = sys.argv[1] if len(sys.argv) > 1 else r'C:\Program Files\PICO Connect TMP'
DRIVER = PICO + r'\openvr_driver\bin\win64\driver_pico.dll'
SDK = PICO + r'\ps_pico_connect_external_sdk.dll'
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
sha = lambda b: hashlib.sha256(b).hexdigest()


def rip_target(insn):
    m = re.search(r'rip ([+-]) 0x([0-9a-f]+)', insn.op_str)
    if not m:
        return None
    d = int(m.group(2), 16)
    return insn.address + insn.size + (d if m.group(1) == '+' else -d)


def driver():
    """VRChat patch: the `setne bl` (0f 95 c3) that turns the result of searching the
    app key for steam.app.438100 into a flag. The installer rewrites it to `mov bl,0; nop`."""
    d = bytearray(open(DRIVER, 'rb').read())
    pe = pefile.PE(DRIVER, fast_load=True)
    key = pe.get_rva_from_offset(d.index(b'steam.app.438100\0'))
    hits = []
    for m in re.finditer(b'\x0f\x95\xc3', d):
        off = m.start()
        rva = pe.get_rva_from_offset(off)
        if rva is None:
            continue
        for back in range(0x20, 0x180):  # find a decode start that lands on this setne
            start = rva - back
            insns = list(md.disasm(bytes(d[pe.get_offset_from_rva(start):off + 3]), start))
            if insns and insns[-1].address == rva and any(rip_target(i) == key for i in insns):
                hits.append(off)
                break
    print('driver sha256 ', sha(d))
    if len(hits) != 1:
        print('  !! expected exactly one patch site, found', [hex(h) for h in hits])
        return
    off = hits[0]
    d[off:off + 3] = b'\xb3\x00\x90'
    print('  VrchatPatchOffset =', hex(off))
    print('  PatchedDriverHash =', sha(d))


def sdk():
    """Desktop bitrate hook: Create export -> constructor -> PICOConnectExternal vtable;
    slot 2 is SendJsonEvent (verified by its logging string)."""
    s = open(SDK, 'rb').read()
    pe = pefile.PE(SDK)
    base = pe.OPTIONAL_HEADER.ImageBase
    off = pe.get_offset_from_rva
    qword = lambda rva: struct.unpack('<Q', s[off(rva):off(rva) + 8])[0]

    def follow(rva):  # incremental-link thunks are a single jmp
        i = next(md.disasm(s[off(rva):off(rva) + 16], rva))
        return int(i.op_str, 16) if i.mnemonic == 'jmp' and i.op_str.startswith('0x') else rva

    exports = {e.name.decode(): e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
    create = next(v for k, v in exports.items() if k.startswith('?Create@PICOConnectExternalInterface'))
    fn = follow(create)
    calls = [int(i.op_str, 16) for i in md.disasm(s[off(fn):off(fn) + 0x80], fn)
             if i.mnemonic == 'call' and i.op_str.startswith('0x')]
    ctor = follow(calls[1])  # calls[0] is operator new
    vtable = next(rip_target(i) for i in md.disasm(s[off(ctor):off(ctor) + 0x60], ctor)
                  if i.mnemonic == 'lea' and rip_target(i))
    col = qword(vtable - 8) - base
    type_desc = struct.unpack('<6I', s[off(col):off(col) + 24])[3]
    rtti = s[off(type_desc + 16):off(type_desc + 16) + 80].split(b'\0')[0].decode()
    slot2 = qword(vtable + 16) - base
    impl = follow(slot2)
    names = []
    for i in md.disasm(s[off(impl):off(impl) + 0x200], impl):
        t = rip_target(i)
        if t:
            try:
                names.append(s[off(t):off(t) + 48])
            except Exception:
                pass
    print('sdk sha256    ', sha(s))
    print('  exports       ', list(exports))
    print(f'  constructor    {ctor:#x}   vtable RTTI {rtti}')
    print(f'  vtable RVA     {vtable:#x}')
    print(f'  slot 2 thunk   {slot2:#x} -> {impl:#x}   SendJsonEvent string referenced: '
          f'{any(b"SendJsonEvent" in n for n in names)}')


if __name__ == '__main__':
    driver()
    sdk()
