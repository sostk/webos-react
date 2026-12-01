// Alert on webOS: not implemented natively yet. Logged so it isn't silently lost.
export function alertWithArgs(args, callback) {
  console.warn('Alert is not implemented on webOS yet:', args?.title, args?.message);
}
