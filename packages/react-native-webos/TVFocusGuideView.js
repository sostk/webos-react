// TVFocusGuideView, as in react-native-tvos: a region that steers the remote's focus.
//
//   <TVFocusGuideView autoFocus trapFocusLeft destinations={[firstCardRef]}> ... </TVFocusGuideView>
//
//   destinations   refs (or tags) of the views focus goes to when it enters the guide; the first one
//                  that can take focus wins (a view that is not focusable itself: its first
//                  focusable child). With destinations, the guide takes focus even when empty.
//   autoFocus      entering, focus goes back to the child focused last in the guide (the first
//                  child, top-left, the first time)
//   trapFocusUp / trapFocusDown / trapFocusLeft / trapFocusRight
//                  focus does not leave the guide that way
//   focusable      false: nothing inside the guide can take focus
//   ref.setDestinations([refs])  changes the destinations
//
// Views also take nextFocusUp / nextFocusDown / nextFocusLeft / nextFocusRight (a tag, as
// findNodeHandle(ref) gives), as on Android TV.
import React, {forwardRef, useImperativeHandle, useRef, useState} from 'react';
import {View, findNodeHandle} from 'react-native';

function toTags(destinations) {
  return (destinations ?? [])
    .map(d => (typeof d === 'number' ? d : d && 'current' in d ? findNodeHandle(d.current) : findNodeHandle(d)))
    .filter(t => typeof t === 'number');
}

const TVFocusGuideView = forwardRef(function TVFocusGuideView(
  {destinations, autoFocus = false, trapFocusUp, trapFocusDown, trapFocusLeft, trapFocusRight, focusable = true,
   children, ...rest},
  ref,
) {
  const view = useRef(null);
  const [set, setSet] = useState(null); // from setDestinations
  useImperativeHandle(ref, () => {
    const handle = view.current ?? {};
    handle.setDestinations = d => setSet(d ?? []);
    return handle;
  }, []);
  return (
    <View
      ref={view}
      collapsable={false}
      {...rest}
      tvFocusGuide
      tvFocusDisabled={focusable === false}
      tvFocusDestinations={toTags(set ?? destinations)}
      tvAutoFocus={autoFocus}
      trapFocusUp={!!trapFocusUp}
      trapFocusDown={!!trapFocusDown}
      trapFocusLeft={!!trapFocusLeft}
      trapFocusRight={!!trapFocusRight}>
      {children}
    </View>
  );
});

export default TVFocusGuideView;
