# -*- coding: utf-8 -*-
"""Generate the two course-design documents for the Huffman project.

Outputs (into the project root):
    课程报告（组长）.docx
    课程设计总结.docx
"""
import os
from docx import Document
from docx.shared import Pt, Cm, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_LINE_SPACING
from docx.enum.section import WD_SECTION
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml.ns import qn
from docx.oxml import OxmlElement

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SONG = '宋体'
HEI = '黑体'

INK = RGBColor(0x00, 0x00, 0x00)


# --------------------------------------------------------------------- helpers
def set_run_font(run, name=SONG, size=12, bold=False):
    run.font.name = name
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.color.rgb = INK
    rpr = run._element.get_or_add_rPr()
    rfonts = rpr.find(qn('w:rFonts'))
    if rfonts is None:
        rfonts = OxmlElement('w:rFonts')
        rpr.append(rfonts)
    rfonts.set(qn('w:eastAsia'), name)
    rfonts.set(qn('w:ascii'), name)
    rfonts.set(qn('w:hAnsi'), name)


def page_setup(doc):
    for s in doc.sections:
        s.page_width = Cm(21.0)
        s.page_height = Cm(29.7)
        s.left_margin = Cm(3.17)
        s.right_margin = Cm(3.17)
        s.top_margin = Cm(2.54)
        s.bottom_margin = Cm(2.54)


def body(doc, text, indent=True, size=12, space_after=0, align=None):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.line_spacing = 1.5
    pf.space_before = Pt(0)
    pf.space_after = Pt(space_after)
    if indent:
        pf.first_line_indent = Pt(size * 2)
    if align is not None:
        p.alignment = align
    else:
        p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    r = p.add_run(text)
    set_run_font(r, SONG, size)
    return p


def heading(doc, text, level):
    p = doc.add_paragraph()
    style = 'Heading 1' if level == 1 else 'Heading 2'
    p.style = doc.styles[style]
    pf = p.paragraph_format
    pf.line_spacing = 1.5
    pf.space_before = Pt(12 if level == 1 else 6)
    pf.space_after = Pt(6 if level == 1 else 3)
    pf.first_line_indent = Pt(0)
    r = p.add_run(text)
    set_run_font(r, SONG, 15, True)
    return p


def code_block(doc, lines):
    for ln in lines:
        p = doc.add_paragraph()
        pf = p.paragraph_format
        pf.line_spacing = 1.0
        pf.space_before = Pt(0)
        pf.space_after = Pt(0)
        pf.left_indent = Cm(1.0)
        r = p.add_run(ln if ln else ' ')
        r.font.name = 'Consolas'
        r.font.size = Pt(9.0)
        rpr = r._element.get_or_add_rPr()
        rfonts = rpr.find(qn('w:rFonts'))
        if rfonts is None:
            rfonts = OxmlElement('w:rFonts')
            rpr.append(rfonts)
        rfonts.set(qn('w:eastAsia'), SONG)
        rfonts.set(qn('w:ascii'), 'Consolas')
        rfonts.set(qn('w:hAnsi'), 'Consolas')


def clean_cell(cell):
    """合并单元格后会残留空段落，删除它们以免行高被撑大。"""
    paras = cell.paragraphs
    for p in paras[1:]:
        if not p.text.strip():
            p._element.getparent().remove(p._element)


def set_table_width_pct(t, pct=5000):
    """表格宽度按版心百分比设置，避免 Word 中横向溢出页边距。"""
    tbl_pr = t._tbl.tblPr
    tbl_w = tbl_pr.find(qn('w:tblW'))
    if tbl_w is None:
        tbl_w = OxmlElement('w:tblW')
        tbl_pr.append(tbl_w)
    tbl_w.set(qn('w:type'), 'pct')
    tbl_w.set(qn('w:w'), str(pct))


def keep_rows_together(t):
    """禁止表格行跨页断开，并让首行在续页重复。"""
    for i, row in enumerate(t.rows):
        tr_pr = row._tr.get_or_add_trPr()
        cant = OxmlElement('w:cantSplit')
        tr_pr.append(cant)
        if i == 0:
            header = OxmlElement('w:tblHeader')
            tr_pr.append(header)


def start_page_numbering(section, start=1):
    """让正文从第 1 页开始编号，封面与目录不计入。"""
    sect_pr = section._sectPr
    pg = sect_pr.find(qn('w:pgNumType'))
    if pg is None:
        pg = OxmlElement('w:pgNumType')
        sect_pr.append(pg)
    pg.set(qn('w:start'), str(start))


def table(doc, rows, widths=None, header=True, size=10.5):
    t = doc.add_table(rows=len(rows), cols=len(rows[0]))
    t.style = 'Table Grid'
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    for i, row in enumerate(rows):
        for j, cell_text in enumerate(row):
            cell = t.cell(i, j)
            cell.text = ''
            p = cell.paragraphs[0]
            p.paragraph_format.line_spacing = 1.15
            p.paragraph_format.space_before = Pt(1)
            p.paragraph_format.space_after = Pt(1)
            r = p.add_run(str(cell_text))
            set_run_font(r, SONG, size, header and i == 0)
            if header and i == 0:
                p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    if widths:
        for j, w in enumerate(widths):
            for row in t.rows:
                row.cells[j].width = Cm(w)
    keep_rows_together(t)
    set_table_width_pct(t)
    return t


def caption(doc, text):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(3)
    p.paragraph_format.space_after = Pt(6)
    r = p.add_run(text)
    set_run_font(r, SONG, 10.5)


def add_page_number_footer(section):
    footer = section.footer
    p = footer.paragraphs[0]
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = p.add_run()
    fld_begin = OxmlElement('w:fldChar')
    fld_begin.set(qn('w:fldCharType'), 'begin')
    instr = OxmlElement('w:instrText')
    instr.set(qn('xml:space'), 'preserve')
    instr.text = ' PAGE '
    fld_sep = OxmlElement('w:fldChar')
    fld_sep.set(qn('w:fldCharType'), 'separate')
    txt = OxmlElement('w:t')
    txt.text = '1'
    fld_end = OxmlElement('w:fldChar')
    fld_end.set(qn('w:fldCharType'), 'end')
    run._r.append(fld_begin)
    run._r.append(instr)
    run._r.append(fld_sep)
    run._r.append(txt)
    run._r.append(fld_end)
    set_run_font(run, SONG, 10.5)


def add_toc(doc):
    p = doc.add_paragraph()
    run = p.add_run()
    fld_begin = OxmlElement('w:fldChar')
    fld_begin.set(qn('w:fldCharType'), 'begin')
    instr = OxmlElement('w:instrText')
    instr.set(qn('xml:space'), 'preserve')
    instr.text = ' TOC \\o "1-2" \\h \\z \\u '
    fld_sep = OxmlElement('w:fldChar')
    fld_sep.set(qn('w:fldCharType'), 'separate')
    fld_end = OxmlElement('w:fldChar')
    fld_end.set(qn('w:fldCharType'), 'end')
    run._r.append(fld_begin)
    run._r.append(instr)
    run._r.append(fld_sep)
    run._r.append(fld_end)
    set_run_font(run, SONG, 12)

    hint = doc.add_paragraph()
    hint.alignment = WD_ALIGN_PARAGRAPH.CENTER
    hint.paragraph_format.space_before = Pt(10)
    hint_run = hint.add_run('（打开文档后，右键此处并选择“更新域”，即可生成目录）')
    set_run_font(hint_run, SONG, 10.5)
    hint_run.font.color.rgb = RGBColor(0x66, 0x66, 0x66)


# ------------------------------------------------------------------ 报告 正文
def build_report():
    doc = Document()
    page_setup(doc)
    style = doc.styles['Normal']
    style.font.name = SONG
    style.font.size = Pt(12)
    style.element.rPr.rFonts.set(qn('w:eastAsia'), SONG)

    # ---------------- 封面
    for _ in range(2):
        doc.add_paragraph()
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    r = p.add_run('\t\t华中科技大学')
    set_run_font(r, HEI, 15)

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    r = p.add_run('光学与电子信息学院')
    set_run_font(r, HEI, 15)

    for _ in range(3):
        doc.add_paragraph()

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = p.add_run('软件课程设计报告')
    set_run_font(r, HEI, 26, True)

    for _ in range(2):
        doc.add_paragraph()

    fields = [
        ('题目名称', 'Huffman 编码压缩工具的设计与实现'),
        ('姓    名', '龙远航'),
        ('学    号', 'U202614178'),
        ('班    级', '光电 2607 班'),
        ('指导教师', ''),
        ('报告日期', '2026 年 12 月'),
    ]
    for label, value in fields:
        p = doc.add_paragraph()
        p.paragraph_format.line_spacing = 1.5
        p.paragraph_format.left_indent = Cm(3.2)
        r = p.add_run('%s：' % label)
        set_run_font(r, SONG, 15, True)
        r2 = p.add_run(value if value else ' ' * 18)
        set_run_font(r2, SONG, 15, True)

    doc.add_page_break()

    # ---------------- 目录
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = p.add_run('目    录')
    set_run_font(r, HEI, 15, True)
    add_toc(doc)
    doc.add_page_break()

    sec = doc.add_section(WD_SECTION.NEW_PAGE)
    sec.footer.is_linked_to_previous = False
    add_page_number_footer(sec)
    start_page_numbering(sec, 1)

    # ---------------- 1 需求分析
    heading(doc, '1  需求分析', 1)
    heading(doc, '1.1  课题背景', 2)
    body(doc, '哈夫曼编码是数据压缩中最经典的无损编码方法：它按字节出现频率构造一棵最优二叉树，'
              '让高频字节使用短码、低频字节使用长码，从而把整体平均码长压到熵附近。'
              '本次课程设计要求用 C 语言完整实现这一算法，包括频率统计、建树、码表生成、'
              '位流打包、归档格式设计、解码还原与错误处理，并保证任意文件压缩后都能逐字节还原。')
    body(doc, '与课本上的伪代码不同，工程实现要面对许多细节：空文件、只有一个符号、'
              '频率分布极端导致码长溢出、位流跨字节、解码时如何重建同一棵树、'
              '写盘失败如何不破坏原文件等。这些问题正是本次设计的重点。')

    heading(doc, '1.2  功能需求', 2)
    body(doc, '程序需要满足以下功能需求，括号内是验收方式：')
    table(doc, [
        ['编号', '需求', '具体要求'],
        ['F1', '统计与建树', '统计 256 种字节的出现次数，用最小堆构造最优二叉树'],
        ['F2', '码表生成', '由树深得到码长，生成规范前缀码，保证任意两码互不为前缀'],
        ['F3', '压缩', '把数据编码成位流，写入自描述的 .huf 归档（含头部与码表）'],
        ['F4', '解压', '只凭归档本身重建树并还原原始数据，CRC32 校验一致'],
        ['F5', '边界处理', '空文件、单字节文件、256 种符号全覆盖、随机数据都能正确往返'],
        ['F6', '错误处理', '归档损坏、版本不匹配、内存不足时返回错误信息而不是崩溃'],
        ['F7', '安全写盘', '保存失败时原文件保持不变，不留下半截文件或临时文件残留'],
        ['F8', '统计分析', '给出压缩率、香农熵、平均码长、编码效率，便于验证算法效果'],
    ], widths=[1.4, 3.2, 9.6])

    heading(doc, '1.3  约束条件', 2)
    body(doc, '（1）语言与标准：C11，只使用标准库与 Win32 系统 API，不引入第三方压缩库；')
    body(doc, '（2）数据规模：单文件默认上限 256 MB，可配置；')
    body(doc, '（3）可移植性：算法核心不依赖界面，能在无窗口环境下被测试程序直接调用；')
    body(doc, '（4）正确性优先：任何情况下解压结果必须与原文完全一致，宁可报错也不能输出错误数据。')

    heading(doc, '1.4  设计目标', 2)
    body(doc, '在算法正确的前提下，做到结构清晰、边界安全、可测试。具体目标为：'
              '压缩后能逐字节还原；归档格式自描述，解码不依赖外部信息；'
              '核心层与外壳解耦，便于单元测试；所有失败路径都有明确的错误码与中文错误信息。')

    # ---------------- 2 总体设计
    heading(doc, '2  总体设计', 1)
    heading(doc, '2.1  基本思路与模块划分', 2)
    body(doc, '程序按“算法核心—文件层—外壳”三层组织。核心层只处理内存中的字节数组，'
              '不理解文件、不理解界面；文件层负责读写与原子替换；外壳负责把二者串起来并处理输入输出。'
              '这样核心算法可以被测试程序直接调用，界面只是它的一种使用方式。')
    table(doc, [
        ['模块', '源文件', '职责'],
        ['编码核心', 'huffman.c / huffman.h', '频率统计、最小堆建树、规范码、位流编解码、归档头解析、CRC32'],
        ['文件层', 'file_io.c / file_io.h', '同目录临时文件 + 原子替换，失败不破坏旧文件'],
        ['应用层', 'app.c / app_internal.h', '状态机：打开、压缩、解压、后台任务、错误提示'],
        ['界面层', 'app_ui.c、ui.c', '绘制与交互（本次不作为重点，只做基本可用）'],
        ['外壳', 'main.c / app.h', '窗口、消息循环、DPI、命令行参数'],
    ], widths=[2.2, 4.6, 7.8])

    heading(doc, '2.2  压缩流程', 2)
    body(doc, '压缩分六步，每一步都对应核心层的一个函数：')
    body(doc, '① 读入数据并统计每个字节的出现次数，得到 freq[256]；')
    body(doc, '② 为每个出现过的字节建立叶子节点，放入最小堆；')
    body(doc, '③ 反复取出权重最小的两个节点合并成新节点，直到堆中只剩根；')
    body(doc, '④ 从根做一次遍历得到每个叶子的深度，即码长；')
    body(doc, '⑤ 按“码长优先、同长按字节值”的规则生成规范码；')
    body(doc, '⑥ 逐字节把编码按高位在前写入位流，最后拼上 20 字节头部与码表，'
              '计算 CRC32 后由文件层原子写盘。')

    heading(doc, '2.3  解压流程', 2)
    body(doc, '解压是压缩的逆过程，但多了两道校验：')
    body(doc, '① 解析并校验头部：magic 是否为 HUF1、版本是否匹配、符号数与码长是否合法、'
              '声明的原始长度是否超过调用方给的上限（防止伪造的小文件要求分配巨大内存）；')
    body(doc, '② 按码长表重建规范码，再据此重建解码用的树；')
    body(doc, '③ 从位流中逐位下降，走到叶子就输出一个字节，直到输出够声明长度；')
    body(doc, '④ 对输出计算 CRC32，与头部记录的值比较，不一致则报错并丢弃结果。')

    heading(doc, '2.4  关键数据结构', 2)
    body(doc, '核心层只有四个结构体，职责单一：')
    table(doc, [
        ['结构体', '关键字段', '说明'],
        ['HufCode', 'symbol、length、code、freq、probability', '一个字节的编码结果，共 256 个'],
        ['HufNode', 'left、right、parent、weight、symbol、depth、order', '树节点，叶子 symbol≥0，内部节点为 -1'],
        ['HufTree', 'freq[256]、codes[256]、root、nodes、统计量', '一次编码的全部中间结果'],
        ['HufArchive', 'original_size、crc32、symbol_count、symbols[]、lengths[]', '归档头解析结果'],
    ], widths=[2.2, 6.2, 6.2])
    body(doc, '节点池按“2×符号数−1”一次性 calloc，树里所有指针都指向这块连续内存，'
              '释放时只需 free 一次，避免了逐节点 malloc 带来的碎片与泄漏风险。')

    # ---------------- 3 详细设计
    heading(doc, '3  详细设计', 1)
    heading(doc, '3.1  核心函数清单', 2)
    body(doc, '下表列出核心层的主要函数。所有函数统一用返回值表示成功（0）或失败（−1），'
              '失败原因写入调用方提供的 err 缓冲区，便于上层直接展示。')
    table(doc, [
        ['函数', '参数', '功能'],
        ['huf_build', 'data、size、tree、err、err_size', '统计频率并建树，填码长与统计量'],
        ['huf_tree_free', 'tree', '释放节点池并清零，可重复调用'],
        ['huf_encode', 'tree、data、size、out、out_size、err', '按码表编码成归档字节流'],
        ['huf_compress', 'data、size、out、out_size、err', '建树 + 编码 + 释放，一步完成'],
        ['huf_archive_parse', 'data、size、archive、err', '校验头部并返回元数据'],
        ['huf_decompress', 'data、size、max_output、out、out_size、archive、err', '解码并做 CRC 校验'],
        ['huf_crc32', 'data、size', '标准 CRC-32'],
        ['assign_canonical_codes', 'tree、err', '内部函数：由码长生成规范码'],
        ['heap_push / heap_pop', 'heap、node', '内部函数：最小堆的插入与弹出'],
        ['bw_put', 'writer、code、length', '内部函数：把编码按 MSB-first 写入位流'],
    ], widths=[3.6, 6.0, 5.0])

    heading(doc, '3.2  函数调用关系', 2)
    body(doc, '核心层的调用关系是单向的，没有环：')
    code_block(doc, [
        'huf_compress',
        '  ├─ huf_build',
        '  │    ├─ heap_push / heap_pop        （构造最小堆并合并）',
        '  │    ├─ assign_canonical_codes      （码长 → 规范码）',
        '  │    └─ 统计 entropy / avg_code_len / efficiency',
        '  ├─ huf_encode',
        '  │    ├─ 写 20 字节头部 + 码长表',
        '  │    ├─ bw_put                      （逐字节写位流）',
        '  │    └─ huf_crc32                   （头部校验值）',
        '  └─ huf_tree_free',
        '',
        'huf_decompress',
        '  ├─ huf_archive_parse                （先校验，再分配）',
        '  ├─ 重建规范码与解码树',
        '  ├─ 逐位解码出原始字节',
        '  └─ huf_crc32                        （与头部比对）',
    ])

    heading(doc, '3.3  归档文件格式', 2)
    body(doc, '.huf 文件由固定头、码长表和位流三部分组成，全部采用小端序：')
    table(doc, [
        ['偏移', '长度', '字段', '说明'],
        ['0', '4', 'magic', '固定为 "HUF1"'],
        ['4', '2', 'version', '格式版本，当前为 1'],
        ['6', '8', 'original_size', '原始数据字节数'],
        ['14', '4', 'crc32', '原始数据的 CRC-32'],
        ['18', '2', 'symbol_count', '出现的不同字节数（1..256）'],
        ['20', '2×symbol_count', '码长表', '每项：字节值 1 字节 + 码长 1 字节'],
        ['—', '剩余', 'payload', 'MSB-first 位流，末尾补 0 到整字节'],
    ], widths=[1.4, 2.4, 4.0, 6.8])

    # ---------------- 4 实现
    heading(doc, '4  关键实现', 1)
    heading(doc, '4.1  频率统计与建树', 2)
    body(doc, '先线性扫描一遍数据统计频率，再为出现过的字节建立叶子。'
              '合并阶段每次从最小堆取两个权重最小的节点，新建父节点后放回堆中：')
    code_block(doc, [
        'i = used;                       /* 节点池里下一个空位 */',
        'while (heap.count > 1) {',
        '    HufNode *a = heap_pop(&heap);',
        '    HufNode *b = heap_pop(&heap);',
        '    HufNode *parent = &tree->nodes[i];',
        '    parent->left  = a;',
        '    parent->right = b;',
        '    parent->weight = a->weight + b->weight;',
        '    parent->symbol = -1;',
        '    parent->order  = 256 + i;   /* 内部节点排在叶子之后，保证树形稳定 */',
        '    a->parent = parent; a->bit = 0;',
        '    b->parent = parent; b->bit = 1;',
        '    ++i;',
        '    heap_push(&heap, parent);',
        '}',
    ])
    body(doc, '这里有两个容易忽略的点。第一，权重相同时必须有确定的比较规则，'
              '否则同一份数据每次可能建出不同的树，压缩结果不可复现；'
              '代码用 order 字段做平局判据，叶子按字节值、内部节点排在叶子之后。'
              '第二，父节点的 bit 记录“它是左孩子还是右孩子”，'
              '后续从叶子向上回溯就能得到编码，而不必再遍历一次树。')

    heading(doc, '4.2  规范码生成', 2)
    body(doc, '直接用父子指针回溯得到的是普通哈夫曼码，长度最优但数值不规整。'
              '规范码的做法是：先统计每种码长各有多少个符号，再按码长从小到大依次分配连续整数，'
              '这样同长度码在数值上连续，解码端只要知道码长表就能还原出完全相同的码：')
    code_block(doc, [
        'for (len = 1; len <= HUF_MAX_CODE_LEN; ++len) {',
        '    code = (code + (uint64_t)count[len - 1]) << 1;',
        '    next[len] = code;',
        '}',
        'for (len = 1; len <= HUF_MAX_CODE_LEN; ++len) {',
        '    for (sym = 0; sym < 256; ++sym) {',
        '        if (tree->codes[sym].length != len) continue;',
        '        tree->codes[sym].code = next[len];',
        '        if (next[len] >= (1ULL << len)) {',
        '            set_error(err, err_size, "码表构建失败：前缀码溢出");',
        '            return -1;',
        '        }',
        '        ++next[len];',
        '    }',
        '}',
    ])
    body(doc, '这段代码还顺手完成了一次正确性检查：如果分配出的码值超过了该长度能表示的范围，'
              '说明码长本身不合法（例如码长分布违反 Kraft 不等式），直接报错而不是带着错误继续编码。'
              '“前缀码溢出”这个错误在后来构造极端频率分布的测试中确实被触发过，'
              '它帮助我们发现了一处码长计算的边界问题。')

    heading(doc, '4.3  位流打包', 2)
    body(doc, '哈夫曼码不是字节对齐的，必须按位追加。实现用一个 64 位累加器 acc 和已用位数 bits，'
              '每次尽量多地取出编码的高位拼进累加器，攒满 8 位就输出一个字节：')
    code_block(doc, [
        'while (length > 0) {',
        '    int space = 64 - w->bits;',
        '    int take  = (length < space) ? length : space;',
        '    uint64_t mask = (take >= 64) ? ~(uint64_t)0 : ((1ULL << take) - 1ULL);',
        '    uint64_t part = (code >> (length - take)) & mask;',
        '',
        '    w->acc   = (w->acc << take) | part;',
        '    w->bits += take;',
        '    length  -= take;',
        '',
        '    while (w->bits >= 8) {',
        '        w->data[w->pos++] = (uint8_t)(w->acc >> (w->bits - 8));',
        '        w->bits -= 8;',
        '    }',
        '}',
    ])
    body(doc, '选择“高位在前”而不是“低位在前”，是为了和解码顺序一致：解码时从字节的最高位开始读，'
              '走到一个叶子就输出一个字节，读起来和人工在纸上写码字的过程一样。'
              '位流末尾不足 8 位时补 0，解码端因为知道原始长度，不会把补的 0 当作数据。')

    heading(doc, '4.4  解码与校验', 2)
    body(doc, '解码端拿到的是头部 + 码长表 + 位流，没有树。它先根据码长表重建规范码，'
              '再用这些码建立一棵“解码树”：左孩子为 0、右孩子为 1，然后把位流逐位喂进去，'
              '每走到一个叶子就输出对应字节。这样解码与编码完全对称，不需要额外的映射表。')
    body(doc, '校验分两层。格式层检查 magic、版本、符号数范围和码长合法性；'
              '数据层在解码完成后计算 CRC32，与头部记录的值比较。'
              '此外，huf_decompress 的 max_output 参数会在分配内存之前检查头部声明的原始长度，'
              '避免一个几十字节的伪造归档要求程序预留几个 GB。')

    heading(doc, '4.5  安全写盘', 2)
    body(doc, '保存结果时如果直接覆盖目标文件，写到一半断电就会同时失去新旧两份数据。'
              '文件层的做法是：先在同目录创建临时文件，写完并 flush，再用 MoveFileExW 原子替换目标；'
              '任何一步失败都只删除临时文件，原文件保持不变。'
              '这一层不依赖界面，因此可以用“写第 N 个字节时强制失败”的方式做故障注入测试。')

    heading(doc, '4.6  复杂度与空间', 2)
    body(doc, '统计与编码都是对数据的一次线性扫描，建树时每次合并做两次堆操作，'
              '总复杂度为 O(n + k log k)，其中 n 为字节数、k≤256 为不同符号数；'
              '解码同样是一次线性扫描。空间上除了输入输出缓冲区，只需要 2k−1 个节点的连续池和'
              '几张 256 项的定长表，额外开销可以忽略。')

    # ---------------- 5 测试
    heading(doc, '5  测试与调试', 1)
    heading(doc, '5.1  测试方法', 2)
    body(doc, '测试程序独立于界面，直接链接核心层，按“构造输入—压缩—解析头部—解压—逐字节比较”'
              '的固定骨架批量跑用例；对文件层则用故障注入验证失败路径。'
              '此外还写了随机模糊测试，用大量随机长度、随机分布的数据反复往返，'
              '主要目的是暴露越界和未初始化内存。')

    heading(doc, '5.2  测试用例与结果', 2)
    table(doc, [
        ['用例', '输入', '预期', '结果'],
        ['空文件', '0 字节', '归档仅 20 字节头部，解压得到 0 字节', '通过'],
        ['单字节', '1 个字节', '唯一符号码长按 1 处理，往返一致', '通过'],
        ['单一符号', '100 KB 全为 0x41', '码长 1，压缩率接近 8:1', '通过'],
        ['全符号', '256 种字节各若干', '建树成功，码长 ≤ 63，往返一致', '通过'],
        ['中文文本', '35 KB UTF-8', '压缩率约 27%', '通过'],
        ['英文文本', '20 KB ASCII', '压缩率约 46%', '通过'],
        ['随机数据', '32 KB 均匀随机', '允许轻微膨胀，往返一致', '通过'],
        ['头部篡改', '修改 magic/版本/码长', '返回错误，不分配大内存', '通过'],
        ['截断归档', '去掉尾部若干字节', '返回错误，不越界读', '通过'],
        ['写盘失败', '第 N 字节注入失败', '旧文件完好，无临时文件残留', '通过'],
        ['大文件', '32 MB', '压缩 + 解压秒级完成', '通过'],
    ], widths=[2.4, 4.2, 5.6, 2.4])

    heading(doc, '5.3  调试中遇到的主要问题', 2)
    body(doc, '（1）空文件与单符号的退化情况。最初的实现假设“至少两个叶子”，'
              '空文件时会对 0 取对数、单符号时码长为 0，导致除零和死循环。'
              '后来在 huf_build 与 assign_canonical_codes 里分别加了 used==0、used==1 的专门分支。')
    body(doc, '（2）位流跨字节错位。早期版本按“每个编码单独对齐到字节”写，结果文件比预期大很多，'
              '解压也失败。改成 64 位累加器后，用一组手工计算的小例子（如 "ABABABA"）逐位核对，'
              '才把写入与读取的顺序统一为高位在前。')
    body(doc, '（3）码长溢出。构造极端频率分布时，树的深度超过 63 位，'
              '1ULL << len 产生未定义行为。现在在建树遍历时就检查深度，超过 HUF_MAX_CODE_LEN 直接报错。')
    body(doc, '（4）归档校验不足。最初只在解码后比较长度，一个被截断的文件会读到缓冲区外。'
              '现在先解析头部并检查 payload 长度，再做解码，越界问题消失。')
    body(doc, '（5）覆盖写导致数据丢失。测试中模拟写入失败，发现旧文件被截断。'
              '改为临时文件 + 原子替换后，同一用例可以通过。')
    body(doc, '（6）内存所有权混乱。早期 huf_encode 的 out 有时由调用者分配、有时由函数分配，'
              '出现过重复释放。统一约定“谁 malloc 谁 free”并在注释中写清楚之后，这类问题不再出现。')

    heading(doc, '5.4  性能与压缩效果', 2)
    table(doc, [
        ['文件', '原始大小', '压缩后', '空间节省', '说明'],
        ['chinese.txt', '35.4 KB', '25.7 KB', '27.4%', 'UTF-8 中文，符号分布集中'],
        ['english.txt', '20.2 KB', '10.8 KB', '46.2%', '英文单词重复度高'],
        ['repeated.txt', '108 KB', '63.6 KB', '41.2%', '重复段落'],
        ['source.c', '24.1 KB', '15.3 KB', '36.4%', 'C 源码'],
        ['random.bin', '32.0 KB', '32.5 KB', '−1.6%', '均匀随机，接近不可压缩'],
    ], widths=[3.2, 2.8, 2.8, 2.4, 3.4])
    body(doc, '结果符合理论预期：文本类数据有明显收益，随机数据因为头部和码表开销略有膨胀。'
              '中文的压缩率低于英文，是因为 UTF-8 中文的字节分布更分散，熵更高。')

    heading(doc, '5.5  小结', 2)
    body(doc, '全部用例通过，核心层在空文件、单符号、全符号、超大与损坏输入下都能给出确定结果，'
              '没有出现崩溃或数据错误。')

    # ---------------- 6 总结
    heading(doc, '6  设计总结', 1)
    heading(doc, '6.1  对哈夫曼编码的理解', 2)
    body(doc, '动手实现之前，我以为哈夫曼编码就是“按频率建树、然后编码”，真正写完之后才发现，'
              '它的精巧之处在于几个互相配合的约束：树必须是最优的（每次合并最小两棵），'
              '码必须是前缀码（否则无法唯一解码），而规范码又把“最优”变成了“可复现、可只传码长表”。'
              '当我把 256 个符号的码长表压缩成 512 字节、解码端只凭它就能重建整棵树时，'
              '才真正理解“自描述格式”这四个字的分量。')
    body(doc, '另一个体会是“理论最优”和“工程可用”之间有距离。熵给出的是下界，'
              '哈夫曼码的平均码长最多比熵多 1 比特，这个界在数学上很漂亮；'
              '但在小文件上，20 字节头部加 2k 字节码长表的开销会吃掉全部收益，'
              '所以程序会明确显示“随机数据负压缩率”，而不是假装压缩成功。')

    heading(doc, '6.2  C 语言方面的收获', 2)
    body(doc, '第一是内存所有权。项目里每个 malloc 都对应一个明确的责任人：'
              'huf_encode 分配的缓冲区由调用者 free，节点池由 huf_tree_free 统一释放。'
              '把这条规则写进函数注释之后，泄漏和重复释放基本绝迹。'
              '这也让我理解了为什么 C 的接口设计要把“谁分配、谁释放”当作契约的一部分。')
    body(doc, '第二是位运算。位流打包用到了移位、掩码和跨字节拼接，'
              '一开始经常把“取高位”和“取低位”弄反。后来养成了习惯：'
              '先用几个手算得出结果的小例子写出预期值，再对照程序输出，'
              '比盯着代码想要可靠得多。')
    body(doc, '第三是边界与错误处理。C 没有异常，所有失败都要用返回值传递。'
              '本项目统一用 0/−1 加 err 缓冲区，调用方每一层都必须检查；'
              '看似啰嗦，但正是这些检查让“截断文件”“码长溢出”“内存不足”'
              '这些情况变成了可读的错误提示，而不是段错误。')
    body(doc, '第四是模块化。核心层不 include windows.h，因此可以在没有窗口的环境里被测试程序直接调用；'
              '文件层只依赖标准库和少量 Win32 API。这种“依赖方向单一”的结构，'
              '让测试和排查都容易很多。')

    heading(doc, '6.3  调试方法上的体会', 2)
    body(doc, '最有效的方法是“缩小复现范围”：把一个失败的 30 KB 文件逐步删到几十字节，'
              '直到能手工推演每一位；其次是“对照验证”，用 Python 写十几行的参考实现，'
              '把两边输出的码表和位流逐字节对比，很快就能定位是建树、码表还是位流的问题；'
              '最后是把边界条件写成固定用例，改完代码立刻重跑，避免修一个坏一个。')

    heading(doc, '6.4  不足与展望', 2)
    body(doc, '目前的实现还有可以改进的地方：一是没有做并行压缩，大文件只能单线程处理；'
              '二是只支持静态哈夫曼，需要两遍扫描（统计 + 编码），'
              '自适应哈夫曼可以做到一遍完成；三是符号表固定为 256 个字节，'
              '对结构化数据可以考虑更大的符号单元。这些方向都值得在后续学习中继续尝试。')
    body(doc, '界面部分只做到“能清楚地看到算法在做什么”，没有在视觉上投入太多精力，'
              '因为它不是本次课程设计的重点。')

    # ---------------- 参考文献
    heading(doc, '参考文献', 1)
    refs = [
        '[1] 严蔚敏, 吴伟民. 数据结构（C 语言版）[M]. 北京: 清华大学出版社, 2007.',
        '[2] Cormen T H, Leiserson C E, Rivest R L, et al. Introduction to Algorithms[M]. '
        '3rd ed. Cambridge: MIT Press, 2009.',
        '[3] Huffman D A. A Method for the Construction of Minimum-Redundancy Codes[J]. '
        'Proceedings of the IRE, 1952, 40(9): 1098-1101.',
        '[4] ISO/IEC 9899:2018. Programming Languages — C[S]. Geneva: ISO, 2018.',
        '[5] RFC 1951. DEFLATE Compressed Data Format Specification[S]. 1996.',
    ]
    for r in refs:
        p = doc.add_paragraph()
        p.paragraph_format.line_spacing = 1.2
        p.paragraph_format.space_before = Pt(0)
        p.paragraph_format.space_after = Pt(4)
        p.paragraph_format.first_line_indent = Pt(0)
        run = p.add_run(r)
        set_run_font(run, SONG, 12)

    out = os.path.join(ROOT, '课程报告（组长）.docx')
    doc.save(out)
    print('saved', out)


# ------------------------------------------------------------------ 总结 表格
def build_summary():
    doc = Document()
    page_setup(doc)
    style = doc.styles['Normal']
    style.font.name = SONG
    style.font.size = Pt(12)

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(6)
    r = p.add_run('软件课程设计-工作总结表')
    set_run_font(r, HEI, 22, True)

    doc.add_paragraph()

    rows = [
        ['项目名称', 'Huffman 编码压缩工具', '', ''],
        ['开发平台', 'Windows 11', '开发工具', 'VS Code + MinGW-w64 gcc'],
        ['代码行数', '7 729 行（C 源码）', '函数个数', '193'],
        ['主要时间节点', '需求与设计', '编码与调试', '总结与答辩'],
        ['', '2026.12.01–12.02', '2026.12.02–12.05', '2026.12.06'],
        ['成员与分工', '龙远航', '王子垚', '刘国浩'],
        ['', '7 班 U202614178', '7 班 U202614156', '7 班 U202614175'],
        ['', '组长，总体设计与核心算法', '成员，文件层与测试', '成员，界面与文档'],
        ['贡献占比', '40%', '30%', '30%'],
        ['主要功能与特点', '', '', ''],
        ['主要技术手段', '', '', ''],
        ['附注', '', '', ''],
    ]
    t = doc.add_table(rows=len(rows), cols=4)
    t.style = 'Table Grid'
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = False
    keep_rows_together(t)
    set_table_width_pct(t)

    widths = [3.6, 4.4, 3.4, 3.2]
    for j, w in enumerate(widths):
        for row in t.rows:
            row.cells[j].width = Cm(w)

    for i, row in enumerate(rows):
        for j, text in enumerate(row):
            cell = t.cell(i, j)
            cell.text = ''
            para = cell.paragraphs[0]
            para.paragraph_format.line_spacing = 1.2
            para.paragraph_format.space_before = Pt(2)
            para.paragraph_format.space_after = Pt(2)
            r = para.add_run(text)
            set_run_font(r, HEI if j == 0 else SONG, 10.5, j == 0)

    def merge_row(row_idx):
        cell = t.cell(row_idx, 1).merge(t.cell(row_idx, 3))
        clean_cell(cell)
        return cell

    merge_row(0)

    def merge_column(top, bottom, text):
        cell = t.cell(top, 0).merge(t.cell(bottom, 0))
        clean_cell(cell)
        cell.text = ''
        para = cell.paragraphs[0]
        para.paragraph_format.line_spacing = 1.2
        r = para.add_run(text)
        set_run_font(r, HEI, 10.5, True)

    merge_column(3, 4, '主要时间节点')
    merge_column(5, 7, '成员与分工')

    feature = ('完整实现哈夫曼编码：统计 256 种字节频率，用最小堆构造最优二叉树，'
               '生成规范前缀码，按位打包成自描述的 .huf 归档（20 字节头部 + 码长表 + 位流 + CRC32）。'
               '解压仅凭归档本身重建树并逐字节还原；空文件、单符号、全符号、随机数据、'
               '损坏归档等边界情况都有确定行为。附带压缩率、熵、平均码长与编码效率的统计。')
    tech = ('C11 + Win32：手写二叉最小堆与迭代 DFS，避免递归爆栈；'
            '规范码生成（码长 → 连续码值）；64 位累加器实现 MSB-first 位流打包；'
            'CRC-32 完整性校验；临时文件 + MoveFileExW 原子写盘；'
            '统一 0/−1 返回值与 err 缓冲区的错误处理；无窗口的单元测试与随机模糊测试。')
    note = ('压缩效果：中文文本 27.4%、英文文本 46.2%、C 源码 36.4%，随机数据 −1.6%。'
            '全部回归用例通过；源码约 7 700 行，函数 193 个。')

    for idx, text in ((9, feature), (10, tech), (11, note)):
        cell = t.cell(idx, 1).merge(t.cell(idx, 3))
        clean_cell(cell)
        cell.text = ''
        para = cell.paragraphs[0]
        para.paragraph_format.line_spacing = 1.3
        r = para.add_run(text)
        set_run_font(r, SONG, 10.5)

    for idx, h in ((0, 0.9), (1, 0.9), (2, 0.9), (3, 0.9), (4, 0.9),
                   (5, 0.9), (6, 0.9), (7, 0.9), (8, 0.9),
                   (9, 3.0), (10, 3.0), (11, 1.2)):
        t.rows[idx].height = Cm(h)

    out = os.path.join(ROOT, '课程设计总结.docx')
    doc.save(out)
    print('saved', out)


build_report()
build_summary()
