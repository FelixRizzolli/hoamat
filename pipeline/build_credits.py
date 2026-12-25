"""Write the sources of CREDITS.md into the game, for the credits screen.

  python pipeline/build_credits.py            writes game/Content/Hoamat/UI/credits.json
  python pipeline/build_credits.py --check    only checks that the file is up to date
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = ROOT + '/game/Content/Hoamat/UI/credits.json'


def plain(text):
    """Links become their text, followed by the address of the source itself"""
    return re.sub(r'\s+', ' ', re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', text).replace('`', '')).strip()


def main():
    sources = []
    for line in open(ROOT + '/CREDITS.md', encoding='utf-8'):
        cells = [cell.strip() for cell in line.strip().strip('|').split('|')]
        if not line.startswith('|') or cells[0] == 'Source' or set(cells[0]) <= set('-: '):
            continue
        links = re.findall(r'\]\(([^)]*)\)', cells[0] + cells[2])
        sources.append({'source': plain(cells[0]), 'used': plain(cells[1]), 'licence': plain(cells[2]), 'links': links})
    if not sources:
        sys.exit('No table in CREDITS.md')
    text = json.dumps({'_': 'made by pipeline/build_credits.py from CREDITS.md', 'sources': sources}, ensure_ascii=False, indent=1) + '\n'
    if '--check' in sys.argv:
        if not os.path.exists(OUT) or open(OUT, encoding='utf-8').read() != text:
            sys.exit('credits.json is not up to date: run python pipeline/build_credits.py')
        print(f'{len(sources)} sources, up to date')
        return
    with open(OUT, 'w', encoding='utf-8', newline='\n') as file:
        file.write(text)
    print(f'{len(sources)} sources')


if __name__ == '__main__':
    main()
