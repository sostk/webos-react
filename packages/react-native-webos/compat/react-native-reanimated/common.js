// react-native-reanimated's common (its logger, for the layout animation builders) on webOS.
export const logger = {warn: (...a) => console.warn(...a), error: (...a) => console.error(...a), info: () => {}, debug: () => {}};
export class ReanimatedError extends Error {}
