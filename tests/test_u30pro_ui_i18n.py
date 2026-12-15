"""The touch UI's English table (devices/u30pro/native/tools/ui/i18n.h): runs everywhere, no compiler needed.

Every TR("...") format in the UI sources has a translation, each translation keeps the printf conversions of its
Chinese key in the same order (snprintf gets the same arguments in both languages), and English text uses only
characters the text fonts carry (ASCII and the · … ‹ ° the Chinese strings already use).
"""
import re
import unittest

from helpers import TOP

UI = TOP / 'devices/u30pro/native/tools'
PAIR = re.compile(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}')
CONV = re.compile(r'%[-+ #0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z)?[diouxXeEfgGcs%]')


def table():
    text = (UI / 'ui/i18n.h').read_text(encoding='utf-8')
    body = text[text.index('tr_table[] = {'):]
    return PAIR.findall(body[:body.index('\n};')])


class TouchUiTranslations(unittest.TestCase):
    def test_keys_unique_and_formats_match(self):
        pairs = table()
        self.assertGreater(len(pairs), 200)
        keys = [k for k, _ in pairs]
        self.assertEqual(len(keys), len(set(keys)), 'duplicate Chinese key')
        for zh, en in pairs:
            self.assertTrue(en, zh)
            self.assertEqual(CONV.findall(zh), CONV.findall(en), zh)

    def test_english_uses_font_characters(self):
        for zh, en in table():
            self.assertTrue(all(' ' <= ch <= '~' or ch in '·…‹°' for ch in en), en)

    def test_every_tr_format_is_translated(self):
        keys = {k for k, _ in table()}
        sources = [UI / 'u30pro_ui.c', *sorted((UI / 'ui').glob('*.h'))]
        for path in sources:
            for literal in re.findall(r'\bTR\("((?:[^"\\]|\\.)*)"\)', path.read_text(encoding='utf-8')):
                if re.search('[一-鿿]', literal):
                    self.assertIn(literal, keys, f'{path.name}: {literal}')

    def test_language_shared_with_luci(self):
        text = (UI / 'ui/i18n.h').read_text(encoding='utf-8')
        self.assertIn('{ "en", "zh_cn" }', text)
        self.assertIn('luci.main.lang', (UI / 'ui/bus.h').read_text(encoding='utf-8'))
        self.assertIn("uci set luci.main.lang='en'", (TOP / 'tools/u30pro-package.py').read_text(encoding='utf-8'))
        for init in (TOP / 'devices/u30pro/overlay/etc/init.d/u30pro-panel',
                     TOP / 'devices/u30pro/native/ui/native-control/overlay/etc/init.d/u30pro-panel'):
            self.assertIn('procd_add_reload_trigger u30pro_native_control luci', init.read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
