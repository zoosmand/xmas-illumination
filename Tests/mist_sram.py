"""Generate and validate the temporary smooth 256-pixel mist SRAM test only."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, 'tools')
import scenario_compiler

mode, folder = sys.argv[1], Path(sys.argv[2])
if mode == 'code':
    image, _ = scenario_compiler.compile_files([Path('scenarios/mist.asm')], 20)
    if hashlib.sha256(image).hexdigest() != 'f0915fcb1a6d0dc4182af72543ae9074ffc78d94cdbb7ec0278783837ccce5c2':
        raise ValueError('not the verified Slow Smooth Mist A4')
    code = image[20:510]
    (folder / 'mist_code.h').write_text('static const uint8_t mistCode[] = {\n' +
        ''.join('    ' + ', '.join(map(str, code[i:i+16])) + ',\n'
                for i in range(0, len(code), 16)) + '};\n')
    # BRIGHTNESS 64, LOOP 0, then 44 x (SHIFT 1, SET_PIXEL 0 r g b, SHOW, WAIT 72).
    if code[:4] != bytes([9, 64, 7, 0]) or code[-2:] != bytes([8, 0]) or len(code) != 4 + 44 * 11 + 2:
        raise ValueError('unexpected Slow Smooth Mist layout')
    levels = []
    for step in range(44):
        record = code[4 + 11 * step:15 + 11 * step]
        if record[:4] != bytes([6, 1, 3, 0]) or record[7:] != bytes([4, 5, 72, 0]):
            raise ValueError('unexpected Slow Smooth Mist step')
        levels.append([(value * 64 + 127) // 255 for value in record[4:7]])
    (folder / 'mist_profile.h').write_text(
        '/* Transmitted A4 levels; one pixel per observed 83 ms frame. */\n'
        '#define MIST_PROFILE_STEP_MS 83U\n'
        'static const RgbColor_TypeDef mistProfile[] = {\n' +
        ''.join('    {%d, %d, %d},\n' % tuple(rgb) for rgb in levels) + '};\n')
elif mode == 'link':
    # Code and data occupy disjoint halves of the same physical SRAM.
    script = Path('stm32f103retx_flash.ld').read_text()
    script = script.replace('0x20000000, LENGTH = 64K', '0x20008000, LENGTH = 32K')
    script = script.replace('0x08000000, LENGTH = 512K', '0x20000000, LENGTH = 32K')
    (folder / 'mist.ld').write_text(script)
elif mode == 'check':
    data = (folder / 'slow_mist_ram.bin').read_bytes()
    sp, *vectors, boot_ram = struct.unpack_from('<121I', data)
    if boot_ram != 0xf1e0f85f:
        raise ValueError('missing STM32 BootRAM marker')
    if sp != 0x20010000 or len(data) > 32768 or not all(
            0x20000000 < x < 0x20000000 + len(data) and x & 1 for x in vectors if x):
        raise ValueError('invalid SRAM vector or extent')
    names = subprocess.check_output(['arm-none-eabi-nm', str(folder / 'slow_mist_ram.elf')], text=True)
    symbols = {s[2]: int(s[0], 16) for line in names.splitlines() if len(s := line.split()) == 3}
    for i, name in [(1, 'Reset_Handler'), (11, 'SVC_Handler'), (14, 'PendSV_Handler'),
                    (15, 'SysTick_Handler'), (28, 'DMA1_Channel2_IRQHandler')]:
        if vectors[i-1] != symbols[name] | 1:
            raise ValueError(name)
    if not 0x20008000 <= symbols['_sdata'] <= symbols['_ebss'] <= 0x2000fc00:
        raise ValueError('invalid static data')
    if 'MistSmooth_Render' not in symbols or any(n.startswith(('Nor', 'Upload', 'Xmup', 'Scenario',
            'pvPortMalloc', 'malloc', '_sbrk')) for n in symbols):
        raise ValueError('unexpected storage, serial or heap symbol')
    print(len(data), hashlib.sha256(data).hexdigest(), hex(vectors[0]))
else:
    raise ValueError(mode)
