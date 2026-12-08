// RN Tests: every test of react-native-webos in one app. The menu lists them by section; OK opens
// one, BACK returns to the menu. Launch parameters open a page at once, also while the app runs:
//   {"test": "input"}                       a page (its id in src/pages.js)
//   {"test": "libraries", "only": "svg"}    the other parameters go to the page
import React, {useEffect, useState} from 'react';
import {BackHandler, StyleSheet, Text, View} from 'react-native';
import {addRelaunchListener} from 'react-native-webos-core';
import Menu from './src/Menu';
import {SECTIONS, findPage} from './src/pages';

// Handlers run last-added first: this one, added before any page's, gets the BACKs no page takes.
let leavePage = null;
BackHandler.addEventListener('hardwareBackPress', () => {
  if (!leavePage) return false; // at the menu: leave the app
  leavePage();
  return true;
});

// A page that cannot load or render must not take the menu down with it
class Boundary extends React.Component {
  state = {error: null};
  static getDerivedStateFromError(error) { return {error}; }
  componentDidCatch(error) { console.log(`TESTS page failed: ${error?.message ?? error}`); }
  render() {
    if (!this.state.error) return this.props.children;
    return (
      <View style={styles.error}>
        <Text style={styles.errorTitle}>This page failed</Text>
        <Text style={styles.errorText}>{String(this.state.error?.message ?? this.state.error)}</Text>
        <Text style={styles.errorText}>BACK: the menu</Text>
      </View>
    );
  }
}

function Page({page, params}) {
  const Component = page.load();
  return <Component launchParams={{...page.params, ...params}} />;
}

// What launch parameters ask for: {page, params, run} or null. `run` keys the page: the same one
// asked for again starts over.
let runs = 0;
function fromParams(all) {
  const {test, ...params} = all ?? {};
  if (typeof test !== 'string') return null;
  const page = findPage(test);
  if (!page) console.log(`TESTS no page "${test}"`);
  return page && {page, params, run: ++runs};
}

export default function App({launchParams}) {
  const [open, setOpen] = useState(() => fromParams(launchParams));
  const [at, setAt] = useState({section: open?.page.section ?? SECTIONS[0].id, page: open?.page.id}); // the menu's place
  useEffect(() => {
    const sub = addRelaunchListener(params => {
      const next = fromParams(params);
      if (next) setOpen(next);
    });
    return () => sub.remove();
  }, []);
  useEffect(() => {
    console.log(`TESTS ${open ? `page ${open.page.id}` : 'menu'}`);
    if (open) setAt({section: open.page.section, page: open.page.id});
    leavePage = open ? () => setOpen(null) : null;
  }, [open]);

  if (!open) return <Menu at={at} onSection={id => setAt({section: id})} onOpen={page => setOpen({page, params: {}, run: ++runs})} />;
  const content = <Page key={open.run} page={open.page} params={open.params} />;
  // (no view around the page: some show video through the window)
  return open.page.fatal ? content : <Boundary key={open.run}>{content}</Boundary>;
}

const styles = StyleSheet.create({
  error: {flex: 1, backgroundColor: '#101820', padding: 96, gap: 24},
  errorTitle: {color: '#fca5a5', fontSize: 48, fontWeight: '700'},
  errorText: {color: '#e8eef5', fontSize: 28},
});
