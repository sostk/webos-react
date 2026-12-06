// Shared between the react-native-screens compat files (ScreenStack -> Screen -> header).
import {createContext} from 'react';

// From ScreenStack to each screen's header: {index (a back arrow from 1 up), setInset(height), onBack()}.
export const HeaderHostContext = createContext(null);
// From the header to its subviews: {register(type) -> unregister}.
export const HeaderSlotsContext = createContext(null);

// From ScreenStack to what each screen holds: {leaving} (true while a pop takes it away). Reanimated's
// shared element transitions (compat/react-native-reanimated.js) fly a leaving screen's tagged
// views back to the screen under it.
export const StackScreenContext = createContext(null);

// Shared element flights under way: a pop keeps its leaving screen until they have landed.
export const sharedFlights = {
  count: 0,
  waiters: [],
  start() { this.count++; },
  end() {
    if (--this.count > 0) return;
    this.count = 0;
    const w = this.waiters;
    this.waiters = [];
    w.forEach(f => f());
  },
  whenDone(f) {
    if (this.count > 0) this.waiters.push(f);
    else f();
  },
};
