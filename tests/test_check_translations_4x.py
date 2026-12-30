#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Focused negative cases for the catalog guard; no Qt installation required."""
import os
import unittest
from pathlib import Path
from subprocess import CompletedProcess
from tempfile import TemporaryDirectory
from unittest.mock import patch
import xml.etree.ElementTree as ET

from check_translations_4x import (
    EXIT_INCOMPLETE,
    catalog_messages,
    check_translation,
    compare_sources,
    extract,
    main as checker_main,
    production_sources,
    validate,
)


class TranslationGuardTest(unittest.TestCase):
    """A broken translation must not pass merely because lrelease accepts it."""

    def catalog(self, translation: str, numerus: bool = False) -> ET.Element:
        root = ET.Element('TS', version='2.1', language='zh_CN', sourcelanguage='en_US')
        context = ET.SubElement(root, 'context')
        ET.SubElement(context, 'name').text = 'PJ::Example'
        message = ET.SubElement(context, 'message', {'numerus': 'yes'} if numerus else {})
        ET.SubElement(message, 'source').text = '%n sources' if numerus else 'Hello %1'
        message.append(ET.fromstring(translation))
        return root

    def test_production_sources_exclude_demo_and_probe_trees(self) -> None:
        with TemporaryDirectory() as directory:
            root = Path(directory)
            for subdir in ('src', 'demo', 'demos', 'wasm_probe', 'tests', 'build-fixture'):
                source = root / 'pj_example' / subdir / 'example.cpp'
                source.parent.mkdir(parents=True)
                source.write_text('void example() {}', encoding='utf-8')
            with patch('check_translations_4x.ROOT', root):
                sources, _ = production_sources()
            self.assertEqual(sources, [root / 'pj_example/src/example.cpp'])

    def test_refresh_preserves_catalog_target_language(self) -> None:
        with TemporaryDirectory() as directory:
            scratch = Path(directory)
            catalog = scratch / 'catalog.ts'
            catalog.write_text('<TS version="2.1" language="zh_TW"/>', encoding='utf-8')
            with patch('check_translations_4x.subprocess.run') as run:
                run.return_value.returncode = 0
                run.return_value.stderr = ''
                extract('lupdate', catalog, scratch)
                command = run.call_args.args[0]
            self.assertEqual(command[command.index('-target-language') + 1], 'zh_TW')

    def test_managed_catalog_rejects_swapped_language_before_refresh(self) -> None:
        with TemporaryDirectory() as directory:
            root = self.catalog('<translation>你好 %1</translation>')
            for name, language in (('zh_TW', 'zh_CN'), ('zh_CN', 'zh_TW')):
                catalog = Path(directory) / f'plotjuggler4_{name}.ts'
                root.set('language', language)
                ET.ElementTree(root).write(catalog)

                def extract_source(_lupdate, output, _scratch):
                    if output != catalog:
                        ET.ElementTree(root).write(output)

                first = Path(directory) / f'plotjuggler4_{language}.ts'
                ET.ElementTree(root).write(first)
                batch = ['--update-ts', '--catalog', str(first)]
                for options in (['--catalog-only'], [], ['--update-ts'], batch):
                    argv = ['check', *options, '--catalog', str(catalog)]
                    with self.subTest(name=name, options=options), patch('sys.argv', argv), \
                         patch('check_translations_4x.find_lupdate', return_value='lupdate'), \
                         patch('check_translations_4x.extract', side_effect=extract_source) as refresh:
                        self.assertEqual(checker_main(), 1)
                        if '--update-ts' in options:
                            refresh.assert_not_called()

    def test_refresh_sets_language_for_missing_catalog(self) -> None:
        with TemporaryDirectory() as directory:
            scratch = Path(directory)
            with patch('check_translations_4x.ROOT', scratch), patch('check_translations_4x.subprocess.run') as run:
                run.return_value = CompletedProcess([], 0, stdout='', stderr='')
                for name, expected in (('plotjuggler4_zh_TW.ts', 'zh_TW'), ('custom.ts', 'zh_CN')):
                    with self.subTest(name=name):
                        extract('lupdate', scratch / name, scratch)
                        command = run.call_args.args[0]
                        self.assertEqual(command[command.index('-target-language') + 1], expected)

    def test_relative_catalog_and_lupdate_use_the_callers_directory(self) -> None:
        temporary = TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(temporary.name)
        caller = Path.cwd()
        repo = caller / 'repo'
        repo.mkdir()
        tool = Path('bin/lupdate.exe')
        tool.parent.mkdir()
        tool.touch()
        catalog = Path('custom.ts')

        def lupdate(command, *, cwd, **kwargs):
            self.assertEqual(cwd, repo)
            output = Path(command[-1])
            self.assertEqual((Path(command[0]), output), (caller / tool, caller / catalog))
            ET.ElementTree(self.catalog('<translation>你好 %1</translation>')).write(cwd / output)
            return CompletedProcess(command, 0, stdout='', stderr='')

        argv = ['check', '--update-ts', '--catalog', str(catalog), '--lupdate', str(tool)]
        with patch('sys.argv', argv), patch('check_translations_4x.ROOT', repo), \
             patch('check_translations_4x.shutil.which', return_value=str(tool)), \
             patch('check_translations_4x.subprocess.run', side_effect=lupdate):
            self.assertEqual(checker_main(), 0)
        self.assertTrue(catalog.is_file())
        self.assertFalse((repo / catalog).exists())

    def test_repeated_placeholders_are_counted(self) -> None:
        self.assertTrue(check_translation('Source %1 of %2: %1', '数据源 %1 / %2'))
        self.assertFalse(check_translation('Source %1 of %2: %1', '数据源 %1 / %2：%1'))

    def test_localized_and_numerus_placeholders_stay_distinct(self) -> None:
        self.assertTrue(check_translation('%L1 / %n', '%1 / %n'))
        self.assertFalse(check_translation('%L1 / %n', '%L1 / %n'))

    def test_links_and_attributes_cannot_change(self) -> None:
        self.assertFalse(check_translation('<a href="%1">Open</a>', '<a href="%1">打开</a>'))
        self.assertTrue(check_translation('<a href="%1">Open</a>', '<a href="https://example.com">打开 %1</a>'))

    def test_void_tags_and_literal_xml_names(self) -> None:
        self.assertFalse(check_translation('Hello<br>world', '你好<br>世界'))
        self.assertFalse(check_translation('Missing <root> element', '缺少 <root> 元素'))
        self.assertTrue(check_translation('Missing <root> element', '缺少 <根> 元素'))

    def test_incorrect_nesting_fails(self) -> None:
        self.assertTrue(check_translation('<b><i>Text</i></b>', '<b><i>文字</b></i>'))

    def test_empty_translation_fails(self) -> None:
        self.assertTrue(validate(self.catalog('<translation/>'))[1])

    def test_unfinished_translation_only_warns(self) -> None:
        _messages, errors, warnings, _stats = validate(self.catalog('<translation type="unfinished">你好 %1</translation>'))
        self.assertFalse(errors)
        self.assertTrue(warnings)

    def test_chinese_requires_one_plural_form(self) -> None:
        correct = '<translation><numerusform>%n 个数据源</numerusform></translation>'
        self.assertFalse(validate(self.catalog(correct, numerus=True))[1])
        wrong = '<translation><numerusform>%n 个</numerusform><numerusform>%n 个</numerusform></translation>'
        self.assertTrue(validate(self.catalog(wrong, numerus=True))[1])

    def test_traditional_catalog_uses_the_same_safety_checks(self) -> None:
        root = self.catalog('<translation>你好 %1</translation>')
        root.set('language', 'zh_TW')
        self.assertFalse(validate(root)[1])
        root.find('context/message/translation').text = '你好'
        self.assertTrue(validate(root)[1])

    def test_wrong_context_is_missing_and_stale(self) -> None:
        root = self.catalog('<translation>你好 %1</translation>')
        messages = catalog_messages(root)
        root.find('context/name').text = 'PJ::Other'
        expected = catalog_messages(root)
        missing, stale = compare_sources(messages, expected)
        self.assertEqual({key[0] for key in missing}, {'PJ::Other'})
        self.assertEqual({key[0] for key in stale}, {'PJ::Example'})
        self.assertEqual(compare_sources(expected, expected), (set(), set()))

    def test_duplicate_context_key_fails(self) -> None:
        root = self.catalog('<translation>你好 %1</translation>')
        context = root.find('context')
        context.append(ET.fromstring(ET.tostring(context.find('message'))))
        with self.assertRaisesRegex(ValueError, 'duplicate active entry'):
            catalog_messages(root)

    def test_catalog_messages_skips_obsolete_and_vanished(self) -> None:
        root = self.catalog('<translation type="obsolete">旧</translation>')
        context = root.find('context')
        vanished = ET.SubElement(context, 'message')
        ET.SubElement(vanished, 'source').text = 'Gone'
        ET.SubElement(vanished, 'translation', {'type': 'vanished'}).text = '消失'
        self.assertEqual(catalog_messages(root), {})

    def test_extract_writes_posix_paths(self) -> None:
        with TemporaryDirectory() as directory:
            root = Path(directory)
            src = root / 'pj_example/src/file.cpp'
            src.parent.mkdir(parents=True)
            src.write_text('void f() {}', encoding='utf-8')
            scratch = root / 'scratch'
            scratch.mkdir()
            catalog = scratch / 'catalog.ts'
            catalog.write_text('<TS version="2.1" language="zh_CN"/>', encoding='utf-8')
            captured = []

            def fake_run(command, **_kwargs):
                list_path = Path(command[1][1:])
                captured.append(list_path.read_text(encoding='utf-8'))
                result = type('R', (), {'returncode': 0, 'stderr': '', 'stdout': ''})()
                return result

            with patch('check_translations_4x.ROOT', root), patch('check_translations_4x.subprocess.run', side_effect=fake_run):
                extract('lupdate', catalog, scratch)
            self.assertEqual(captured, ['pj_example/src/file.cpp\n'])

    def test_main_exit_codes_and_update_ts_multi_catalog(self) -> None:
        with TemporaryDirectory() as directory:
            root = Path(directory)
            cn = root / 'cn.ts'
            tw = root / 'tw.ts'
            unfinished = '<TS version="2.1" language="zh_CN" sourcelanguage="en_US"><context><name>A</name><message><source>Hi</source><translation type="unfinished"></translation></message></context></TS>'
            complete = '<TS version="2.1" language="zh_CN" sourcelanguage="en_US"><context><name>A</name><message><source>Hi</source><translation>你好</translation></message></context></TS>'
            broken = '<TS version="2.1" language="zh_CN" sourcelanguage="en_US"><context><name>A</name><message><source>Hi %1</source><translation>你好</translation></message></context></TS>'
            cn.write_text(unfinished, encoding='utf-8')
            tw.write_text(unfinished.replace('zh_CN', 'zh_TW'), encoding='utf-8')

            # --catalog-only cannot combine with --update-ts
            with patch('sys.argv', ['check', '--catalog-only', '--update-ts']):
                with self.assertRaises(SystemExit) as ctx:
                    checker_main()
                self.assertEqual(ctx.exception.code, 2)

            # --update-ts refreshes BOTH catalogs and exits 0 even with unfinished entries.
            extracted_calls = []
            def fake_extract(_lupdate, output, _scratch):
                extracted_calls.append(output)
            with patch('check_translations_4x.find_lupdate', return_value='lupdate'), \
                 patch('check_translations_4x.extract', side_effect=fake_extract), \
                 patch('sys.argv', ['check', '--update-ts', '--catalog', str(cn), '--catalog', str(tw)]):
                self.assertEqual(checker_main(), 0)
            self.assertEqual(extracted_calls, [cn, tw])

            # Check-only returns 77 on unfinished entries, 0 when complete, 1 on runtime error.
            with patch('check_translations_4x.find_lupdate', return_value='lupdate'), \
                 patch('check_translations_4x.extract', side_effect=lambda _l, out, _s: out.write_text(complete, encoding='utf-8')), \
                 patch('sys.argv', ['check', '--catalog', str(cn)]):
                self.assertEqual(checker_main(), EXIT_INCOMPLETE)
            cn.write_text(complete, encoding='utf-8')
            with patch('check_translations_4x.find_lupdate', return_value='lupdate'), \
                 patch('check_translations_4x.extract', side_effect=lambda _l, out, _s: out.write_text(complete, encoding='utf-8')), \
                 patch('sys.argv', ['check', '--catalog', str(cn)]):
                self.assertEqual(checker_main(), 0)
            cn.write_text(broken, encoding='utf-8')
            with patch('check_translations_4x.find_lupdate', return_value='lupdate'), \
                 patch('check_translations_4x.extract', side_effect=lambda _l, out, _s: out.write_text(broken, encoding='utf-8')), \
                 patch('sys.argv', ['check', '--catalog', str(cn)]):
                self.assertEqual(checker_main(), 1)


if __name__ == '__main__':
    unittest.main()
