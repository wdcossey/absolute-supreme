"""Run every parser over every level variant of a game install and report counts / failures.

usage: python survey_levels.py <GAME_DIR> [--json out.json]
"""
import sys
import os
import json
import collections
import traceback
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hmcfg                    # noqa: E402
import sslevel as S             # noqa: E402
from gamefs import GameFS       # noqa: E402


def main():
    game = sys.argv[1]
    fs = GameFS(game)
    refs = S.find_levels(fs)
    stats = collections.Counter()
    fails = []
    notes = []
    rows = []
    seen_courses = {}
    seen_rc = {}
    for ref in refs:
        row = {'level': ref.name()}
        try:
            ld = hmcfg.parse_file(fs.resolve(ref.level_data))
            stats['level_data ok'] += 1
        except Exception as e:
            fails.append((ref.name(), 'Level_Data', repr(e))); stats['level_data FAIL'] += 1
            continue
        try:
            L = S.load_level(fs, ref, want=('terrain', 'shadow', 'materials'))
        except Exception as e:
            fails.append((ref.name(), 'load_level', repr(e))); stats['load FAIL'] += 1
            traceback.print_exc()
            continue
        t = L['terrain']
        row.update(terrain=f"{t.width}x{t.height} ps={t.ps} {t.source}",
                   world=f"{t.world_size[0]:.0f}x{t.world_size[1]:.0f}",
                   y_range=f"{t.world_heights().min():.0f}..{t.world_heights().max():.0f}")
        stats['terrain ok'] += 1
        # shadow
        exp = S.expected_shadow_size(t)
        sh = L['shadow']
        if sh is None:
            row['shadow'] = f"MISSING ({L['shadow_path']})"
            stats['shadow missing'] += 1
        else:
            ok = (sh.shape[1], sh.shape[0]) == exp
            row['shadow'] = f"{sh.shape[1]}x{sh.shape[0]}" + ("" if ok else f" != expected {exp[0]}x{exp[1]} -> ignored by game")
            stats['shadow ok' if ok else 'shadow size mismatch'] += 1
        # material maps (once per resource config)
        rc_key = (L['resource_config_path'] or '').lower()
        if rc_key not in seen_rc:
            mm = []
            for lv, rel, p in L['material_maps']:
                if not p:
                    mm.append(f"L{lv}:missing")
                    stats['material map missing'] += 1
                    continue
                try:
                    m = S.read_material_map(p)
                    # level 0: patches = grid * material_map_scale / 16; level n: ceil(p0 / 2^n)
                    msc = L['resource_config'].get('material_map_scale', [2, 2, 0])
                    p0x = int(t.width * msc[0]) // S.PATCH
                    p0z = int(t.height * msc[1]) // S.PATCH
                    exp_p = (-(-p0x // (1 << lv)), -(-p0z // (1 << lv)))
                    flag = '' if tuple(m['patches']) == exp_p else f'(!= {exp_p[0]}x{exp_p[1]}p)'
                    if flag:
                        stats['material map size mismatch'] += 1
                    mx = int(max(m['m0'].max(), m['m1'].max()))
                    if mx >= len(L['land_materials']):
                        notes.append(f"{ref.name()}: material id {mx} >= {len(L['land_materials'])} land materials")
                    mm.append(f"L{lv}:{m['patches'][0]}x{m['patches'][1]}p{flag}")
                    stats['material map ok'] += 1
                except Exception as e:
                    fails.append((ref.name(), f'material map L{lv}', repr(e)))
                    stats['material map FAIL'] += 1
            seen_rc[rc_key] = ' '.join(mm) + f" mats={len(L['land_materials'])}"
        row['materials'] = seen_rc[rc_key]
        # course-level files (once per course)
        ck = ref.course_dir.lower()
        if ck not in seen_courses:
            info = {}
            try:
                objs = S.load_objects(fs, ref.object_data)
                info['objects'] = len(objs)
                stats['object_data ok'] += 1
                # ground contact check: objects whose y matches the terrain (|dy| < 0.05)
                locs = np.array([o.get('loc') for o in objs if o.get('loc')], float)
                if len(locs):
                    dy = t.sample(locs[:, 0], locs[:, 2]) - locs[:, 1]
                    info['on_ground'] = f"{(np.abs(dy) < 0.05).mean() * 100:.0f}%"
                cls = collections.Counter(o.name for o in objs)
                info['classes'] = len(cls)
            except FileNotFoundError:
                info['objects'] = 'none'
            except Exception as e:
                fails.append((ref.name(), 'Object_Data', repr(e))); stats['object_data FAIL'] += 1
            try:
                paths, summ = S.load_ai_paths(fs, ref.course_dir)
                info['ai_paths'] = len(paths)
                if paths:
                    stats['ai course ok'] += 1
                    kinds = collections.Counter(int(k) for p in paths for k in p['kind'])
                    info['ai_kinds'] = dict(kinds)
                    info['ai_records'] = sum(len(p) for p in paths)
                if summ is not None and len(summ) != len(paths):
                    notes.append(f"{ref.course_dir}: Summary.lst has {len(summ)} rows for {len(paths)} paths")
            except Exception as e:
                fails.append((ref.name(), 'AI paths', repr(e))); stats['ai FAIL'] += 1
            seen_courses[ck] = info
        row.update(seen_courses[ck])
        rows.append(row)
    for r in rows:
        print(r)
    print()
    print("level variants:", len(refs), " courses:", len(seen_courses), " resource configs:", len(seen_rc))
    for k, v in sorted(stats.items()):
        print(f"  {k:28s} {v}")
    print("failures:", len(fails))
    for f in fails:
        print("  ", f)
    print("notes:")
    for n in notes:
        print("  ", n)
    if '--json' in sys.argv:
        json.dump(dict(rows=rows, stats=stats, fails=fails, notes=notes),
                  open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1, default=str)


if __name__ == '__main__':
    main()
