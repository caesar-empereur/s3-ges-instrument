"""Local version store. Never use this directory as a source of factory inputs."""
import csv
from datetime import datetime
from hashlib import sha256
import io
import json
from pathlib import Path
import sys
from zipfile import ZipFile, ZIP_DEFLATED

from bundle import ROOT

sys.path.insert(0, str(ROOT / 'updater'))
from firmware import ENC_NAME, Release, require

STORE = ROOT / 'releases'
TOOLS = ('update-firmware.bat', 'update-batch.bat', 'monitor.bat',
         'export-fault-log.bat', 'README.md')


def save(path, data, replace=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not replace and path.exists():
        require(path.read_bytes() == data, f'已归档内容与预期不一致，未覆盖 {path}')
        return
    tmp = path.with_suffix(path.suffix + '.tmp')
    tmp.write_bytes(data)
    tmp.replace(path)


def csv_bytes(rows):
    stream = io.StringIO(newline='')
    csv.writer(stream).writerows(rows)
    return stream.getvalue().encode('utf-8-sig')


def capture(path, current=False):
    release = Release.load(path)
    build = release.manifest['build']
    digest = sha256(release.image).hexdigest()
    tag = f'{build[:12]}-{digest[:12]}'
    folder = STORE / 'factory' / tag
    save(folder / (ENC_NAME if current else path.name), release.image)
    meta = folder / 'version.json'
    info = json.loads(meta.read_text(encoding='utf8')) if meta.exists() else {
        'build': build, 'sha256': digest, 'sources': {}, 'packages': {}}
    require((info['build'], info['sha256']) == (build, digest), '版本标识冲突')
    source = path.relative_to(ROOT).as_posix()
    info['sources'].setdefault(source, datetime.fromtimestamp(path.stat().st_mtime).isoformat(' '))
    package = ''
    if current:
        files = {ENC_NAME: release.image}
        for name in TOOLS:
            tool = path.with_name(name)
            require(not tool.is_symlink() and tool.is_file(), f'缺少客户工具 {name}')
            files[name] = tool.read_bytes()
        signature = sha256(b''.join(sha256(x).digest() for x in files.values())).hexdigest()
        package = f'{Path(ENC_NAME).stem}-{tag}-{signature[:10]}.zip'
        dest = STORE / 'customer' / package
        if not dest.exists():
            buf = io.BytesIO()
            with ZipFile(buf, 'w', ZIP_DEFLATED) as z:
                for name, data in files.items():
                    z.writestr('updater/' + name, data)
            save(dest, buf.getvalue())
        with ZipFile(dest) as z:
            require(z.namelist() == ['updater/' + x for x in files], '客户包文件列表不符')
            for name, data in files.items():
                require(z.read('updater/' + name) == data, f'客户包校验失败 {name}')
        info['packages'][package] = sha256(dest.read_bytes()).hexdigest()
    save(meta, json.dumps(info, ensure_ascii=False, indent=2).encode(), True)
    return tag, package


def register(image, history=False):
    if history:
        for path in sorted((ROOT / 'private/archive').rglob('*.bin')):
            if path.name in (ENC_NAME, 'instrument.bin'):
                capture(path)
    tag, package = capture(image, True)
    rows = [['当前包', '内部版本标识', '首次记录的源文件时间', '完整构建号', '镜像 SHA256',
             '整片镜像路径', '客户升级包路径', '客户包 SHA256', '来源记录']]
    for meta in sorted((STORE / 'factory').glob('*/version.json')):
        info = json.loads(meta.read_text(encoding='utf8'))
        key = meta.parent.name
        binary = meta.with_name(ENC_NAME)
        if not binary.exists():
            binary = meta.with_name('instrument.bin')  # Previous archive layout
        require(sha256(binary.read_bytes()).hexdigest() == info['sha256'], f'镜像已变化 {key}')
        for name, checksum in (info['packages'] or {'': ''}).items():
            if name:
                require(sha256((STORE / 'customer' / name).read_bytes()).hexdigest() == checksum,
                        f'升级包已变化 {name}')
            rows.append(['是' if name == package else '', key, min(info['sources'].values()),
                         info['build'], info['sha256'], binary.relative_to(STORE).as_posix(),
                         'customer/' + name if name else '仅历史镜像', checksum,
                         ' | '.join(info['sources'])])
    rows[1:] = sorted(rows[1:], key=lambda x: (x[0], x[2]), reverse=True)
    save(STORE / '版本登记.csv', csv_bytes(rows), True)
    save(STORE / '当前版本.txt', (f'内部版本 {tag}\n构建号 {rows[1][3]}\n'
         f'镜像 SHA256 {rows[1][4]}\n镜像归档 {rows[1][5]}\n客户升级包 {rows[1][6]}\n'
         f'升级包 SHA256 {rows[1][7]}\n').encode('utf-8-sig'), True)
    notes = STORE / '发版记录.csv'
    if not notes.exists():
        save(notes, csv_bytes([['内部版本标识', '对外版本号', '发布日期', '变更说明', '测试结果', '生产批次', '客户包文件名'],
                               [tag, '', '', '', '', '', package]]))
    save(STORE / '使用说明.md', (ROOT / 'RELEASES.md').read_bytes(), True)
    print('已登记', tag, '客户包', STORE / 'customer' / package)


if __name__ == '__main__':
    from package import assemble, FLASH, IMAGE
    _, verified = assemble(FLASH.read_bytes())
    require(verified == Release.load(IMAGE), '当前镜像与量产构建不匹配，请检查构建')
    register(IMAGE, history=True)

