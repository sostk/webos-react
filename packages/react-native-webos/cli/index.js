#!/usr/bin/env node
/**
 * react-native-webos CLI — build, package and run React Native apps on LG webOS TVs.
 *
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
 * TV access: root SSH (webosbrew-rooted TV). Device from --device, $RNW_DEVICE or ./.webos-device;
 * key from $RNW_SSH_KEY (else ssh's defaults).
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
function device() {
  const d = opt('device') || process.env.RNW_DEVICE ||
    (fs.existsSync(path.join(app, '.webos-device')) ? fs.readFileSync(path.join(app, '.webos-device'), 'utf8').trim() : '');
  if (!d) die('no TV: pass --device IP, set RNW_DEVICE or write the IP to .webos-device');
  return d;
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
  const remote = `/tmp/${path.basename(ipk)}`;
  sh('scp', [...sshArgs(), '-q', ipk, `root@${device()}:${remote}`]);
  const reply = luna(90, `-i -a com.webos.appInstallService luna://com.webos.appInstallService/dev/install '{"id":"${info.id}","ipkUrl":"${remote}","subscribe":true}'`);
  tvShell(`rm -f ${remote}`, {allowFail: true});
  const state = /"state":"(installed|install failed|failed)"|errorText":"([^"]*)"/.exec(reply);
  if (!state || state[1] !== 'installed') die(`install failed: ${state ? state[0] : reply.slice(0, 300)}`);
  console.log(`installed ${info.id} on ${device()}`);
}

function launch() {
  const {id} = appInfo();
  luna(20, `-n 1 luna://com.webos.applicationManager/launch '{"id":"${id}"}'`);
  console.log(`launched ${id}`);
}
function close() {
  const {id} = appInfo();
  luna(20, `-n 1 luna://com.webos.applicationManager/closeByAppId '{"id":"${id}"}'`);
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
  const host = localAddressFor(device());
  tvShell(`echo ${host}:${port} > ${appDir()}/devserver`);
  console.log(`TV app now loads JS from Metro at ${host}:${port} (start it with: npx react-native start --host 0.0.0.0)`);
  close();
  launch();
}

function log() {
  const main = appInfo().main || 'rnwebos';
  process.stdout.write(tvShell(`cat /tmp/${main}.log`, {capture: true, allowFail: true}));
}

switch (cmd) {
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
    tvShell(`rm -f ${appDir()}/devserver`, {allowFail: true}); // embedded bundle; `dev` re-enables Metro
    close();
    launch();
    break;
  }
  default:
    console.log(fs.readFileSync(__filename, 'utf8').split('*/')[0].replace(/^#!.*\n\/\*\*?/, '').replace(/^ \* ?/gm, ''));
    process.exit(cmd ? 1 : 0);
}
