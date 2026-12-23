"""Fail the C/C++ job on narrow products, including tests and bundled sources."""
import json
from pathlib import Path
import sys

RULE = 'cpp/integer-multiplication-cast-to-long'


def check(directory):
    seen_rule = False
    count = 0
    for path in sorted(directory.glob('*.sarif')):
        for run in json.loads(path.read_text())['runs']:
            tool = run['tool']
            # CodeQL can list the query under the driver or its query pack.
            for component in [tool['driver'], *tool.get('extensions', [])]:
                if any(rule['id'] == RULE for rule in component.get('rules', [])):
                    seen_rule = True
            for result in run['results']:
                if result['ruleId'] != RULE:
                    continue
                count += 1
                location = result['locations'][0]['physicalLocation']
                print(f"{location['artifactLocation']['uri']}:{location['region']['startLine']}: "
                      "widen an operand before multiplying")
    if count:
        sys.exit(f'{count} CodeQL finding(s) for {RULE}')
    if not seen_rule:
        sys.exit(f'No CodeQL report covering {RULE} in {directory}')


if __name__ == '__main__':
    check(Path(sys.argv[1]))
