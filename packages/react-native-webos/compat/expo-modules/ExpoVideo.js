// expo-video's native module ('ExpoVideo') on webOS: VideoPlayer keeps the player's state and
// emits Expo's events; a VideoView (compat/expo-video/VideoView.js) plays it with
// react-native-webos's <Video> (the TV's media player) and reports back here. expo-video's own
// JS (useVideoPlayer, createVideoPlayer, replace's source parsing) runs unchanged on top.
//
// Differences from iOS and Android: the media loads once a VideoView shows the player (the TV's
// player draws into a view's video window; there is no audio-only playback), and only the first
// VideoView of a player shows it. No thumbnails, caching, picture in picture or external playback.
import {unavailable} from './common';

export default function create() {
  const {NativeModule, SharedObject} = globalThis.expo;

  const sourceOf = source => (source == null ? null : typeof source === 'string' ? {uri: source} : source);
  const subtitleTrackOf = t => ({id: String(t.index), language: t.language ?? '', label: t.title ?? t.language ?? '',
    name: t.title ?? t.language ?? ''});
  const audioTrackOf = t => ({id: String(t.index), language: t.language ?? '', label: t.title ?? t.language ?? '',
    name: t.title ?? t.language ?? ''});

  class VideoPlayer extends SharedObject {
    constructor(source) {
      super();
      this._source = sourceOf(source);
      this._status = this._source?.uri ? 'loading' : 'idle';
      this._error = null;
      this._wantsPlay = false; // play() / pause()
      this._playing = false;
      this._loaded = false;
      this._muted = false;
      this._volume = 1;
      this._loop = false;
      this._rate = 1;
      this._time = 0; // the last reported position, and when (playing: it runs on from there)
      this._timeAt = 0;
      this._duration = 0;
      this._pendingSeek = null;
      this._timeInterval = 0;
      this._timer = null;
      this._views = []; // the VideoViews showing this player; the first one plays it
      this._subtitles = [];
      this._subtitle = undefined; // undefined: the TV's caption setting decides
      this._audioTracks = [];
      this._audio = null;
      // accepted, without effect on a TV
      this.preservesPitch = true;
      this.allowsExternalPlayback = false;
      this.isExternalPlaybackActive = false;
      this.staysActiveInBackground = false;
      this.showNowPlayingNotification = false;
      this.audioMixingMode = 'auto';
      this.keepScreenOnWhilePlaying = true;
      this.bufferOptions = {};
      this.seekTolerance = {};
      this.scrubbingModeOptions = {};
      this.targetOffsetFromLive = 0;
      this.currentLiveTimestamp = null;
      this.currentOffsetFromLive = null;
      this.availableVideoTracks = [];
      this.videoTrack = null;
      this.maxResolution = null;
    }

    // --- state the app reads and sets ---
    get playing() { return this._playing; }
    get status() { return this._status; }
    get duration() { return this._duration; }
    get isLive() { return false; }
    get currentTime() {
      if (this._pendingSeek != null) return this._pendingSeek;
      if (!this._playing) return this._time;
      const t = this._time + ((Date.now() - this._timeAt) / 1000) * this._rate;
      return this._duration > 0 ? Math.min(t, this._duration) : t;
    }
    set currentTime(seconds) {
      const t = Math.max(0, Number(seconds) || 0);
      this._time = t;
      this._timeAt = Date.now();
      const view = this._views[0];
      if (view && this._loaded) view.seek(t);
      else this._pendingSeek = t;
    }
    get bufferedPosition() { return this._status === 'error' ? -1 : this.currentTime; }
    get muted() { return this._muted; }
    set muted(value) {
      value = !!value;
      if (value === this._muted) return;
      const old = this._muted;
      this._muted = value;
      this.emit('mutedChange', {muted: value, oldMuted: old});
      this._changed();
    }
    get volume() { return this._volume; }
    set volume(value) {
      value = Math.min(1, Math.max(0, Number(value) || 0));
      if (value === this._volume) return;
      const old = this._volume;
      this._volume = value;
      this.emit('volumeChange', {volume: value, oldVolume: old});
      this._changed();
    }
    get loop() { return this._loop; }
    set loop(value) { this._loop = !!value; this._changed(); }
    get playbackRate() { return this._rate; }
    set playbackRate(value) {
      value = Number(value) || 1;
      if (value === this._rate) return;
      const old = this._rate;
      this._time = this.currentTime;
      this._timeAt = Date.now();
      this._rate = value;
      this.emit('playbackRateChange', {playbackRate: value, oldPlaybackRate: old});
      this._changed();
    }
    get timeUpdateEventInterval() { return this._timeInterval; }
    set timeUpdateEventInterval(seconds) {
      this._timeInterval = Number(seconds) || 0;
      if (this._timer) clearInterval(this._timer);
      this._timer = null;
      if (this._timeInterval > 0) {
        const tick = () => this.emit('timeUpdate', {currentTime: this.currentTime, currentLiveTimestamp: null,
          currentOffsetFromLive: null, bufferedPosition: this.bufferedPosition});
        tick();
        this._timer = setInterval(tick, this._timeInterval * 1000);
      }
    }
    get availableSubtitleTracks() { return this._subtitles; }
    get subtitleTrack() { return this._subtitle ?? null; }
    set subtitleTrack(track) {
      const next = track == null ? null : this._subtitles.find(t => t.id === track.id) ?? null;
      const old = this._subtitle ?? null;
      this._subtitle = next;
      if (next !== old) this.emit('subtitleTrackChange', {subtitleTrack: next, oldSubtitleTrack: old});
      this._changed();
    }
    get availableAudioTracks() { return this._audioTracks; }
    get audioTrack() { return this._audio; }
    set audioTrack(track) {
      const next = track == null ? null : this._audioTracks.find(t => t.id === track.id) ?? null;
      const old = this._audio;
      this._audio = next;
      if (next !== old) this.emit('audioTrackChange', {audioTrack: next, oldAudioTrack: old});
      this._changed();
    }

    // --- methods ---
    play() { this._wantsPlay = true; this._sync(); }
    pause() { this._wantsPlay = false; this._sync(); }
    seekBy(seconds) { this.currentTime = this.currentTime + (Number(seconds) || 0); }
    replay() { this.currentTime = 0; this.play(); }
    replace(source) {
      const old = this._source;
      this._source = sourceOf(source);
      this._loaded = false;
      this._time = 0;
      this._duration = 0;
      this._pendingSeek = null;
      this._subtitles = [];
      this._subtitle = undefined;
      this._audioTracks = [];
      this._audio = null;
      this._setStatus(this._source?.uri ? 'loading' : 'idle');
      this.emit('sourceChange', {source: this._source, oldSource: old});
      this._sync();
    }
    async replaceAsync(source) { this.replace(source); }
    async generateThumbnailsAsync() { throw unavailable('VideoPlayer', 'generateThumbnailsAsync'); }
    release() {
      if (this._timer) clearInterval(this._timer);
      this._timer = null;
      super.release?.();
    }

    // --- the VideoViews (compat/expo-video/VideoView.js) ---
    // view: {seek(seconds), update()}; the first attached plays the media
    _attach(view) {
      this._views.push(view);
      this._changed();
    }
    _detach(view) {
      const first = this._views[0] === view;
      this._views = this._views.filter(v => v !== view);
      if (first) { // the media goes with the view; another one loads it again from here
        this._pendingSeek ??= this.currentTime;
        this._loaded = false;
        if (this._source?.uri && this._status !== 'error') this._setStatus('loading');
      }
      this._sync();
    }
    _isPrimary(view) { return this._views[0] === view; }
    _videoProps() { // what the playing view gives <Video>
      const subtitle = this._subtitle;
      return {
        uri: this._source?.uri ?? null,
        drm: this._source?.drm,
        headers: this._source?.headers,
        paused: !this._wantsPlay,
        muted: this._muted,
        volume: this._volume,
        rate: this._rate,
        repeat: this._loop,
        selectedTextTrack: subtitle === undefined ? {type: 'system'}
          : subtitle === null ? {type: 'disabled'} : {type: 'index', value: Number(subtitle.id)},
        selectedAudioTrack: this._audio ? {type: 'index', value: Number(this._audio.id)} : undefined,
      };
    }
    _onLoad({duration, audioTracks}) {
      this._loaded = true;
      this._duration = duration ?? 0;
      const tracks = (audioTracks ?? []).map(audioTrackOf);
      const oldTracks = this._audioTracks;
      this._audioTracks = tracks;
      if (tracks.length || oldTracks.length)
        this.emit('availableAudioTracksChange', {availableAudioTracks: tracks, oldAvailableAudioTracks: oldTracks});
      if (this._pendingSeek != null) {
        const t = this._pendingSeek;
        this._pendingSeek = null;
        if (t > 0) this._views[0]?.seek(t);
        this._time = t;
        this._timeAt = Date.now();
      }
      this._setStatus('readyToPlay');
      this.emit('sourceLoad', {videoSource: this._source, duration: this._duration, availableVideoTracks: [],
        availableSubtitleTracks: this._subtitles, availableAudioTracks: tracks});
      this._sync();
    }
    _onProgress({currentTime}) {
      if (this._pendingSeek != null) return;
      this._time = currentTime ?? 0;
      this._timeAt = Date.now();
    }
    _onSeek({currentTime}) {
      this._time = currentTime ?? this._time;
      this._timeAt = Date.now();
    }
    _onBuffer({isBuffering}) {
      if (this._loaded) this._setStatus(isBuffering ? 'loading' : 'readyToPlay');
    }
    _onEnd() {
      this._time = this._duration;
      this._timeAt = Date.now();
      this._wantsPlay = false;
      this._sync();
      this.emit('playToEnd');
    }
    _onError({error}) {
      const message = error?.errorText ?? error?.errorString ?? error?.message ??
        (typeof error === 'string' ? error : JSON.stringify(error ?? 'unknown player error'));
      this._error = {message: String(message)};
      this._loaded = false;
      this._setStatus('error');
      this._sync();
    }
    _onTextTracks({textTracks}) {
      const tracks = (textTracks ?? []).map(subtitleTrackOf);
      const old = this._subtitles;
      this._subtitles = tracks;
      this.emit('availableSubtitleTracksChange', {availableSubtitleTracks: tracks, oldAvailableSubtitleTracks: old});
    }

    _setStatus(status) {
      if (status === this._status) return;
      const old = this._status;
      this._status = status;
      if (status === 'error') this.emit('statusChange', {status, oldStatus: old, error: this._error});
      else {
        this._error = null;
        this.emit('statusChange', {status, oldStatus: old});
      }
    }
    // playing: asked to play, loaded and shown
    _sync() {
      const playing = this._wantsPlay && this._loaded && this._views.length > 0;
      if (playing !== this._playing) {
        this._time = this.currentTime;
        this._timeAt = Date.now();
        this._playing = playing;
        this.emit('playingChange', {isPlaying: playing, oldIsPlaying: !playing});
      }
      this._changed();
    }
    _changed() {
      for (const view of this._views) view.update();
    }
  }

  const module = new NativeModule();
  module.__expo_module_name__ = 'ExpoVideo';
  return Object.assign(module, {
    VideoPlayer,
    isPictureInPictureSupported: () => false,
    async clearVideoCacheAsync() {},
    async setVideoCacheSizeAsync() {},
    getCurrentVideoCacheSize: () => 0,
  });
}
