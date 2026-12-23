import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

CHECK = Path(__file__).resolve().parents[1] / 'check-products.py'
RULE = 'cpp/integer-multiplication-cast-to-long'


class ProductsTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name)

    def report(self, name, rule, paths=()):
        results = [{'ruleId': rule, 'locations': [{'physicalLocation': {
            'artifactLocation': {'uri': path}, 'region': {'startLine': 42},
        }}]} for path in paths]
        pack = {'rules': [{'id': rule}]}
        run = {'tool': {'driver': {}, 'extensions': [pack]}, 'results': results}
        (self.directory / name).write_text(json.dumps({'runs': [run]}))

    def check(self):
        return subprocess.run([sys.executable, CHECK, self.directory],
                              text=True, capture_output=True)

    def test_clean_scan_with_unrelated_warning(self):
        self.report('cpp.sarif', RULE)
        self.report('other.sarif', 'cpp/other', ['src/other.cpp'])
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_checks_every_report_and_source(self):
        self.report('clean.sarif', RULE)
        paths = ['src/example.cpp', 'tests/example.cpp', 'subprojects/codec/example.c']
        self.report('cpp.sarif', RULE, paths)
        result = self.check()
        self.assertNotEqual(result.returncode, 0)
        for path in paths:
            self.assertIn(f'{path}:42', result.stdout)

    def test_missing_report_or_query_fails(self):
        self.assertNotEqual(self.check().returncode, 0)
        self.report('cpp.sarif', 'cpp/other')
        self.assertNotEqual(self.check().returncode, 0)
