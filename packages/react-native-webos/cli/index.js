#!/usr/bin/env node
/**
 * react-native-webos CLI — build, package and run React Native apps on LG webOS TVs.
 *
 *   react-native-webos init     <AppName> [--id com.example.app]   new webOS app in ./<AppName>
 *   react-native-webos run      [--device IP] [--release]  bundle + package + install + launch
 *   react-native-webos bundle   [--dev]                 JS (platform webos) -> Hermes bytecode + assets
 *   react-native-webos package  [--release]             -> build/webos/<id>_<version>_arm.ipk
 *
 * --release: production JS (no dev) and the release runtime (no developer test hooks).
 *   react-native-webos install  [--device IP]           install the ipk on the TV
 *   react-native-webos launch | close [--device IP]
 *   react-native-webos dev      [--device IP] [--port 8081]   point the TV app at Metro on this PC
 *   react-native-webos log      [--device IP]           runtime log (console.* included)
 *
 * The app keeps its webOS files in ./webos (appinfo.json, icons), like ./android and ./ios.
 *
 * TV access, either:
 *   Developer Mode (any TV): LG's ares tools. --ares NAME, $RNW_ARES_DEVICE, or `ares:NAME` in
 *     ./.webos-device (NAME as set up with ares-setup-device).
 *   Rooted TV (webosbrew): root SSH. --device IP, $RNW_DEVICE or the IP in ./.webos-device;
 *     key from $RNW_SSH_KEY (else ssh's defaults).
 * Launch parameters reach the app as initialProps.launchParams; `dev` passes {devServer}.
 */
'use strict';
const {spawnSync} = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const {writeIpk} = require('./ipk');

const app = process.cwd();
const out = path.join(app, 'build', 'webos');
const args = process.argv.slice(2);
const cmd = args[0];
const flag = name => args.includes(`--${name}`);
const opt = (name, def) => {
  const i = args.indexOf(`--${name}`);
  return i >= 0 && args[i + 1] && !args[i + 1].startsWith('--') ? args[i + 1] : def;
};

function die(msg) {
  console.error(`react-native-webos: ${msg}`);
  process.exit(1);
}
function sh(command, cmdArgs, options = {}) {
  const r = spawnSync(command, cmdArgs, {stdio: options.capture ? 'pipe' : 'inherit', encoding: 'utf8', ...options});
  if (r.status !== 0 && !options.allowFail) die(`${command} ${cmdArgs.join(' ')} failed`);
  return r.stdout ?? '';
}
function appInfo() {
  const f = path.join(app, 'webos', 'appinfo.json');
  if (!fs.existsSync(f)) die('webos/appinfo.json not found (run in the app directory)');
  return JSON.parse(fs.readFileSync(f, 'utf8'));
}
// A dependency's directory, found on disk (package "exports" maps hide most deep paths from
// require.resolve, e.g. react-native/cli.js).
function packageDir(name) {
  for (let dir = app; ; dir = path.dirname(dir)) {
    const candidate = path.join(dir, 'node_modules', name);
    if (fs.existsSync(path.join(candidate, 'package.json'))) return candidate;
    if (path.dirname(dir) === dir) return null;
  }
}

// --- the native runtime: shipped prebuilt in this package, or the monorepo's own build
function runtimeBinary() {
  const release = flag('release');
  const name = release ? 'rnwebos-release' : 'rnwebos';
  const candidates = [
    release ? process.env.RNW_RUNTIME_RELEASE : process.env.RNW_RUNTIME,
    path.join(__dirname, '..', 'runtime', name),
    path.join(__dirname, '..', '..', '..', 'build', release ? 'runtime-webos-release' : 'runtime-webos', 'rnwebos'),
  ];
  const found = candidates.find(c => c && fs.existsSync(c));
  if (!found) die('webOS runtime binary not found (set RNW_RUNTIME or build runtime/)');
  return found;
}

function hermesc() {
  const sub = process.platform === 'darwin' ? 'osx-bin' : 'linux64-bin';
  const pkg = packageDir('hermes-compiler');
  const bin = pkg && path.join(pkg, 'hermesc', sub, 'hermesc');
  if (!bin || !fs.existsSync(bin)) die('hermesc not found (hermes-compiler is installed with react-native)');
  return bin;
}

function bundle() {
  const dev = !flag('release');
  fs.mkdirSync(out, {recursive: true});
  const js = path.join(out, 'index.bundle.js');
  const rnDir = packageDir('react-native');
  if (!rnDir) die('react-native not installed in this app');
  const rnCli = path.join(rnDir, 'cli.js');
  sh(process.execPath, [rnCli, 'bundle', '--platform', 'webos', '--entry-file', opt('entry', 'index.js'),
    '--bundle-output', js, '--assets-dest', out, '--dev', String(dev), '--minify', String(!dev)], {cwd: app});
  sh(hermesc(), ['-emit-binary', '-O', '-w', '-out', path.join(out, 'index.hbc'), js]);
  console.log(`bundled -> ${path.relative(app, path.join(out, 'index.hbc'))}`);
}

function packageApp() {
  const info = appInfo();
  const stage = path.join(out, 'stage');
  fs.rmSync(stage, {recursive: true, force: true});
  fs.mkdirSync(stage, {recursive: true});
  fs.cpSync(path.join(app, 'webos'), stage, {recursive: true});
  const hbc = path.join(out, 'index.hbc');
  if (!fs.existsSync(hbc)) die('no bundle: run `react-native-webos bundle` first');
  fs.copyFileSync(hbc, path.join(stage, 'index.hbc'));
  if (fs.existsSync(path.join(out, 'assets'))) fs.cpSync(path.join(out, 'assets'), path.join(stage, 'assets'), {recursive: true});
  const main = path.join(stage, info.main || 'rnwebos');
  const strip = process.env.WEBOS_SDK
    ? path.join(process.env.WEBOS_SDK, 'bin', 'arm-webos-linux-gnueabi-strip')
    : path.join(os.homedir(), 'webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot/bin/arm-webos-linux-gnueabi-strip');
  if (fs.existsSync(strip)) sh(strip, ['-o', main, runtimeBinary()]);
  else fs.copyFileSync(runtimeBinary(), main);
  fs.chmodSync(main, 0o755);
  const ipk = writeIpk(stage, out);
  console.log(`packaged -> ${path.relative(app, ipk)}`);
  return ipk;
}

// --- TV access over root SSH
function deviceFile() {
  const f = path.join(app, '.webos-device');
  return fs.existsSync(f) ? fs.readFileSync(f, 'utf8').trim() : '';
}
// Developer Mode device name (ares), or null for a rooted TV reached over SSH
function aresDevice() {
  const n = opt('ares') || process.env.RNW_ARES_DEVICE || (deviceFile().startsWith('ares:') ? deviceFile().slice(5) : '');
  return n || null;
}
function device() {
  const d = opt('device') || process.env.RNW_DEVICE || (deviceFile().startsWith('ares:') ? '' : deviceFile());
  if (!d) die('no TV: pass --device IP (rooted) or --ares NAME (Developer Mode), or write it to .webos-device');
  return d;
}
function ares(tool, toolArgs, options) {
  return sh(tool, ['-d', aresDevice(), ...toolArgs], options);
}
// the TV's address for a Developer Mode device, from ares-setup-device's list
function aresHost() {
  const list = sh('ares-setup-device', ['-F'], {capture: true, allowFail: true});
  const m = new RegExp(`"name":\\s*"${aresDevice()}"[\\s\\S]*?"host":\\s*"([^"]+)"`).exec(list) ||
    new RegExp(`${aresDevice()}[^\\n]*?@([0-9.]+)`).exec(list);
  if (!m) die(`could not find the address of ares device ${aresDevice()} (pass --host-ip)`);
  return m[1];
}
function sshArgs() {
  const a = ['-o', 'LogLevel=ERROR', '-o', 'ConnectTimeout=8'];
  if (process.env.RNW_SSH_KEY) a.push('-i', process.env.RNW_SSH_KEY);
  return a;
}
function tvShell(command, options) {
  return sh('ssh', [...sshArgs(), `root@${device()}`, command], options);
}
// luna-send needs a tty (script) and a bound: subscriptions never end on their own
function luna(seconds, lunaArgs) {
  const inner = `luna-send ${lunaArgs}`.replace(/"/g, '\\"');
  return tvShell(`if timeout -t 1 true 2>/dev/null; then T="timeout -t"; else T=timeout; fi; $T ${seconds} script -qc "${inner}" /dev/null`,
    {capture: true, allowFail: true});
}

function install(ipkPath) {
  const info = appInfo();
  const ipk = ipkPath || path.join(out, `${info.id}_${info.version}_arm.ipk`);
  if (!fs.existsSync(ipk)) die('no ipk: run `react-native-webos package` first');
  if (aresDevice()) {
    ares('ares-install', [ipk]);
    console.log(`installed ${info.id} on ${aresDevice()}`);
    return;
  }
  const remote = `/tmp/${path.basename(ipk)}`;
  sh('scp', [...sshArgs(), '-q', ipk, `root@${device()}:${remote}`]);
  const reply = luna(90, `-i -a com.webos.appInstallService luna://com.webos.appInstallService/dev/install '{"id":"${info.id}","ipkUrl":"${remote}","subscribe":true}'`);
  tvShell(`rm -f ${remote}`, {allowFail: true});
  const state = /"state":"(installed|install failed|failed)"|errorText":"([^"]*)"/.exec(reply);
  if (!state || state[1] !== 'installed') die(`install failed: ${state ? state[0] : reply.slice(0, 300)}`);
  console.log(`installed ${info.id} on ${device()}`);
}

function launch(params = {}) {
  const {id} = appInfo();
  if (aresDevice()) ares('ares-launch', [id, '-p', JSON.stringify(params)]);
  else luna(20, `-n 1 luna://com.webos.applicationManager/launch '${JSON.stringify({id, params})}'`);
  console.log(`launched ${id}${Object.keys(params).length ? ' ' + JSON.stringify(params) : ''}`);
}
function close() {
  const {id} = appInfo();
  if (aresDevice()) ares('ares-launch', ['--close', id], {allowFail: true});
  else luna(20, `-n 1 luna://com.webos.applicationManager/closeByAppId '{"id":"${id}"}'`);
}
function appDir() {
  return `/media/developer/apps/usr/palm/applications/${appInfo().id}`;
}

// The PC address the TV reaches: the source address of the route to the TV.
function localAddressFor(target) {
  const r = spawnSync('ip', ['-4', 'route', 'get', target], {encoding: 'utf8'});
  const m = /src (\d+\.\d+\.\d+\.\d+)/.exec(r.stdout || '');
  if (m) return m[1];
  for (const list of Object.values(os.networkInterfaces()))
    for (const a of list || []) if (a.family === 'IPv4' && !a.internal) return a.address;
  die('could not determine this PC\'s LAN address');
}

function dev() {
  const port = opt('port', '8081');
  const host = opt('host-ip') || localAddressFor(aresDevice() ? aresHost() : device());
  close();
  launch({devServer: `${host}:${port}`}); // the runtime loads JS from Metro when launched with devServer
  console.log(`TV app loads JS from Metro at ${host}:${port} (start it with: npx react-native start --host 0.0.0.0)`);
}

function log() {
  const main = appInfo().main || 'rnwebos';
  const text = aresDevice()
    ? ares('ares-shell', ['-r', `cat /tmp/${main}.log`], {capture: true, allowFail: true})
    : tvShell(`cat /tmp/${main}.log`, {capture: true, allowFail: true});
  process.stdout.write(text);
}

function init() {
  const name = args[1];
  if (!name || name.startsWith('--')) die('usage: react-native-webos init <AppName> [--id com.example.app]');
  const dest = path.resolve(name);
  if (fs.existsSync(dest)) die(`${dest} already exists`);
  const id = opt('id', `com.example.${name.toLowerCase().replace(/[^a-z0-9]/g, '')}`);
  const subst = t => t.replace(/__APP_TITLE__/g, name).replace(/__APP_ID__/g, id).replace(/__APP_VENDOR__/g, opt('vendor', 'me'));
  const template = path.join(__dirname, '..', 'template');
  fs.cpSync(template, dest, {recursive: true});
  fs.renameSync(path.join(dest, '_gitignore'), path.join(dest, '.gitignore'));
  fs.renameSync(path.join(dest, '_npmrc'), path.join(dest, '.npmrc'));
  for (const f of ['App.js', 'webos/appinfo.json']) fs.writeFileSync(path.join(dest, f), subst(fs.readFileSync(path.join(dest, f), 'utf8')));
  const self = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'package.json'), 'utf8'));
  const rnVersion = self.peerDependencies['react-native'].replace('.x', '.1');
  const pkg = {
    name: name.toLowerCase().replace(/[^a-z0-9-]/g, '-'),
    version: '0.1.0',
    private: true,
    scripts: {start: 'react-native start --host 0.0.0.0', webos: 'react-native-webos run', 'webos:dev': 'react-native-webos dev', 'webos:log': 'react-native-webos log'},
    dependencies: {react: '^19.3.0', 'react-native': rnVersion, 'react-native-webos': process.env.RNW_PACKAGE_SPEC || `^${self.version}`},
    devDependencies: {'@react-native/babel-preset': rnVersion, '@react-native/metro-config': rnVersion,
      '@react-native-community/cli': 'latest', '@react-native/community-cli-plugin': rnVersion},
  };
  fs.writeFileSync(path.join(dest, 'package.json'), JSON.stringify(pkg, null, 2) + '\n');
  console.log(`Created ${name} (${id}).\n\n  cd ${name}\n  npm install\n  echo <TV-IP> > .webos-device    # or ares:<device> for Developer Mode\n  npm run webos\n`);
}

switch (cmd) {
  case 'init': init(); break;
  case 'bundle': bundle(); break;
  case 'package': packageApp(); break;
  case 'install': install(opt('ipk')); break;
  case 'launch': launch(); break;
  case 'close': close(); break;
  case 'dev': dev(); break;
  case 'log': log(); break;
  case 'run': {
    bundle();
    const ipk = packageApp();
    install(ipk);
    close();
    launch();
    break;
  }
  default:
    console.log(fs.readFileSync(__filename, 'utf8').split('*/')[0].replace(/^#!.*\n\/\*\*?/, '').replace(/^ \* ?/gm, ''));
    process.exit(cmd ? 1 : 0);
}
