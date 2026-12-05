// Shared between the react-native-screens compat files (ScreenStack -> Screen -> header).
import {createContext} from 'react';

// From ScreenStack to each screen's header: {index (a back arrow from 1 up), setInset(height), onBack()}.
export const HeaderHostContext = createContext(null);
// From the header to its subviews: {register(type) -> unregister}.
export const HeaderSlotsContext = createContext(null);
