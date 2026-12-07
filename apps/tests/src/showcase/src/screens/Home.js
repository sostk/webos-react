// Home: a hero for the focused movie, then rows. Continue watching and My List come from MMKV;
// the photo rows are fetched with react-query and laid out by FlashList.
import React, {useMemo, useRef, useState} from 'react';
import {Image, ScrollView, StyleSheet, Text, View} from 'react-native';
import LinearGradient from 'react-native-linear-gradient';
import {FlashList} from '@shopify/flash-list';
import {useQuery} from '@tanstack/react-query';
import {VIDEOS, PHOTO_PAGES, fetchPhotos, videoById} from '../catalog';
import {useMyList, useProgress} from '../store';
import {Card, FocusButton, colors} from '../ui';

function Row({title, children}) {
  return (
    <View style={styles.row}>
      <Text style={styles.rowTitle}>{title}</Text>
      {children}
    </View>
  );
}

function VideoRow({title, videos, progress, navigation, onFocusVideo}) {
  return (
    <Row title={title}>
      <ScrollView horizontal showsHorizontalScrollIndicator={false} contentContainerStyle={styles.rowContent}>
        {videos.map(v => {
          const p = progress[v.id];
          return (
            <Card key={v.id} image={v.poster} title={v.title} subtitle={`${v.year} · ${v.minutes} min · ${v.kind}`}
              progress={p ? p.position / p.duration : 0}
              onFocus={() => onFocusVideo(v)} onPress={() => navigation.navigate('Details', {id: v.id})} />
          );
        })}
      </ScrollView>
    </Row>
  );
}

function PhotoRow({page, navigation}) {
  const {data, error, isPending} = useQuery({queryKey: ['photos', page], queryFn: () => fetchPhotos(page), staleTime: 10 * 60_000});
  return (
    <Row title={`Photography · page ${page}`}>
      {isPending ? <Text style={styles.note}>Loading…</Text>
        : error ? <Text style={styles.note}>Could not load: {error.message}</Text>
        : (
          <View style={{height: 290}}>
            <FlashList horizontal data={data} keyExtractor={p => p.id} contentContainerStyle={styles.rowContent}
              showsHorizontalScrollIndicator={false}
              renderItem={({item}) => (
                <Card image={item.thumb} title={item.author} subtitle={`${item.width} × ${item.height}`} width={320} height={180}
                  onPress={() => navigation.navigate('Photo', {photo: item})} />
              )} />
          </View>
        )}
    </Row>
  );
}

export default function Home({navigation}) {
  const [hero, setHero] = useState(VIDEOS[0]);
  const [myList] = useMyList();
  const progress = useProgress();
  const continuing = useMemo(() => Object.entries(progress).sort((a, b) => b[1].at - a[1].at)
    .map(([id]) => videoById(id)).filter(Boolean), [progress]);
  const listed = useMemo(() => myList.map(videoById).filter(Boolean), [myList]);
  const scroll = useRef(null);
  const toTop = () => scroll.current?.scrollTo({y: 0, animated: true}); // the whole hero back in view
  return (
    <View style={styles.root}>
      <Image source={{uri: hero.backdrop}} style={styles.backdrop} resizeMode="cover" />
      <LinearGradient start={{x: 0, y: 0}} end={{x: 1, y: 0}} colors={[colors.bg, colors.bg, 'rgba(11,15,20,0)']} locations={[0, 0.28, 0.6]} style={StyleSheet.absoluteFill} />
      <LinearGradient colors={['rgba(11,15,20,0.2)', 'rgba(11,15,20,0.85)', colors.bg]} locations={[0, 0.45, 0.62]} style={StyleSheet.absoluteFill} />
      <ScrollView ref={scroll} style={StyleSheet.absoluteFill} contentContainerStyle={styles.scroll}>
        <View style={styles.hero}>
          <Text style={styles.brand}>Showcase</Text>
          <Text style={styles.heroTitle}>{hero.title}</Text>
          <Text style={styles.heroMeta}>{hero.year} · {hero.minutes} min · {hero.kind}</Text>
          <Text style={styles.heroText} numberOfLines={3}>{hero.description}</Text>
          <View style={styles.heroButtons}>
            <FocusButton preferred icon="▶" title="Play" onFocus={toTop} onPress={() => navigation.navigate('Player', {id: hero.id})} />
            <FocusButton title="Details" onFocus={toTop} onPress={() => navigation.navigate('Details', {id: hero.id})} />
            <FocusButton title="Search" onFocus={toTop} onPress={() => navigation.navigate('Search')} />
          </View>
        </View>
        {continuing.length > 0 && <VideoRow title="Continue watching" videos={continuing} progress={progress} navigation={navigation} onFocusVideo={setHero} />}
        <VideoRow title="Open movies" videos={VIDEOS} progress={progress} navigation={navigation} onFocusVideo={setHero} />
        {listed.length > 0 && <VideoRow title="My List" videos={listed} progress={progress} navigation={navigation} onFocusVideo={setHero} />}
        {PHOTO_PAGES.map(page => <PhotoRow key={page} page={page} navigation={navigation} />)}
      </ScrollView>
    </View>
  );
}

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: colors.bg},
  backdrop: {position: 'absolute', top: 0, right: 0, width: 1400, height: 788},
  scroll: {paddingBottom: 80},
  hero: {paddingHorizontal: 96, paddingTop: 72, height: 640},
  brand: {color: colors.accent, fontSize: 28, fontWeight: '700', letterSpacing: 4},
  heroTitle: {color: colors.text, fontSize: 80, fontWeight: '700', marginTop: 120},
  heroMeta: {color: colors.dim, fontSize: 28, marginTop: 8},
  heroText: {color: colors.text, fontSize: 28, lineHeight: 40, marginTop: 20, width: 900},
  heroButtons: {flexDirection: 'row', marginTop: 36},
  row: {marginTop: 28},
  rowTitle: {color: colors.text, fontSize: 32, fontWeight: '600', marginLeft: 96, marginBottom: 14},
  rowContent: {paddingHorizontal: 96, paddingVertical: 12},
  note: {color: colors.dim, fontSize: 24, marginLeft: 96, height: 60},
});
