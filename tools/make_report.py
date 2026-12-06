# -*- coding: utf-8 -*-
"""Build the course-design report for Huffman Studio.

Run with the bundled Python that has python-docx installed.
"""
import os
from docx import Document
from docx.shared import Cm, Pt, Inches, RGBColor
from docx.enum.text import (WD_ALIGN_PARAGRAPH, WD_LINE_SPACING,
                            WD_TAB_ALIGNMENT, WD_TAB_LEADER)
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.section import WD_SECTION
from docx.oxml import OxmlElement
from docx.oxml.ns import qn

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHOTS = os.path.join(ROOT, "docs", "screenshots")
OUT = os.path.join(ROOT, "docs", "课程设计报告.docx")

INK = RGBColor(0x1E, 0x24, 0x38)
MUTED = RGBColor(0x5B, 0x63, 0x7A)
ACCENT = RGBColor(0xB5, 0x52, 0x39)
WHITE = RGBColor(0xFF, 0xFF, 0xFF)

BODY_FONT = "宋体"
HEAD_FONT = "黑体"
LATIN_FONT = "Times New Roman"
UI_FONT = "微软雅黑"
CODE_FONT = "Consolas"


def set_run_font(run, name=BODY_FONT, size=10.5, bold=False,
                 color=INK, italic=False):
    run.font.name = name
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.italic = italic
    run.font.color.rgb = color
    rpr = run._element.get_or_add_rPr()
    rfonts = rpr.find(qn("w:rFonts"))
    if rfonts is None:
        rfonts = OxmlElement("w:rFonts")
        rpr.append(rfonts)
    rfonts.set(qn("w:eastAsia"), name)
    rfonts.set(qn("w:ascii"), LATIN_FONT if name in (BODY_FONT, HEAD_FONT) else name)
    rfonts.set(qn("w:hAnsi"), LATIN_FONT if name in (BODY_FONT, HEAD_FONT) else name)


def set_para(p, align=WD_ALIGN_PARAGRAPH.JUSTIFY, before=0, after=0,
             line=1.5, indent=True, keep_next=False):
    p.alignment = align
    pf = p.paragraph_format
    pf.space_before = Pt(before)
    pf.space_after = Pt(after)
    pf.line_spacing = line
    if indent:
        pf.first_line_indent = Pt(21)
    pf.keep_with_next = keep_next
    return p


def body(text, indent=True, after=0, before=0, line=1.5, bold=False,
         color=INK, size=10.5):
    p = doc.add_paragraph()
    set_para(p, before=before, after=after, line=line, indent=indent)
    r = p.add_run(text)
    set_run_font(r, BODY_FONT, size, bold, color)
    return p


def heading(text, level=1):
    p = doc.add_paragraph(style="Heading 1" if level == 1 else "Heading 2")
    p.alignment = WD_ALIGN_PARAGRAPH.LEFT
    pf = p.paragraph_format
    pf.space_before = Pt(16 if level == 1 else 10)
    pf.space_after = Pt(8 if level == 1 else 5)
    pf.keep_with_next = True
    pf.page_break_before = level == 1
    p.add_run(text)
    for r in p.runs:
        set_run_font(r, HEAD_FONT, 16 if level == 1 else 12.5, True,
                     ACCENT if level == 1 else INK)
    return p


def bottom_border(p, color="4F46E5", size=8):
    pPr = p._p.get_or_add_pPr()
    pbdr = OxmlElement("w:pBdr")
    bottom = OxmlElement("w:bottom")
    bottom.set(qn("w:val"), "single")
    bottom.set(qn("w:sz"), str(size))
    bottom.set(qn("w:space"), "1")
    bottom.set(qn("w:color"), color)
    pbdr.append(bottom)
    pPr.append(pbdr)


def shade_cell(cell, fill):
    tcPr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), fill)
    tcPr.append(shd)


def cell_margins(table, top=60, bottom=60, left=100, right=100):
    tblPr = table._tbl.tblPr
    mar = OxmlElement("w:tblCellMar")
    for tag, value in (("top", top), ("left", left),
                       ("bottom", bottom), ("right", right)):
        node = OxmlElement("w:" + tag)
        node.set(qn("w:w"), str(value))
        node.set(qn("w:type"), "dxa")
        mar.append(node)
    tblPr.append(mar)


def add_caption(text):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    pf = p.paragraph_format
    pf.space_before = Pt(3)
    pf.space_after = Pt(9)
    pf.keep_with_next = False
    r = p.add_run(text)
    set_run_font(r, BODY_FONT, 9, False, MUTED)


def add_figure(filename, caption, width=6.25):
    path = os.path.join(SHOTS, filename)
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(6)
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.keep_with_next = True
    p.add_run().add_picture(path, width=Inches(width))
    add_caption(caption)


def add_table(headers, rows, widths_cm, caption=None, font_size=9,
              cell_align=None):
    if caption:
        p = doc.add_paragraph()
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.space_before = Pt(8)
        p.paragraph_format.space_after = Pt(3)
        p.paragraph_format.keep_with_next = True
        r = p.add_run(caption)
        set_run_font(r, BODY_FONT, 9, True, INK)

    table = doc.add_table(rows=1, cols=len(headers))
    table.style = "Table Grid"
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    cell_margins(table)

    # python-docx does not apply cell.width without a fixed table layout.
    tblPr = table._tbl.tblPr
    tblW = OxmlElement("w:tblW")
    tblW.set(qn("w:w"), str(int(sum(widths_cm) * 567)))
    tblW.set(qn("w:type"), "dxa")
    tblPr.append(tblW)
    layout = OxmlElement("w:tblLayout")
    layout.set(qn("w:type"), "fixed")
    tblPr.append(layout)
    for i, width in enumerate(widths_cm):
        table.columns[i].width = Cm(width)
    hdr = table.rows[0]
    trPr = hdr._tr.get_or_add_trPr()
    tblHeader = OxmlElement("w:tblHeader")
    tblHeader.set(qn("w:val"), "true")
    trPr.append(tblHeader)
    for i, text in enumerate(headers):
        cell = hdr.cells[i]
        cell.width = Cm(widths_cm[i])
        shade_cell(cell, "EEF2FF")
        p = cell.paragraphs[0]
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.space_before = Pt(1)
        p.paragraph_format.space_after = Pt(1)
        r = p.add_run(text)
        set_run_font(r, HEAD_FONT, font_size, True, INK)
    for row in rows:
        cells = table.add_row().cells
        for i, text in enumerate(row):
            cell = cells[i]
            cell.width = Cm(widths_cm[i])
            p = cell.paragraphs[0]
            align = WD_ALIGN_PARAGRAPH.CENTER
            if cell_align and i < len(cell_align):
                align = cell_align[i]
            p.alignment = align
            p.paragraph_format.space_before = Pt(1)
            p.paragraph_format.space_after = Pt(1)
            r = p.add_run(str(text))
            set_run_font(r, BODY_FONT, font_size, False, INK)
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.line_spacing = 0.8
    return table


def bullet(text, level=0):
    p = doc.add_paragraph()
    p.paragraph_format.left_indent = Cm(0.75 + level * 0.6)
    p.paragraph_format.first_line_indent = Cm(-0.45)
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.line_spacing = 1.4
    p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    r = p.add_run("• " if level == 0 else "– ")
    set_run_font(r, BODY_FONT, 10.5)
    r = p.add_run(text)
    set_run_font(r, BODY_FONT, 10.5)


def code_block(lines, caption=None):
    if caption:
        p = doc.add_paragraph()
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.space_before = Pt(8)
        p.paragraph_format.space_after = Pt(3)
        p.paragraph_format.keep_with_next = True
        r = p.add_run(caption)
        set_run_font(r, BODY_FONT, 9, True, INK)
    p = doc.add_paragraph()
    p.paragraph_format.left_indent = Cm(0.6)
    p.paragraph_format.right_indent = Cm(0.6)
    p.paragraph_format.space_before = Pt(2)
    p.paragraph_format.space_after = Pt(8)
    p.paragraph_format.line_spacing = 1.0
    p.alignment = WD_ALIGN_PARAGRAPH.LEFT
    pPr = p._p.get_or_add_pPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), "F4F6FB")
    pPr.append(shd)
    for i, line in enumerate(lines):
        r = p.add_run(line)
        set_run_font(r, CODE_FONT, 8.5, False, RGBColor(0x33, 0x3A, 0x52))
        if i != len(lines) - 1:
            r.add_break()


def add_field(paragraph, instr):
    run = paragraph.add_run()
    fldBegin = OxmlElement("w:fldChar")
    fldBegin.set(qn("w:fldCharType"), "begin")
    run._r.append(fldBegin)
    run2 = paragraph.add_run()
    instrText = OxmlElement("w:instrText")
    instrText.set(qn("xml:space"), "preserve")
    instrText.text = instr
    run2._r.append(instrText)
    run3 = paragraph.add_run()
    fldSep = OxmlElement("w:fldChar")
    fldSep.set(qn("w:fldCharType"), "separate")
    run3._r.append(fldSep)
    run4 = paragraph.add_run("1")
    set_run_font(run4, BODY_FONT, 9, False, MUTED)
    run5 = paragraph.add_run()
    fldEnd = OxmlElement("w:fldChar")
    fldEnd.set(qn("w:fldCharType"), "end")
    run5._r.append(fldEnd)


def add_toc():
    heading("目  录", 1)
    entries = [
        (1, "1  绪论", 4),
        (2, "1.1  课题背景与意义", 4),
        (2, "1.2  设计目标", 4),
        (2, "1.3  开发环境与工具", 4),
        (1, "2  哈夫曼编码原理", 5),
        (2, "2.1  前缀码与最优二叉树", 5),
        (2, "2.2  构造算法", 5),
        (2, "2.3  规范哈夫曼编码", 5),
        (2, "2.4  压缩效果度量", 5),
        (2, "2.5  理论边界", 6),
        (1, "3  系统需求与总体设计", 7),
        (2, "3.1  功能需求", 7),
        (2, "3.2  非功能需求", 7),
        (2, "3.3  总体架构", 8),
        (2, "3.4  关键流程", 8),
        (1, "4  数据结构与核心算法实现", 9),
        (2, "4.1  核心数据结构", 9),
        (2, "4.2  频率统计与最小堆", 9),
        (2, "4.3  树的构建与码长计算", 9),
        (2, "4.4  规范码生成", 10),
        (2, "4.5  位流写入与归档封装", 10),
        (2, "4.6  解码与校验", 10),
        (2, "4.7  复杂度分析", 10),
        (1, "5  归档文件格式", 11),
        (2, "5.1  设计考虑", 11),
        (2, "5.2  字段定义", 11),
        (2, "5.3  解码流程", 11),
        (2, "5.4  健壮性设计", 12),
        (1, "6  软件界面与交互设计", 13),
        (2, "6.1  设计风格", 13),
        (2, "6.2  页面结构", 13),
        (2, "6.3  压缩概览", 14),
        (2, "6.4  哈夫曼树可视化", 14),
        (2, "6.5  编码表", 15),
        (2, "6.6  归档模式与关于页", 16),
        (2, "6.7  高 DPI 与无窗口渲染", 17),
        (1, "7  测试与结果分析", 18),
        (2, "7.1  测试方法", 18),
        (2, "7.2  单元测试结果", 18),
        (2, "7.3  压缩基准", 18),
        (2, "7.4  性能", 19),
        (2, "7.5  结果分析", 19),
        (1, "8  总结与展望", 20),
        (2, "8.1  完成的工作", 20),
        (2, "8.2  不足与改进", 20),
        (1, "参考文献", 21),
        (1, "附录 A  构建、运行与截图命令", 22),
        (1, "附录 B  快捷键", 23),
    ]
    for level, title, page in entries:
        p = doc.add_paragraph()
        pf = p.paragraph_format
        pf.left_indent = Cm(0.0 if level == 1 else 0.65)
        pf.first_line_indent = Cm(0)
        pf.space_before = Pt(0)
        pf.space_after = Pt(0)
        pf.line_spacing = 0.96
        pf.tab_stops.add_tab_stop(Cm(15.85), WD_TAB_ALIGNMENT.RIGHT,
                                  WD_TAB_LEADER.DOTS)
        r = p.add_run(title)
        set_run_font(r, HEAD_FONT if level == 1 else BODY_FONT,
                     9.8 if level == 1 else 9.0, level == 1,
                     INK if level == 1 else MUTED)
        r = p.add_run("\t" + str(page))
        set_run_font(r, BODY_FONT, 9.0, level == 1,
                     INK if level == 1 else MUTED)


doc = Document()

# Page setup: A4, academic margins.
sec = doc.sections[0]
sec.page_width = Cm(21.0)
sec.page_height = Cm(29.7)
sec.top_margin = Cm(2.4)
sec.bottom_margin = Cm(2.3)
sec.left_margin = Cm(2.6)
sec.right_margin = Cm(2.4)
sec.header_distance = Cm(1.2)
sec.footer_distance = Cm(1.2)

# Normal style.
normal = doc.styles["Normal"]
normal.font.name = LATIN_FONT
normal.font.size = Pt(10.5)
normal.element.rPr.rFonts.set(qn("w:eastAsia"), BODY_FONT)
normal.paragraph_format.line_spacing = 1.5
normal.paragraph_format.space_after = Pt(0)

# Heading styles: map to built-in so TOC works.
for lvl, size in ((1, 16), (2, 12.5)):
    st = doc.styles["Heading %d" % lvl]
    st.font.name = HEAD_FONT
    st.font.size = Pt(size)
    st.font.bold = True
    st.font.color.rgb = INK
    st.element.rPr.rFonts.set(qn("w:eastAsia"), HEAD_FONT)

# Header / footer, no header on cover.
sec.different_first_page_header_footer = True
header = sec.header
hp = header.paragraphs[0]
hp.alignment = WD_ALIGN_PARAGRAPH.LEFT
r = hp.add_run("数据结构课程设计  ·  哈夫曼编码压缩软件")
set_run_font(r, UI_FONT, 8, False, RGBColor(0x8A, 0x91, 0xA6))
bottom_border(hp, "D9DEEA", 4)

footer = sec.footer
fp = footer.paragraphs[0]
fp.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = fp.add_run("—  ")
set_run_font(r, BODY_FONT, 9, False, MUTED)
add_field(fp, "PAGE")
r = fp.add_run("  —")
set_run_font(r, BODY_FONT, 9, False, MUTED)

# ---------------------------------------------------------------------------
# Cover
# ---------------------------------------------------------------------------
p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(34)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("数 据 结 构 课 程 设 计")
set_run_font(r, HEAD_FONT, 13, True, ACCENT)

p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(8)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("Huffman Studio")
set_run_font(r, "Segoe UI", 11, False, MUTED)

p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(24)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("哈夫曼编码压缩软件")
set_run_font(r, HEAD_FONT, 27, True, INK)
p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("的设计与实现")
set_run_font(r, HEAD_FONT, 27, True, INK)

p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(16)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("—— 基于 C 语言与 Win32 / GDI+ 的可视化压缩工具 ——")
set_run_font(r, BODY_FONT, 11, False, MUTED)

p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(18)
p.paragraph_format.space_after = Pt(0)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
bottom_border(p, "4F46E5", 12)

# Cover info table.
p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(64)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER

info = [
    ("课程名称", "数据结构课程设计"),
    ("设计题目", "哈夫曼编码压缩软件的设计与实现"),
    ("学生姓名", "____________________"),
    ("学    号", "____________________"),
    ("班    级", "____________________"),
    ("指导教师", "____________________"),
    ("完成日期", "2026 年 11 月"),
]
table = doc.add_table(rows=0, cols=2)
table.alignment = WD_TABLE_ALIGNMENT.CENTER
table.autofit = False
for label, value in info:
    cells = table.add_row().cells
    cells[0].width = Cm(3.6)
    cells[1].width = Cm(7.4)
    p0 = cells[0].paragraphs[0]
    p0.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    p0.paragraph_format.space_after = Pt(5)
    r = p0.add_run(label + "：")
    set_run_font(r, BODY_FONT, 11, False, MUTED)
    p1 = cells[1].paragraphs[0]
    p1.alignment = WD_ALIGN_PARAGRAPH.LEFT
    p1.paragraph_format.space_after = Pt(5)
    r = p1.add_run(value)
    set_run_font(r, BODY_FONT, 11, False, INK)
    # underline value
    pPr = p1._p.get_or_add_pPr()
    pbdr = OxmlElement("w:pBdr")
    bottom = OxmlElement("w:bottom")
    bottom.set(qn("w:val"), "single")
    bottom.set(qn("w:sz"), "4")
    bottom.set(qn("w:space"), "2")
    bottom.set(qn("w:color"), "D9DEEA")
    pbdr.append(bottom)
    pPr.append(pbdr)

p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(70)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("Huffman Studio  ·  v1.0  ·  2026")
set_run_font(r, UI_FONT, 9, False, RGBColor(0x9A, 0xA1, 0xB5))
r = p.add_run("\n完整源码、测试与可执行文件见项目目录 huffman-studio/")
set_run_font(r, BODY_FONT, 8.5, False, RGBColor(0x9A, 0xA1, 0xB5))

# ---------------------------------------------------------------------------
# Abstract
# ---------------------------------------------------------------------------
heading("摘  要", 1)
body("哈夫曼编码是一种依据字符出现频率构造最优前缀码的熵编码方法，"
     "广泛应用于无损数据压缩。本文完成了一套以 C 语言实现的哈夫曼压缩软件："
     "核心层独立于界面，完成频率统计、最优二叉树构造、规范码生成、位流打包、"
     "归档读写、CRC32 校验与解码；应用层使用 Win32 与 GDI+ 构建中文桌面界面，"
     "将压缩率、香农熵、平均码长、哈夫曼树和编码表以可交互的方式呈现。")
body("程序定义了自描述的 HUF1 归档格式，只保存码长表而不保存树结构，"
     "解码端按规范码规则重建前缀码；同时对魔数、版本、重复符号、码长上界、"
     "Kraft 等式、补位和 CRC 进行校验，保证损坏文件被安全拒绝。"
     "在 5 组代表性样本上的测试表明，文本文件可节省 27.39%～46.23% 的空间，"
     "平均码长与香农熵的差距小于 0.06 bit，编码效率超过 98.7%；"
     "随机数据因熵接近 8 bit/byte 而无法压缩，验证了熵编码的理论边界。"
     "核心测试共 2211 项，覆盖边界、随机分布、单 bit 损坏、截断和 8 MiB 性能场景，"
     "全部通过。")
p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(12)
r = p.add_run("关键词：")
set_run_font(r, HEAD_FONT, 10.5, True, INK)
r = p.add_run("哈夫曼编码；无损压缩；最优二叉树；规范码；C 语言；Win32 / GDI+")
set_run_font(r, BODY_FONT, 10.5)

# ---------------------------------------------------------------------------
# TOC
# ---------------------------------------------------------------------------
add_toc()

# ---------------------------------------------------------------------------
# Chapter 1
# ---------------------------------------------------------------------------
heading("1  绪论", 1)
heading("1.1  课题背景与意义", 2)
body("在计算机信息处理中，数据压缩分为有损压缩与无损压缩两类。"
     "文本、源代码、配置文件、日志等数据不允许任何字节丢失，必须使用无损压缩。"
     "哈夫曼编码由 David A. Huffman 于 1952 年提出，是最经典的无损压缩方法之一："
     "它为出现频率高的字节分配短码，为出现频率低的字节分配长码，"
     "并使整棵树的带权路径长度（WPL）最小，因此也称为最优二叉树。")
body("哈夫曼编码不仅是数据结构课程中“树”与“贪心算法”的综合性案例，"
     "也是理解熵、前缀码、编码效率等信息的天然载体。"
     "然而，课堂实验常停留在控制台输出码表，难以直观看到“压缩了多少”“树长什么样”"
     "“编码为什么唯一可解”。本课题希望把算法、文件格式和交互界面结合起来，"
     "做一个既能完成课程设计验收、又真正方便使用的压缩工具。")

heading("1.2  设计目标", 2)
body("本项目的目标分为三个层次：")
bullet("算法正确：实现最优哈夫曼树、规范前缀码、位流打包与严格解码，压缩后可逐字节还原。")
bullet("效果可验证：给出原始大小、归档大小、压缩比、空间节省、香农熵、平均码长和编码效率。")
bullet("操作方便、界面美观：提供文件拖放、一键压缩/解压、树的可视化、编码表、错误提示和快捷键；"
       "界面采用统一的奶油色导航栏与暖白工作区，适配高 DPI 屏幕。")

heading("1.3  开发环境与工具", 2)
body("开发与测试环境如下：Windows 11，MinGW-w64 gcc 16.2，windres；"
     "界面使用 Win32 API 与 GDI+（C 扁平接口），不依赖 EasyX、Qt 或 .NET；"
     "构建脚本为 PowerShell，最终静态链接为单个可执行文件。"
     "测试程序与基准程序均为独立 C 文件，直接链接核心层。")

# ---------------------------------------------------------------------------
# Chapter 2
# ---------------------------------------------------------------------------
heading("2  哈夫曼编码原理", 1)
heading("2.1  前缀码与最优二叉树", 2)
body("前缀码要求任意一个码字都不是另一个码字的前缀，因此解码时不需要分隔符，"
     "也不会产生歧义。把字符放在二叉树的叶子结点上，向左走记 0、向右走记 1，"
     "从根到叶子的路径就是一个前缀码。若叶子 i 的权值为 w_i、深度为 d_i，"
     "则整棵树的带权路径长度为：")
p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("WPL = Σ w_i · d_i")
set_run_font(r, "Cambria Math", 12, False, INK)
body("WPL 等于编码后位流的总位数。哈夫曼树通过贪心构造使 WPL 最小，"
     "从而在“每个符号都必须可唯一解码”的约束下得到最短的平均码长。")

heading("2.2  构造算法", 2)
body("设不同字节集合为 S，|S| = m。构造过程如下：")
bullet("统计每个字节的出现次数，作为叶子结点的权值。")
bullet("把所有结点放入最小堆，每次取出权值最小的两个结点，合并为一个新的内部结点，"
       "权值为二者之和，再放回堆中。")
bullet("重复上述步骤，直到堆中只剩一个结点，它就是根。")
body("当两个权值相等时，程序先比较结点的插入顺序，再比较符号值，"
     "以保证同一输入每次构造出的树完全一致，便于测试与复现。"
     "时间复杂度为 O(m log m)，其中 m ≤ 256。")

heading("2.3  规范哈夫曼编码", 2)
body("直接保存整棵树的指针结构既浪费空间，也不适合跨平台归档。"
     "本项目只保存每个符号的码长，再按“规范码”规则重建码字：")
bullet("统计每个码长 L 对应的符号数量 count[L]。")
bullet("令 code = 0；对 L 从 1 到最大码长：code = (code + count[L-1]) << 1，"
       "然后按符号顺序把当前 code 分配给码长为 L 的符号，每分配一个 code 加 1。")
body("这样得到的码字满足前缀性质，且相同码长内的码字连续。"
     "解码端只需码长表即可重建同一套码字，因此归档中每个符号只占 2 字节"
     "（符号值 + 码长）。")

heading("2.4  压缩效果度量", 2)
body("设符号 i 的概率为 p_i，码长为 L_i，则香农熵、平均码长和编码效率分别为：")
p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
r = p.add_run("H = −Σ p_i log2 p_i        L̄ = Σ p_i L_i        η = H / L̄")
set_run_font(r, "Cambria Math", 11.5, False, INK)
body("熵是理论下界，平均码长越接近熵，编码效率越高。"
     "哈夫曼编码的平均码长满足 H ≤ L̄ < H + 1，"
     "在实际文本中通常只比熵高 0.01～0.06 bit。")

heading("2.5  理论边界", 2)
body("哈夫曼编码的压缩能力来自符号分布的不均匀性。"
     "如果 256 种字节等概率出现，熵为 8 bit/byte，任何前缀码的平均码长都不小于 8，"
     "此时压缩不会带来收益；再加上文件头，归档反而会略微变大。"
     "本项目的随机样本正好验证了这一点：32,768 字节的随机数据压缩后为 33,300 字节，"
     "空间节省为 −1.62%。这不是程序错误，而是熵编码的理论边界。")

# ---------------------------------------------------------------------------
# Chapter 3
# ---------------------------------------------------------------------------
heading("3  系统需求与总体设计", 1)
heading("3.1  功能需求", 2)
body("系统面向课程设计演示与日常小文件压缩，主要功能如下：")
add_table(
    ["编号", "功能", "说明"],
    [
        ["F1", "打开文件", "支持对话框、双工作区拖放和命令行 --open；自动识别普通文件与 .huf 归档"],
        ["F2", "压缩", "构建哈夫曼树，生成 .huf 归档并保存；普通文件可先预览压缩效果"],
        ["F3", "解压", "解析归档、重建规范码、解码、校验 CRC32，并保存为原始文件"],
        ["F4", "统计展示", "原始/归档大小、压缩比、空间节省、熵、平均码长、编码效率、文件头"],
        ["F5", "树可视化", "自适应布局、缩放、平移、悬停查看叶子编码与路径高亮"],
        ["F6", "编码表", "按频率降序显示字节、字符、频率、概率、编码和码长，支持复制"],
        ["F7", "说明与反馈", "关于软件全屏页、Toast、成功/错误对话框、快捷键"],
    ],
    [1.4, 3.0, 11.2],
    caption="表 3-1  功能需求",
    cell_align=[WD_ALIGN_PARAGRAPH.CENTER, WD_ALIGN_PARAGRAPH.LEFT,
                WD_ALIGN_PARAGRAPH.LEFT],
)

heading("3.2  非功能需求", 2)
bullet("易用性：常用操作不超过两次点击；拖放即可打开；错误信息用中文说明原因。")
bullet("美观性：统一的颜色、字号、圆角与间距；压缩概览用图形化方式表达比例。")
bullet("健壮性：拒绝超过 256 MB 的文件；对损坏归档给出明确错误，不崩溃、不越界。")
bullet("性能：8 MiB 数据压缩约 160–170 MiB/s、解压约 85–90 MiB/s；界面动画不阻塞主流程。")
bullet("可移植性：核心层不依赖 Windows，可单独编译为测试程序或命令行工具。")

h33 = heading("3.3  总体架构", 2)
h33.paragraph_format.page_break_before = True
body("程序采用“核心层—应用层—界面层”的分层结构：")
add_table(
    ["层次", "文件", "职责"],
    [
        ["核心层", "huffman.h / huffman.c", "频率统计、建树、规范码、位流、归档、CRC、解码"],
        ["绘图基础", "ui.h / ui.c", "GDI+ 封装：圆角、渐变、阴影、文字、图标、环形图"],
        ["应用层", "app.h / app_internal.h / app.c", "文档状态、文件读写、压缩/解压、对话框、交互状态"],
        ["界面层", "app_ui.c", "侧栏、顶栏、文件卡、三个标签页、弹窗、Toast 的全部绘制"],
        ["窗口层", "main.c", "Win32 窗口、DPI、拖放、键盘、双缓冲、headless 渲染"],
    ],
    [2.2, 5.2, 8.4],
    caption="表 3-2  模块划分",
    cell_align=[WD_ALIGN_PARAGRAPH.CENTER, WD_ALIGN_PARAGRAPH.LEFT,
                WD_ALIGN_PARAGRAPH.LEFT],
)
body("核心层只暴露 C 结构体与函数，不包含 HWND、GDI+ 或任何界面类型；"
     "应用层持有 HufTree 与 HufArchive，负责把算法结果转换为界面所需的文字和布局；"
     "界面层只读应用状态，不直接做文件 I/O。这种划分使核心测试无需启动窗口即可运行。")

heading("3.4  关键流程", 2)
body("压缩流程：读取文件 → 统计频率 → 建树 → 计算码长与统计量 → 生成规范码 → "
     "写文件头 → 按位写入编码 → 保存 .huf → 刷新概览。")
body("解压流程：读取 .huf → 校验魔数/版本/符号表 → 重建规范码 → 构建解码 Trie → "
     "按原始大小逐位解码 → 检查补位与多余字节 → CRC32 校验 → 保存原始文件。"
     "所有步骤在内存中完成，失败时删除不完整的输出文件，避免留下半成品。")

# ---------------------------------------------------------------------------
# Chapter 4
# ---------------------------------------------------------------------------
heading("4  数据结构与核心算法实现", 1)
heading("4.1  核心数据结构", 2)
body("核心层定义了四个主要结构体，分别描述单个编码、树结点、整棵树和归档元数据。")
code_block([
    "typedef struct {",
    "    uint8_t  symbol;   uint8_t  length;",
    "    uint64_t code;     uint64_t freq;",
    "    long double probability;",
    "} HufCode;",
    "",
    "typedef struct HufNode {",
    "    struct HufNode *left, *right, *parent;",
    "    uint64_t weight;  int symbol, depth, order;",
    "    unsigned char bit;",
    "} HufNode;",
], caption="代码 4-1  编码与树结点")
body("HufTree 保存 256 个频率、256 个编码、结点池、根指针以及压缩统计量；"
     "HufArchive 只保存解析出的文件头信息（原始大小、CRC、符号数、码长表），"
     "不持有解码后的数据。这样既减少了界面层的依赖，也便于分别测试。")

heading("4.2  频率统计与最小堆", 2)
body("频率统计只需一次线性扫描。建堆时只为出现过的字节创建叶子，"
     "因此堆的大小最多为 256。堆的比较规则是：先比权值，权值相同比 order，"
     "order 在叶子创建时按符号递增，在内部结点创建时递增，"
     "从而保证构造过程确定、可复现。")
code_block([
    "while (heap_size > 1) {",
    "    HufNode *a = heap_pop(&heap);",
    "    HufNode *b = heap_pop(&heap);",
    "    HufNode *p = new_internal(a->weight + b->weight);",
    "    p->left = a;  p->right = b;",
    "    a->parent = p; b->parent = p;",
    "    a->bit = 0;    b->bit = 1;",
    "    heap_push(&heap, p);",
    "}",
], caption="代码 4-2  合并最小权值结点")

heading("4.3  树的构建与码长计算", 2)
body("树建成后，从根出发做一次迭代 DFS，记录每个结点的深度；"
     "遇到叶子时把深度写入对应符号的码长。使用显式栈而不是递归，"
     "是为了避免极端分布下树很深时耗尽调用栈。程序同时限制最大码长为 63 bit，"
     "超过时拒绝该输入并给出中文错误，避免 64 位码字溢出。")

heading("4.4  规范码生成", 2)
body("规范码生成分为“计数—分配”两步。先统计每个码长的符号数，"
     "再按码长从小到大分配连续码字；由于相同码长的符号按符号值排序，"
     "解码端可以用完全相同的规则重建码表。这样归档中不需要保存树，"
     "也不需要保存每个码字的整数值。")
code_block([
    "for (sym = 0; sym < 256; ++sym)",
    "    if (tree->codes[sym].length)",
    "        ++bl_count[tree->codes[sym].length];",
    "code = 0;  bl_count[0] = 0;",
    "for (bits = 1; bits <= max_len; ++bits) {",
    "    code = (code + bl_count[bits - 1]) << 1;",
    "    next_code[bits] = code;",
    "}",
], caption="代码 4-3  规范码的 next_code 计算")

heading("4.5  位流写入与归档封装", 2)
body("编码器使用 64 位累加器 acc 和位数 nbits：每编码一个符号，"
     "把 code 左移后按位并入 acc；当 nbits ≥ 8 时输出一个字节。"
     "所有位按 MSB-first 写入，最后一个字节不足 8 位时补 0。"
     "文件头固定 20 字节，之后是 2n 字节的码长表，最后是位流。"
     "空文件只写文件头；单符号文件写入 1 bit 的 0，解码端按原始大小截断。")

heading("4.6  解码与校验", 2)
body("解码端先解析并校验文件头：魔数必须为 HUF1，版本必须为 1，"
     "符号数不得超过 256，符号不得重复，码长必须在 1～63 之间，"
     "并且所有码长必须满足 Kraft 等式（单符号情况单独处理）。"
     "校验通过后，用码长表重建规范码，再构建一棵二叉解码 Trie。"
     "读取位流时沿 Trie 下行，到达叶子就输出一个字节，直到输出原始大小个字节。")
body("解码结束后还要做三项检查：剩余补位必须全为 0；不得存在多余的完整字节；"
     "输出数据的 CRC32 必须与文件头一致。任何一项失败都返回错误，"
     "而不是把损坏的数据交给用户。")

heading("4.7  复杂度分析", 2)
body("设输入长度为 N，不同字节数为 m（m ≤ 256）。"
     "频率统计 O(N)，建堆 O(m)，合并 O(m log m)，码长与规范码 O(m + Lmax)，"
     "编码 O(N + 输出位数)，解码 O(输出位数)。"
     "总时间复杂度 O(N + m log m)，空间复杂度 O(N + m)。"
     "由于 Huffman 树是满二叉树，m 个叶子对应 2m−1 个结点，"
     "结点池可以一次性分配，避免频繁 malloc。")

# ---------------------------------------------------------------------------
# Chapter 5
# ---------------------------------------------------------------------------
heading("5  归档文件格式", 1)
heading("5.1  设计考虑", 2)
body("归档格式需要在“体积小”“解析快”“可校验”“可扩展”之间取舍。"
     "本项目不保存树结构，只保存每个符号的码长，解码端用规范码规则重建；"
     "这样每个符号只占 2 字节，且格式与具体建树顺序无关。"
     "文件头固定 20 字节，便于快速判断与预览。")

heading("5.2  字段定义", 2)
add_table(
    ["偏移", "长度", "字段", "说明"],
    [
        ["0", "4", "magic", "ASCII “HUF1”"],
        ["4", "8", "original_size", "原始文件字节数，小端序"],
        ["12", "4", "crc32", "原始数据的 CRC32"],
        ["16", "2", "symbol_count", "实际使用的符号数 n（0～256）"],
        ["18", "2", "version", "格式版本，当前为 1"],
        ["20", "2n", "table", "每个符号 {uint8 symbol, uint8 length}"],
        ["20+2n", "变长", "payload", "MSB-first 位流，末尾补 0"],
    ],
    [1.8, 2.0, 3.2, 8.6],
    caption="表 5-1  HUF1 归档格式",
    cell_align=[WD_ALIGN_PARAGRAPH.CENTER, WD_ALIGN_PARAGRAPH.CENTER,
                WD_ALIGN_PARAGRAPH.LEFT, WD_ALIGN_PARAGRAPH.LEFT],
)
body("所有整数均为小端序。文件头长度 = 20 + 2n 字节；"
     "例如中文样本 n = 85，文件头为 20 + 170 = 190 字节，"
     "与基准程序输出的 header 190 B 一致。")

heading("5.3  解码流程", 2)
body("解码分为“元数据校验”和“位流解码”两个阶段。"
     "元数据阶段只读取文件头，不分配原始大小的缓冲区，"
     "因此可以在打开归档时快速展示压缩统计；真正解压时再校验 Kraft 等式、"
     "重建码表并分配输出缓冲区。")
body("位流解码使用 Trie：每个结点有两个子指针，叶结点保存符号值。"
     "对每一位，从当前结点走向 0/1 分支；若走到空指针，说明码流非法；"
     "若走到叶子，输出符号并回到根。输出达到 original_size 后停止，"
     "再检查剩余位是否全 0、是否还有未消费的完整字节。")

heading("5.4  健壮性设计", 2)
bullet("长度检查：任何字段读取前都确认剩余字节足够，避免越界。")
bullet("重复符号检查：码长表中同一个符号出现两次即拒绝。")
bullet("Kraft 校验：Σ 2^(−L_i) 必须等于 1（单符号除外），否则不是完整前缀码。")
bullet("补位检查：最后一个字节中超出原始位数的位必须为 0。")
bullet("CRC32：解码结果与文件头中的 CRC 不一致时拒绝输出。")
bullet("资源上限：原始大小超过 256 MB 时拒绝，防止恶意文件导致内存耗尽。")

# ---------------------------------------------------------------------------
# Chapter 6
# ---------------------------------------------------------------------------
heading("6  软件界面与交互设计", 1)
heading("6.1  设计风格", 2)
body("界面采用左侧奶油色导航栏 + 右侧暖白工作区的布局，整体按商业桌面软件"
     "的层级组织：固定的品牌与状态区、明确的任务入口、低饱和的卡片与柔和阴影。"
     "主色为陶土红 #B55239，辅助色为赭石橙 #C77C3A，强调色为琥珀 #E0A458，"
     "成功色为绿色 #3A7C5C，危险色为砖红 #AC4A38；背景为 #F8F4EE，"
     "卡片为白色圆角矩形，导航栏为 #FBF3E9 到 #F8F4EE 的竖向渐变。"
     "字体使用微软雅黑 UI，代码与数字使用 Cascadia Mono / Consolas。"
     "树页使用暖白画布配陶土红枝干，与整体保持同一色系；所有尺寸以 96 DPI "
     "的逻辑像素设计，再按实际 DPI 缩放。")

heading("6.2  页面结构", 2)
body("启动后进入中央工作区：左侧导航只保留“压缩工作台 / 关于软件”，"
     "顶部是品牌、页面标题和“本地处理 · 无上传”状态；原先集中在上右角的"
     "打开/压缩/解压按钮已移入工作区。工作区由两张并排任务卡组成：左侧压缩、"
     "右侧解压。每张卡片包含步骤说明、虚线拖放区、主按钮和大小限制；把文件"
     "拖入虚线框并松开，即按对应任务自动执行，同时保留“选择文件 / 选择归档”"
     "的打开入口。加载文档后，文件信息卡、标签栏和右侧上下文操作出现；"
     "三个标签页使用滑动指示器。侧栏底部的隐私卡与版本号保持固定。")
add_figure("01-workbench.png", "图 6-1  中央工作区：压缩/解压双任务卡与虚线拖放区", 6.15)

heading("6.3  压缩概览", 2)
body("概览页左侧是压缩结果卡片：环形图显示空间节省比例，中间是百分比，"
     "右侧是原始大小、归档大小、压缩比和编码效率。"
     "下方用三条对比条展示固定 8 bit、Huffman 平均码长和香农熵下界，"
     "让“离理论极限还有多远”一目了然。"
     "右侧是编码分析卡片和高频字节 TOP 5，后者用横向条形图表示频率。")
add_figure("02-overview.png", "图 6-2  压缩概览：27.39% 空间节省与编码效率 99.43%", 6.15)
body("概览底部的提示会根据数据动态生成：文本文件显示“高频字节拿到了更短的编码”，"
     "随机文件则提示“分布接近均匀，压缩收益有限”，避免用户误解负压缩率。")

heading("6.4  哈夫曼树可视化", 2)
body("树页采用暖白画布与放射状布局：根位于中心，叶子均匀分布在椭圆外圈，"
     "内部结点按深度落在中间环上，边沿角度和半径插值成贝塞尔曲线。"
     "画布叠加点阵、中心柔光、12 条辐条和多层琥珀色导引环，"
     "形成空间纵深；枝干从根部的深陶土红 #92422A 渐变到叶片的琥珀 #C4762C，"
     "先铺一层极淡的柔光再画细线，浅色背景下依然清晰。"
     "节点带白色外圈、陶土红核心与高光，根节点使用多层光环与“根”徽标。"
     "默认只标注频率最高的 5 个字节（小文件为 10 个），其余叶子以发光圆点呈现；"
     "悬停叶子会高亮完整路径，并在浮层显示字节、频率、码长和编码。"
     "画布支持滚轮缩放、拖动平移和“自适应”复位。")
add_figure("03-tree-detail.png", "图 6-3  哈夫曼树：放射布局、TOP 5 高亮与路径提示", 6.15)

heading("6.5  编码表", 2)
body("编码表按频率降序排列，列为字节、字符、频率、概率、编码和码长。"
     "编码用等宽字体逐位绘制，0 和 1 使用不同的颜色，便于观察前缀关系；"
     "字符列对可打印 ASCII 直接显示，对空格、换行等控制字符使用中文名称。"
     "表体使用虚拟滚动，只绘制可见行；底部显示符号总数和“Ctrl+C 复制”提示。"
     "复制内容为 TSV，可直接粘贴到 Excel 或论文中。")
add_figure("04-table.png", "图 6-4  编码表：频率、概率、规范码与码长", 6.15)

heading("6.6  归档模式与关于页", 2)
body("打开 .huf 文件时，程序先解析文件头并解压到内存，校验 CRC 后再展示，"
     "因此概览中的“归档大小”“原始大小”与真实文件一致。"
     "此时标签栏右侧的动作变为“解压文件”，文件类型标签变为“HUF 归档”，"
     "路径下方显示“已解压预览 · 归档 25.7 KB · 85 种符号”。"
     "“关于软件”不再是弹窗，而是覆盖整个窗口的独立页面：暖色品牌区、"
     "返回按钮、版本号，以及“关于这个项目 / 核心能力 / 技术实现 / 数据与隐私”"
     "四张说明卡和标签组；它与文档工作区互斥，关闭后回到原页面。"
     "压缩或解压成功后弹出结果对话框，显示输出路径和大小，并提供"
     "“在资源管理器中显示”。")
add_figure("05-archive.png", "图 6-5  归档模式：解压为主操作，统计来自归档元数据", 6.15)

heading("6.7  高 DPI 与无窗口渲染", 2)
body("main.c 在进程启动时启用 Per-Monitor V2 DPI 感知，创建窗口前查询工作区，"
     "把初始客户区限制在屏幕内；绘制时通过 GDI+ 世界变换统一缩放，"
     "避免手工乘以缩放因子。所有绘制先落到内存位图，再一次性 BitBlt，"
     "消除闪烁。")
body("为了批量生成课程设计插图，程序支持 --render 参数：不创建窗口，"
     "直接创建同样尺寸的位图，调用同一套 app_render，再保存为 PNG。"
     "这样文档中的截图与真实界面完全一致，也方便回归测试布局。")

# ---------------------------------------------------------------------------
# Chapter 7
# ---------------------------------------------------------------------------
heading("7  测试与结果分析", 1)
heading("7.1  测试方法", 2)
body("测试分为三层：核心单元测试、归档损坏测试和端到端基准测试。"
     "单元测试使用一个轻量的 CHECK 宏累计断言数，失败时打印文件、行号和表达式；"
     "基准测试对每个样本执行“压缩 → 写归档 → 重新解析 → 解压 → memcmp”，"
     "任何一步失败都会使进程返回非零。")
body("核心测试覆盖：CRC32 已知向量；空文件、单字节、全 0、全部 256 种字节；"
     "前缀码性质、规范码性质、Kraft 等式与树的最优性；已知文本的压缩率；"
     "300 组随机频率分布 fuzz；每一个单 bit 损坏、每一种截断、尾部多余字节；"
     "8 MiB 数据的性能。")

heading("7.2  单元测试结果", 2)
body("在 gcc 16.2 -O2 下，测试程序输出：")
code_block([
    "test_crc32 ....................... ok",
    "test_edge_cases ................... ok",
    "test_tree_properties .............. ok",
    "test_entropy_and_optimality ....... ok",
    "test_archive_validation ........... ok",
    "test_fuzz (300 distributions) ..... ok",
    "test_large_performance ............ ok",
    "2211 checks, 0 failure(s)",
], caption="代码 7-1  核心测试输出（节选）")
body("所有单 bit 损坏和截断都被拒绝，说明解析器的边界检查、Kraft 校验、"
     "补位检查和 CRC 校验共同构成了可靠的防线。")

heading("7.3  压缩基准", 2)
body("5 组代表性样本的压缩结果如下（均为完整归档，包含文件头）：")
add_table(
    ["文件", "原始", "归档", "节省", "熵 H", "平均码长", "效率", "树深"],
    [
        ["chinese.txt", "36,278", "26,340", "27.39%", "5.73", "5.77", "99.43%", "11"],
        ["english.txt", "20,646", "11,102", "46.23%", "4.24", "4.27", "99.33%", "10"],
        ["repeated.txt", "110,700", "65,111", "41.18%", "4.64", "4.70", "98.76%", "7"],
        ["source.c", "24,633", "15,663", "36.41%", "4.96", "4.98", "99.54%", "14"],
        ["random.bin", "32,768", "33,300", "−1.62%", "7.99", "8.00", "99.93%", "8"],
    ],
    [2.5, 1.9, 1.9, 1.7, 1.5, 1.8, 1.6, 1.2],
    caption="表 7-1  压缩基准（单位：字节；效率 = 熵 / 平均码长）",
    font_size=8.5,
)
add_figure("09-benchmark.png", "图 7-1  各样本的空间节省比例；随机数据为负值", 5.9)
body("文本类样本节省 27.39%～46.23%，其中英文文本的符号分布最不均匀，收益最高；"
     "中文样本的 UTF-8 字节种类多、分布较分散，收益相对低一些。"
     "随机样本的熵为 7.99 bit/byte，平均码长 8.00，已经接近理论上限，"
     "因此压缩后反而增加 532 字节的文件头开销。")

heading("7.4  性能", 2)
body("8 MiB 测试数据（约 290 万字节的重复模式）压缩 0.049 s，约 163 MiB/s；"
     "解压 0.091 s，约 88 MiB/s。编码与解码均为单遍位操作，"
     "没有逐位 malloc，性能主要受内存带宽和位流分支影响。"
     "对于课程设计规模的文件，界面上的压缩/解压操作通常在几十毫秒内完成。")

heading("7.5  结果分析", 2)
body("实验验证了三点：第一，哈夫曼编码确实能达到接近熵的理论压缩率，"
     "平均码长只比熵高 0.01～0.06 bit；第二，压缩收益完全取决于符号分布，"
     "对均匀随机数据无能为力；第三，固定文件头对小文件不友好，"
     "因此程序在统计中单独显示“文件头”大小，帮助用户理解真实开销。")
body("从工程角度看，规范码 + 码长表的方案显著简化了归档格式；"
     "严格的头部校验和 CRC32 使程序可以安全地处理损坏文件；"
     "核心层与界面层分离，使 2211 项测试可以在没有窗口的环境下运行。")

# ---------------------------------------------------------------------------
# Chapter 8
# ---------------------------------------------------------------------------
heading("8  总结与展望", 1)
heading("8.1  完成的工作", 2)
bullet("实现完整的哈夫曼压缩/解压核心：频率统计、最小堆建树、规范码、位流、归档、CRC。")
bullet("设计并实现 HUF1 归档格式，支持空文件、单符号文件和任意 256 种字节分布。")
bullet("完成一套中文桌面界面：概览、树、编码表、归档模式、原理弹窗、Toast 和快捷键。")
bullet("建立 2211 项自动化测试与 5 组端到端基准，验证正确性、鲁棒性和压缩效果。")
bullet("完成构建脚本、应用图标、版本信息、高 DPI 适配和无窗口截图工具。")

heading("8.2  不足与改进", 2)
body("当前版本仍有以下改进空间：")
bullet("大文件的树可视化默认只标注高频叶子，后续可以加入按频率剪枝、"
       "分层展开或叶子搜索定位，让 85 个以上叶子的树也能快速找到任意字节。")
bullet("压缩/解压目前是同步操作，处理数百 MB 文件时界面会短暂无响应；"
       "可以改为工作线程 + 进度条，并支持取消。")
bullet("归档格式尚未保存原始文件名和修改时间；后续可增加可选扩展块，"
       "并在解压时恢复文件名。")
bullet("可以增加命令行模式（compress/decompress），便于脚本批量处理；"
       "核心层已经具备这个能力，只需补充参数解析。")
body("总体而言，本课题完成了从算法、文件格式到交互界面的完整闭环，"
     "既满足课程设计对“用 C 实现并验证压缩效果”的要求，"
     "也提供了一个可以直接演示、可以继续扩展的桌面软件。")

# ---------------------------------------------------------------------------
# References
# ---------------------------------------------------------------------------
heading("参考文献", 1)
refs = [
    "[1] 严蔚敏, 吴伟民. 数据结构（C 语言版）[M]. 北京: 清华大学出版社, 2018.",
    "[2] Huffman D A. A Method for the Construction of Minimum-Redundancy Codes[J]. "
    "Proceedings of the IRE, 1952, 40(9): 1098-1101.",
    "[3] 王卫东. 数据结构课程设计案例教程[M]. 北京: 人民邮电出版社, 2016.",
    "[4] Salomon D, Motta G. Handbook of Data Compression[M]. 5th ed. London: Springer, 2010.",
    "[5] Microsoft. GDI+ Reference[EB/OL]. https://learn.microsoft.com/windows/win32/gdiplus, 2026.",
    "[6] RFC 1951. DEFLATE Compressed Data Format Specification version 1.3[S]. 1996.",
]
for ref in refs:
    p = doc.add_paragraph()
    p.paragraph_format.left_indent = Cm(0.8)
    p.paragraph_format.first_line_indent = Cm(-0.8)
    p.paragraph_format.space_after = Pt(4)
    p.paragraph_format.line_spacing = 1.4
    p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    r = p.add_run(ref)
    set_run_font(r, BODY_FONT, 9.5)

# ---------------------------------------------------------------------------
# Appendix
# ---------------------------------------------------------------------------
heading("附录 A  构建、运行与截图命令", 1)
body("在项目根目录执行：")
code_block([
    "cd D:\\Study\\DSH\\huffman-studio",
    ".\\build.ps1            # 生成 dist\\huffman_studio.exe",
    ".\\build.ps1 -Test      # 编译并运行 2211 项核心测试",
    ".\\build.ps1 -Run       # 构建后启动程序",
    "",
    "# 无窗口渲染（用于文档截图）",
    ".\\dist\\huffman_studio.exe --render out.png --demo --tab 0",
    ".\\dist\\huffman_studio.exe --render out.png --open samples\\chinese.txt --tab 2",
], caption="代码 A-1  常用命令")
body("若 gcc 不在 PATH，可使用 .\\build.ps1 -Gcc \"D:\\path\\to\\gcc.exe\"。"
     "程序为静态链接的单个 Windows 可执行文件，不需要额外运行库。")

heading("附录 B  快捷键", 1)
add_table(
    ["快捷键", "功能", "快捷键", "功能"],
    [
        ["Ctrl+O", "打开文件", "Ctrl+S", "保存/导出"],
        ["Ctrl+D", "载入示例", "Ctrl+C", "复制编码表"],
        ["Ctrl+1", "压缩概览", "Ctrl+2", "哈夫曼树"],
        ["Ctrl+3", "编码表", "F1", "关于软件"],
        ["Esc", "关闭弹窗", "鼠标滚轮", "树缩放 / 表格滚动"],
    ],
    [2.4, 5.0, 2.4, 5.2],
    caption="表 B-1  快捷键",
    cell_align=[WD_ALIGN_PARAGRAPH.CENTER, WD_ALIGN_PARAGRAPH.LEFT,
                WD_ALIGN_PARAGRAPH.CENTER, WD_ALIGN_PARAGRAPH.LEFT],
)
body("报告中的界面截图由程序自身的 --render 模式生成，"
     "与用户实际看到的界面一致；样本、归档和基准程序均保存在项目目录中，"
     "便于复现实验。")

# Core properties.
doc.core_properties.title = "哈夫曼编码压缩软件的设计与实现"
doc.core_properties.author = "Huffman Studio"
doc.core_properties.subject = "数据结构课程设计"
doc.core_properties.keywords = "哈夫曼编码, 数据压缩, 最优二叉树, C语言, Win32, GDI+"

doc.save(OUT)
print("saved", OUT)
