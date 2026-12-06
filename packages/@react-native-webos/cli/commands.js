// React Native CLI commands for the webOS platform (registered by react-native-webos's
// react-native.config.js):  npx react-native run-webos | bundle-webos | package-webos |
//                           install-webos | dev-webos | log-webos
'use strict';
const {createProject, CliError} = require('./lib');

const deviceOptions = [
  {name: '--device <ip>', description: 'Rooted TV (webosbrew) reached over root SSH'},
  {name: '--ares <name>', description: 'Developer Mode TV, by its ares-setup-device name'},
];
const releaseOption = {name: '--release', description: 'Production JS and the release runtime'};

function command(name, description, action, options = []) {
  return {
    name,
    description,
    options,
    func: async (_argv, config, args) => {
      try {
        action(createProject({root: config.root, ...args}));
      } catch (e) {
        if (!(e instanceof CliError)) throw e;
        console.error(`error: ${e.message}`);
        process.exitCode = 1;
      }
    },
  };
}

module.exports = [
  command('run-webos', 'Bundle, package, install and launch the app on a webOS TV', p => p.run(),
    [...deviceOptions, releaseOption, {name: '--entry <file>', description: 'JS entry file (default index.js, else package.json main)'}]),
  command('bundle-webos', 'Bundle the JS for webOS (Hermes bytecode + assets) into build/webos', p => p.bundle(),
    [releaseOption, {name: '--entry <file>', description: 'JS entry file (default index.js, else package.json main)'}]),
  command('package-webos', 'Bundle the JS, then write build/webos/<id>_<version>_arm.ipk', p => { p.bundle(); return p.packageApp(); }, [releaseOption]),
  command('install-webos', 'Install the packaged app on the TV', p => p.install(), deviceOptions),
  command('dev-webos', 'Launch the app with its JS served by Metro on this PC (Fast Refresh)', p => p.dev(),
    [...deviceOptions, {name: '--port <port>', description: 'Metro port (default 8081)'},
     {name: '--host-ip <ip>', description: 'This PC\'s address as the TV sees it'}]),
  command('log-webos', 'Print the app\'s runtime log (console.* included)', p => p.log(), deviceOptions),
];
