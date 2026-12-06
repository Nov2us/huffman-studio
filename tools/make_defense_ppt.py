# -*- coding: utf-8 -*-
"""Build the course-design defense deck on the given template.

Design language: 13.333 x 7.5 in, cream #FDF6E2 / deep red #8E0121 / tan #D1B48C,
SimHei headings, small gold rule, kicker chip, tan cards, thin footer.
Typography: Latin -> Times New Roman, code-like tokens -> Consolas,
CJK body -> SimSun, headings -> SimHei, small annotations -> STZhongsong.
Font sizes are deliberately huge: the deck must read from the back row.
"""
import os
import re as _re

from pptx import Presentation
from pptx.dml.color import RGBColor
from pptx.enum.shapes import MSO_SHAPE
from pptx.enum.text import MSO_ANCHOR, PP_ALIGN
from pptx.util import Inches, Pt

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TPL = r'E:\Users\lyh35\Desktop\huffman-course-project\我和新时代的故事_最终版.pptx'
OUT = os.path.join(ROOT, '软件课程设计答辩_哈夫曼压缩工具.pptx')
SHOT = os.path.join(ROOT, 'docs', 'screenshots')

CREAM = RGBColor(0xFD, 0xF6, 0xE2)
DEEP = RGBColor(0x8E, 0x01, 0x21)
GOLD = RGBColor(0xD1, 0xB4, 0x8C)
INK = RGBColor(0x3B, 0x2A, 0x2A)
MUTED = RGBColor(0x6F, 0x50, 0x50)
TAN_INK = RGBColor(0x5A, 0x2E, 0x22)
WHITE = RGBColor(0xFF, 0xFF, 0xFF)

LATIN = 'Times New Roman'
HEI = 'SimHei'
SONG = 'SimSun'
NOTE = 'STZhongsong'
MONO = 'code'

CODE_TOKENS = [
    'samples/chinese.txt', 'app_internal.h', 'huffman.c', 'huffman.h', 'file_io.c',
    'file_io.h', 'app_ui.c', 'app.h', 'ui.h', 'app.c', 'ui.c', 'main.c',
    'HUF_MAX_CODE_LEN', 'MoveFileEx', '1ULL<<len', 'used==0', 'used==1',
    'freq[256]', 'CRC32', '0x41', 'HUF1', '#B55239', '#C77C3A', '#E0A458',
    '#F8F4EE', '#2B2622', '.huf', 'malloc', 'free', 'flush', 'err', 'PNG',
    'assign_canonical_codes', 'huf_build', 'bw_put', 'huf_compress', 'huf_crc32',
    'file_write_atomic', 'BitWriter', 'uint64_t', 'uint8_t', 'windows.h',
]

TOTAL = 14


def set_font(run, name, size, color, bold=False):
    if name == MONO:
        latin = ea = 'Consolas'
    elif name == NOTE:
        latin, ea = LATIN, NOTE
    else:
        latin, ea = LATIN, name
    run.font.name = latin
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.color.rgb = color
    rpr = run._r.get_or_add_rPr()
    for tag, face in (('ea', ea), ('cs', ea)):
        el = rpr.find('{http://schemas.openxmlformats.org/drawingml/2006/main}' + tag)
        if el is None:
            el = rpr.makeelement(
                '{http://schemas.openxmlformats.org/drawingml/2006/main}' + tag, {})
            rpr.append(el)
        el.set('typeface', face)


_TOKEN_RE = _re.compile('|'.join(_re.escape(t) for t in
                                 sorted(CODE_TOKENS, key=len, reverse=True)))


def segments(text):
    for i, part in enumerate(text.split('`')):
        if not part:
            continue
        if i % 2 == 1:
            yield part, True
            continue
        pos = 0
        for m in _TOKEN_RE.finditer(part):
            if m.start() > pos:
                yield part[pos:m.start()], False
            yield m.group(0), True
            pos = m.end()
        if pos < len(part):
            yield part[pos:], False


def add_text(p, text, size, font, color, bold=False):
    for chunk, is_code in segments(text):
        run = p.add_run()
        run.text = chunk
        set_font(run, MONO if is_code else font, size, color, bold)


def rect(slide, x, y, w, h, color, radius=None, line=None, line_w=1.0):
    shape = slide.shapes.add_shape(
        MSO_SHAPE.ROUNDED_RECTANGLE if radius is not None else MSO_SHAPE.RECTANGLE,
        Inches(x), Inches(y), Inches(w), Inches(h))
    if radius is not None:
        shape.adjustments[0] = radius
    if color is None:
        shape.fill.background()
    else:
        shape.fill.solid()
        shape.fill.fore_color.rgb = color
    if line is None:
        shape.line.fill.background()
    else:
        shape.line.color.rgb = line
        shape.line.width = Pt(line_w)
    shape.shadow.inherit = False
    shape.text_frame.word_wrap = True
    return shape


def textbox(slide, x, y, w, h, anchor=MSO_ANCHOR.TOP):
    box = slide.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf = box.text_frame
    tf.word_wrap = True
    tf.vertical_anchor = anchor
    tf.margin_left = 0
    tf.margin_right = 0
    tf.margin_top = 0
    tf.margin_bottom = 0
    return tf


def para(tf, text, size, font=SONG, color=INK, bold=False, align=PP_ALIGN.LEFT,
         line=1.35, before=0, after=0, first=False):
    p = tf.paragraphs[0] if first else tf.add_paragraph()
    p.alignment = align
    p.line_spacing = line
    p.space_before = Pt(before)
    p.space_after = Pt(after)
    if isinstance(text, str):
        text = [(text, {})]
    for chunk, style in text:
        add_text(p, chunk, style.get('size', size), style.get('font', font),
                 style.get('color', color), style.get('bold', bold))
    return p


def bullets(tf, items, size=19, gap=18):
    for i, (head, body) in enumerate(items):
        p = tf.paragraphs[0] if i == 0 else tf.add_paragraph()
        p.line_spacing = 1.3
        p.space_after = Pt(gap)
        lead = p.add_run()
        lead.text = '◆  '
        set_font(lead, HEI, size - 6, GOLD, True)
        add_text(p, head + '　', size, HEI, DEEP, True)
        add_text(p, body, size - 1, SONG, INK)


def kicker(slide, text):
    box = rect(slide, 10.0, 0.4, 2.55, 0.44, DEEP, radius=0.12)
    tf = box.text_frame
    tf.vertical_anchor = MSO_ANCHOR.MIDDLE
    p = tf.paragraphs[0]
    p.alignment = PP_ALIGN.CENTER
    run = p.add_run()
    run.text = text
    set_font(run, HEI, 13, CREAM, True)


def head(slide, title, sub, index, label):
    tf = textbox(slide, 0.58, 0.22, 9.2, 0.8)
    para(tf, title, 38, HEI, DEEP, bold=True, first=True, line=1.0)
    rect(slide, 0.6, 1.0, 0.9, 0.06, GOLD)
    stf = textbox(slide, 0.6, 1.1, 12.2, 0.42)
    para(stf, sub, 18, SONG, MUTED, first=True, line=1.0)
    ltf = textbox(slide, 0.6, 7.1, 7.4, 0.26)
    para(ltf, 'Huffman Studio  /  ' + label, 11, NOTE, MUTED, first=True, line=1.0)
    ptf = textbox(slide, 11.6, 7.08, 1.1, 0.26)
    para(ptf, '%02d / %d' % (index, TOTAL), 11, NOTE, MUTED,
         align=PP_ALIGN.RIGHT, first=True, line=1.0)


def picture(slide, name, x, y, w):
    return slide.shapes.add_picture(os.path.join(SHOT, name), Inches(x), Inches(y),
                                    width=Inches(w))


def picture_h(slide, name, x, y, h):
    return slide.shapes.add_picture(os.path.join(SHOT, name), Inches(x), Inches(y),
                                    height=Inches(h))


def code_block(slide, x, y, w, h, lines, caption, size=14.5):
    rect(slide, x, y, w, h, DEEP, radius=0.03)
    ctf = textbox(slide, x + 0.24, y + 0.12, w - 0.4, 0.3)
    para(ctf, caption, 13, NOTE, GOLD, first=True, line=1.0)
    tf = textbox(slide, x + 0.24, y + 0.5, w - 0.45, h - 0.6)
    for i, line in enumerate(lines):
        p = tf.paragraphs[0] if i == 0 else tf.add_paragraph()
        p.line_spacing = 1.12
        if line.strip().startswith('//'):
            add_text(p, '//', size, MONO, GOLD)
            add_text(p, line.strip()[2:], size, NOTE, GOLD)
        else:
            run = p.add_run()
            run.text = line
            set_font(run, MONO, size, CREAM)


def build():
    prs = Presentation(TPL)
    ids = prs.slides._sldIdLst
    for sld in list(ids):
        prs.part.drop_rel(sld.rId)
        ids.remove(sld)
    blank = None
    for layout in prs.slide_layouts:
        if len(layout.placeholders) == 0:
            blank = layout
            break

    def new(dark=False):
        s = prs.slides.add_slide(blank)
        s.background.fill.solid()
        s.background.fill.fore_color.rgb = DEEP if dark else CREAM
        return s

    # ------------------------------------------------------------------ cover
    s = new()
    rect(s, 7.3, 0, 6.033, 7.5, GOLD)
    rect(s, 7.3, 0, 0.08, 7.5, DEEP)
    picture(s, '02-overview.png', 7.6, 1.05, 5.45)
    para(textbox(s, 7.62, 4.62, 5.4, 0.36),
         '程序实拍：35 KB 中文文本，压缩率 27.4%', 14, NOTE, TAN_INK,
         first=True, line=1.0)
    kpis = [('27.4%', '空间节省'), ('5.77 bit', '平均码长'), ('99.4%', '编码效率')]
    kx = 7.62
    for value, label in kpis:
        ktf = textbox(s, kx, 5.2, 1.85, 0.95)
        para(ktf, value, 30, SONG, DEEP, bold=True, first=True, line=1.0)
        para(ktf, label, 14, NOTE, TAN_INK, line=1.1)
        kx += 1.85

    c = rect(s, 0.7, 0.55, 3.5, 0.46, DEEP, radius=0.16)
    ct = c.text_frame
    ct.vertical_anchor = MSO_ANCHOR.MIDDLE
    cp = ct.paragraphs[0]
    cp.alignment = PP_ALIGN.CENTER
    r = cp.add_run()
    r.text = '软件课程设计 · 答辩'
    set_font(r, HEI, 14, CREAM, True)

    para(textbox(s, 0.72, 1.18, 6.4, 0.45),
         '华中科技大学　光学与电子信息学院', 17, HEI, DEEP, first=True, line=1.0)
    para(textbox(s, 0.66, 1.72, 6.6, 1.0),
         'Huffman 编码', 56, HEI, DEEP, bold=True, first=True, line=1.0)
    para(textbox(s, 0.66, 2.62, 6.6, 1.0),
         '压缩工具', 56, HEI, DEEP, bold=True, first=True, line=1.0)
    para(textbox(s, 0.7, 3.62, 6.4, 0.55),
         '从一棵最优二叉树，到一个能用的桌面程序', 24, HEI,
         RGBColor(0x5A, 0x38, 0x38), first=True, line=1.0)
    rect(s, 0.72, 4.28, 1.9, 0.06, DEEP)
    tf = textbox(s, 0.7, 4.5, 6.4, 1.0)
    para(tf, '最小堆建树　·　规范前缀码　·　位流打包', 18, SONG, MUTED,
         first=True, line=1.5)
    para(tf, 'C11 / Win32 / GDI+　·　单文件 256 MB', 18, SONG, MUTED, line=1.5)
    tf = textbox(s, 0.7, 5.85, 6.4, 1.2)
    para(tf, [('汇报人　', {'color': MUTED, 'size': 16}),
              ('龙远航　光电 2607 班　U202614178', {'color': INK, 'size': 17})],
         17, SONG, INK, first=True, line=1.5)
    para(tf, [('指导教师　', {'color': MUTED, 'size': 16}),
              ('（待填）　　2026 年 12 月', {'color': INK, 'size': 17})],
         17, SONG, INK, line=1.5)

    # -------------------------------------------------------------------- toc
    s = new(dark=True)
    para(textbox(s, 0.75, 0.6, 11.6, 0.9), '汇报内容', 46, HEI, CREAM, bold=True,
         first=True, line=1.0)
    para(textbox(s, 0.77, 1.5, 11.6, 0.5), '原理、分工、框架、实现与实测数据', 20,
         SONG, GOLD, first=True, line=1.0)

    items = [('01', '原理', '一棵树如何\n保证无损还原'),
             ('02', '分工', '三个人分别\n承担什么'),
             ('03', '框架', '分层结构\n7 729 行 C 代码'),
             ('04', '实现', '建树、打包\n与校验'),
             ('05', '界面与数据', '看见算法\n验证结果')]
    x = 0.75
    for num, name, desc in items:
        rect(s, x, 2.3, 2.3, 2.95, None, radius=0.05, line=GOLD, line_w=1.1)
        para(textbox(s, x + 0.24, 2.44, 2.0, 0.8), num, 44, HEI, GOLD, bold=True,
             first=True, line=1.0)
        para(textbox(s, x + 0.24, 3.2, 2.0, 0.5), name, 26, HEI, CREAM, bold=True,
             first=True, line=1.0)
        para(textbox(s, x + 0.24, 3.78, 2.0, 1.2), desc, 16, SONG, GOLD, first=True,
             line=1.35)
        x += 2.44

    tf = textbox(s, 0.77, 5.6, 11.6, 1.2)
    para(tf, '核心结论：35 KB 中文文本压缩至 25.7 KB，解码逐字节一致。', 19, SONG,
         CREAM, first=True, line=1.4)
    para(tf, '以下为本项目最终交付形态。', 19, SONG, GOLD, line=1.4)

    # -------------------------------------------------------------- principle
    s = new()
    head(s, 'Huffman 编码的基本原理', '最优二叉树、前缀码与可自描述的归档', 3, '01 原理')
    kicker(s, 'HOW IT WORKS')

    nodes = [(3.55, 1.95, 0.8, '100'), (2.2, 2.95, 0.74, '45'),
             (4.9, 2.95, 0.74, '55'), (1.45, 3.95, 0.68, '20'),
             (2.95, 3.95, 0.68, '25'), (4.15, 3.95, 0.68, '30'),
             (5.65, 3.95, 0.68, '25')]
    edges = [((3.55, 1.95), (2.2, 2.95)), ((3.55, 1.95), (4.9, 2.95)),
             ((2.2, 2.95), (1.45, 3.95)), ((2.2, 2.95), (2.95, 3.95)),
             ((4.9, 2.95), (4.15, 3.95)), ((4.9, 2.95), (5.65, 3.95))]
    for (x1, y1), (x2, y2) in edges:
        conn = s.shapes.add_connector(1, Inches(x1), Inches(y1), Inches(x2), Inches(y2))
        conn.line.color.rgb = GOLD
        conn.line.width = Pt(1.6)
    for cx, cy, d, label in nodes:
        shape = rect(s, cx - d / 2, cy - d / 2, d, d, CREAM, radius=0.5,
                     line=DEEP, line_w=1.5)
        t = shape.text_frame
        t.word_wrap = False
        t.margin_left = 0
        t.margin_right = 0
        t.vertical_anchor = MSO_ANCHOR.MIDDLE
        p = t.paragraphs[0]
        p.alignment = PP_ALIGN.CENTER
        run = p.add_run()
        run.text = label
        set_font(run, MONO, 15, DEEP, True)
    for (name, freq, code), lx in zip(
            [('A', '20', '00'), ('B', '25', '01'), ('C', '30', '10'), ('D', '25', '11')],
            [1.45, 2.95, 4.15, 5.65]):
        t = textbox(s, lx - 0.65, 4.4, 1.3, 0.7)
        para(t, name + ' · ' + freq, 15, HEI, DEEP, align=PP_ALIGN.CENTER,
             first=True, line=1.0)
        para(t, code, 15, MONO, MUTED, align=PP_ALIGN.CENTER, line=1.0)
    para(textbox(s, 0.75, 5.2, 6.0, 0.4), '4 个符号各 2 bit，固定长度要 8 bit', 14,
         NOTE, MUTED, first=True, line=1.0)

    tf = textbox(s, 6.25, 1.75, 6.4, 3.8)
    bullets(tf, [
        ('按频率建树', '统计 256 种字节，每次合并最小的两棵'),
        ('前缀码', '任何编码都不是别的前缀，解码不用分隔符'),
        ('规范码', '只传 2k 字节码长表，解码端重建同一棵树'),
        ('逼近下界', '平均码长最多比熵多 1 bit，实测 5.77/5.73'),
    ], size=19, gap=16)

    rect(s, 0.6, 5.95, 12.05, 0.95, GOLD, radius=0.04)
    para(textbox(s, 0.6, 6.1, 12.05, 0.7),
         [('5.73 bit', {'font': SONG, 'size': 24, 'color': DEEP, 'bold': True}),
          ('　熵　　', {'size': 16}),
          ('5.77 bit', {'font': SONG, 'size': 24, 'color': DEEP, 'bold': True}),
          ('　平均码长　　', {'size': 16}),
          ('99.4%', {'font': SONG, 'size': 24, 'color': DEEP, 'bold': True}),
          ('　编码效率', {'size': 16})], 16, SONG, INK, first=True, line=1.0,
         align=PP_ALIGN.CENTER)

    # ------------------------------------------------------------------- flow
    s = new()
    head(s, '压缩流程与归档格式', '六个步骤，各自对应核心层的一个函数', 4, '01 原理')
    kicker(s, 'PIPELINE')

    steps = [('①', '统计频率', '读入字节，得到 freq[256]'),
             ('②', '建叶子入堆', '每个出现过的字节入堆'),
             ('③', '合并到根', '最小两棵合并，共 255 次'),
             ('④', 'DFS 得码长', '遍历一次，记下叶子深度'),
             ('⑤', '生成规范码', '码长优先、同长按字节值'),
             ('⑥', '打包写盘', '位流 + 头部 + CRC32')]
    y = 1.62
    for i, (num, name, desc) in enumerate(steps):
        badge = rect(s, 0.75, y, 0.58, 0.58, DEEP, radius=0.5)
        bt = badge.text_frame
        bt.vertical_anchor = MSO_ANCHOR.MIDDLE
        bp = bt.paragraphs[0]
        bp.alignment = PP_ALIGN.CENTER
        run = bp.add_run()
        run.text = num
        set_font(run, SONG, 17, CREAM, True)
        if i < len(steps) - 1:
            rect(s, 1.03, y + 0.62, 0.02, 0.2, GOLD)
        ttf = textbox(s, 1.5, y - 0.02, 4.9, 0.8)
        para(ttf, name, 20, HEI, DEEP, bold=True, first=True, line=1.0)
        para(ttf, desc, 15, SONG, MUTED, line=1.15)
        y += 0.8

    rect(s, 6.55, 1.6, 6.1, 5.05, GOLD, radius=0.03)
    tf = textbox(s, 6.85, 1.76, 5.6, 0.9)
    para(tf, '.huf 归档格式', 24, HEI, DEEP, bold=True, first=True, line=1.0)
    para(tf, '解码只凭这一个文件', 15, SONG, MUTED, line=1.2)
    rows = [('0 - 3', 'magic "HUF1"'), ('4 - 5', '版本号'),
            ('6 - 13', '原始长度（64 位）'), ('14 - 17', 'CRC32'),
            ('18 - 19', '符号数'), ('20 起', '每符号 2 字节码长'),
            ('之后', '位流（MSB 优先）')]
    yy = 2.85
    for off, what in rows:
        para(textbox(s, 6.85, yy, 1.9, 0.36), off, 15, MONO, MUTED, first=True,
             line=1.0)
        para(textbox(s, 8.75, yy, 3.7, 0.36), what, 16, SONG, INK, first=True,
             line=1.0)
        yy += 0.46
    para(textbox(s, 6.85, 6.15, 5.6, 0.4), '20 字节头 + 码长表 + 位流', 14, NOTE,
         MUTED, first=True, line=1.0)

    # ------------------------------------------------------------------- team
    s = new()
    head(s, '项目分工与各自职责', '按核心算法、文件层、界面三个方向划分', 5, '02 分工')
    kicker(s, 'TEAM OF THREE')

    people = [('龙远航', '组长 · 贡献 40%', '总体设计与核心算法',
               ['huffman.c：建树、位流', '归档格式定义', '边界与错误处理'],
               '交付：huffman.c / huffman.h'),
              ('王子垚', '成员 · 贡献 30%', '文件层与测试',
               ['file_io.c：原子替换', '单元测试与模糊测试', '故障注入验证'],
               '交付：file_io.c、11 个用例'),
              ('刘国浩', '成员 · 贡献 30%', '界面与文档',
               ['Win32 + GDI+ 界面', '树视图与码表', '文档与配图'],
               '交付：app_ui.c / ui.c、文档')]
    x = 0.6
    for name, role, job, points, deliver in people:
        rect(s, x, 1.6, 3.95, 4.75, GOLD, radius=0.03)
        para(textbox(s, x + 0.3, 1.78, 3.3, 0.7), name, 32, HEI, DEEP, bold=True,
             first=True, line=1.0)
        para(textbox(s, x + 0.3, 2.5, 3.3, 0.4), role, 15, NOTE, MUTED, first=True,
             line=1.0)
        para(textbox(s, x + 0.3, 3.0, 3.35, 0.5), job, 20, HEI, DEEP, bold=True,
             first=True, line=1.0)
        ptf = textbox(s, x + 0.3, 3.62, 3.4, 1.6)
        for i, pt in enumerate(points):
            para(ptf, '· ' + pt, 15, SONG, INK, first=(i == 0), line=1.35, after=8)
        para(textbox(s, x + 0.3, 5.5, 3.4, 0.55), deliver, 14, NOTE, TAN_INK,
             first=True, line=1.25)
        x += 4.05

    para(textbox(s, 0.62, 6.5, 12.0, 0.45),
         '共同约定：谁 malloc 谁 free；0 / -1 + err 缓冲区。', 15, SONG, MUTED,
         first=True, line=1.0)

    # -------------------------------------------------------------- framework
    s = new()
    head(s, '代码框架与模块划分', '核心层不依赖 windows.h，可脱离界面测试', 6, '03 框架')
    kicker(s, 'ARCHITECTURE')

    layers = [('外壳', 'main.c / app.h', '窗口、消息循环、DPI'),
              ('应用层', 'app.c / app_internal.h', '状态机、后台任务、拖放'),
              ('界面层', 'app_ui.c / ui.c', 'GDI+ 双缓冲、命中测试'),
              ('文件层', 'file_io.c', '临时文件 + 原子替换'),
              ('核心层', 'huffman.c', '建树、规范码、位流、CRC32')]
    y = 1.6
    for i, (name, files, duty) in enumerate(layers):
        dark = i >= 3
        rect(s, 0.58, y, 7.3, 0.9, DEEP if dark else GOLD, radius=0.04)
        para(textbox(s, 0.84, y + 0.1, 1.7, 0.4), name, 18, HEI,
             CREAM if dark else DEEP, bold=True, first=True, line=1.0)
        para(textbox(s, 0.84, y + 0.5, 2.6, 0.34), files, 13, MONO,
             CREAM if dark else TAN_INK, first=True, line=1.0)
        para(textbox(s, 3.45, y + 0.1, 4.2, 0.72, anchor=MSO_ANCHOR.MIDDLE), duty,
             16, SONG, CREAM if dark else INK, first=True, line=1.15)
        if i < len(layers) - 1:
            ar = s.shapes.add_shape(MSO_SHAPE.DOWN_ARROW, Inches(4.1), Inches(y + 0.91),
                                    Inches(0.26), Inches(0.18))
            ar.fill.solid()
            ar.fill.fore_color.rgb = DEEP
            ar.line.fill.background()
        y += 1.05

    rect(s, 8.15, 1.6, 4.4, 2.15, DEEP, radius=0.03)
    tf = textbox(s, 8.4, 1.74, 3.9, 1.9)
    para(tf, '7 729', 48, SONG, CREAM, bold=True, first=True, line=1.0)
    para(tf, '行 C 源码 / 193 个函数', 16, SONG, GOLD, line=1.3)
    para(tf, '0 个第三方依赖', 16, SONG, GOLD, line=1.3)

    tf = textbox(s, 8.15, 4.05, 4.4, 2.7)
    para(tf, '几个坚持', 20, HEI, DEEP, bold=True, first=True, line=1.0, after=8)
    for line in ['核心层不认识文件与界面', '依赖方向单一', '失败一律 0 / -1 + err',
                 '无窗口也能完整测试']:
        para(tf, '· ' + line, 16, SONG, INK, line=1.3, after=8)

    # ---------------------------------------------------------- implement one
    s = new()
    head(s, '核心实现：建树与规范码', '最小堆保证最优，规范码保证可重建', 7, '04 实现')
    kicker(s, 'CORE ALGORITHM')

    code_block(s, 0.58, 1.6, 6.85, 3.3, [
        '// 合并权重最小的两棵',
        'for (i = 256; i < tree->node_count; i++) {',
        '    Node a = heap_pop(&h), b = heap_pop(&h);',
        '    Node *p = &tree->nodes[i];',
        '    p->left = a;  p->right = b;',
        '    p->weight = a->weight + b->weight;',
        '    p->order = 256 + i;   /* 稳定顺序 */',
        '    a->bit = 0;  b->bit = 1;',
        '    heap_push(&h, p);',
        '}',
    ], 'src/huffman.c  ·  huf_build')

    code_block(s, 0.58, 5.05, 6.85, 1.75, [
        '// 码长优先，同长按字节值',
        'for (len = 1; len <= HUF_MAX_CODE_LEN; len++) {',
        '    code = (code + count[len - 1]) << 1;',
        '    for (sym = 0; sym < 256; sym++)',
        '        if (lengths[sym] == len) codes[sym] = code++;',
        '}',
    ], 'src/huffman.c  ·  assign_canonical_codes', size=13)

    tf = textbox(s, 7.7, 1.6, 5.1, 5.2)
    para(tf, '为什么这样写', 22, HEI, DEEP, bold=True, first=True, line=1.0,
         after=10)
    for head_txt, body_txt in [
            ('① 堆里放的是下标', '节点池一次分配，合并不搬数据'),
            ('② order 打破平局', '权重相同按插入顺序，结果可复现'),
            ('③ 码长表代替整棵树', '256 个符号压到 512 字节'),
            ('④ 两个退化分支', 'used==0 空归档；used==1 码长 1')]:
        para(tf, head_txt, 16, HEI, DEEP, line=1.2, after=3)
        para(tf, body_txt, 15, SONG, INK, line=1.25, after=10)

    # ---------------------------------------------------------- implement two
    s = new()
    head(s, '核心实现：位流、校验与安全写盘', '压缩率、数据完整性与写盘安全', 8, '04 实现')
    kicker(s, 'BITSTREAM & SAFETY')

    code_block(s, 0.58, 1.6, 6.85, 2.75, [
        'static void bw_put(BitWriter *w, uint64_t code, int bits) {',
        '    w->acc = (w->acc << bits) | code;',
        '    w->count += bits;',
        '    while (w->count >= 8) {',
        '        w->count -= 8;',
        '        w->out[w->size++] = (uint8_t)(w->acc >> w->count);',
        '    }',
        '}',
    ], 'src/huffman.c  ·  64 位累加器', size=13)

    tf = textbox(s, 7.7, 1.6, 5.1, 2.4)
    para(tf, '位流为什么用累加器', 20, HEI, DEEP, bold=True, first=True, line=1.0,
         after=8)
    para(tf, '每个编码单独对齐到字节，压缩率立刻崩。64 位累加器把跨字节的位拼起来。',
         15, SONG, INK, line=1.3)

    code_block(s, 0.58, 4.55, 6.85, 1.75, [
        'huf_compress(...)            -> 20B 头 + 码长表 + 位流',
        'crc = huf_crc32(original)    -> 头部第 14-17 字节',
        'file_write_atomic(path, ...) -> tmp + MoveFileEx',
    ], '三层配合：核心算、文件层落盘', size=13)

    tf = textbox(s, 7.7, 4.45, 5.1, 2.4)
    para(tf, '两道保险', 20, HEI, DEEP, bold=True, first=True, line=1.0, after=8)
    para(tf, '· 解码后重算 CRC32，不一致就报错并丢弃结果。', 15, SONG, INK,
         line=1.3, after=8)
    para(tf, '· 先写临时文件，再用 MoveFileEx 原子替换。', 15, SONG, INK,
         line=1.3)

    # --------------------------------------------------------------------- ui
    s = new()
    head(s, '程序界面与交互设计', '打开文件即可查看码表、树形与压缩数据', 9, '05 界面')
    kicker(s, 'THE PRODUCT')

    rect(s, 0.58, 1.55, 8.3, 5.3, GOLD, radius=0.02)
    picture(s, '02-overview.png', 0.72, 1.67, 7.45)
    para(textbox(s, 0.74, 6.58, 8.0, 0.32),
         '工作台 → 压缩概览：压缩率、熵、平均码长、高频字节', 14, NOTE, DEEP,
         first=True, line=1.0)

    tf = textbox(s, 9.15, 1.6, 3.6, 5.2)
    para(tf, '三个设计目标', 22, HEI, DEEP, bold=True, first=True, line=1.0,
         after=10)
    for head_txt, body_txt in [
            ('① 一屏回答压了多少', '压缩率与 bit 对比并列'),
            ('② 树可以交互', '悬停看编码，滚轮缩放'),
            ('③ 码表能抄走', '排序后可复制进报告')]:
        para(tf, head_txt, 18, HEI, DEEP, line=1.2, after=3)
        para(tf, body_txt, 15, SONG, INK, line=1.25, after=14)

    # ---------------------------------------------------------------- ai help
    s = new()
    head(s, '界面设计中的 AI 辅助', 'AI 出初稿，人工完成取舍', 10, '05 界面')
    kicker(s, 'AI-ASSISTED')

    rect(s, 0.58, 1.55, 6.2, 5.3, GOLD, radius=0.03)
    tf = textbox(s, 0.86, 1.72, 5.7, 5.0)
    para(tf, 'AI 做了什么', 20, HEI, DEEP, bold=True, first=True, line=1.0, after=8)
    para(tf, '· 参考 Claude 的暖中性 token，给出整套色板', 15, SONG, INK, line=1.3,
         after=7)
    para(tf, '· 生成卡片、胶囊、进度条的尺寸与间距', 15, SONG, INK, line=1.3,
         after=7)
    para(tf, '· 把 1 500 多处硬编码颜色收成主题常量', 15, SONG, INK, line=1.3,
         after=12)
    para(tf, '我改了什么', 20, HEI, DEEP, bold=True, line=1.0, after=8)
    para(tf, '· 深红黑太重，改为浅底 + 单一强调色', 15, SONG, INK, line=1.3,
         after=7)
    para(tf, '· 字号整体上调，保证投影可读', 15, SONG, INK, line=1.3, after=7)
    para(tf, '· 删掉装饰渐变，保留信息本身', 15, SONG, INK, line=1.3, after=12)
    para(tf, '结果：一套色板覆盖 30 余个界面区块。', 15, SONG, INK, line=1.3)

    swatches = [('#B55239', '主色'), ('#C77C3A', '辅助'), ('#E0A458', '强调'),
                ('#F8F4EE', '底色'), ('#2B2622', '正文')]
    x = 7.0
    for hexval, label in swatches:
        rect(s, x, 1.56, 1.06, 1.06, RGBColor.from_string(hexval[1:]), radius=0.06,
             line=GOLD, line_w=0.6)
        t = textbox(s, x, 2.68, 1.15, 0.6)
        para(t, hexval, 11, MONO, MUTED, first=True, line=1.0)
        para(t, label, 11, NOTE, MUTED, line=1.0)
        x += 1.16

    rect(s, 7.0, 3.4, 5.6, 1.95, GOLD, radius=0.02)
    picture_h(s, '03-tree.png', 7.14, 3.52, 1.7)
    picture_h(s, '06-about.png', 9.75, 3.52, 1.7)
    para(textbox(s, 7.0, 5.44, 5.6, 0.4),
         '同一套 token 落到树的画布与关于页。', 13, NOTE, MUTED, first=True, line=1.0)
    para(textbox(s, 7.0, 5.9, 5.6, 0.9),
         '结论：AI 压缩了配色与排版初稿，取舍仍由人判断。', 15, SONG, INK,
         first=True, line=1.3)

    # ------------------------------------------------------------------- data
    s = new()
    head(s, '压缩效果实测数据', '五个样本的实际压缩率', 11, '05 界面')
    kicker(s, 'BENCHMARK')

    rect(s, 0.58, 1.55, 7.75, 4.45, WHITE, radius=0.02, line=GOLD, line_w=1.0)
    picture(s, '09-benchmark.png', 0.75, 1.7, 7.4)
    para(textbox(s, 0.75, 5.3, 7.45, 0.55),
         '中文 27.4　英文 46.2　重复 41.2　源码 36.4　随机 -1.6 (%)', 13, NOTE,
         MUTED, first=True, line=1.0)

    tf = textbox(s, 8.55, 1.6, 4.15, 4.2)
    for head_txt, body_txt in [
            ('中文低于英文', 'UTF-8 中文 3 字节一字，熵更高'),
            ('随机数据变大', '头部与码长表摊不薄，-1.6%'),
            ('速度', '35 KB 压缩解码都在 0.1 s 内')]:
        para(tf, head_txt, 19, HEI, DEEP, bold=True, first=(head_txt == '中文低于英文'),
             line=1.05, after=5)
        para(tf, body_txt, 15, SONG, INK, line=1.3, after=16)

    rect(s, 8.55, 5.95, 4.1, 1.1, DEEP, radius=0.03)
    tf = textbox(s, 8.8, 6.05, 3.7, 0.9)
    para(tf, '平均码长 5.77 bit', 19, HEI, CREAM, bold=True, first=True, line=1.0)
    para(tf, '比固定 8 bit 少 2.23 bit', 14, SONG, GOLD, line=1.2)

    # ------------------------------------------------------------------ tests
    s = new()
    head(s, '测试设计与边界验证', '11 个固定用例与随机模糊测试', 12, '04 实现')
    kicker(s, 'TESTING')

    cases = [('空文件', '只有 20 字节头，解压 0 字节'),
             ('单字节', '唯一符号码长按 1 处理'),
             ('256 种符号', '码长 ≤ 63，往返一致'),
             ('损坏与截断', '返回错误，不越界、不分配大内存'),
             ('写盘失败', '旧文件完好，无临时文件'),
             ('超大文件', '32 MB 秒级完成')]
    y = 1.6
    for name, desc in cases:
        rect(s, 0.58, y, 8.0, 0.82, GOLD, radius=0.03)
        para(textbox(s, 0.84, y + 0.12, 2.5, 0.4), name, 17, HEI, DEEP, bold=True,
             first=True, line=1.0)
        para(textbox(s, 3.35, y + 0.14, 5.0, 0.5), desc, 15, NOTE, INK, first=True,
             line=1.15)
        y += 0.87

    tf = textbox(s, 8.95, 1.6, 3.8, 2.9)
    para(tf, '踩过的坑', 19, HEI, DEEP, bold=True, first=True, line=1.0, after=8)
    for line in ['空文件取对数除零', '每码对齐导致压缩率崩', '树深超 63 未定义',
                 '截断文件越界读']:
        para(tf, '· ' + line, 15, SONG, INK, line=1.3, after=6)

    rect(s, 8.95, 4.7, 3.75, 1.4, DEEP, radius=0.03)
    tf = textbox(s, 9.2, 4.82, 3.4, 1.15)
    para(tf, '11 / 11', 40, SONG, CREAM, bold=True, first=True, line=1.0)
    para(tf, '固定用例全部通过', 14, SONG, GOLD, line=1.2)

    para(textbox(s, 8.95, 6.35, 3.8, 0.6), '核心层可独立于界面测试。', 14, NOTE,
         MUTED, first=True, line=1.2)

    # ---------------------------------------------------------------- lessons
    s = new()
    head(s, '设计总结与体会', '三个收获，一个不足', 13, '06 总结')
    kicker(s, 'TAKEAWAYS')

    cards = [('对算法', '“最优”不是终点', '前缀码保证唯一解，规范码保证可复现。'),
             ('对 C', '所有权写进注释', '谁 malloc 谁 free，出错回 0 或 -1。'),
             ('对工程', '先证伪，再优化', '手算小例子对位流，再写参考实现对照。')]
    x = 0.58
    for tag, title, body in cards:
        rect(s, x, 1.55, 3.95, 3.3, GOLD, radius=0.03)
        para(textbox(s, x + 0.32, 1.75, 3.3, 0.4), tag, 15, NOTE, MUTED, bold=True,
             first=True, line=1.0)
        para(textbox(s, x + 0.32, 2.15, 3.35, 0.6), title, 22, HEI, DEEP, bold=True,
             first=True, line=1.1)
        para(textbox(s, x + 0.32, 2.95, 3.35, 1.8), body, 16, SONG, INK, first=True,
             line=1.45)
        x += 4.05

    rect(s, 0.58, 5.15, 12.1, 1.65, DEEP, radius=0.03)
    tf = textbox(s, 0.88, 5.3, 11.6, 1.4)
    para(tf, '不足与下一步', 18, HEI, GOLD, bold=True, first=True, line=1.0, after=5)
    para(tf, '单线程、静态 Huffman 需两遍扫描；下一步试自适应与并行分块。', 17,
         SONG, CREAM, line=1.35)

    # ----------------------------------------------------------------- thanks
    s = new()
    rect(s, 0, 0, 13.333, 1.15, DEEP)
    para(textbox(s, 0.85, 0.38, 8.0, 0.5), 'Huffman Studio　·　软件课程设计', 15,
         SONG, GOLD, first=True, line=1.0)
    para(textbox(s, 0.82, 1.95, 7.4, 1.3), '汇报完毕，敬请指正', 58, HEI, DEEP,
         bold=True, first=True, line=1.0)
    rect(s, 0.86, 3.55, 1.9, 0.06, GOLD)
    tf = textbox(s, 0.84, 3.85, 7.4, 1.7)
    para(tf, '项目仓库包含可执行程序、带注释的 C 源码与课程报告。', 18, SONG, INK,
         first=True, line=1.45)
    para(tf, '现场可直接打开程序演示。', 18, SONG, MUTED, line=1.45)

    rect(s, 8.3, 1.95, 4.1, 3.3, GOLD, radius=0.03)
    tf = textbox(s, 8.58, 2.15, 3.65, 3.0)
    para(tf, '现场演示清单', 18, HEI, DEEP, bold=True, first=True, line=1.0, after=8)
    for i, line in enumerate(['打开 chinese.txt', '看哈夫曼树', '复制一段码表',
                              '保存并解压 .huf', '改字节看报错']):
        para(tf, '%d. %s' % (i + 1, line), 16, SONG, INK, line=1.35, after=6)

    para(textbox(s, 0.84, 6.95, 7.4, 0.35),
         '华中科技大学　光学与电子信息学院　·　2026 年 12 月', 13, NOTE, MUTED,
         first=True, line=1.0)

    prs.save(OUT)
    print('saved', OUT, len(prs.slides._sldIdLst))


if __name__ == '__main__':
    build()
