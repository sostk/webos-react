// The menu: the sections on the left (focusing one shows it), its pages on the right.
import React, {useLayoutEffect, useMemo, useRef} from 'react';
import {Pressable, ScrollView, StyleSheet, Text, View} from 'react-native';
import {TVFocusGuideView, webOSVersion} from 'react-native-webos-core';
import {SECTIONS, pagesOf} from './pages';

export default function Menu({at, onSection, onOpen}) {
  const section = SECTIONS.find(s => s.id === at.section) ?? SECTIONS[0];
  const [pages, error] = useMemo(() => {
    try {
      return [pagesOf(section)];
    } catch (e) { // a suite that cannot load: the section's own pages still show
      console.log(`TESTS section ${section.id} failed: ${e?.message ?? e}`);
      return [section.pages.map(p => ({...p, section: section.id})), String(e?.message ?? e)];
    }
  }, [section]);
  // from the pages, Left goes to their section (focusing another would show that one)
  const side = useRef(null);
  const buttons = useRef({});
  useLayoutEffect(() => side.current.setDestinations([buttons.current[section.id]]), [section]);
  return (
    <View style={styles.root}>
      <TVFocusGuideView ref={side} style={styles.side}>
        <Text style={styles.brand}>RN Tests</Text>
        <Text style={styles.version}>webOS {webOSVersion}</Text>
        {SECTIONS.map(s => (
          <Pressable key={s.id} ref={v => { buttons.current[s.id] = v; }} hasTVPreferredFocus={!at.page && s === section} onFocus={() => s !== section && onSection(s.id)}
            style={({focused}) => [styles.section, s === section && styles.sectionOn, focused && styles.focused]}>
            {({focused}) => <Text style={[styles.sectionText, focused && styles.focusedText]}>{s.title}</Text>}
          </Pressable>
        ))}
        <Text style={styles.hint}>OK: open{'\n'}BACK: this menu, then exit</Text>
      </TVFocusGuideView>
      <TVFocusGuideView key={section.id} autoFocus style={styles.main}>
        <Text style={styles.title}>{section.title}</Text>
        <Text style={styles.about}>{error ? `Some pages could not load: ${error}` : section.about}</Text>
        <ScrollView style={styles.scroll} contentContainerStyle={styles.grid}>
          {pages.map(p => (
            <Pressable key={p.id} hasTVPreferredFocus={p.id === at.page} onPress={() => onOpen(p)}
              style={({focused}) => [styles.page, focused && styles.focused]}>
              {({focused}) => (
                <>
                  <Text numberOfLines={1} style={[styles.pageTitle, focused && styles.focusedText]}>{p.title}</Text>
                  {p.about && <Text numberOfLines={1} style={[styles.pageAbout, focused && styles.focusedText]}>{p.about}</Text>}
                </>
              )}
            </Pressable>
          ))}
        </ScrollView>
      </TVFocusGuideView>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, flexDirection: 'row', backgroundColor: '#0b1016'},
  side: {width: 460, backgroundColor: '#121a24', paddingHorizontal: 40, paddingTop: 64},
  brand: {color: '#fff', fontSize: 48, fontWeight: '700', marginLeft: 24},
  version: {color: '#8fa0b3', fontSize: 24, marginLeft: 24, marginBottom: 36},
  section: {height: 76, borderRadius: 14, paddingHorizontal: 24, justifyContent: 'center', marginBottom: 8},
  sectionOn: {backgroundColor: '#22303f'},
  sectionText: {color: '#e8eef5', fontSize: 32, fontWeight: '600'},
  focused: {backgroundColor: '#61dafb'},
  focusedText: {color: '#06121a'},
  hint: {position: 'absolute', left: 64, bottom: 48, color: '#8fa0b3', fontSize: 22, lineHeight: 32},
  main: {flex: 1, paddingTop: 64},
  title: {color: '#fff', fontSize: 48, fontWeight: '700', marginLeft: 64},
  about: {color: '#8fa0b3', fontSize: 26, marginLeft: 64, marginTop: 4, marginBottom: 28},
  scroll: {flex: 1},
  grid: {flexDirection: 'row', flexWrap: 'wrap', gap: 24, paddingHorizontal: 64, paddingBottom: 64},
  page: {width: 650, height: 120, borderRadius: 16, backgroundColor: '#1a2430', paddingHorizontal: 28, justifyContent: 'center'},
  pageTitle: {color: '#fff', fontSize: 30, fontWeight: '600'},
  pageAbout: {color: '#8fa0b3', fontSize: 22, marginTop: 6},
});
