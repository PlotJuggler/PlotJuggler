#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Regenerate the Chinese UI font embedded in the browser build.

The browser has no system font fallback, so the WebAssembly build embeds a
subset of Noto Sans SC: every character used by the zh_CN and zh_TW catalogs
(including Qt's merged qtbase_zh_CN.qm and qtbase_zh_TW.qm catalogs), the
hardcoded language-selector endonyms, the 3,755 common GB2312 level-1 hanzi
(so Chinese series and file names render too), and CJK punctuation. It also
embeds a subset of Noto Sans Symbols 2 for the menu separator glyph. Rerun
after a catalog refresh adds new characters:

  python3 scripts/make_cjk_font_subset.py /path/to/NotoSansSC-Regular.otf \
      --symbols-source /path/to/NotoSansSymbols2-Regular.ttf

Sources:
  - NotoSansSC-Regular.otf from https://github.com/notofonts/noto-cjk (Sans/SubsetOTF/SC)
  - NotoSansSymbols2-Regular.ttf from https://github.com/google/fonts (ofl/notosanssymbols2)
Needs fontTools.
"""
from __future__ import annotations

import argparse
import re
import struct
import unicodedata
from pathlib import Path
import xml.etree.ElementTree as ET

from fontTools import subset
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[1]
CATALOGS = [ROOT / f'pj_app/translations/plotjuggler4_{language}.ts' for language in ('zh_CN', 'zh_TW')]
OUTPUT = ROOT / 'resources/fonts/NotoSansSC/NotoSansSC-Subset.otf'
SYMBOL_OUTPUT = ROOT / 'resources/fonts/NotoSansSymbols2/NotoSansSymbols2-Subset.ttf'
LATIN = ROOT / 'resources/fonts/PlotJugglerSans/PlotJugglerSans-Regular.ttf'
ENDONYMS = '中文简体繁體'
# Keep the WASM shaping probe's sample glyphs (pj_app/tests/wasm_acceptance_probes.inc) covered even when catalog
# wording avoids a character (e.g. Taiwan Traditional prefers 建立/按一下 over 創建/點擊).
PROBE_GLYPHS = '简体中文点击补丁创建繁體中文點擊補丁創建▸'
_QM_MAGIC = b'\x3c\xb8\x64\x18\xca\xef\x9c\x95\xcd\x21\x1c\xbf\x60\xa1\xbd\xdd'
_QM_TAG_MESSAGES = 0x69
_QM_ENTRY_END = 0x01
_QM_ENTRY_TRANSLATION = 0x03


def cmap(path: Path) -> set[int]:
    with TTFont(path) as font:
        return set(font.getBestCmap())


def required_codepoints(text: str) -> set[int]:
    # Control/format characters affect layout, not glyph coverage. Keep all
    # printable catalog characters (including unassigned ones if actually used).
    return {ord(c) for c in text if unicodedata.category(c) not in ('Cc', 'Cf')}


def check_coverage(text: str, fonts: list[Path]) -> None:
    covered = set().union(*(cmap(path) for path in fonts))
    missing = required_codepoints(text) - covered
    if missing:
        raise ValueError('Missing catalog glyphs: ' + ', '.join(
            f'U+{cp:04X} {chr(cp)}' for cp in sorted(missing)))


def qm_translations(path: Path) -> str:
    """Extract all translation strings from a Qt binary .qm catalog."""
    data = path.read_bytes()
    if data[:len(_QM_MAGIC)] != _QM_MAGIC:
        raise ValueError(f'Not a Qt .qm file: {path}')
    pos = len(_QM_MAGIC)
    messages = b''
    while pos + 5 <= len(data):
        tag = data[pos]
        length = struct.unpack_from('>I', data, pos + 1)[0]
        pos += 5
        if pos + length > len(data):
            raise ValueError(f'Truncated Qt .qm section in {path}')
        if tag == _QM_TAG_MESSAGES:
            messages = data[pos:pos + length]
            break
        pos += length
    if not messages:
        return ''
    texts: list[str] = []
    idx = 0
    while idx < len(messages):
        tag = messages[idx]
        idx += 1
        if tag == _QM_ENTRY_END:
            continue
        if idx + 4 > len(messages):
            raise ValueError(f'Truncated Qt .qm message entry in {path}')
        length = struct.unpack_from('>I', messages, idx)[0]
        idx += 4
        if length == 0xFFFFFFFF:
            continue
        if idx + length > len(messages):
            raise ValueError(f'Truncated Qt .qm message payload in {path}')
        payload = messages[idx:idx + length]
        idx += length
        if tag == _QM_ENTRY_TRANSLATION:
            texts.append(payload.decode('utf-16-be'))
    return ''.join(texts)


def default_qt_qms() -> list[Path]:
    """Locate pinned Qt's qtbase_zh_{CN,TW}.qm files under .qt/ when installed."""
    versions = ROOT / 'versions.env'
    if not versions.is_file():
        return []
    match = re.search(r'^PJ_QT_VERSION=["\']?([^\s"\']+)', versions.read_text(encoding='utf-8'), re.MULTILINE)
    if not match:
        return []
    qt_dir = ROOT / '.qt' / match.group(1)
    if not qt_dir.is_dir():
        return []
    found: list[Path] = []
    for language in ('zh_CN', 'zh_TW'):
        matches = sorted(qt_dir.glob(f'*/translations/qtbase_{language}.qm'))
        if matches:
            found.append(matches[0])
    return found


def save_subset(source: Path, output: Path, codepoints: set[int], *, horizontal_only: bool = False) -> None:
    options = subset.Options()
    options.ignore_missing_unicodes = False
    options.name_IDs = ['*']
    options.notdef_outline = True
    if horizontal_only:
        options.layout_features = ['locl', 'ccmp', 'rlig', 'liga', 'clig', 'calt', 'kern', 'mark', 'mkmk']
        options.drop_tables += ['vmtx', 'vhea', 'VORG', 'BASE']
    else:
        options.layout_features = ['*']
    font = subset.load_font(str(source), options)
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=codepoints)
    subsetter.subset(font)
    output.parent.mkdir(parents=True, exist_ok=True)
    subset.save_font(font, str(output), options)
    print(f'{output.relative_to(ROOT)}: {len(cmap(output))} covered codepoints, '
          f'{output.stat().st_size} bytes')


def gb2312_level1() -> str:
    """Rows 16-55 of GB2312 hold the 3,755 most common hanzi."""
    chars = []
    for row in range(0xB0, 0xD8):
        for cell in range(0xA1, 0xFF):
            try:
                chars.append(bytes((row, cell)).decode('gb2312'))
            except UnicodeDecodeError:
                pass
    return ''.join(chars)


def catalog_text(extra_qms: list[Path] | None = None) -> str:
    parts = [ENDONYMS, PROBE_GLYPHS]
    for catalog in CATALOGS:
        for translation in ET.parse(catalog).getroot().iter('translation'):
            if translation.get('type') in ('obsolete', 'vanished'):
                continue
            parts.append(''.join(translation.itertext()))
    for qm in extra_qms or []:
        parts.append(qm_translations(qm))
    return ''.join(parts)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source', nargs='?', type=Path, help='NotoSansSC-Regular.otf')
    parser.add_argument('--symbols-source', type=Path, help='NotoSansSymbols2-Regular.ttf')
    parser.add_argument('--qm', type=Path, action='append',
                        help='Qt .qm catalog to include in coverage/subsetting (repeatable; defaults to pinned qtbase_zh_{CN,TW}.qm when present)')
    parser.add_argument('--check', action='store_true', help='Check committed fonts against current catalogs')
    args = parser.parse_args()
    qms = args.qm if args.qm else default_qt_qms()
    catalog = catalog_text(qms)
    if args.check:
        check_coverage(catalog, [LATIN, OUTPUT, SYMBOL_OUTPUT])
        scope = f' (including {len(qms)} .qm catalog(s))' if qms else ''
        print(f'All printable catalog characters covered by bundled fonts{scope}')
        return 0
    if args.source is None or args.symbols_source is None:
        parser.error('generation requires source and --symbols-source')
    if not qms:
        parser.error('generation requires qtbase_zh_CN.qm and qtbase_zh_TW.qm (pass --qm or install pinned Qt in .qt/)')
    punctuation = ''.join(map(chr, range(0x3000, 0x3040))) + ''.join(map(chr, range(0xFF00, 0xFFF0))) + '“”‘’…—·'
    latin_cmap = cmap(LATIN)
    source_cmap = cmap(args.source)
    check_coverage(catalog, [LATIN, args.source, args.symbols_source])
    required = required_codepoints(catalog + gb2312_level1())
    # Optional ranges contain unassigned scalars and Hangul filler; they are not
    # catalog requirements. Never silently discard a required glyph.
    requested = required | {ord(c) for c in punctuation}
    save_subset(args.source, OUTPUT, {cp for cp in requested & source_cmap if cp > 0x7F}, horizontal_only=True)
    save_subset(args.symbols_source, SYMBOL_OUTPUT, required - latin_cmap - source_cmap)
    check_coverage(catalog, [LATIN, OUTPUT, SYMBOL_OUTPUT])
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
