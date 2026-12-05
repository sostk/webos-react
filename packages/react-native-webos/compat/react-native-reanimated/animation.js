// react-native-reanimated's lib/module/animation for its layout animation builders on webOS
// (FadeIn, Keyframe, LinearTransition...): their build() describes animations with the compat's
// withTiming etc., which it plays on the JS thread. Swapped in by react-native-webos/metro.
export {withTiming, withSpring, withDelay, withSequence, withRepeat, withDecay, withClamp, cancelAnimation, defineAnimation} from '../react-native-reanimated.js';
