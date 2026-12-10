/**
 * Build, package and run React Native apps on LG webOS TVs. Used by the React Native CLI commands
 * (run-webos, log-webos, ...; see react-native-webos/react-native.config.js) and by the
 * `react-native-webos` binary.
 *
 * An app keeps its webOS files in ./webos (appinfo.json, icons), like ./android and ./ios.
 *
 * TV access, either:
 *   Developer Mode (any TV): LG's ares tools. options.ares, $RNW_ARES_DEVICE, or `ares:NAME` in
 *     ./.webos-device (NAME as set up with ares-setup-device).
 *   Rooted TV (webosbrew): root SSH. options.device, $RNW_DEVICE or the IP in ./.webos-device;
 *     key from $RNW_SSH_KEY (else ssh's defaults).
 * Launch parameters reach the app as initialProps.launchParams; dev mode passes {devServer}.
 */
'use strict';
const {spawnSync} = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const {writeIpk} = require('./ipk');

class CliError extends Error {}
const die = msg => {
  throw new CliError(msg);
};

function sh(command, args, options = {}) {
  const r = spawnSync(command, args, {stdio: options.capture ? 'pipe' : 'inherit', encoding: 'utf8', ...options});
  if (r.error && !options.allowFail) die(`${command}: ${r.error.message}`);
  if (r.status !== 0 && !options.allowFail) die(`${command} ${args.join(' ')} failed`);
  return r.stdout ?? '';
}

// A dependency's directory, found on disk from `root` upwards (package "exports" maps hide most
// deep paths from require.resolve, e.g. react-native/cli.js; workspaces hoist to the repo root).
function packageDir(root, name) {
  for (let dir = root; ; dir = path.dirname(dir)) {
    const candidate = path.join(dir, 'node_modules', name);
    if (fs.existsSync(path.join(candidate, 'package.json'))) return fs.realpathSync(candidate);
    if (path.dirname(dir) === dir) return null;
  }
}

function createProject(options = {}) {
  const root = path.resolve(options.root ?? process.cwd());
  const out = path.join(root, 'build', 'webos');

  function appInfo() {
    const f = path.join(root, 'webos', 'appinfo.json');
    if (!fs.existsSync(f)) die(`${path.relative(process.cwd(), f) || f} not found: is this a webOS app?`);
    return JSON.parse(fs.readFileSync(f, 'utf8'));
  }

  // --- the native runtime: prebuilt in the react-native-webos package, or this monorepo's build
  function runtimeBinary() {
    const release = !!options.release;
    const pkg = packageDir(root, 'react-native-webos-core');
    const candidates = [
      release ? process.env.RNW_RUNTIME_RELEASE : process.env.RNW_RUNTIME,
      pkg && path.join(pkg, 'runtime', release ? 'rnwebos-release' : 'rnwebos'),
      pkg && path.join(pkg, '..', '..', 'build', release ? 'runtime-webos-release' : 'runtime-webos', 'rnwebos'),
    ];
    const found = candidates.find(c => c && fs.existsSync(c));
    if (!found) die('webOS runtime not found (set RNW_RUNTIME, or run scripts/build-runtime.sh)');
    return found;
  }

  function hermesc() {
    const pkg = packageDir(root, 'hermes-compiler');
    const bin = pkg && path.join(pkg, 'hermesc', process.platform === 'darwin' ? 'osx-bin' : 'linux64-bin', 'hermesc');
    if (!bin || !fs.existsSync(bin)) die('hermesc not found (hermes-compiler comes with react-native)');
    return bin;
  }

  // index.js, else what package.json's "main" names: a file (Expo apps: index.ts) or a module
  // (expo-router/entry)
  function entryFile() {
    if (fs.existsSync(path.join(root, 'index.js'))) return 'index.js';
    let main;
    try {
      main = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8')).main;
    } catch {}
    if (!main) return 'index.js';
    if (fs.existsSync(path.join(root, main))) return main;
    try {
      return path.relative(root, require.resolve(main, {paths: [root]}));
    } catch {
      return main;
    }
  }

  function bundle() {
    const dev = !options.release;
    fs.mkdirSync(out, {recursive: true});
    const js = path.join(out, 'index.bundle.js');
    const rn = packageDir(root, 'react-native');
    if (!rn) die('react-native is not installed in this app');
    sh(process.execPath, [path.join(rn, 'cli.js'), 'bundle', '--platform', 'webos', '--entry-file', options.entry ?? entryFile(),
      '--bundle-output', js, '--assets-dest', out, '--dev', String(dev), '--minify', String(!dev)], {cwd: root});
    sh(hermesc(), ['-emit-binary', '-O', '-w', '-out', path.join(out, 'index.hbc'), js]);
    console.log(`bundled -> ${path.relative(root, path.join(out, 'index.hbc'))}`);
  }

  function packageApp() {
    const info = appInfo();
    const stage = path.join(out, 'stage');
    fs.rmSync(stage, {recursive: true, force: true});
    fs.cpSync(path.join(root, 'webos'), stage, {recursive: true});
    const hbc = path.join(out, 'index.hbc');
    if (!fs.existsSync(hbc)) die('no bundle yet: bundle first');
    fs.copyFileSync(hbc, path.join(stage, 'index.hbc'));
    if (fs.existsSync(path.join(out, 'assets'))) fs.cpSync(path.join(out, 'assets'), path.join(stage, 'assets'), {recursive: true});
    const main = path.join(stage, info.main || 'rnwebos');
    const sdk = process.env.WEBOS_SDK || path.join(os.homedir(), 'webos-ndk', 'arm-webos-linux-gnueabi_sdk-buildroot');
    const strip = path.join(sdk, 'bin', 'arm-webos-linux-gnueabi-strip');
    if (fs.existsSync(strip)) sh(strip, ['-o', main, runtimeBinary()]);
    else fs.copyFileSync(runtimeBinary(), main);
    fs.chmodSync(main, 0o755);
    copyNativeModules(stage, fs.existsSync(strip) ? strip : null);
    copyFonts(stage);
    writeExpoConfig(stage);
    const ipk = writeIpk(stage, out);
    console.log(`packaged -> ${path.relative(root, ipk)}`);
    return ipk;
  }

  // An Expo app's config (app.json "expo", or app.config.js/ts through Expo's CLI) as app.config:
  // expo-constants' Constants.expoConfig (as Expo's native build embeds it).
  function writeExpoConfig(stage) {
    if (!packageDir(root, 'expo-constants')) return;
    let config = null;
    if (['app.config.js', 'app.config.ts', 'app.config.mjs', 'app.config.cjs'].some(f => fs.existsSync(path.join(root, f)))) {
      const expo = packageDir(root, 'expo');
      if (!expo) die('app.config.js needs the expo package to read it');
      const r = require('child_process').spawnSync(process.execPath, [path.join(expo, 'bin', 'cli'), 'config', '--json', '--type', 'public'],
        {cwd: root, encoding: 'utf8'});
      if (r.status !== 0) die(`expo config failed:\n${r.stderr}`);
      config = JSON.parse(r.stdout);
    } else if (fs.existsSync(path.join(root, 'app.json'))) {
      const app = JSON.parse(fs.readFileSync(path.join(root, 'app.json'), 'utf8'));
      config = app.expo ?? app;
    }
    if (config) fs.writeFileSync(path.join(stage, 'app.config'), JSON.stringify(config));
  }

  // Fonts: webos/fonts/ (copied with webos/), and the .ttf/.otf files in React Native's usual
  // font folders: the app's react-native.config.js `assets` and its direct dependencies'
  // `dependency.assets` (what react-native-asset links on iOS/Android), into fonts/. The runtime
  // matches fontFamily against each file's family, PostScript name and file name.
  function copyFonts(stage) {
    const readConfig = dir => {
      const file = path.join(dir, 'react-native.config.js');
      if (!fs.existsSync(file)) return null;
      try { return require(file); } catch (e) { console.warn(`warning: ${file}: ${e.message}`); return null; }
    };
    const dirs = [];
    for (const a of readConfig(root)?.assets ?? []) dirs.push(path.resolve(root, a));
    let deps = {};
    try { deps = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8')).dependencies ?? {}; } catch {}
    for (const name of Object.keys(deps)) {
      const dir = packageDir(root, name);
      for (const a of (dir && readConfig(dir)?.dependency?.assets) ?? []) dirs.push(path.resolve(dir, a));
    }
    const dest = path.join(stage, 'fonts');
    let n = 0;
    for (const dir of dirs) {
      if (!fs.existsSync(dir)) continue;
      for (const file of fs.readdirSync(dir)) {
        if (!/\.(ttf|otf)$/i.test(file)) continue;
        fs.mkdirSync(dest, {recursive: true});
        fs.copyFileSync(path.join(dir, file), path.join(dest, file));
        n++;
      }
    }
    if (n) console.log(`fonts: ${n} from ${dirs.map(d => path.relative(root, d)).join(', ')}`);
  }

  // Native modules (react-native-webos/sdk): webos/modules/*.so of the app and of each of its
  // dependencies, into the package's lib/modules/ where the runtime loads them at start.
  const STANDS_IN = {'react-native-webview': '@react-native-webos/webview'};
  function copyNativeModules(stage, strip) {
    fs.rmSync(path.join(stage, 'modules'), {recursive: true, force: true}); // the app's, copied with webos/
    const sources = [path.join(root, 'webos', 'modules')];
    let deps = {};
    try {
      deps = JSON.parse(fs.readFileSync(path.join(root, 'package.json'), 'utf8')).dependencies ?? {};
    } catch {}
    // every installed package the app depends on, directly or through others (Nitro comes with
    // the libraries built on it): its own webos/modules, and react-native-webos's prebuilt
    // modules for it (scripts/build-modules.sh) when they were built from the installed version
    const rnw = packageDir(root, 'react-native-webos-core');
    const seenPkgs = new Set();
    const queue = Object.keys(deps);
    while (queue.length) {
      const name = queue.shift();
      if (seenPkgs.has(name)) continue;
      seenPkgs.add(name);
      const dir = packageDir(root, name);
      if (!dir) continue;
      sources.push(path.join(dir, 'webos', 'modules'));
      let pkg = {};
      try {
        pkg = JSON.parse(fs.readFileSync(path.join(dir, 'package.json'), 'utf8'));
      } catch {}
      queue.push(...Object.keys(pkg.dependencies ?? {}), ...Object.keys(pkg.peerDependencies ?? {}));
      // a webOS package that stands in for this one (react-native-webos's metro.js COMPAT_PACKAGES)
      if (STANDS_IN[name]) queue.push(STANDS_IN[name]);
      const prebuilt = rnw && path.join(rnw, 'prebuilt', name);
      if (prebuilt && fs.existsSync(prebuilt)) {
        const built = fs.readFileSync(path.join(prebuilt, 'version'), 'utf8').trim();
        if (built === '*' || built === pkg.version) sources.push(prebuilt);
        else console.warn(`warning: ${name} is ${pkg.version}, react-native-webos's native module for it was built from ${built}: not packaged (rebuild with scripts/build-modules.sh)`);
      }
    }
    const dest = path.join(stage, 'lib', 'modules');
    const seen = new Map();
    for (const dir of sources) {
      if (!fs.existsSync(dir)) continue;
      for (const file of fs.readdirSync(dir).filter(f => f.endsWith('.so')).sort()) {
        if (seen.has(file)) {
          // the same library for two packages (libthorvg.so: lottie-react-native and react-native-svg)
          if (fs.readFileSync(path.join(seen.get(file), file)).equals(fs.readFileSync(path.join(dir, file)))) continue;
          die(`native module ${file} is in both ${seen.get(file)} and ${dir}`);
        }
        seen.set(file, dir);
        fs.mkdirSync(dest, {recursive: true});
        const target = path.join(dest, file);
        if (strip) sh(strip, ['--strip-unneeded', '-o', target, path.join(dir, file)]);
        else fs.copyFileSync(path.join(dir, file), target);
        console.log(`native module ${path.relative(root, path.join(dir, file))}`);
      }
    }
  }

  // --- the TV
  function deviceFile() {
    const f = path.join(root, '.webos-device');
    return fs.existsSync(f) ? fs.readFileSync(f, 'utf8').trim() : '';
  }
  function aresDevice() {
    const n = options.ares || process.env.RNW_ARES_DEVICE || (deviceFile().startsWith('ares:') ? deviceFile().slice(5) : '');
    return n || null;
  }
  function device() {
    const d = options.device || process.env.RNW_DEVICE || (deviceFile().startsWith('ares:') ? '' : deviceFile());
    if (!d) die('no TV: --device IP (rooted) or --ares NAME (Developer Mode), or write it to .webos-device');
    return d;
  }
  const ares = (tool, args, opts) => sh(tool, ['-d', aresDevice(), ...args], opts);
  // The TV's address from LG's device list: `ares-setup-device -F` prints JSON
  // ([{name, deviceinfo: {ip, port, user}, ...}] in @webos-tools/cli 3.x); older or other ares
  // tools print a table with user@ip:port.
  function aresHost() {
    const out = sh('ares-setup-device', ['-F'], {capture: true, allowFail: true});
    try {
      const dev = JSON.parse(out.slice(out.indexOf('['))).find(d => d.name === aresDevice());
      const ip = dev && (dev.deviceinfo?.ip || dev.host);
      if (ip) return ip;
    } catch {}
    const list = out + sh('ares-setup-device', ['-l'], {capture: true, allowFail: true});
    const name = aresDevice().replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
    const m = new RegExp(`^${name}\\s[^\\n]*?@([0-9.]+)`, 'm').exec(list);
    if (!m) die(`could not find the address of ares device ${aresDevice()} (pass --host-ip)`);
    return m[1];
  }
  // A command on a Developer Mode TV, as its `prisoner` user: LG's CLI allows ares-shell only for
  // other profiles (ose, apollo); ares-novacom --run works on TVs.
  const aresRun = (command, opts) => ares('ares-novacom', ['--run', command], opts);
  function sshArgs() {
    const a = ['-o', 'LogLevel=ERROR', '-o', 'ConnectTimeout=8'];
    if (process.env.RNW_SSH_KEY) a.push('-i', process.env.RNW_SSH_KEY);
    return a;
  }
  const tvShell = (command, opts) => sh('ssh', [...sshArgs(), `root@${device()}`, command], opts);
  // luna-send needs a tty (script) and a bound: subscriptions never end on their own
  function luna(seconds, args) {
    const inner = `luna-send ${args}`.replace(/"/g, '\\"');
    return tvShell(`if timeout -t 1 true 2>/dev/null; then T="timeout -t"; else T=timeout; fi; $T ${seconds} script -qc "${inner}" /dev/null`,
      {capture: true, allowFail: true});
  }

  function install(ipkPath) {
    const info = appInfo();
    const ipk = ipkPath || path.join(out, `${info.id}_${info.version}_arm.ipk`);
    if (!fs.existsSync(ipk)) die('no ipk yet: package first');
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

  // this PC's address as the TV sees it: the source address of the route to the TV
  function localAddressFor(target) {
    const r = spawnSync('ip', ['-4', 'route', 'get', target], {encoding: 'utf8'});
    const m = /src (\d+\.\d+\.\d+\.\d+)/.exec(r.stdout || '');
    if (m) return m[1];
    for (const list of Object.values(os.networkInterfaces()))
      for (const a of list || []) if (a.family === 'IPv4' && !a.internal) return a.address;
    return die('could not determine this PC\'s LAN address (pass --host-ip)');
  }

  function dev() {
    const port = options.port ?? 8081;
    const host = options.hostIp || localAddressFor(aresDevice() ? aresHost() : device());
    close();
    launch({devServer: `${host}:${port}`}); // the runtime loads JS from Metro when launched with devServer
    console.log(`the app loads JS from Metro at ${host}:${port} (start it with: npx react-native start --host 0.0.0.0)`);
  }

  function log() {
    // one log per app (/tmp/<appId>.log): each app's jail runs as its own user
    const file = `/tmp/${appInfo().id}.log`;
    process.stdout.write(aresDevice()
      ? aresRun(`cat ${file}`, {capture: true, allowFail: true})
      : tvShell(`cat ${file}`, {capture: true, allowFail: true}));
  }

  function run() {
    bundle();
    install(packageApp());
    close();
    launch();
  }

  return {bundle, packageApp, install, launch, close, dev, log, run, appInfo};
}

// `react-native-webos init`: a new app from @react-native-webos/template
function init(name, options = {}) {
  if (!name) die('usage: init <AppName> [--id com.example.app]');
  const dest = path.resolve(options.directory ?? name);
  if (fs.existsSync(dest)) die(`${dest} already exists`);
  const template = path.dirname(require.resolve('@react-native-webos/template/package.json'));
  const config = require(path.join(template, 'template.config.js'));
  const lower = name.toLowerCase().replace(/[^a-z0-9]/g, '');
  const id = options.id ?? `com.example.${lower}`;
  fs.cpSync(path.join(template, config.templateDir), dest, {recursive: true});
  for (const [from, to] of [['_gitignore', '.gitignore'], ['_npmrc', '.npmrc']])
    if (fs.existsSync(path.join(dest, from))) fs.renameSync(path.join(dest, from), path.join(dest, to));
  (function substitute(dir) {
    for (const f of fs.readdirSync(dir)) {
      const p = path.join(dir, f);
      if (fs.statSync(p).isDirectory()) substitute(p);
      else if (/\.(js|json|md|ts|tsx)$/.test(f))
        fs.writeFileSync(p, fs.readFileSync(p, 'utf8')
          .replace(/com\.example\.helloworld/g, id)
          .replace(new RegExp(config.placeholderName, 'g'), name)
          .replace(new RegExp(config.placeholderName.toLowerCase(), 'g'), lower));
    }
  })(dest);
  if (process.env.RNW_LOCAL_REPO) { // use a local checkout of this repo instead of the npm packages
    const repo = path.resolve(process.env.RNW_LOCAL_REPO);
    const local = name => `file:${path.join(repo, 'packages', name)}`;
    const pkgFile = path.join(dest, 'package.json');
    const pkg = JSON.parse(fs.readFileSync(pkgFile, 'utf8'));
    pkg.dependencies['react-native-webos-core'] = local('react-native-webos');
    pkg.overrides = {'@react-native-webos/cli': local('@react-native-webos/cli'),
      '@react-native-webos/template': local('@react-native-webos/template')};
    fs.writeFileSync(pkgFile, JSON.stringify(pkg, null, 2) + '\n');
  }
  console.log(`Created ${name} (${id}).\n\n  cd ${path.relative(process.cwd(), dest)}\n  npm install\n` +
    `  echo <TV-IP> > .webos-device      # or ares:<device> for Developer Mode\n  npx react-native run-webos\n`);
}

module.exports = {createProject, init, CliError};
