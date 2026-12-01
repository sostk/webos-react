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
