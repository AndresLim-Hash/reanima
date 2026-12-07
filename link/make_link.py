"""Builds REANIMA Link.amxd: a Max for Live MIDI effect that sends Live's scale (the transport's Scale chooser, the
Song's root_note, scale_mode and scale_intervals) to Reanima on the same track, and shows it.

Its face: only REANIMA's logo and a text box with the key, on Reanima's background (Theme::bg).
The MIDI it plays through goes on as it came; Live's key goes as controllers on channel 16 (VST3 in Live gets them as
parameter changes, which drop a value equal to the last one: so each is sent as 127 and then its value):
    CC102 tonic 0..11 · CC103 Scale mode 0/1 · CC104 the scale's notes 0..5 (bits) · CC105 notes 6..11.
Everything is sent again every second (a project loaded, a Reanima added after it) and at once on any change.

The device is written frozen (the logo inside it), in the format of the frozen devices Live ships (see Ableton's
maxdevtools, maxdiff/freezing_utils.py): 'ampf' 'mmmm', 'meta', 'ptch' = 'mx@c' + header + files + 'dlst' footer.

    python link/make_link.py [out.amxd]
"""
import json, struct, sys, time, pathlib

from escalas import scales

HERE = pathlib.Path(__file__).resolve().parent
NAME = 'REANIMA Link.amxd'
WIDTH = 250

BG = [12 / 255, 14 / 255, 18 / 255, 1.0]         # Theme::bg
WELL = [8 / 255, 9 / 255, 12 / 255, 1.0]         # Theme::well
EDGE = [43 / 255, 49 / 255, 61 / 255, 1.0]       # Theme::panelEdge
TEXT = [230 / 255, 234 / 255, 241 / 255, 1.0]    # Theme::text

boxes, lines = [], []


def obj(id, text, ins, outs, x, y, w=120, **extra):
    box = {'id': id, 'maxclass': 'newobj', 'text': text, 'numinlets': ins, 'numoutlets': outs,
           'outlettype': [''] * outs, 'patching_rect': [x, y, w, 22.0]}
    box.update(extra)
    boxes.append({'box': box})


def msg(id, text, x, y, w=120):
    boxes.append({'box': {'id': id, 'maxclass': 'message', 'text': text, 'numinlets': 2, 'numoutlets': 1,
                          'outlettype': [''], 'patching_rect': [x, y, w, 22.0]}})


def wire(src, out, dst, inlet):
    lines.append({'patchline': {'source': [src, out], 'destination': [dst, inlet]}})


# the MIDI that comes in goes on
obj('in', 'midiin', 1, 1, 20, 20)
obj('out', 'midiout', 1, 0, 20, 60)
wire('in', 0, 'out', 0)

# Live's Song: its key, observed
obj('dev', 'live.thisdevice', 1, 3, 200, 20)
obj('init', 't b b', 1, 2, 200, 50, 60)
msg('pathmsg', 'path live_set', 260, 80)
obj('path', 'live.path', 2, 3, 260, 110)
wire('dev', 0, 'init', 0)
wire('init', 1, 'pathmsg', 0)
wire('pathmsg', 0, 'path', 0)
obs = {'oroot': 'root_note', 'omode': 'scale_mode', 'oint': 'scale_intervals'}
for i, (id, prop) in enumerate(obs.items()):
    obj(id, 'live.observer ' + prop, 2, 2, 200 + 170 * i, 150, 160)
    wire('path', 0, id, 1)

# any change: show it, then send it
obj('changed', 't b b', 1, 2, 560, 200, 60)
obj('troot', 't b i', 1, 2, 200, 190, 60)
obj('tmode', 't b i', 1, 2, 370, 190, 60)
obj('tint', 't b l', 1, 2, 540, 240, 60)
wire('oroot', 0, 'troot', 0)
wire('omode', 0, 'tmode', 0)
wire('oint', 0, 'tint', 0)
for t in ('troot', 'tmode', 'tint'):
    wire(t, 0, 'changed', 0)

# the stores: what is sent, and what is shown
obj('iroot', 'i', 2, 1, 200, 330, 40)
obj('imode', 'i', 2, 1, 260, 330, 40)
obj('ilo', 'i', 2, 1, 320, 330, 40)
obj('ihi', 'i', 2, 1, 380, 330, 40)
obj('imask', 'i', 2, 1, 440, 330, 40)
obj('iroot2', 'i', 2, 1, 600, 420, 40)
obj('imode2', 'i', 2, 1, 600, 330, 40)
wire('troot', 1, 'iroot', 1)
wire('troot', 1, 'iroot2', 1)
wire('tmode', 1, 'imode', 1)
wire('tmode', 1, 'imode2', 1)
# the scale's notes as a 12-bit mask, in two halves of 6
obj('bits', 'vexpr 1 << $i1', 1, 1, 540, 270, 110)
obj('sum', 'zl sum', 2, 2, 540, 300, 60)
obj('tmask', 't i i i', 1, 3, 440, 300, 80)
obj('low', '& 63', 2, 1, 320, 300, 40)
obj('high', '>> 6', 2, 1, 380, 300, 40)
wire('tint', 1, 'bits', 0)
wire('bits', 0, 'sum', 0)
wire('sum', 0, 'tmask', 0)
wire('tmask', 2, 'imask', 1)
wire('tmask', 1, 'low', 0)
wire('tmask', 0, 'high', 0)
wire('low', 0, 'ilo', 1)
wire('high', 0, 'ihi', 1)

# sending: every second, and on any change; each value after a 127
obj('metro', 'metro 1000', 2, 1, 120, 200, 80)
obj('send', 't b b b b', 1, 4, 200, 380, 160)
wire('init', 0, 'metro', 0)
wire('metro', 0, 'send', 0)
wire('changed', 0, 'send', 0)
for k, (store, cc) in enumerate((('iroot', 102), ('imode', 103), ('ilo', 104), ('ihi', 105))):
    x = 200 + 120 * k
    wire('send', k, store, 0)
    obj('t' + store, 't i b', 1, 2, x, 420, 50)
    msg('m' + store, '127', x + 40, 450, 40)
    obj('cc' + store, 'ctlout %d 16' % cc, 3, 0, x, 490, 90)
    wire(store, 0, 't' + store, 0)
    wire('t' + store, 1, 'm' + store, 0)
    wire('m' + store, 0, 'cc' + store, 0)
    wire('t' + store, 0, 'cc' + store, 0)

# the text box: «Do menor», the scale's name as in Reanima (by its notes; «escala de Live» for one not known)
wire('changed', 1, 'imode2', 0)
obj('off', 'sel 0', 2, 2, 600, 390, 50)
wire('imode2', 0, 'off', 0)
msg('offmsg', 'set Escala de Live apagada', 560, 520, 170)
wire('off', 0, 'offmsg', 0)
obj('showseq', 't b b b b', 1, 4, 660, 390, 120)
obj('tb', 't b', 1, 1, 640, 390, 30)
wire('off', 1, 'tb', 0)
wire('tb', 0, 'showseq', 0)
obj('names', 'zl.lookup Do Do# Re Re# Mi Fa Fa# Sol Sol# La La# Si', 2, 2, 600, 460, 300)
msg('unknown', 'escala de Live', 700, 450, 100)
coll_data = {'count': 0, 'data': []}
# the scale's name by its notes: Reanima's, then the scales of Live that Reanima has not (Live's scale_name is
# English, and a name with a space did not come through whole)
LIVE_ONLY = {'española de 8 tonos': (0, 1, 3, 4, 5, 6, 8, 10), 'pelog tembung': (0, 1, 5, 7, 8),
             'Messiaen 3': (0, 2, 3, 4, 6, 7, 8, 10, 11), 'Messiaen 4': (0, 1, 2, 5, 6, 7, 8, 11),
             'Messiaen 5': (0, 1, 5, 6, 7, 11), 'Messiaen 6': (0, 2, 4, 5, 6, 8, 10, 11),
             'Messiaen 7': (0, 1, 2, 3, 5, 6, 7, 8, 9, 11)}
names = scales()
for name, steps in LIVE_ONLY.items():
    names.setdefault(sum(1 << x for x in steps), name)
for mask, name in names.items():
    coll_data['data'].append({'key': mask, 'value': [name]})
coll_data['count'] = len(coll_data['data'])
obj('coll', 'coll @embed 1', 1, 4, 800, 420, 100,
    saved_object_attributes={'embed': 1, 'precision': 6}, coll_data=coll_data)
obj('croute', 'route symbol', 2, 2, 800, 450, 80)
obj('csym', 'tosymbol', 1, 1, 800, 480, 70)
obj('format', 'sprintf %s %s', 2, 1, 600, 490, 100)
obj('prepend', 'prepend set', 1, 1, 600, 520, 80)
wire('showseq', 3, 'unknown', 0)
wire('unknown', 0, 'format', 1)
wire('showseq', 2, 'iroot2', 0)
wire('showseq', 1, 'imask', 0)
wire('imask', 0, 'coll', 0)
wire('coll', 0, 'croute', 0)
wire('croute', 0, 'csym', 0)
wire('croute', 1, 'csym', 0)
wire('csym', 0, 'format', 1)
wire('showseq', 0, 'iroot2', 0)
wire('iroot2', 0, 'names', 0)
wire('names', 0, 'format', 0)
wire('format', 0, 'prepend', 0)

# the face
boxes.append({'box': {'id': 'bg', 'maxclass': 'panel', 'numinlets': 1, 'numoutlets': 0, 'background': 1,
                      'bgcolor': BG, 'border': 0, 'patching_rect': [20, 600, 190, 169],
                      'presentation': 1, 'presentation_rect': [0, 0, WIDTH, 169]}})
boxes.append({'box': {'id': 'logo', 'maxclass': 'fpic', 'numinlets': 1, 'numoutlets': 1, 'outlettype': ['jit_matrix'],
                      'pic': 'reanima_link_logo.png', 'ignoreclick': 1,
                      'patching_rect': [20, 780, 166, 38], 'presentation': 1, 'presentation_rect': [(WIDTH - 166) // 2, 40, 166, 38]}})
# the text box: one object with its own background and edge (a panel behind a comment hid the text)
boxes.append({'box': {'id': 'key', 'maxclass': 'textedit', 'numinlets': 1, 'numoutlets': 4, 'outlettype': ['', 'int', '', ''],
                      'text': 'Esperando a Live', 'readonly': 1, 'ignoreclick': 1, 'lines': 1, 'wordwrap': 0,
                      'bgcolor': WELL, 'bordercolor': EDGE, 'border': 1.0, 'rounded': 6.0, 'textcolor': TEXT,
                      'fontsize': 13.0, 'fontface': 1, 'textjustification': 1,
                      'patching_rect': [220, 780, 226, 30], 'presentation': 1, 'presentation_rect': [12, 94, WIDTH - 24, 30]}})
wire('prepend', 0, 'key', 0)
wire('offmsg', 0, 'key', 0)

pics = ['reanima_link_logo.png', 'reanima_link_logo@2x.png']
patcher = {'patcher': {
    'fileversion': 1,
    'appversion': {'major': 9, 'minor': 1, 'revision': 5, 'architecture': 'x64', 'modernui': 1},
    'classnamespace': 'box',
    'rect': [100.0, 100.0, 1000.0, 900.0],
    'openinpresentation': 1,
    'default_fontsize': 12.0,
    'devicewidth': float(WIDTH),
    'description': "REANIMA Link: lleva la escala de Live (Escala del transporte) a Reanima, en la misma pista, "
                   "delante de Reanima. En Reanima, enciende SYNC DAW (pestaña CHD · ARP · SEQ).",
    'boxes': boxes,
    'lines': lines,
    'dependency_cache': [{'name': p, 'type': 'PNG ', 'implicit': 1} for p in pics],
    'autosave': 0,
}}


def hfs_now():
    return int(time.time()) + 2082844800


def field(tag, data):
    return tag + struct.pack('>I', 8 + len(data)) + data


def dire(kind, name, size, offset, flag):
    fname = name.encode('utf-8')
    fname += b'\0' * (4 - len(fname) % 4)       # zero-padded to 4, at least one zero
    body = (field(b'type', kind) + field(b'fnam', fname) + field(b'sz32', struct.pack('>I', size))
            + field(b'of32', struct.pack('>I', offset)) + field(b'vers', struct.pack('>I', 0))
            + field(b'flag', struct.pack('>I', flag)) + field(b'mdat', struct.pack('>I', hfs_now())))
    return b'dire' + struct.pack('>I', 8 + len(body)) + body


def build(out):
    files = [(b'JSON', NAME, (json.dumps(patcher, indent=1, ensure_ascii=False) + '\n').encode('utf-8') + b'\0', 0x11)]
    for p in pics:
        files.append((b'PNG ', p, (HERE / p).read_bytes(), 0))
    body, entries, offset = b'', b'', 16
    for kind, name, data, flag in files:
        entries += dire(kind, name, len(data), offset, flag)
        body += data
        offset += len(data)
    footer = b'dlst' + struct.pack('>I', 8 + len(entries)) + entries
    ptch = b'mx@c' + struct.pack('>I', 16) + struct.pack('>Q', 16 + len(body)) + body + footer
    amxd = (b'ampf' + struct.pack('<I', 4) + b'mmmm' + b'meta' + struct.pack('<I', 4) + b'\0\0\0\0'
            + b'ptch' + struct.pack('<I', len(ptch)) + ptch)
    out.write_bytes(amxd)
    return out


if __name__ == '__main__':
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / NAME
    print(build(out), out.stat().st_size, 'bytes')
