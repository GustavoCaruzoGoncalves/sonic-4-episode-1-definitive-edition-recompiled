"""Bounded native diagnostic sessions, bound to exact local inputs and binary."""
import json
import os
from pathlib import Path
import subprocess
import time
import re
import struct

from ps3native.catalog import digest
from ps3native.dependency import dependency
from ps3native.boot_subset import pointer_table_seeds, select_boot
from ps3native.preparation import spu_artifacts
from ps3native.firmware import firmware_artifacts


def workspace_path(path):
    """Return an absolute path only when it is lexically inside the active workspace."""
    workspace_value = os.environ.get('PS3RECOMP_ROOT')
    if not workspace_value:
        raise ValueError('Dot-source environment/setup_env.ps1 before native work')
    workspace = Path(os.path.abspath(workspace_value))
    path = Path(os.path.abspath(path))

    path_text = os.path.normcase(os.path.normpath(str(path)))
    parent_text = os.path.normcase(os.path.normpath(str(workspace))).rstrip('\\/')
    if path_text != parent_text and not path_text.startswith(parent_text + os.sep):
        raise ValueError('Native paths must remain inside PS3RECOMP_ROOT')
    return path


def isolated_build_tools(project_root, build_dir, require_cache=True):
    """Resolve only workspace-local build tools and reject stale CMake state."""
    workspace_value = os.environ.get('PS3RECOMP_ROOT')
    if not workspace_value:
        raise ValueError('Dot-source environment/setup_env.ps1 before building')
    workspace = Path(os.path.abspath(workspace_value))
    project_root = workspace_path(project_root)
    build_dir = workspace_path(build_dir)

    def inside(path, parent):
        path_text = os.path.normcase(os.path.normpath(os.path.abspath(path)))
        parent_text = os.path.normcase(os.path.normpath(os.path.abspath(parent))).rstrip('\\/')
        return path_text == parent_text or path_text.startswith(parent_text + os.sep)

    cache = build_dir / 'CMakeCache.txt'
    if cache.is_file():
        text = cache.read_text(encoding='utf-8', errors='replace')
        if re.search(r'(?i)(?<![A-Z0-9_])G:[/\\]PS3Recomp[/\\]', text):
            raise ValueError('Refusing a CMake cache that references the legacy workspace')

    def local_path(name, directory=False):
        value = os.environ.get(name)
        if not value:
            raise ValueError(f'Missing explicit local build input: {name}')
        path = Path(os.path.abspath(value))
        if not inside(path, workspace):
            raise ValueError(f'{name} must resolve inside PS3RECOMP_ROOT')
        if directory and not path.is_dir():
            raise ValueError(f'{name} directory does not exist')
        if not directory and not path.is_file():
            raise ValueError(f'{name} executable does not exist')
        return path

    cmake = local_path('PS3RECOMP_CMAKE')
    ninja = local_path('PS3RECOMP_NINJA')
    c_compiler = local_path('PS3RECOMP_C_COMPILER')
    cxx_compiler = local_path('PS3RECOMP_CXX_COMPILER')
    linker = local_path('PS3RECOMP_LINKER')
    rc_compiler = local_path('PS3RECOMP_RC_COMPILER')
    archiver = local_path('PS3RECOMP_AR')
    ranlib = local_path('PS3RECOMP_RANLIB')
    windows_sdk = local_path('PS3RECOMP_WINDOWS_SDK', directory=True)
    vulkan_sdk = local_path('PS3RECOMP_VULKAN_SDK', directory=True)

    if require_cache and not cache.is_file():
        raise ValueError('Refusing to build an unconfigured directory without a validated CMake cache')
    if cache.is_file():
        expected = {
            'CMAKE_C_COMPILER': c_compiler,
            'CMAKE_CXX_COMPILER': cxx_compiler,
            'CMAKE_LINKER': linker,
            'CMAKE_RC_COMPILER': rc_compiler,
            'CMAKE_AR': archiver,
            'CMAKE_RANLIB': ranlib,
            'CMAKE_MAKE_PROGRAM': ninja,
            'CMAKE_HOME_DIRECTORY': project_root,
            'CMAKE_CACHEFILE_DIR': build_dir,
        }
        values = {}
        for line in text.splitlines():
            if line and not line.startswith(('#', '//')) and '=' in line:
                key, value = line.split('=', 1)
                values[key.split(':', 1)[0]] = value
        for key, expected_path in expected.items():
            cached = values.get(key)
            if not cached or os.path.normcase(os.path.normpath(cached)) != os.path.normcase(os.path.normpath(str(expected_path))):
                raise ValueError(f'CMake cache {key} does not match the explicit workspace tool')
        for key in ('Vulkan_INCLUDE_DIR', 'Vulkan_LIBRARY', 'Vulkan_LIBRARY_RELEASE',
                    'VULKAN_SDK', 'CMAKE_TOOLCHAIN_FILE', 'CMAKE_PREFIX_PATH'):
            value = values.get(key)
            if value:
                candidates = value.split(';') if key == 'CMAKE_PREFIX_PATH' else [value]
                if any(not inside(candidate, workspace) for candidate in candidates if candidate):
                    raise ValueError(f'CMake cache {key} resolves outside PS3RECOMP_ROOT')

    env = os.environ.copy()
    allowed_bins = [
        cmake.parent, ninja.parent, c_compiler.parent, cxx_compiler.parent,
        linker.parent, rc_compiler.parent, archiver.parent, ranlib.parent,
        workspace / 'repositories/ps3recomp/tools',
        workspace / 'tools/llvm-mingw/llvm-mingw-20261117-ucrt-x86_64/bin',
        workspace / 'tools/glslang-16.6.0-install/bin',
        workspace / 'tools/glslang-16.6.0/bin',
        workspace / 'tools/ps3dk-v0.30.0/build-tools',
        Path(os.environ.get('SystemRoot', r'C:\Windows')) / 'System32',
    ]
    env['PATH'] = os.pathsep.join(str(path) for path in allowed_bins if path.is_dir())
    env['VULKAN_SDK'] = str(vulkan_sdk)
    env['WindowsSdkDir'] = str(windows_sdk)
    env['CMAKE_MAKE_PROGRAM'] = str(ninja)
    return {
        'cmake': str(cmake), 'ninja': str(ninja), 'c_compiler': str(c_compiler),
        'cxx_compiler': str(cxx_compiler), 'linker': str(linker),
        'rc_compiler': str(rc_compiler), 'archiver': str(archiver),
        'ranlib': str(ranlib), 'env': env,
    }


def _boot_path(value):
    if value is not None and (not isinstance(value, str) or not value.startswith('/') or
            len(value.encode('utf-8')) > 1023 or any(c in value for c in ('\0', '\\', ':')) or
            '..' in value.split('/')):
        raise ValueError('Invalid guest boot path')
    return value


def _spawn_attributes(value):
    if value is not None and (not isinstance(value, dict) or set(value) != {'priority', 'flags'} or
            type(value['priority']) is not int or not 0 <= value['priority'] <= 3071 or
            type(value['flags']) is not int or value['flags'] not in range(0, 0x80, 0x10)):
        raise ValueError('Invalid guest spawn attributes')
    return value


def _self_metadata(source, elf):
    """Read original process attributes; structural pairing is not signature verification."""
    with source.open('rb') as stream:
        header = stream.read(112)
        if len(header) != 112 or header[:8] != b'SCE\0\0\0\0\2' or header[10:12] != b'\0\1':
            raise ValueError('Invalid original SELF header')
        limit = struct.unpack_from('>Q', header, 16)[0]
        eh, ph = struct.unpack_from('>QQ', header, 48)
        control, size = struct.unpack_from('>QQ', header, 88)
        if not 112 <= limit <= min(source.stat().st_size, 1024 * 1024):
            raise ValueError('Invalid original SELF header bounds')
        stream.seek(0); data = stream.read(limit)
    def part(offset, length):
        if offset < 112 or offset > limit or length > limit - offset:
            raise ValueError('Invalid original SELF header range')
        return data[offset:offset + length]
    with elf.open('rb') as stream:
        executable = stream.read(64)
        if len(executable) != 64 or executable[:6] != b'\x7fELF\2\2' or part(eh, 64) != executable:
            raise ValueError('Original SELF and ELF headers differ')
        entry_size, count = struct.unpack_from('>HH', executable, 54)
        if entry_size != 56 or not 0 < count <= 128:
            raise ValueError('Invalid original ELF program headers')
        if eh + 64 > ph or ph + count * entry_size > control:
            raise ValueError('Overlapping original SELF headers')
        stream.seek(struct.unpack_from('>Q', executable, 32)[0])
        if part(ph, count * entry_size) != stream.read(count * entry_size):
            raise ValueError('Original SELF and ELF program headers differ')
    records = part(control, size)
    flags = None
    while records:
        if len(records) < 16:
            raise ValueError('Truncated original SELF control header')
        kind, length, following = struct.unpack_from('>IIQ', records)
        if length < 16 or length % 16 or length > len(records) or following != int(length < len(records)):
            raise ValueError('Invalid original SELF control record')
        if kind == 1:
            if length != 48 or flags is not None:
                raise ValueError('Invalid original SELF process control flags')
            flags = records[16:48].hex()
        records = records[length:]
    if flags is None:
        raise ValueError('Original SELF process control flags are missing')
    appinfo = struct.unpack_from('>Q', header, 40)[0]
    identity = part(appinfo, 32)
    if appinfo + 32 > eh:
        raise ValueError('Overlapping original SELF program identity')
    return {'control': flags, 'authority_id': identity[:8].hex()}


def _self_control(source, elf):
    return _self_metadata(source, elf)['control']


def bind(root, original, elf, generation, build, *, boot_path=None, spawn_attributes=None, self_path=None):
    boot_path = _boot_path(boot_path)
    spawn_attributes = _spawn_attributes(spawn_attributes)
    self_input = None
    if self_path is not None:
        self_path = Path(self_path).resolve()
        self_input = {'path': str(self_path), 'sha256': digest(self_path), **_self_metadata(self_path, elf)}
    _, lock = dependency(root)
    exe = build / ('ps3-native-module.exe' if os.name == 'nt' else 'ps3-native-module')
    if not exe.is_file():
        raise ValueError('Native module is not built')
    cache = (build / 'CMakeCache.txt').read_text(encoding='utf-8')
    configured = re.search(r'^PS3_NATIVE_RECOMP_DIR:PATH=(.*)$', cache, re.M)
    if not configured or Path(configured[1]).resolve() != generation.resolve():
        raise ValueError('Build is configured for a different AOT generation')
    spu = re.search(r'^PS3_NATIVE_SPU_DIR:PATH=(.+)$', cache, re.M)
    spu_files = spu_artifacts(root, Path(spu[1]), elf) if spu else {}
    firmware = re.search(r'^PS3_NATIVE_FIRMWARE_DIR:PATH=(.+)$', cache, re.M)
    firmware_files = firmware_artifacts(root, Path(firmware[1])) if firmware else {}
    extra_firmware = re.search(r'^PS3_NATIVE_EXTRA_FIRMWARE_DIRS:STRING=(.+)$', cache, re.M)
    if extra_firmware:
        for directory in extra_firmware[1].split(';'):
            firmware_files.update(firmware_artifacts(root, Path(directory)))
    receipt = {'schema': 2, 'diagnostic_only': True, 'original_id': original['id'],
               'original_source': original['source'], 'elf': str(elf.resolve()), 'elf_sha256': digest(elf),
               'binary': str(exe.resolve()), 'binary_sha256': digest(exe), 'boot_path': boot_path,
               'spawn_attributes': spawn_attributes,
               'self_input': self_input,
               'upstream': lock, 'cmake_cache_sha256': digest(build / 'CMakeCache.txt'),
               'generation': {**{str(p.resolve()): digest(p) for p in generation.glob('ppu_recomp*.*')}, **spu_files, **firmware_files},
               'guard_sha256': digest(root / 'src/native_guard.cpp'),
               'own_sources': {str(p): digest(root / p) for p in
                               ('src/module_hooks.cpp', 'src/native_stop.cpp', 'src/native_storage.cpp', 'src/native_storage.h', 'src/native_system_manager.cpp', 'src/native_system_manager.h', 'src/native_usb.cpp', 'src/native_usb.h', 'src/native_scheduler.cpp', 'src/native_scheduler.h', 'src/native_rsxaudio.cpp', 'src/native_rsxaudio.h', 'src/native_config.cpp', 'src/native_input.cpp', 'src/native_gpu_memory.cpp', 'src/native_lle.cpp', 'src/native_lle.h', 'src/ps3native/firmware.py', 'src/ps3native/prx_identity.py', 'src/ps3native/session.py', 'cmake/NativeModule.cmake', 'CMakeLists.txt', 'src/ps3native/codegen.py')}}
    target = build / 'module/receipt.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    temporary = target.with_suffix('.pending')
    temporary.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    os.replace(temporary, target)
    return receipt


def run(root, original, build, seconds=20, *, enter_button=None, experimental_sm_boot=False, experimental_memory_boot=False, usb_devices='none', bluetooth_devices='none'):
    if usb_devices != 'none':
        raise ValueError('USB forwarding is not implemented; supported device routing is none')
    if bluetooth_devices != 'none':
        raise ValueError('Bluetooth forwarding is not implemented; supported device routing is none')
    if type(experimental_memory_boot) is not bool or (experimental_memory_boot and
            (not experimental_sm_boot or not 0 < seconds <= 20)):
        raise ValueError('Experimental memory boot requires explicit System Manager diagnostics and at most 20 seconds')
    if type(experimental_sm_boot) is not bool:
        raise ValueError('Experimental System Manager boot must be an explicit boolean')
    if enter_button is not None and enter_button not in ('cross', 'circle'):
        raise ValueError('Enter button must be cross or circle')
    _, lock = dependency(root)
    receipt = json.loads((build / 'module/receipt.json').read_text(encoding='utf-8'))
    if receipt.get('schema') != 2:
        raise ValueError('Native receipt is outdated; prepare the module again')
    if receipt['original_id'] != original['id'] or receipt['upstream'] != lock:
        raise ValueError('Native session does not match this input revision/runtime')
    checks = {receipt['elf']: receipt['elf_sha256'], receipt['binary']: receipt['binary_sha256'],
              str(build / 'CMakeCache.txt'): receipt['cmake_cache_sha256'],
              str(root / 'src/native_guard.cpp'): receipt['guard_sha256'], **receipt['generation'],
              **{str(root / p): expected for p, expected in receipt['own_sources'].items()}}
    for name, expected in checks.items():
        if digest(Path(name)) != expected:
            raise ValueError(f'Prepared native artifact changed: {name}')
    self_input = receipt.get('self_input')
    if self_input is not None and (digest(Path(self_input['path'])) != self_input['sha256'] or
            _self_metadata(Path(self_input['path']), Path(receipt['elf'])) !=
            {key: self_input.get(key) for key in ('control', 'authority_id')}):
        raise ValueError('Original SELF process attributes changed')
    boot_path = _boot_path(receipt.get('boot_path'))
    if experimental_sm_boot and boot_path != '/dev_flash/vsh/module/vsh.self':
        raise ValueError('Experimental System Manager boot is restricted to the bound VSH boot path')
    state = root / ('.local/state-memory-diagnostic' if experimental_memory_boot else
                    '.local/state-sm-diagnostic' if experimental_sm_boot else '.local/state')
    state.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    # Diagnostic overrides in the upstream must not silently change guest behavior.
    env = {k: v for k, v in env.items() if not k.upper().startswith(('YDKJ_', 'PPU_', 'SPU_', 'SPURS_', 'PS3_', 'PAD_', 'D3D12_', 'LBP_', 'GH3_', 'FS_', 'RSX_', 'GCM_', 'PSNR_', 'A2O_', 'SYS_HEAP_', 'TTY_'))}
    if enter_button is not None: env['PS3_ENTER_BUTTON'] = enter_button
    env['PS3_USB_DEVICES'] = usb_devices
    env['PS3_BLUETOOTH_DEVICES'] = bluetooth_devices
    if experimental_sm_boot: env['PS3_SM_BOOT_DIAGNOSTIC'] = 'reference'
    if experimental_memory_boot: env['PS3_MEMORY_BOOT_DIAGNOSTIC'] = 'reference'
    if boot_path is not None: env['PS3_BOOT_PATH'] = boot_path
    if self_input is not None:
        env['PS3_BOOT_CONTROL'] = self_input['control']
        env['PS3_BOOT_AUTHORITY'] = self_input['authority_id']
    spawn = _spawn_attributes(receipt.get('spawn_attributes'))
    if spawn is not None:
        env['PS3_BOOT_PRIORITY'] = str(spawn['priority'])
        env['PS3_BOOT_SPAWN_FLAGS'] = str(spawn['flags'])
    source = Path(original['source'])
    vfs = source.parent if source.name == 'PS3_GAME' or source.is_file() else source
    env.update(PS3_VFS_ROOT=str(vfs), PS3_HDD0_ROOT=str(state / 'dev_hdd0'),
               PS3_NATIVE_CONTENT_ID=original['id'],
               PS3_HDD1_ROOT=str(state / 'dev_hdd1'), PS3_FLASH2_ROOT=str(state / 'dev_flash2'),
               PS3_FLASH3_ROOT=str(state / 'dev_flash3'), PS3_STDIO_UNBUFFERED='1')
    metadata = original.get('metadata', {}).get('PARAM.SFO', {})
    if isinstance(metadata.get('TITLE'), str): env['PS3_TITLE'] = metadata['TITLE']
    (state / 'dev_hdd0').mkdir(exist_ok=True)
    (state / 'dev_hdd1').mkdir(exist_ok=True)
    (state / 'dev_flash2').mkdir(exist_ok=True)
    (state / 'dev_flash3').mkdir(exist_ok=True)
    logs = root / '.local/session'
    logs.mkdir(parents=True, exist_ok=True)
    start = time.monotonic()
    reason = None
    with (logs / 'stdout.log').open('wb') as out, (logs / 'stderr.log').open('wb') as err:
        process = subprocess.Popen([receipt['binary'], receipt['elf']], cwd=state, env=env, stdout=out, stderr=err)
        while process.poll() is None:
            if time.monotonic() - start >= seconds:
                reason = 'duration limit'
            elif out.tell() + err.tell() >= 1024 * 1024:
                reason = '1 MiB log limit'
            if reason:
                process.kill()
                break
            time.sleep(0.05)
        code = process.wait()
    return {'exit': code, 'stop': reason, 'seconds': round(time.monotonic() - start, 3),
            'stdout': str(logs / 'stdout.log'), 'stderr': str(logs / 'stderr.log'),
            'diagnostic_only': True, 'gameplay_verified': False,
            'experimental_sm_boot': experimental_sm_boot,
            'experimental_memory_boot': experimental_memory_boot, 'usb_devices': usb_devices,
            'bluetooth_devices': bluetooth_devices}


def build_native(root, original, elf, generation, build):
    build = Path(os.path.abspath(build))
    tools = isolated_build_tools(root, build, require_cache=False)
    sdk, lock = dependency(root)
    generation = generation.resolve()
    receipt = json.loads((generation / 'receipt.json').read_text(encoding='utf-8'))
    if receipt['key']['input_sha256'] != digest(elf):
        raise ValueError('AOT generation belongs to another ELF revision')
    key = receipt['key']
    commit = key.get('upstream_commit') or key.get('upstream', {}).get('commit')
    if commit != lock['commit'] or key['guards_sha256'] != digest(root / 'src/ps3native/codegen.py'):
        raise ValueError('AOT generation requires the locked lifter and current strict adapter')
    for name, expected in receipt['outputs'].items():
        if Path(name).name != name or digest(generation / name) != expected:
            raise ValueError('AOT output changed; regenerate before native preparation')
    import sys
    sys.path.insert(0, str(sdk / 'tools'))
    from elf_parser import ELFFile
    image = ELFFile(str(elf)); image.load()
    from elf_parser import vaddr_to_offset
    import struct
    entry_offset = vaddr_to_offset(image.program_headers, image.elf_header.e_entry)
    entry = struct.unpack_from('>I', image.raw_data, entry_offset)[0]
    seeds = set(pointer_table_seeds(image))
    priority = []
    previous = generation / 'boot/selection.json'
    limit = 1024
    if previous.exists():
        selected = json.loads(previous.read_text(encoding='utf-8'))
        if selected['entry'] != entry:
            raise ValueError('Existing startup slice belongs to another entry')
        seeds.update(selected['selected'])
        limit = len(seeds) + 256
        session_receipt = build / 'module/receipt.json'
        if session_receipt.exists() and json.loads(session_receipt.read_text(encoding='utf-8'))['original_id'] == original['id']:
            log = root / '.local/session/stderr.log'
            if log.exists():
                priority = [int(a, 16) for a in re.findall(r'\[native-blocked\].*PPU target=0x([0-9A-Fa-f]+)', log.read_text(encoding='utf-8', errors='replace'))]
        if not priority:
            limit = len(seeds)
    output = select_boot(generation, entry, limit, seeds=sorted(seeds), pages=priority)
    configure = [
        tools['cmake'], '-S', str(root), '-B', str(build), '-G', 'Ninja',
        f'-DCMAKE_MAKE_PROGRAM={tools["ninja"]}',
        f'-DCMAKE_C_COMPILER={tools["c_compiler"]}',
        f'-DCMAKE_CXX_COMPILER={tools["cxx_compiler"]}',
        f'-DCMAKE_LINKER={tools["linker"]}',
        f'-DCMAKE_RC_COMPILER={tools["rc_compiler"]}',
        f'-DCMAKE_AR={tools["archiver"]}',
        f'-DCMAKE_RANLIB={tools["ranlib"]}',
        f'-DVulkan_ROOT={os.environ["PS3RECOMP_VULKAN_SDK"]}',
        f'-DPS3_NATIVE_RECOMP_DIR={output}',
    ]
    subprocess.run(configure, check=True, timeout=120, env=tools['env'])
    tools = isolated_build_tools(root, build, require_cache=True)
    subprocess.run([tools['cmake'], '--build', str(build), '--target',
                    'ps3-native-module', '--parallel', '4'], check=True,
                   timeout=1200, env=tools['env'])
    return bind(root, original, elf, output, build)
