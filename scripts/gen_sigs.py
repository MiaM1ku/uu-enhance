#!/usr/bin/env python3
"""生成/校验 ver::sigpat 特征码。

用法：
  # 重建 src/signatures.h（需要两个已知版本做交叉验证，任一方差异字节会被通配）
  python3 scripts/gen_sigs.py emit --a <4.49.0.exe> --b <4.50.0.exe> -o src/signatures.h

  # 校验任意 exe：把 signatures.h 里的模式扫一遍，打印每个 hook 的 RVA（应唯一命中）
  python3 scripts/gen_sigs.py check --exe <new.exe>

规则：保留全部定值字节；`call/jmp` 的相对位移、绝对地址 `[140xxxxx]`、RIP 相对 `[rip+x]`
一律通配成 `??`——这些字节每次重链接都会变。通配后仍要求「定值 >= 32 字节且唯一命中」。

依赖：pip install capstone
"""
import argparse
import re
import struct
import sys

try:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_64
except ImportError:
    sys.exit("需要 capstone：pip install capstone")

# name -> (4.49.0 RVA, 4.50.0 RVA, C++ 常量名, 说明)
TARGETS = {
    'isCtrlNarrow':      (0x2EED40, 0x2EEF40, 'kIsCtrlNarrow',    'HomePageContent::isControlled()（movzx eax,[rcx+10Ah]）'),
    'dispatcher':        (0x2F8240, 0x2F8440, 'kDispatcher',      'HomePageContent 命令分发器（call [rax+0F0h] 在其中）'),
    'deviceSceneRender': (0x432660, 0x42F240, 'kDeviceSceneRender','DeviceDesktopScene::render'),
    'buttonState':       (0x7203B0, 0x723FC0, 'kDeviceButtonState','DesktopButton 启用状态设置'),
    'toolEnabled':       (0xB4D400, 0xB52AE0, 'kDeviceToolEnabled','DeviceDetailPresenter::isToolEnabled'),
    'memberApply':       (0x9332A0, 0x938790, 'kMemberApply',     'login_model user_info_query 落地'),
    'memberType':        (0x932610, 0x937B00, 'kMemberType',      'login_model member_type()'),
    'memberStatus':      (0x9325F0, 0x937AE0, 'kMemberStatus',    'login_model display_status()'),
    'memberActive':      (0x933CD0, 0x9391C0, 'kMemberActive',    'login_model is_member()'),
    'memberExpired':     (0x933CF0, 0x9391E0, 'kMemberExpired',   'login_model is_expired()'),
    'qualityCheck':      (0x110CB90, 0x11137A0, 'kQualityCheck',  'screen_quality_entitlement'),
    'fpsCheck':          (0x110CE90, 0x1113AA0, 'kFpsCheck',      'screen_refresh_rate_entitlement'),
    'bitrateCheck':      (0x110BC50, 0x1112860, 'kBitrateCheck',  'screen_custom_bitrate_entitlement'),
    'featureCheck':      (0x0D189D0, 0xD1ED80, 'kFeatureCheck',   'feature_enabled_entitlement'),
    'fpsLimit':          (0x110DE70, 0x1114A80, 'kFpsLimit',      'screen_refresh_rate_limit'),
    'bitrateLimit':      (0x110C390, 0x1112FA0, 'kBitrateLimit',  'screen_custom_bitrate_limit'),
    'promptRule':        (0x1087550, 0x108E160, 'kPromptRule',    'connection_membership_prompt_rule（reason -> feature/prompt_type）'),
    'peerState':         (0x1206910, 0x120DAB0, 'kPeerState',     'control_connection_session 的 peer_state 状态机'),
}


class PE:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        d = self.d
        e = struct.unpack_from('<I', d, 0x3C)[0]
        if d[e:e + 4] != b'PE\0\0':
            raise SystemExit(f'{path}: not a PE')
        nsec = struct.unpack_from('<H', d, e + 6)[0]
        optsz = struct.unpack_from('<H', d, e + 20)[0]
        opt = e + 24
        self.imagebase = struct.unpack_from('<Q', d, opt + 24)[0]
        self.sizeofimage = struct.unpack_from('<I', d, opt + 56)[0]
        secoff = opt + optsz
        self.secs = []
        for i in range(nsec):
            o = secoff + i * 40
            name = d[o:o + 8].rstrip(b'\0').decode('latin1')
            vsz, va, rawsz, rawptr = struct.unpack_from('<IIII', d, o + 8)
            self.secs.append((name, va, vsz, rawptr, rawsz))

    def rva2off(self, rva):
        for name, va, vsz, ptr, rsz in self.secs:
            if va <= rva < va + max(vsz, rsz):
                return ptr + (rva - va)
        return None

    def read(self, rva, n):
        o = self.rva2off(rva)
        return None if o is None else self.d[o:o + n]

    def text(self):
        name, va, vsz, ptr, rsz = self.secs[0]
        return va, self.d[ptr:ptr + rsz]


md = Cs(CS_ARCH_X86, CS_MODE_64)
md.detail = True

X86_OP_MEM, X86_REG_RIP = 3, 41


def mask_insn(ins):
    b = ins.bytes
    w = set()
    if not b:
        return w
    b0 = b[0]
    if b0 in (0xE8, 0xE9):
        w.update(range(len(b) - 4, len(b)))
    elif b0 == 0xEB or 0x70 <= b0 <= 0x7F:
        w.update(range(len(b) - 1, len(b)))
    elif b0 == 0x0F and len(b) > 1 and 0x80 <= b[1] <= 0x8F:
        w.update(range(len(b) - 4, len(b)))
    else:
        for op in ins.operands:
            if op.type == X86_OP_MEM and (op.mem.base in (0, X86_REG_RIP) or op.mem.index == X86_REG_RIP):
                w.update(range(len(b) - 4, len(b)))
    return w


def build(pe, rva, want_fixed=32, cap=192):
    code = pe.read(rva, cap)
    pat, fixed = [], 0
    for ins in md.disasm(code, rva):
        w = mask_insn(ins)
        for i, bb in enumerate(ins.bytes):
            pat.append(None if i in w else bb)
            if i not in w:
                fixed += 1
        if fixed >= want_fixed:
            break
    return pat


def longest_run(pat):
    best = (0, 0)
    i = 0
    while i < len(pat):
        if pat[i] is None:
            i += 1
            continue
        j = i
        while j < len(pat) and pat[j] is not None:
            j += 1
        if j - i > best[0]:
            best = (j - i, i)
        i = j
    return best


def scan(pe, pat):
    alen, astart = longest_run(pat)
    if alen < 4:
        return []
    va, txt = pe.text()
    anchor = bytes(pat[astart:astart + alen])
    n = len(pat)
    hits, i = [], 0
    while True:
        i = txt.find(anchor, i)
        if i < 0:
            break
        base = i - astart
        if base >= 0 and base + n <= len(txt) and all(
                pat[k] is None or txt[base + k] == pat[k] for k in range(n)):
            hits.append(va + base)
        i += 1
    return hits


def fmt(pat):
    return ' '.join('??' if b is None else f'{b:02X}' for b in pat)


def cmd_emit(args):
    a, b = PE(args.a), PE(args.b)
    out = ['#pragma once',
           '// 自动生成，勿手改：scripts/gen_sigs.py emit 从两个已知版本比对产出。',
           '// 规则：保留全部定值字节；call/jmp 相对位移、绝对地址([140xxxxx])、RIP 相对([rip+x]) 通配成 ??。',
           '// 每个模式都是函数入口，运行时从 .text 扫唯一命中；匹配不到就拒绝安装该 hook。',
           'namespace ver { namespace sigpat {']
    bad = False
    for key, (ra, rb, cname, desc) in TARGETS.items():
        pat = build(a, ra)
        sa, sb = scan(a, pat), scan(b, pat)
        # 允许 ICF 折叠出的同码副本：只要期望地址在命中集合里就算 OK，
        # 运行时用「离版本表里的 RVA 最近」来挑（pin_rva 的 preferNear）。
        ok = ra in sa and rb in sb
        bad |= not ok
        fixed = sum(1 for x in pat if x is not None)
        extra = '' if len(sa) == 1 else f' (ICF x{len(sa)}, 取最近)'
        print(f'{key:18s} fixed={fixed:3d} a={[hex(x) for x in sa][:3]} b={[hex(x) for x in sb][:3]} '
              f'{"OK" if ok else "*** FAIL"}{extra}')
        out += ['',
                f'// {desc}（4.49.0 RVA 0x{ra:X} / 4.50.0 RVA 0x{rb:X}，定值 {fixed} 字节）',
                f'inline constexpr const char* {cname} =',
                f'    "{fmt(pat)}";']
    out += ['', '}}  // namespace ver::sigpat', '']
    text = '\n'.join(out)
    if args.o:
        open(args.o, 'w', encoding='utf-8').write(text)
        print('wrote', args.o)
    else:
        print(text)
    return 1 if bad else 0


def cmd_check(args):
    src = open(args.h, encoding='utf-8').read()
    pairs = re.findall(r'const char\* (\w+)\s*=\s*\n\s*"([^"]+)"', src)
    if not pairs:
        sys.exit('signatures.h 里没解析到模式')
    pe = PE(args.exe)
    print(f'{args.exe}: sizeofimage=0x{pe.sizeofimage:X}')
    def hits_of(text):
        return scan(pe, [None if t == '??' else int(t, 16) for t in text.split()])

    bad, found = 0, {}
    # 先落 kMemberType：memberApply 有 ICF 同码副本，要靠它定最近的那一份
    pairs.sort(key=lambda kv: 0 if kv[0] == 'kMemberType' else 1)
    for cname, text in pairs:
        toks = text.split()
        pat = [None if t == '??' else int(t, 16) for t in toks]
        hits = scan(pe, pat)
        note = ''
        if len(hits) > 1 and cname == 'kMemberApply' and 'kMemberType' in found:
            # ICF 折叠会造出同码函数：取离 member_type 最近的那个（运行时 pin_rva 同规则）
            near = found['kMemberType']
            hits = [min(hits, key=lambda h: abs(h - near))]
            note = ' (nearest kMemberType)'
        flag = 'OK' if len(hits) == 1 else ('MULTI' if hits else 'MISS')
        if len(hits) != 1:
            bad += 1
        if hits:
            found[cname] = hits[0]
        print(f'  {cname:22s} {flag:5s} {[hex(h) for h in hits][:4]}{note}')
    print('全部唯一命中' if not bad else f'{bad} 项需要人工处理')
    return 0 if not bad else 1


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    e = sub.add_parser('emit')
    e.add_argument('--a', required=True, help='已知版本 exe（4.49.0.6162）')
    e.add_argument('--b', required=True, help='另一个已知版本 exe（4.50.0.6652）')
    e.add_argument('-o', help='输出头文件')
    e.set_defaults(func=cmd_emit)
    c = sub.add_parser('check')
    c.add_argument('--exe', required=True)
    c.add_argument('--h', default='src/signatures.h')
    c.set_defaults(func=cmd_check)
    args = ap.parse_args()
    return args.func(args)


if __name__ == '__main__':
    sys.exit(main())
