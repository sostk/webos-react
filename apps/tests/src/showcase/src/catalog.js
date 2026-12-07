// The catalogue: open movies that play on LG's media pipeline (HLS, MP4, MOV), and photo rows
// fetched at runtime from picsum.photos' list API (react-query).
const poster = id => `https://picsum.photos/seed/showcase-${id}/480/270`;
const backdrop = id => `https://picsum.photos/seed/showcase-${id}/1280/720`;

export const VIDEOS = [
  {id: 'tos-hls', title: 'Tears of Steel', year: 2012, minutes: 12, kind: 'HLS',
   uri: 'https://test-streams.mux.dev/tos_ismc/main.m3u8',
   description: 'In an apocalyptic future, a group of soldiers and scientists takes refuge in Amsterdam to try to stop an army of robots that threatens the planet. A Blender Foundation open movie.',
   backdrop: 'https://mango.blender.org/wp-content/uploads/2013/05/01_thom_celia_bridge.jpg'},
  {id: 'bbb-hls', title: 'Big Buck Bunny', year: 2008, minutes: 10, kind: 'HLS',
   uri: 'https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8',
   description: 'A giant rabbit with a heart bigger than himself takes on three bullying rodents. A Blender Foundation open movie.',
   backdrop: 'https://peach.blender.org/wp-content/uploads/title_anouncement.jpg'},
  {id: 'sintel-trailer', title: 'Sintel (trailer)', year: 2010, minutes: 1, kind: 'MP4',
   uri: 'https://download.blender.org/durian/trailer/sintel_trailer-480p.mp4',
   description: 'A lonely young woman, Sintel, helps and befriends a dragon, whom she calls Scales. A Blender Foundation open movie.'},
  {id: 'bbb-trailer', title: 'Big Buck Bunny (trailer)', year: 2008, minutes: 1, kind: 'MOV',
   uri: 'https://download.blender.org/peach/trailer/trailer_480p.mov',
   description: 'The trailer of Big Buck Bunny, as a QuickTime file.'},
  {id: 'tos-720', title: 'Tears of Steel 720p', year: 2012, minutes: 12, kind: 'MOV',
   uri: 'https://download.blender.org/demo/movies/ToS/tears_of_steel_720p.mov',
   description: 'Tears of Steel as one progressive 720p file (seeking uses HTTP ranges).'},
  {id: 'bipbop-ts', title: 'Bip Bop (TS, subtitles)', year: 2016, minutes: 30, kind: 'HLS',
   uri: 'https://devstreaming-cdn.apple.com/videos/streaming/examples/img_bipbop_adv_example_ts/master.m3u8',
   description: "Apple's HLS example: several bit rates, alternative audio and WebVTT subtitles in MPEG-TS segments."},
  {id: 'bipbop-hevc', title: 'Bip Bop (HEVC)', year: 2017, minutes: 30, kind: 'HLS',
   uri: 'https://devstreaming-cdn.apple.com/videos/streaming/examples/bipbop_adv_example_hevc/master.m3u8',
   description: "Apple's HLS example in HEVC with fragmented MP4 segments."},
].map(v => ({...v, poster: poster(v.id), backdrop: v.backdrop ?? backdrop(v.id)}));

export const videoById = id => VIDEOS.find(v => v.id === id);

export const PHOTO_PAGES = [1, 2, 3, 4, 5, 6];

export async function fetchPhotos(page) {
  const res = await fetch(`https://picsum.photos/v2/list?page=${page}&limit=24`);
  if (!res.ok) throw new Error(`picsum: HTTP ${res.status}`);
  const list = await res.json();
  return list.map(p => ({
    id: p.id, author: p.author, width: p.width, height: p.height,
    thumb: `https://picsum.photos/id/${p.id}/480/270`,
    full: `https://picsum.photos/id/${p.id}/1600/900`,
  }));
}
