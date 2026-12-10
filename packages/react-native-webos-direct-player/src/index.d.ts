import * as React from 'react';
import {TextStyle, ViewProps} from 'react-native';

export interface Track {
  index: number; codec: string; language: string; title: string; default: boolean;
  width: number; height: number; frameRate: number; channels: number;
}
export interface SelectedTrack {type: 'index' | 'language' | 'title' | 'disabled'; value?: number | string}
export interface DirectVideoProps extends ViewProps {
  /** startPosition in milliseconds */
  source: {uri: string; headers?: Record<string, string>; startPosition?: number};
  paused?: boolean;
  resizeMode?: 'contain' | 'cover' | 'stretch';
  selectedAudioTrack?: SelectedTrack;
  selectedTextTrack?: SelectedTrack;
  /** Subtitle files (WebVTT or SRT); in onLoad's textTracks they come after the video's own */
  textTracks?: {uri: string; title?: string; language?: string; type?: string}[];
  /** Speed, 0.5 to 2; the sound keeps its pitch */
  rate?: number;
  /** Stereo sound the TV doesn't take itself (FLAC, Opus...) goes to it as 16-bit PCM, not AC-3. Default false */
  losslessStereo?: boolean;
  /** Milliseconds the sound is held back. Default: 0, or 400 for PCM on webOS 4 and later */
  audioDelay?: number;
  /** Milliseconds subtitles are shown later (earlier if negative), to match a file that is out of step. Default 0 */
  subtitleDelay?: number;
  /** HLS and DASH: the largest picture height and bitrate (bits a second) to play */
  maxHeight?: number;
  maxBitrate?: number;
  subtitleStyle?: TextStyle;
  progressUpdateInterval?: number;
  onLoad?(e: {duration: number; currentTime: number; naturalSize: {width: number; height: number}; videoTracks: Track[]; audioTracks: Track[]; textTracks: Track[]}): void;
  onProgress?(e: {currentTime: number; playableDuration: number; seekableDuration: number}): void;
  onBuffer?(e: {isBuffering: boolean}): void;
  onSeek?(e: {seekTime: number; currentTime: number}): void;
  onEnd?(): void;
  onError?(e: {error: {errorText: string}}): void;
}
export interface DirectVideoRef {seek(seconds: number): void}
export const DirectVideo: React.ForwardRefExoticComponent<DirectVideoProps & React.RefAttributes<DirectVideoRef>>;
export default DirectVideo;
export function directVideoSupport(): {supported: boolean; reason?: string};
