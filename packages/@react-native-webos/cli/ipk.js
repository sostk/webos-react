// Writes a webOS .ipk reproducibly: fixed mtimes/owners, sorted entries, and BARE `ar` member
// names (GNU ar's trailing '/' makes LG's appinstalld reject the package).
// Layout: usr/palm/applications/<id>/... + usr/palm/packages/<id>/packageinfo.json.
'use strict';
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const EPOCH = 1262304000;

function octal(n, len) {
  return n.toString(8).padStart(len - 1, '0') + '\0';
}

function tarHeader(name, size, mode, isDir) {
  const h = Buffer.alloc(512);
  let prefix = '';
  if (Buffer.byteLength(name) > 100) { // ustar: split into prefix/name
    const cut = name.lastIndexOf('/', 155);
    prefix = name.slice(0, cut);
    name = name.slice(cut + 1);
  }
  h.write(name, 0, 100);
  h.write(octal(mode, 8), 100);
  h.write(octal(0, 8), 108); // uid
  h.write(octal(0, 8), 116); // gid
  h.write(octal(size, 12), 124);
  h.write(octal(EPOCH, 12), 136);
  h.write('        ', 148); // checksum placeholder
  h.write(isDir ? '5' : '0', 156);
  h.write('ustar\0', 257);
  h.write('00', 263);
  h.write('root', 265);
  h.write('root', 297);
  h.write(prefix, 345, 155);
  let sum = 0;
  for (const b of h) sum += b;
  h.write(octal(sum, 7) + ' ', 148);
  return h;
}

function tarGz(entries) { // [{name, data|null, mode}]
  const parts = [];
  for (const e of [...entries].sort((a, b) => (a.name < b.name ? -1 : 1))) {
    // Bare names (control, usr/palm/...), as the apps-repo checker and webosbrew's tools read them; a './' prefix
    // made its Python tarfile look for `./control` and fail.
    const name = e.name + (e.data == null ? '/' : '');
    parts.push(tarHeader(name, e.data ? e.data.length : 0, e.mode, e.data == null));
    if (e.data) {
      parts.push(e.data);
      const pad = (512 - (e.data.length % 512)) % 512;
      if (pad) parts.push(Buffer.alloc(pad));
    }
  }
  parts.push(Buffer.alloc(1024));
  const gz = zlib.gzipSync(Buffer.concat(parts), {level: 9});
  gz.writeUInt32LE(0, 4); // no mtime in the gzip header
  return gz;
}

function ar(members) {
  const out = [Buffer.from('!<arch>\n')];
  for (const [name, data] of members) {
    const hdr = name.padEnd(16) + '0'.padEnd(12) + '0'.padEnd(6) + '0'.padEnd(6) + '100644'.padEnd(8) +
      String(data.length).padEnd(10) + '`\n';
    out.push(Buffer.from(hdr), data);
    if (data.length % 2) out.push(Buffer.from('\n'));
  }
  return Buffer.concat(out);
}

/** Packages `stageDir` (appinfo.json + files) into outDir/<id>_<version>_arm.ipk. */
function writeIpk(stageDir, outDir) {
  const info = JSON.parse(fs.readFileSync(path.join(stageDir, 'appinfo.json'), 'utf8'));
  const base = `usr/palm/applications/${info.id}`;
  const entries = [];
  const dirs = new Set();
  const addDirs = p => {
    const parts = p.split('/');
    for (let i = 1; i < parts.length; i++) dirs.add(parts.slice(0, i).join('/'));
  };
  let size = 0;
  (function walk(dir, rel) {
    for (const f of fs.readdirSync(dir).sort()) {
      const abs = path.join(dir, f);
      const r = rel ? `${rel}/${f}` : f;
      if (fs.statSync(abs).isDirectory()) walk(abs, r);
      else {
        const data = fs.readFileSync(abs);
        const exec = f === info.main || (fs.statSync(abs).mode & 0o111) !== 0;
        entries.push({name: `${base}/${r}`, data, mode: exec ? 0o755 : 0o644});
        addDirs(`${base}/${r}`);
        size += data.length;
      }
    }
  })(stageDir, '');
  const pkgInfo = Buffer.from(JSON.stringify({app: info.id, id: info.id, loc_name: info.title ?? info.id,
    package_format_version: 2, vendor: info.vendor ?? '', version: info.version}, null, 4));
  entries.push({name: `usr/palm/packages/${info.id}/packageinfo.json`, data: pkgInfo, mode: 0o644});
  addDirs(`usr/palm/packages/${info.id}/packageinfo.json`);
  for (const d of dirs) entries.push({name: d, data: null, mode: 0o755});
  const control = Buffer.from(
    `Package: ${info.id}\nVersion: ${info.version}\nSection: misc\nPriority: optional\nArchitecture: arm\n` +
    `Installed-Size: ${Math.ceil(size / 1024)}\nMaintainer: ${info.vendor ?? 'unknown'}\n` +
    `Description: ${info.title ?? info.id}\nwebOS-Package-Format-Version: 2\nwebOS-Packager-Version: react-native-webos\n`);
  const ipk = ar([
    ['debian-binary', Buffer.from('2.0\n')],
    ['control.tar.gz', tarGz([{name: 'control', data: control, mode: 0o644}])],
    ['data.tar.gz', tarGz(entries)],
  ]);
  fs.mkdirSync(outDir, {recursive: true});
  const dest = path.join(outDir, `${info.id}_${info.version}_arm.ipk`);
  fs.writeFileSync(dest, ipk);
  return dest;
}

module.exports = {writeIpk};
