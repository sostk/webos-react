#!/usr/bin/env node
// react-native-webos: `init` creates a webOS app; the other commands mirror the React Native CLI
// ones (run-webos, ...) for use outside it:  react-native-webos run|bundle|package|install|dev|log
'use strict';
const {createProject, init, CliError} = require('./lib');

const argv = process.argv.slice(2);
const flag = name => argv.includes(`--${name}`);
const opt = name => {
  const i = argv.indexOf(`--${name}`);
  return i >= 0 && argv[i + 1] && !argv[i + 1].startsWith('--') ? argv[i + 1] : undefined;
};
const options = {
  device: opt('device'), ares: opt('ares'), release: flag('release'), entry: opt('entry'),
  port: opt('port'), hostIp: opt('host-ip'), id: opt('id'), directory: opt('directory'),
};
try {
  const cmd = argv[0];
  if (cmd === 'init') init(argv[1], options);
  else if (['run', 'bundle', 'install', 'dev', 'log', 'launch', 'close'].includes(cmd)) createProject(options)[cmd]();
  else if (cmd === 'package') createProject(options).packageApp();
  else {
    console.log('usage: react-native-webos init <AppName> [--id com.example.app]\n' +
      '       react-native-webos run|bundle|package|install|dev|log [--device IP | --ares NAME] [--release]\n' +
      'In an app, the same commands are available as `npx react-native run-webos` etc.');
    process.exitCode = cmd ? 1 : 0;
  }
} catch (e) {
  if (!(e instanceof CliError)) throw e;
  console.error(`react-native-webos: ${e.message}`);
  process.exitCode = 1;
}
