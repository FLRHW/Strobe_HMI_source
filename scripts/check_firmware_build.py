#!/usr/bin/env python3
"""Independently compile the CubeIDE Debug source set and report memory usage.

Adapted from Desk_controller_source/scripts/check_firmware_build.py.
Uses a curated source manifest, not generated Debug products; no hardware is programmed.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import struct
import tempfile

INCLUDES = [
    'Core/Inc', 'Drivers/STM32G4xx_HAL_Driver/Inc',
    'Drivers/CMSIS/Device/ST/STM32G4xx/Include', 'Drivers/CMSIS/Include',
    'Drivers/STM32G4xx_HAL_Driver/Inc/Legacy', 'USB_Device/App',
    'USB_Device/Target', 'Middlewares/ST/STM32_USB_Device_Library/Core/Inc',
    'Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc',
]
COMMON = ['-mcpu=cortex-m4', '-mfpu=fpv4-sp-d16', '-mfloat-abi=hard',
          '-mthumb', '--specs=nano.specs']
DEFINES = ['-DDEBUG', '-DSTM32G431xx', '-DUSE_FULL_LL_DRIVER', '-DUSE_HAL_DRIVER']
CFLAGS = ['-std=gnu11', '-g3', '-ffunction-sections', '-fdata-sections',
          '-Wall', '-fstack-usage']


def source_order(root):
    """Read the curated source manifest, independent of CubeIDE build output."""
    manifest = root / 'scripts/firmware_sources.txt'
    sources = [line.strip() for line in manifest.read_text().splitlines()
               if line.strip() and not line.lstrip().startswith('#')]
    if len(sources) != len(set(sources)):
        raise ValueError('Duplicate source in firmware manifest')
    if len({str(Path(name).with_suffix('.o')) for name in sources}) != len(sources):
        raise ValueError('Duplicate object path in firmware manifest')
    for name in sources:
        path = Path(name)
        if path.is_absolute() or '..' in path.parts or path.suffix not in ('.c', '.s', '.S'):
            raise ValueError(f'Invalid source path: {name}')
        if not (root / path).is_file():
            raise ValueError(f'Missing source: {name}')
    for folder in ('Core/Src', 'Core/Startup', 'Modules', 'USB_Device'):
        for source in (root / folder).rglob('*'):
            if source.is_file() and source.suffix in ('.c', '.s', '.S'):
                if source.relative_to(root).as_posix() not in sources:
                    raise ValueError(f'Application source missing from scripts/firmware_sources.txt: {source.relative_to(root)}')
    if 'Core/Src/hmi.c' not in sources or 'Core/Src/main.c' not in sources:
        raise ValueError('Incomplete HMI source manifest')
    return sources


def memory_regions(script):
    regions = {}
    for name, number, unit in re.findall(r'\b(FLASH|RAM)\s*\([^)]*\)\s*:\s*ORIGIN\s*=\s*[^,]+,\s*LENGTH\s*=\s*(\d+)\s*([KkMm]?)', script):
        regions[name] = int(number) * {'': 1, 'K': 1024, 'M': 1048576}[unit.upper()]
    if set(regions) != {'FLASH', 'RAM'}:
        raise ValueError('Cannot determine FLASH/RAM capacity from linker script')
    return regions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--toolchain-dir', type=Path, help='Directory containing arm-none-eabi-gcc and size')
    parser.add_argument('--out', type=Path, help='Empty output directory outside repository (default: temporary directory)')
    parser.add_argument('--opt', choices=['O0', 'Og', 'O1', 'O2', 'Os'], default='Og', help='C compiler optimization level (default matches CubeIDE Debug)')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    compiler = args.toolchain_dir / 'arm-none-eabi-gcc' if args.toolchain_dir else shutil.which('arm-none-eabi-gcc')
    if not compiler or not Path(compiler).is_file():
        parser.error('Arm GNU Toolchain not found; use --toolchain-dir /path/to/bin')
    compiler = Path(compiler).absolute()
    size_tool = compiler.with_name('arm-none-eabi-size')
    if not size_tool.is_file():
        parser.error('arm-none-eabi-size not found next to compiler')
    linker = root / 'STM32G431K8TX_FLASH.ld'
    try:
        sources = source_order(root)
        regions = memory_regions(linker.read_text())
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    build = args.out.resolve() if args.out else Path(tempfile.mkdtemp(prefix='strobe-arm-build-')).resolve()
    if build == root or root in build.parents or (build.exists() and any(build.iterdir())):
        parser.error('Choose an empty output directory outside the repository')
    build.mkdir(parents=True, exist_ok=True)
    warnings = []
    log = build / 'build.log'

    def run(cmd):
        result = subprocess.run([str(x) for x in cmd], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, errors='replace')
        with log.open('a') as stream:
            stream.write(repr([str(x) for x in cmd]) + '\n' + result.stdout + '\n')
        print(result.stdout, end='', flush=True)
        warnings.extend(line for line in result.stdout.splitlines() if 'warning:' in line.lower())
        result.check_returncode()
        return result.stdout

    version = run([compiler, '--version']).splitlines()[0]
    objects = []
    for name in sources:
        source = root / name
        obj = build / Path(name).with_suffix('.o')
        obj.parent.mkdir(parents=True, exist_ok=True)
        flags = [*DEFINES, *CFLAGS, '-' + args.opt, *['-I' + str(root / inc) for inc in INCLUDES]] if source.suffix == '.c' else ['-g3', '-DDEBUG', '-x', 'assembler-with-cpp']
        run([compiler, *COMMON, *flags, '-c', source, '-o', obj])
        objects.append(obj)
    elf = build / 'StrobeHMI.elf'
    linked = run([compiler, *COMMON, '--specs=nosys.specs', '-static', '-T' + str(linker),
                  '-Wl,--gc-sections', '-Wl,-Map=' + str(build / 'StrobeHMI.map'),
                  '-Wl,--print-memory-usage', '-o', elf, *objects,
                  '-Wl,--start-group', '-lc', '-lm', '-Wl,--end-group'])
    # Verify every file-backed ELF load segment lies outside reserved NVM.
    # ELF32 little endian, program headers: p_type,p_offset,p_vaddr,p_paddr,
    # p_filesz,p_memsz,p_flags,p_align. .data load address is p_paddr.
    image = elf.read_bytes()
    if image[:6] != b'\x7fELF\x01\x01':
        raise ValueError('Unexpected target ELF format')
    phoff = struct.unpack_from('<I', image, 28)[0]
    phentsize, phnum = struct.unpack_from('<HH', image, 42)
    nv_start, nv_end = 0x0800F800, 0x08010000
    for i in range(phnum):
        kind, _, _, paddr, filesz, _, _, _ = struct.unpack_from('<8I', image, phoff + i*phentsize)
        if kind == 1 and filesz and paddr < nv_end and paddr + filesz > nv_start:
            raise ValueError('ELF load segment overlaps reserved calibration page')
    if regions['FLASH'] != nv_start - 0x08000000:
        raise ValueError('Unexpected application flash region')
    print('Reserved calibration page: 0x0800F800..0x0800FFFF; no ELF load overlap')
    sized = run([size_tool, elf])
    text_size, data, bss = map(int, sized.splitlines()[-1].split()[:3])
    inputs = {root / name for name in sources} | {linker, Path(__file__).resolve(), root / 'scripts/firmware_sources.txt', root / '.cproject'}
    for inc in INCLUDES:
        inputs.update((root / inc).rglob('*.h'))
    report = {
        'compiler': version, 'configuration': f'CubeIDE Debug flags, -{args.opt}, no LTO (ST-only complexity report omitted)',
        'flash_image_bytes': text_size + data, 'flash_region_bytes': regions['FLASH'],
        'flash_free_bytes': regions['FLASH'] - text_size - data,
        'flash_reserved_bytes': 2048, 'flash_physical_bytes': 65536,
        'ram_data_bss_bytes': data + bss, 'ram_region_bytes': regions['RAM'],
        'ram_free_bytes': regions['RAM'] - data - bss,
        'linker_memory_usage': linked, 'warning_count': len(warnings), 'warnings': warnings,
        'input_sha256': {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                         for p in sorted(inputs)},
        'notes': 'Independent target link/size evidence, not hardware validation. Linker region usage is authoritative; size data+bss includes reserved heap/stack, not measured peak runtime stack.'
    }
    (build / 'BUILD_REPORT.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Build outputs:', build)


if __name__ == '__main__':
    main()
