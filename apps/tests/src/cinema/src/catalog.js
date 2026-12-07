// The catalog: free, openly licensed films and public test streams. The Blender Foundation's open
// movies are CC BY (credits shown in the app); the test streams are published by their providers
// for player testing. Artwork is a frame of each video, bundled with the app.

const BLENDER_TOS_SUBS = 'https://download.blender.org/demo/movies/ToS/subtitles/';
const BLENDER_SINTEL_SUBS = 'https://download.blender.org/durian/subs/';

const srt = (base, file, title, language) => ({title, language, type: 'application/x-subrip', uri: base + file});

export const TITLES = [
  {
    id: 'tears-of-steel',
    title: 'Tears of Steel',
    kicker: 'Blender Open Movie',
    year: 2012,
    minutes: 12,
    genres: ['Sci-fi', 'Action'],
    badges: ['HD', 'HLS', 'Subtitles'],
    description:
      'In an apocalyptic future, a group of soldiers and scientists takes refuge in Amsterdam to try to ' +
      'stop an army of robots that threatens the planet — and to mend a broken heart from long ago.',
    credit: 'Blender Foundation · mango.blender.org · CC BY 3.0',
    uri: 'https://demo.unified-streaming.com/k8s/features/stable/video/tears-of-steel/tears-of-steel.ism/.m3u8',
    card: require('../assets/tos-card.jpg'),
    backdrop: require('../assets/tos-backdrop.jpg'),
    textTracks: [
      srt(BLENDER_TOS_SUBS, 'TOS-en.srt', 'English', 'en'),
      srt(BLENDER_TOS_SUBS, 'TOS-de.srt', 'Deutsch', 'de'),
      srt(BLENDER_TOS_SUBS, 'TOS-es.srt', 'Español', 'es'),
      srt(BLENDER_TOS_SUBS, 'TOS-fr-orig.srt', 'Français', 'fr'),
      srt(BLENDER_TOS_SUBS, 'TOS-it.srt', 'Italiano', 'it'),
      srt(BLENDER_TOS_SUBS, 'TOS-nl.srt', 'Nederlands', 'nl'),
    ],
  },
  {
    id: 'big-buck-bunny',
    title: 'Big Buck Bunny',
    kicker: 'Blender Open Movie',
    year: 2008,
    minutes: 10,
    genres: ['Animation', 'Comedy'],
    badges: ['Full HD', 'HLS'],
    description:
      'A giant, gentle rabbit enjoys a quiet day in the meadow — until three bullying rodents push him ' +
      'too far. Then it is payback time, in the most elaborate way imaginable.',
    credit: 'Blender Foundation · peach.blender.org · CC BY 3.0',
    uri: 'https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8',
    card: require('../assets/bbb-card.jpg'),
    backdrop: require('../assets/bbb-backdrop.jpg'),
  },
  {
    id: 'sintel',
    title: 'Sintel',
    kicker: 'Blender Open Movie',
    year: 2010,
    minutes: 15,
    genres: ['Fantasy', 'Adventure'],
    badges: ['Full HD', 'MKV', 'Subtitles'],
    description:
      'A lonely young woman sets out on a dangerous quest through a hostile land to find the baby dragon ' +
      'she once rescued and lost. What she finds is not what she was looking for.',
    credit: 'Blender Foundation · durian.blender.org · CC BY 3.0',
    uri: 'https://download.blender.org/demo/movies/Sintel.2010.1080p.mkv',
    card: require('../assets/sintel-card.jpg'),
    backdrop: require('../assets/sintel-backdrop.jpg'),
    textTracks: [
      srt(BLENDER_SINTEL_SUBS, 'sintel_fr.srt', 'Français', 'fr'),
      srt(BLENDER_SINTEL_SUBS, 'sintel_nl.srt', 'Nederlands', 'nl'),
      srt(BLENDER_SINTEL_SUBS, 'sintel_pl.srt', 'Polski', 'pl'),
      srt(BLENDER_SINTEL_SUBS, 'sintel_ru.srt', 'Русский', 'ru'),
    ],
  },
  {
    id: 'sintel-trailer',
    title: 'Sintel — Trailer',
    kicker: 'Trailer',
    year: 2010,
    minutes: 1,
    genres: ['Fantasy'],
    badges: ['HD', 'MP4'],
    description: 'The trailer for Sintel, the Blender Foundation\'s third open movie.',
    credit: 'Blender Foundation · durian.blender.org · CC BY 3.0',
    uri: 'https://download.blender.org/durian/trailer/sintel_trailer-720p.mp4',
    card: require('../assets/trailer-card.jpg'),
    backdrop: require('../assets/sintel-backdrop.jpg'),
  },
  {
    id: 'live-test',
    title: 'Live Test Channel',
    kicker: 'Live',
    live: true,
    genres: ['Test signal'],
    badges: ['LIVE', '720p', 'HLS'],
    description: 'A continuous live HLS stream with a test pattern and a running clock, from Unified Streaming.',
    credit: 'Unified Streaming demo stream',
    uri: 'https://demo.unified-streaming.com/k8s/live/stable/live.isml/.m3u8',
    card: require('../assets/live-card.jpg'),
  },
  {
    id: 'bipbop',
    title: 'Bipbop — Advanced',
    kicker: 'Streaming test',
    minutes: 10,
    genres: ['Test stream'],
    badges: ['Adaptive', 'HLS', 'Subtitles'],
    description:
      'Apple\'s reference HLS stream: adaptive bitrates up to 1080p, alternate audio and WebVTT subtitle ' +
      'renditions in the stream itself.',
    credit: 'Apple HLS examples',
    uri: 'https://devstreaming-cdn.apple.com/videos/streaming/examples/img_bipbop_adv_example_ts/master.m3u8',
    card: require('../assets/bipbop-card.jpg'),
  },
];

export const byId = Object.fromEntries(TITLES.map(t => [t.id, t]));

export const ROWS = [
  {title: 'Blender Open Movies', ids: ['tears-of-steel', 'big-buck-bunny', 'sintel']},
  {title: 'Live', ids: ['live-test']},
  {title: 'Trailers & streaming tests', ids: ['sintel-trailer', 'bipbop']},
];

export function metaLine(t) {
  const parts = [];
  if (t.live) parts.push('Live now');
  if (t.year) parts.push(String(t.year));
  if (t.minutes) parts.push(t.minutes >= 60 ? `${Math.floor(t.minutes / 60)} h ${t.minutes % 60} min` : `${t.minutes} min`);
  if (t.genres?.length) parts.push(t.genres.join(', '));
  return parts.join('  ·  ');
}
