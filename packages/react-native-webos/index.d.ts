export declare const isWebOS: boolean;
export declare const webOSVersion: string | null;
export declare const Keys: Readonly<Record<
  'LEFT' | 'UP' | 'RIGHT' | 'DOWN' | 'OK' | 'BACK' | 'RED' | 'GREEN' | 'YELLOW' | 'BLUE' |
  'PLAY' | 'PAUSE' | 'STOP' | 'REWIND' | 'FAST_FORWARD', number>>;
export declare const Luna: {
  call<T = Record<string, unknown>>(uri: string, params?: object): Promise<T & {returnValue: boolean}>;
  subscribe<T = Record<string, unknown>>(uri: string, params: object | undefined, onReply: (payload: T) => void): () => void;
};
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
export interface VideoProps extends ViewProps {
  source: {uri: string};
  paused?: boolean;
  /** contain (default): whole picture, letterboxed; cover: fills the view, cropped (contain before webOS 5); stretch */
  resizeMode?: 'contain' | 'cover' | 'stretch';
  /** 0..1 (default 1) */
  volume?: number;
  muted?: boolean;
  /** playback rate (default 1) */
  rate?: number;
  repeat?: boolean;
  /** audio track to play, by index in onLoad's audioTracks, language or title (progressive media; not HLS/DASH yet) */
  selectedAudioTrack?: {type: 'index'; value: number} | {type: 'language' | 'title'; value: string};
  /** ms to wait for the media to load before onError with errorCode 'timeout' (default 30000, 0 = none) */
  loadTimeout?: number;
  onLoad?: (e: {duration: number; naturalSize: {width: number; height: number}; audioTracks: VideoAudioTrack[]}) => void;
  onSeek?: (e: {currentTime: number; seekTime: number}) => void;
  onProgress?: (e: {currentTime: number; duration: number}) => void;
  onEnd?: () => void;
  onError?: (e: {error: unknown}) => void;
  onBuffer?: (e: {isBuffering: boolean}) => void;
  onMediaEvent?: (event: Record<string, unknown>) => void;
  ref?: Ref<VideoRef>;
}
export declare const Video: ComponentType<VideoProps>;
