"""Writes Code/client/Services/HearthfireData.h from HearthFires.esm.

Usage: python -I generate_hearthfire_data.py <path to HearthFires.esm> <output HearthfireData.h>

Each house quest (BYOHHouseFalkreath, BYOHHouseHjaalmarch, BYOHHousePale) has a byohhousescript whose properties list
the references it switches on and off while the house is built. We follow those, and the references that the scripts
on them name (finish-room and interior-swap scripts), and keep what can be switched directly.
"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from esm import parse, sub, zstr
from vmad import scripts

UTILITY_CELL = 0x2002FE4  # BYOHHouseUtilityCell: holding chests shared by all houses
HOUSES = [(0x200305E, 'Lakeview'), (0x200BE09, 'Windstad'), (0x2010BEE, 'Heljarchen')]
TOOL_SCRIPTS = ('BYOHWorkbenchScript', 'BYOHHouseCraftingTriggerScript')


def objs(value):
    if isinstance(value, tuple) and value[0] == 'obj':
        yield value[1]
    elif isinstance(value, list):
        for item in value:
            yield from objs(item)


def script_props(record):
    data = sub(record, 'VMAD')
    if not data:
        return []
    try:
        return scripts(data)
    except Exception:
        return []


def main(esm_path, out_path):
    records = parse(esm_path)
    by_id = {}
    for record in records:
        by_id.setdefault(record['fid'], record)

    sets = []
    for quest, _ in HOUSES:
        todo = [f for _, props in script_props(by_id[quest]) for v in props.values() for f in objs(v)]
        seen = set()
        while todo:
            fid = todo.pop()
            record = by_id.get(fid)
            if not fid or fid in seen or not record or record['type'] not in ('REFR', 'ACHR'):
                continue
            seen.add(fid)
            todo += [f for _, props in script_props(record) for v in props.values() for f in objs(v)]
        keep = {f for f in seen if by_id[f]['cell'] != UTILITY_CELL and by_id[f]['type'] != 'ACHR' and not sub(by_id[f], 'XESP')}
        sets.append(keep)
    shared = (sets[0] & sets[1]) | (sets[0] & sets[2]) | (sets[1] & sets[2])

    lines = ['#pragma once', '',
             '// Generated from HearthFires.esm by Tools/hearthfire-coop/generate_hearthfire_data.py. Every reference the three house',
             '// quests (byohhousescript) and their finish-room / interior-swap scripts switch on or off while a house is built.',
             "// Ids are HearthFires.esm base ids (no load order index). Actors (mannequins), the shared utility cell's holding",
             '// chests, references with an enable parent and the two references two houses share are left out.', '',
             '#include <cstdint>', '', 'namespace HearthfireData', '{']
    for (_, name), refs in zip(HOUSES, sets):
        ids = sorted(f & 0xFFFFFF for f in refs - shared if (f >> 24) == 2)
        lines.append(f'inline constexpr uint32_t k{name}Refs[] = {{')
        for i in range(0, len(ids), 10):
            lines.append('    ' + ', '.join(f'0x{x:05X}' for x in ids[i:i + 10]) + ',')
        lines.append('};')
    tools = sorted((r['fid'] & 0xFFFFFF, zstr(sub(r, 'EDID'))) for r in records
                   if r['type'] in ('FURN', 'ACTI') and (r['fid'] >> 24) == 2 and any(n in TOOL_SCRIPTS for n, _ in script_props(r)))
    lines.append("// Drafting tables, carpenter's and room workbenches and the crafting triggers by them: the house quest's building tools.")
    lines.append('inline constexpr uint32_t kBuildingTools[] = {')
    lines += [f'    0x{fid:05X}, // {edid}' for fid, edid in tools]
    lines += ['};', '} // namespace HearthfireData']
    with open(out_path, 'w', newline='\n') as out:
        out.write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
