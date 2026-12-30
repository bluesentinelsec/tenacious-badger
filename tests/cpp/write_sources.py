"""Write the C++ source that reads every public header and uses every starting value.

    python write_sources.py <output.cpp> <directory of headers>...

A header added to a directory is found, and so is a macro `TB_<NAME>_INIT` in it: its type
is the one of that name, or the structure whose name begins it, as TB_FOG_MIST_INIT is
a tb_fog's.
"""
import re
import sys
from pathlib import Path

# Of these the type is not the beginning of the macro's name.
TYPES = {'AUDIO_PLAY': 'tb_audio_play_options', 'CLI_OUTCOME': 'tb_cli_outcome',
         'MIXER_PLAY': 'tb_mixer_play_desc', 'PARTICLE_SMOKE': 'tb_particle_effect',
         'PARTICLE_FIRE': 'tb_particle_effect', 'PARTICLE_SPARKS': 'tb_particle_effect',
         'PARTICLE_DUST': 'tb_particle_effect'}

output, directories = Path(sys.argv[1]), [Path(name) for name in sys.argv[2:]]
headers = sorted((path for directory in directories for path in directory.glob('*.h')),
                 key=lambda path: path.name)
text = '\n'.join(path.read_text(encoding='utf-8') for path in headers)
types = set(re.findall(r'^\} (tb_\w+);', text, re.MULTILINE))
lines = [f'#include "badger/{path.name}"' for path in headers]
lines += ['', '#include "starting_values.hpp"', '', 'void use_starting_values()', '{']
for macro in sorted(set(re.findall(r'^#define TB_(\w+)_INIT\b(?!\()', text, re.MULTILINE))):
    words = macro.lower().split('_')
    known = TYPES.get(macro)
    for length in range(len(words), 0, -1):
        name = 'tb_' + '_'.join(words[:length])
        if known is None and name in types:
            known = name
    if known is None:
        sys.exit(f'TB_{macro}_INIT: of what type is it? Say so in {__file__}')
    lines.append(f'    {{ {known} value = TB_{macro}_INIT; use(value); }}')
lines += ['}', '']
written = '\n'.join(lines)
if not output.is_file() or output.read_text(encoding='utf-8') != written:
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(written, encoding='utf-8', newline='\n')
