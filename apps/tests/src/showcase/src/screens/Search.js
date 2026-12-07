// Search: a TextInput (the TV keyboard) filtering the movies by title and description.
import React, {useMemo, useState} from 'react';
import {ScrollView, StyleSheet, Text, TextInput, View} from 'react-native';
import {VIDEOS} from '../catalog';
import {Card, colors} from '../ui';

export default function Search({navigation}) {
  const [query, setQuery] = useState('');
  const results = useMemo(() => {
    const q = query.trim().toLowerCase();
    return q ? VIDEOS.filter(v => (v.title + ' ' + v.description).toLowerCase().includes(q)) : VIDEOS;
  }, [query]);
  return (
    <View style={styles.root}>
      <Text style={styles.heading}>Search</Text>
      <TextInput style={styles.input} value={query} onChangeText={setQuery} placeholder="Title or words in the description"
        placeholderTextColor={colors.dim} hasTVPreferredFocus returnKeyType="search" />
      <Text style={styles.count}>{results.length} {results.length === 1 ? 'result' : 'results'}</Text>
      <ScrollView contentContainerStyle={styles.grid}>
        {results.map(v => (
          <View key={v.id} style={styles.cell}>
            <Card image={v.poster} title={v.title} subtitle={`${v.year} · ${v.kind}`} onPress={() => navigation.navigate('Details', {id: v.id})} />
          </View>
        ))}
      </ScrollView>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: colors.bg, paddingTop: 72},
  heading: {color: colors.text, fontSize: 56, fontWeight: '700', marginLeft: 96},
  input: {color: colors.text, fontSize: 32, backgroundColor: colors.panel, borderRadius: 12, marginLeft: 96, marginTop: 24,
          width: 900, paddingHorizontal: 20, paddingVertical: 14},
  count: {color: colors.dim, fontSize: 24, marginLeft: 96, marginTop: 16},
  grid: {flexDirection: 'row', flexWrap: 'wrap', paddingHorizontal: 96, paddingTop: 16, paddingBottom: 80},
  cell: {marginBottom: 32},
});
