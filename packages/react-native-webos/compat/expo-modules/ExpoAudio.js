// expo-audio's native module ('ExpoAudio') on webOS: AudioPlayer and AudioPlaylist play through
// the runtime's WebOSMediaPlayer (LG's NDL media library, as <Video> does) without a video window;
// volume, mute and rate go to the TV's media server (com.webos.media setVolume / setPlayRate).
// expo-audio's own JS (useAudioPlayer, useAudioPlayerStatus, createAudioPlayer, useAudioPlaylist,
// the source resolution) runs unchanged on top.
//
// Differences from iOS and Android:
// - recording and audio streams are unavailable (a TV gives apps no microphone): the recorder's
//   and stream's methods throw ERR_UNAVAILABLE, recording permission is denied;
// - no audio sampling, lock-screen controls, external playback or pitch correction settings;
//   preload() only remembers the source;
// - a source's headers are not sent;
// - players pause while the app is in the background, unless setAudioModeAsync({
//   shouldPlayInBackground: true });
// - each loaded player holds one of the TV's media players: five from webOS 5, one before (shared
//   with <Video>), so before webOS 5 one sound plays at a time.
import {AppState, DeviceEventEmitter, Platform, TurboModuleRegistry} from 'react-native';
import {Luna} from '../../luna';
import {toPath, unavailable} from './common';

const Media = TurboModuleRegistry.get('WebOSMediaPlayer');

// the media URI of an expo-audio source ({uri} after its resolveSource, or a string)
function mediaUri(source) {
  const uri = typeof source === 'string' ? source : source?.uri;
  if (!uri) return null;
  if (/^[a-z][a-z0-9+.-]*:/i.test(uri) && !/^file:/i.test(uri)) return uri;
  return `file://${encodeURI(toPath(uri))}`;
}

function transportType(uri) {
  if (/\.mpd(\?|$)/i.test(uri)) return 'MPEG-DASH';
  if (/m3u8/i.test(uri)) return 'HLS';
  return null;
}

const denied = {status: 'denied', granted: false, canAskAgain: false, expires: 'never'};

export default function create() {
  const {NativeModule, SharedObject} = globalThis.expo;
  const module = new NativeModule();
  module.__expo_module_name__ = 'ExpoAudio';

  let nextId = 0;
  const players = new Set(); // every live player and playlist
  const bySlot = new Map(); // NDL slot -> player
  let active = true; // setIsAudioActiveAsync
  let playInBackground = false; // setAudioModeAsync's shouldPlayInBackground
  let foreground = AppState.currentState !== 'background';
  let listening = false;
  const listen = () => {
    if (listening) return;
    listening = true;
    DeviceEventEmitter.addListener('webosMediaEvent', ({slot, event}) => {
      if (event && typeof event === 'object') bySlot.get(slot)?._onEvent(event);
    });
    AppState.addEventListener('change', state => {
      foreground = state !== 'background';
      for (const p of players) p._sync();
    });
  };
  const preloaded = new Set();
  let dropped = 0; // slots of players dropped while loading
  const waiting = new Set(); // players with no slot that get the next of those
  // stands in bySlot for a player dropped while loading
  const abandoned = slot => {
    const free = () => {
      clearTimeout(timer);
      bySlot.delete(slot);
      dropped--;
      Media.unload(slot);
      Media.release(slot);
      const next = [...waiting][0];
      if (next) next._load(next._uri);
    };
    dropped++;
    const timer = setTimeout(free, 120000);
    return {_onEvent: event => { if (event.loadCompleted || event.error || event.unloadCompleted) free(); }};
  };

  // A player of one source at a time; AudioPlayer plays one, AudioPlaylist moves through several.
  class Playback extends SharedObject {
    constructor(updateInterval) {
      super();
      this.id = `webos-audio-${++nextId}`;
      this._interval = Math.max(50, Number(updateInterval) || 500);
      this._slot = -1;
      this._uri = null;
      this._wants = false; // play() / pause()
      this._muted = false;
      this._volume = 1;
      this._rate = 1;
      this._ticker = null;
      this._reset();
      players.add(this);
      listen();
    }
    _reset() {
      this._loaded = false;
      this._buffering = false;
      this._ended = false;
      this._error = null;
      this._mediaId = null;
      this._duration = 0;
      this._time = 0;
      this._timeAt = 0;
      this._started = false; // NDL told to play (play/pause are sent once loaded)
      this._pendingSeek = null;
      this._seeks = [];
    }

    // --- loading ---
    _load(uri) {
      this._unload();
      this._uri = uri;
      if (!uri) return this._changed();
      if (!Media) {
        this._error = 'audio playback is not available (this runtime has no WebOSMediaPlayer)';
        return this._changed();
      }
      const slot = Media.create('');
      if (slot < 0 && dropped > 0) {
        waiting.add(this);
        return this._changed();
      }
      if (slot < 0) {
        this._error = 'no media player free on this TV';
        console.warn(`expo-audio: ${this._error}`);
        return this._changed();
      }
      this._slot = slot;
      bySlot.set(slot, this);
      const transport = transportType(uri);
      const payload = {...(transport ? {mediaTransportType: transport} : {}), option: {appId: Platform.constants.appId}};
      if (!Media.load(slot, uri, JSON.stringify(payload))) this._error = 'load failed';
      this._changed();
    }
    _unload() {
      waiting.delete(this);
      if (this._slot >= 0) {
        const slot = this._slot;
        bySlot.delete(slot);
        // NDL refuses to unload media that is still loading: keep the slot until it has loaded (or
        // failed), or the late player would play on in a slot someone else has by then
        if (Media.unload(slot) || this._loaded || this._error) Media.release(slot);
        else bySlot.set(slot, abandoned(slot));
      }
      this._slot = -1;
      for (const s of this._seeks) s();
      this._reset();
    }

    _onEvent(event) {
      if (event.loadCompleted) {
        this._loaded = true;
        this._mediaId = event.loadCompleted.mediaId ?? null;
        this._applyVolume();
        if (this._rate !== 1) this._applyRate();
        if (this._pendingSeek != null) this._seek(this._pendingSeek);
        this._pendingSeek = null;
        this._sync();
      } else if (event.sourceInfo) {
        this._duration = (event.sourceInfo.programInfo?.[0]?.duration ?? 0) / 1000;
      } else if (event.currentTime) {
        this._time = (event.currentTime.currentTime ?? 0) / 1000;
        this._timeAt = Date.now();
        return; // the ticker reports the position
      } else if (event.bufferingStart || event.bufferingEnd) {
        this._time = this.currentTime;
        this._timeAt = Date.now();
        this._buffering = !!event.bufferingStart;
      } else if (event.seekDone) {
        for (const s of this._seeks.splice(0)) s();
      } else if (event.endOfStream) {
        this._time = this._duration || this.currentTime;
        this._timeAt = Date.now();
        return this._end();
      } else if (event.error) {
        this._error = event.error.errorText ?? `error ${event.error.errorCode}`;
        console.warn(`expo-audio: ${this._error}`);
      } else return;
      this._changed();
    }

    // end of the media: the player's own handling (loop, next track)
    _end() {
      this._ended = true;
      this._started = false;
      this._wants = false;
      this._changed(true);
    }

    // NDL plays when the app wants it, audio is active and the app is in front (or may play behind)
    _sync() {
      if (!this._loaded || this._slot < 0) return this._changed();
      const play = this._wants && active && (foreground || playInBackground) && !this._ended;
      if (play !== this._started) {
        this._time = this.currentTime;
        this._timeAt = Date.now();
        this._started = play;
        (play ? Media.play : Media.pause)(this._slot);
      }
      this._changed();
    }

    _seek(seconds) {
      const t = Math.max(0, Number(seconds) || 0);
      this._time = t;
      this._timeAt = Date.now();
      if (!this._loaded) {
        this._pendingSeek = t;
        return Promise.resolve();
      }
      this._ended = false;
      return new Promise(resolve => {
        const timer = setTimeout(() => done(), 5000); // the TV reports seekDone; don't wait forever
        const done = () => {
          clearTimeout(timer);
          const i = this._seeks.indexOf(done);
          if (i >= 0) this._seeks.splice(i, 1);
          resolve();
        };
        this._seeks.push(done);
        Media.seek(this._slot, Math.round(t * 1000));
      });
    }

    _applyVolume() {
      if (!this._mediaId) return;
      const mediaId = this._mediaId;
      const volume = this._muted ? 0 : Math.round(this._volume * 100);
      Luna.call('luna://com.webos.media/setVolume', {mediaId, volume})
        .catch(e => mediaId === this._mediaId && console.warn(`expo-audio: setVolume: ${e.message}`)); // else: unloaded since
    }
    _applyRate() {
      if (!this._mediaId) return;
      Luna.call('luna://com.webos.media/setPlayRate', {mediaId: this._mediaId, playRate: this._rate, audioOutput: true})
        .catch(e => console.warn(`expo-audio: setPlayRate: ${e.message}`));
    }

    // a status event now (didJustFinish: once, at the end), and every updateInterval while playing
    _changed(didJustFinish = false) {
      this.emit(this._eventName, {...this.currentStatus, didJustFinish});
      if (this.playing && !this._ticker) {
        this._ticker = setInterval(() => {
          if (!this.playing) {
            clearInterval(this._ticker);
            this._ticker = null;
          }
          this.emit(this._eventName, this.currentStatus);
        }, this._interval);
      }
    }

    // --- state ---
    get playing() { return this._started && !this._ended; }
    get isLoaded() { return this._loaded; }
    get isBuffering() { return this._buffering || (!!this._uri && !this._loaded && !this._error); }
    get duration() { return this._duration; }
    get currentTime() {
      if (this._pendingSeek != null) return this._pendingSeek;
      if (!this.playing || this._buffering) return this._time;
      const t = this._time + ((Date.now() - this._timeAt) / 1000) * this._rate;
      return this._duration > 0 ? Math.min(t, this._duration) : t;
    }
    set currentTime(seconds) { this._seek(seconds); }
    get muted() { return this._muted; }
    set muted(value) {
      this._muted = !!value;
      this._applyVolume();
      this._changed();
    }
    get volume() { return this._volume; }
    set volume(value) {
      this._volume = Math.min(1, Math.max(0, Number(value) || 0));
      this._applyVolume();
      this._changed();
    }
    get playbackRate() { return this._rate; }
    set playbackRate(value) { this.setPlaybackRate(value); }
    setPlaybackRate(rate) {
      const value = Math.min(2, Math.max(0.5, Number(rate) || 1));
      this._time = this.currentTime;
      this._timeAt = Date.now();
      this._rate = value;
      this._applyRate();
      this._changed();
    }

    play() {
      if (this._ended) { // from the start again, as after seekTo(0)
        this._ended = false;
        this._seek(0);
      }
      this._wants = true;
      this._sync();
    }
    pause() {
      this._wants = false;
      this._sync();
    }
    seekTo(seconds) { return this._seek(seconds); }

    // accepted, without effect on a TV
    setActiveForLockScreen() {}
    updateLockScreenMetadata() {}
    clearLockScreenControls() {}

    release() {
      if (this._ticker) clearInterval(this._ticker);
      this._ticker = null;
      this._unload();
      players.delete(this);
      super.release?.();
    }
  }

  class AudioPlayer extends Playback {
    constructor(source, updateInterval) {
      super(updateInterval);
      this._eventName = 'playbackStatusUpdate';
      this.loop = false;
      this.shouldCorrectPitch = true;
      this.isAudioSamplingSupported = false;
      this._load(mediaUri(source));
    }
    get paused() { return !this.playing; }
    get currentStatus() {
      const playing = this.playing;
      return {
        id: this.id,
        currentTime: this.currentTime,
        playbackState: !this._uri || this._error ? 'idle' : this.isBuffering ? 'buffering' : this._ended ? 'ended' : 'ready',
        timeControlStatus: playing ? 'playing' : this._wants && !this._ended ? 'waitingToPlayAtSpecifiedRate' : 'paused',
        reasonForWaitingToPlay: '',
        mute: this._muted,
        duration: this._duration,
        playing,
        loop: this.loop,
        didJustFinish: false,
        isBuffering: this.isBuffering,
        isLoaded: this._loaded,
        playbackRate: this._rate,
        shouldCorrectPitch: this.shouldCorrectPitch,
        isLive: this._loaded && !(this._duration > 0),
        currentOffsetFromLive: null,
        error: this._error,
      };
    }
    _end() {
      if (this.loop && this._loaded) {
        this._changed(true);
        this._seek(0);
        Media.play(this._slot);
        return;
      }
      super._end();
    }
    replace(source) {
      const wants = this._wants;
      this._load(mediaUri(source));
      this._wants = wants;
      this._sync();
    }
    setAudioSamplingEnabled() {}
    remove() { this.release(); }
  }

  class AudioPlaylist extends Playback {
    constructor(sources, updateInterval, loop) {
      super(updateInterval);
      this._eventName = 'playlistStatusUpdate';
      this._sources = (Array.isArray(sources) ? sources : []).map(sourceInfo).filter(Boolean);
      this._index = 0;
      this.loop = loop ?? 'none';
      this._load(mediaUri(this._sources[0]));
    }
    get currentIndex() { return this._index; }
    get trackCount() { return this._sources.length; }
    get sources() { return this._sources.map(s => ({...s})); }
    get currentStatus() {
      return {
        id: this.id,
        currentIndex: this._index,
        trackCount: this._sources.length,
        currentTime: this.currentTime,
        duration: this._duration,
        playing: this.playing,
        isBuffering: this.isBuffering,
        isLoaded: this._loaded,
        playbackRate: this._rate,
        muted: this._muted,
        volume: this._volume,
        loop: this.loop,
        didJustFinish: false,
      };
    }
    // to track `index`, playing on if it was
    _go(index) {
      const previous = this._index;
      const wants = this._wants || this._ended;
      this._index = index;
      this._load(mediaUri(this._sources[index]));
      this._wants = wants;
      this._sync();
      if (index !== previous) this.emit('trackChanged', {previousIndex: previous, currentIndex: index});
    }
    _end() {
      const n = this._sources.length;
      if (this.loop === 'single' && this._loaded) {
        this._seek(0);
        Media.play(this._slot);
        return;
      }
      if (this._index + 1 < n) return this._go(this._index + 1);
      if (this.loop === 'all' && n > 0) return this._go(0);
      super._end();
    }
    next() {
      const n = this._sources.length;
      if (!n) return;
      if (this._index + 1 < n) this._go(this._index + 1);
      else if (this.loop === 'all') this._go(0);
    }
    previous() {
      const n = this._sources.length;
      if (!n) return;
      if (this._index > 0) this._go(this._index - 1);
      else if (this.loop === 'all') this._go(n - 1);
      else this._seek(0);
    }
    skipTo(index) {
      if (index >= 0 && index < this._sources.length) this._go(index);
    }
    add(source) {
      const s = sourceInfo(source);
      if (!s) return;
      this._sources.push(s);
      if (this._sources.length === 1) this._go(0);
      else this._changed();
    }
    insert(source, index) {
      const s = sourceInfo(source);
      if (!s) return;
      const i = Math.max(0, Math.min(this._sources.length, index));
      this._sources.splice(i, 0, s);
      if (this._sources.length === 1) return this._go(0);
      if (i <= this._index) this._index++;
      this._changed();
    }
    remove(index) {
      if (index < 0 || index >= this._sources.length) return;
      this._sources.splice(index, 1);
      if (index < this._index) this._index--;
      else if (index === this._index) {
        if (!this._sources.length) {
          this._index = 0;
          this._wants = false;
          this._load(null);
          return;
        }
        this._go(Math.min(this._index, this._sources.length - 1));
        return;
      }
      this._changed();
    }
    clear() {
      this._sources = [];
      this._index = 0;
      this._wants = false;
      this._load(null);
    }
    destroy() { this.release(); }
  }

  function sourceInfo(source) {
    if (source == null) return null;
    if (typeof source === 'string') return {uri: source};
    return source.uri ? {uri: source.uri, ...(source.name ? {name: source.name} : {})} : null;
  }

  // a TV gives apps no microphone
  class AudioRecorder extends SharedObject {
    constructor() {
      super();
      this.id = `webos-recorder-${++nextId}`;
      this.currentTime = 0;
      this.isRecording = false;
      this.uri = null;
    }
    async prepareToRecordAsync() { throw unavailable('AudioRecorder', 'prepareToRecordAsync (no microphone)'); }
    record() { throw unavailable('AudioRecorder', 'record (no microphone)'); }
    recordForDuration() { throw unavailable('AudioRecorder', 'recordForDuration (no microphone)'); }
    startRecordingAtTime() { throw unavailable('AudioRecorder', 'startRecordingAtTime (no microphone)'); }
    async stop() {}
    pause() {}
    getAvailableInputs() { return []; }
    async getCurrentInput() { throw unavailable('AudioRecorder', 'getCurrentInput (no microphone)'); }
    setInput() { throw unavailable('AudioRecorder', 'setInput (no microphone)'); }
    getStatus() { return {canRecord: false, isRecording: false, durationMillis: 0, mediaServicesDidReset: false, url: null}; }
  }

  class AudioStream extends SharedObject {
    constructor(options = {}) {
      super();
      this.id = `webos-stream-${++nextId}`;
      this.sampleRate = options.sampleRate ?? 0;
      this.channels = options.channels ?? 0;
      this.isStreaming = false;
    }
    async start() { throw unavailable('AudioStream', 'start (no microphone)'); }
    stop() {}
  }

  return Object.assign(module, {
    AudioPlayer,
    AudioPlaylist,
    AudioRecorder,
    AudioStream,
    async setIsAudioActiveAsync(value) {
      active = !!value;
      for (const p of players) p._sync();
    },
    async setAudioModeAsync(mode) {
      if (mode && 'shouldPlayInBackground' in mode && mode.shouldPlayInBackground !== undefined)
        playInBackground = !!mode.shouldPlayInBackground;
      for (const p of players) p._sync();
    },
    async requestRecordingPermissionsAsync() { return {...denied}; },
    async getRecordingPermissionsAsync() { return {...denied}; },
    async requestNotificationPermissionsAsync() { return {...denied}; },
    async preload(source) {
      const uri = mediaUri(source);
      if (uri) preloaded.add(typeof source === 'string' ? source : source.uri);
    },
    async clearPreloadedSource(source) { preloaded.delete(typeof source === 'string' ? source : source?.uri); },
    async clearAllPreloadedSources() { preloaded.clear(); },
    async getPreloadedSources() { return [...preloaded]; },
  });
}
