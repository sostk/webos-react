// ReadableStream, WritableStream and TransformStream: Expo's own polyfill, which its bundler adds to an app
if (typeof globalThis.ReadableStream !== 'function') {
  try {
    require('expo/virtual/streams');
  } catch {} // an Expo without it: expo/fetch has no Response.body
}
