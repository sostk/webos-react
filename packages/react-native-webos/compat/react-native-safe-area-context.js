// react-native-safe-area-context for webOS: the same API (v5). A TV has no notch, rounded corners
// or system bars over the app, so every inset is 0 and the frame is the window; the contexts,
// hooks and views behave as the library's do with those values. Swapped in by
// react-native-webos/metro when bundling for webOS.
import React, {createContext, forwardRef, useContext, useEffect} from 'react';
import {Dimensions, View, useWindowDimensions} from 'react-native';

const ZERO = Object.freeze({top: 0, right: 0, bottom: 0, left: 0});
const windowFrame = () => {
  const {width, height} = Dimensions.get('window');
  return {x: 0, y: 0, width, height};
};

export const initialWindowMetrics = {insets: ZERO, frame: windowFrame()};
export const initialWindowSafeAreaInsets = ZERO;

export const SafeAreaInsetsContext = createContext(null);
SafeAreaInsetsContext.displayName = 'SafeAreaInsetsContext';
export const SafeAreaFrameContext = createContext(null);
SafeAreaFrameContext.displayName = 'SafeAreaFrameContext';
export const SafeAreaCornerAdaptedInsetsContext = createContext(null);
export const SafeAreaContext = SafeAreaInsetsContext;
export const SafeAreaConsumer = SafeAreaInsetsContext.Consumer;

export function SafeAreaProvider({children, initialMetrics, initialSafeAreaInsets, style, ...others}) {
  const parentInsets = useContext(SafeAreaInsetsContext);
  const {width, height} = useWindowDimensions();
  const insets = initialMetrics?.insets ?? initialSafeAreaInsets ?? parentInsets ?? ZERO;
  const corners = React.useMemo(() => ({vertical: insets, horizontal: insets}), [insets]);
  const frame = React.useMemo(() => initialMetrics?.frame ?? {x: 0, y: 0, width, height}, [initialMetrics, width, height]);
  return (
    <View style={[{flex: 1}, style]} {...others}>
      <SafeAreaFrameContext.Provider value={frame}>
        <SafeAreaInsetsContext.Provider value={insets}>
          <SafeAreaCornerAdaptedInsetsContext.Provider value={corners}>{children}</SafeAreaCornerAdaptedInsetsContext.Provider>
        </SafeAreaInsetsContext.Provider>
      </SafeAreaFrameContext.Provider>
    </View>
  );
}

export function SafeAreaListener({onChange, style, children, ...others}) {
  useEffect(() => { onChange?.({insets: ZERO, frame: windowFrame()}); }, [onChange]);
  return <View style={style} {...others}>{children}</View>;
}

export function useSafeAreaInsets() {
  return useContext(SafeAreaInsetsContext) ?? ZERO; // the library throws without a provider; 0 is right here
}
export function useSafeAreaFrame() {
  const frame = useContext(SafeAreaFrameContext);
  const {width, height} = useWindowDimensions();
  return frame ?? {x: 0, y: 0, width, height};
}
export const useSafeArea = useSafeAreaInsets;

export function withSafeAreaInsets(WrappedComponent) {
  return forwardRef((props, ref) => <WrappedComponent {...props} insets={useSafeAreaInsets()} ref={ref} />);
}

// insets are 0: the view is a View (its edges / mode props change nothing)
export const SafeAreaView = forwardRef(function SafeAreaView({edges, mode, ...props}, ref) {
  return <View ref={ref} {...props} />;
});
