export declare const isWebOS: boolean;
export declare const webOSVersion: string | null;
export declare const Keys: Readonly<Record<
  'LEFT' | 'UP' | 'RIGHT' | 'DOWN' | 'OK' | 'BACK' | 'RED' | 'GREEN' | 'YELLOW' | 'BLUE' |
  'PLAY' | 'PAUSE' | 'PLAY_PAUSE' | 'STOP' | 'REWIND' | 'FAST_FORWARD' | 'NEXT' | 'PREVIOUS' |
  'CHANNEL_UP' | 'CHANNEL_DOWN' | 'INFO', number>>;
/** A remote key event, as react-native-tvos delivers it. */
export interface HWEvent {
  eventType: 'up' | 'down' | 'left' | 'right' | 'select' | 'play' | 'pause' | 'playPause' | 'stop' |
    'rewind' | 'fastForward' | 'next' | 'previous' | 'red' | 'green' | 'yellow' | 'blue' |
    'channelUp' | 'channelDown' | 'info';
  /** 0 pressed, 1 released */
  eventKeyAction: 0 | 1;
  keyCode: number;
  repeat: boolean;
}
export declare const TVEventHandler: {addListener(listener: (event: HWEvent) => void): {remove(): void}};
export declare class LegacyTVEventHandler {
  enable(component: unknown, callback: (component: unknown, event: HWEvent) => void): void;
  disable(): void;
}
export declare function useTVEventHandler(handler: (event: HWEvent) => void): void;
export declare const Luna: {
  call<T = Record<string, unknown>>(uri: string, params?: object): Promise<T & {returnValue: boolean}>;
  subscribe<T = Record<string, unknown>>(uri: string, params: object | undefined, onReply: (payload: T) => void): () => void;
};
/** A received datagram: its bytes, readable as a Node Buffer is. */
export interface DgramMessage extends Uint8Array {
  toString(encoding?: 'utf8' | 'hex' | 'base64' | 'latin1' | 'ascii'): string;
}
export interface DgramRemoteInfo { address: string; port: number; family: 'IPv4' | 'IPv6'; size: number }
export interface DgramSocket {
  bind(port?: number, address?: string, callback?: () => void): this;
  bind(port?: number, callback?: () => void): this;
  bind(callback?: () => void): this;
  bind(options: {port?: number; address?: string; exclusive?: boolean; reuseAddr?: boolean}, callback?: () => void): this;
  send(msg: string | Uint8Array | number[] | ReadonlyArray<string | Uint8Array>, port: number, address?: string, callback?: (error: Error | null, bytes?: number) => void): void;
  send(msg: string | Uint8Array | number[], offset: number, length: number, port: number, address?: string, callback?: (error: Error | null, bytes?: number) => void): void;
  address(): {address: string; port: number; family: 'IPv4' | 'IPv6'};
  setBroadcast(on: boolean): void;
  setTTL(ttl: number): number;
  setMulticastTTL(ttl: number): number;
  addMembership(group: string, iface?: string): void;
  dropMembership(group: string, iface?: string): void;
  close(callback?: () => void): this;
  on(event: 'message', listener: (msg: DgramMessage, rinfo: DgramRemoteInfo) => void): this;
  on(event: 'error', listener: (error: Error & {code?: string}) => void): this;
  on(event: 'listening' | 'close', listener: () => void): this;
  once: DgramSocket['on'];
  off(event: string, listener: (...args: any[]) => void): this;
}
/** UDP sockets, as Node's dgram module (LAN discovery, Wake-on-LAN). Also what 'react-native-udp' gives on webOS. */
export declare const dgram: {
  createSocket(type: 'udp4' | 'udp6' | {type: 'udp4' | 'udp6'}, onMessage?: (msg: DgramMessage, rinfo: DgramRemoteInfo) => void): DgramSocket;
};
/** Hold off the TV's screensaver while active (a playing <Video> does so itself). Same API as expo-keep-awake. */
export declare function activateKeepAwake(tag?: string): void;
export declare function deactivateKeepAwake(tag?: string): void;
export declare function useKeepAwake(tag?: string, options?: {isEnabled?: boolean}): void;
/** The parameters the app was launched with. */
export declare function getLaunchParams(): Record<string, unknown>;
/** A native crash record from the app's last run (read once), or null. */
export interface CrashRecord {
  signal: number;
  name: string;
  address: string;
  time: number;
  pid: number;
  backtrace: string[];
  log: string[];
}
export declare function getPreviousCrash(): CrashRecord | null;
/** The app launched again while running (needs "handlesRelaunch": true in appinfo.json). */
export type MemoryLevel = 'normal' | 'medium' | 'low' | 'critical';
/** The TV's memory level changes; at 'low' and 'critical' AppState also emits 'memoryWarning'. */
export declare function addMemoryLevelListener(
  listener: (level: MemoryLevel, previous: MemoryLevel) => void,
): {remove(): void};
export declare function addRelaunchListener(
  listener: (params: Record<string, unknown>, event: {parameters: Record<string, unknown>; reason?: string}) => void,
): {remove(): void};
/** Opens another app with optional launch parameters (a deep link is often `contentTarget`). */
export declare function launchApp(appId: string, params?: Record<string, unknown>): Promise<void>;
/** Whether an app is installed. */
export declare function isAppInstalled(appId: string): Promise<boolean>;
export declare function useLunaSubscription<T = Record<string, unknown>>(uri: string, params?: object): T | null;
import type {ComponentType, Ref} from 'react';
import type {ViewProps} from 'react-native';
export interface VideoRef { seek(seconds: number): Promise<unknown>; play(): Promise<unknown>; pause(): Promise<unknown>; }
export interface VideoAudioTrack {
  index: number;
  language: string;
  title: string;
  codec: string;
  channels: number;
}
export interface VideoTextTrack {
  title?: string;
  /** e.g. 'en', 'pt-BR' */
  language?: string;
  /** 'text/vtt' or 'application/x-subrip'; by the file extension if left out */
  type?: string;
  uri: string;
}
export interface VideoTextTrackInfo {
  index: number;
  title: string;
  language: string;
  type: string;
  selected: boolean;
}
export interface VideoSubtitleStyle {
  fontSize?: number;
  paddingTop?: number;
  paddingBottom?: number;
  paddingLeft?: number;
  paddingRight?: number;
  opacity?: number;
  /** true (default): placed on the picture (inside contain's letterbox); false: on the view */
  subtitlesFollowVideo?: boolean;
  color?: string;
  backgroundColor?: string;
}
export interface VideoDrm {
  type?: 'playready' | 'widevine' | (string & {});
  licenseServer?: string;
  /** sent with the licence requests */
  headers?: Record<string, string>;
  /** PlayReady */
  customData?: string;
}
export interface VideoProps extends ViewProps {
  source: {
    uri: string;
    drm?: VideoDrm;
    /** ms: where playback starts */
    startPosition?: number;
    /** sent with the media's requests: its playlists, segments and keys */
    headers?: Record<string, string>;
  };
  /** as source.drm */
  drm?: VideoDrm;
  paused?: boolean;
  /** contain (default): whole picture, letterboxed; cover: fills the view, cropped (contain before webOS 5); stretch */
  resizeMode?: 'contain' | 'cover' | 'stretch';
  /** 0..1 (default 1) */
  volume?: number;
  muted?: boolean;
  /** playback rate (default 1) */
  rate?: number;
  repeat?: boolean;
  /** audio track to play, by index in onLoad's audioTracks, language or title (progressive media, HLS, on-demand DASH) */
  selectedAudioTrack?: {type: 'index'; value: number} | {type: 'language' | 'title'; value: string};
  /** sidecar subtitle files (WebVTT, SRT); an HLS stream's WebVTT renditions are listed after them */
  textTracks?: VideoTextTrack[];
  /** the subtitles shown: 'system' (default) follows the TV's caption setting and language */
  selectedTextTrack?: {type: 'system' | 'disabled'} | {type: 'index'; value: number} | {type: 'language' | 'title'; value: string};
  onTextTracks?: (e: {textTracks: VideoTextTrackInfo[]}) => void;
  /** the text of the cues now shown ('' when none) */
  onTextTrackDataChanged?: (e: {subtitleTracks: string}) => void;
  subtitleStyle?: VideoSubtitleStyle;
  /** Milliseconds subtitle files' cues are shown later (earlier if negative). Default 0 */
  subtitleDelay?: number;
  /** ms to wait for the media to load before onError with errorCode 'timeout' (default 30000, 0 = none) */
  loadTimeout?: number;
  onLoad?: (e: {duration: number; naturalSize: {width: number; height: number}; audioTracks: VideoAudioTrack[]}) => void;
  onSeek?: (e: {currentTime: number; seekTime: number}) => void;
  onProgress?: (e: {currentTime: number; duration: number; playableDuration: number; seekableDuration: number}) => void;
  onEnd?: () => void;
  onError?: (e: {error: unknown}) => void;
  onBuffer?: (e: {isBuffering: boolean}) => void;
  onMediaEvent?: (event: Record<string, unknown>) => void;
  ref?: Ref<VideoRef>;
}
export declare const Video: ComponentType<VideoProps>;

/** react-native-tvos's TVFocusGuideView: steers the remote's focus into, around and out of a region. */
export interface TVFocusGuideViewProps extends import('react-native').ViewProps {
  /** Where focus goes when it enters the guide: refs or tags; the first that can take focus wins. */
  destinations?: Array<import('react').RefObject<any> | number | null | undefined>;
  /** Entering, focus goes back to the child focused last in the guide. */
  autoFocus?: boolean;
  trapFocusUp?: boolean;
  trapFocusDown?: boolean;
  trapFocusLeft?: boolean;
  trapFocusRight?: boolean;
  /** false: nothing inside the guide can take focus. */
  focusable?: boolean;
}
export declare const TVFocusGuideView: import('react').ForwardRefExoticComponent<
  TVFocusGuideViewProps & import('react').RefAttributes<
    import('react-native').View & {setDestinations(destinations: TVFocusGuideViewProps['destinations']): void}>>;

// Pressable's state has the TV's focus on webOS, as on react-native-tvos:
//   <Pressable style={({pressed, focused}) => ...}>
// (in TypeScript apps that import react-native-webos, or list it in tsconfig's "types")
declare module 'react-native' {
  interface PressableStateCallbackType {
    /** The Pressable has the D-pad / Magic Remote focus (webOS; react-native-tvos). */
    readonly focused?: boolean;
  }
}
