// The sound level of one of the TV's media players, by its mediaId (Video.js, compat/expo-modules/
// ExpoAudio.js). On the TV (webOS 6.5), setVolume without `ease` answers that it worked and changes
// nothing; with it, it does. Mute is also the media server's own setAudioMute: a TV without it has
// the level of 0. Resolves once the level is set; rejects if the TV can't (webOS 1-2).
import {Luna} from './luna';

const wasMuted = new Set(); // mediaIds muted by setAudioMute: only those are unmuted by it

export function setMediaAudio(mediaId, volume, muted) {
  if (muted !== wasMuted.has(mediaId)) {
    if (muted) wasMuted.add(mediaId);
    else wasMuted.delete(mediaId);
    Luna.call('luna://com.webos.media/setAudioMute', {mediaId, isMuteOn: muted}).catch(() => {});
  }
  const level = muted ? 0 : Math.round(Math.max(0, Math.min(1, volume)) * 100);
  return Luna.call('luna://com.webos.media/setVolume', {mediaId, volume: level, ease: {duration: 200, type: 'Linear'}});
}

/** The media is unloaded: forget it. */
export function forgetMediaAudio(mediaId) {
  wasMuted.delete(mediaId);
}
