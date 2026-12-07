"""The scales of Reanima (Source/StepSeq.cpp): their 12-bit masks and Spanish names, for REANIMA Link's text box."""
import re, pathlib

def scales():
    src = (pathlib.Path(__file__).resolve().parent.parent / 'Source' / 'StepSeq.cpp').read_text(encoding='utf-8')
    table = src[src.index('static const Scale scales[numScales] = {'):]
    table = table[:table.index('};')]
    masks = []
    for m in re.finditer(r'\{\s*\{([^{}]*)\}\s*,\s*(\d+)\s*\}', table):
        steps = [int(x) for x in m.group(1).split(',')][: int(m.group(2))]
        masks.append(sum(1 << s for s in set(steps)))
    block = src[src.index('static const char* names[numScales] = {'):]
    block = block[block.index('{') + 1: block.index('};')]
    names, cur = [], b''
    for tok in re.finditer(r'"((?:[^"\\]|\\.)*)"|(,)', block):
        if tok.group(2):
            names.append(cur.decode('utf-8')); cur = b''
        else:
            cur += re.sub(rb'\\x([0-9a-fA-F]{2})', lambda x: bytes([int(x.group(1), 16)]), tok.group(1).encode('latin-1'))
    if cur:
        names.append(cur.decode('utf-8'))
    assert len(masks) == len(names), (len(masks), len(names))
    out = {}
    for mask, name in zip(masks, names):
        out.setdefault(mask, name)          # the first scale with that mask, as Reanima's scaleForMask
    return out

if __name__ == '__main__':
    for k, v in scales().items():
        print(k, v)
