// Host component for <Video>'s picture area (C++: ReactWebOS/src/components/video). Lives in the
// mirrored tree so its imports resolve inside react-native without deep 'react-native/...' imports.
import * as NativeComponentRegistry from '../../NativeComponent/NativeComponentRegistry';
import {createViewConfig} from '../../NativeComponent/ViewConfig';

export default NativeComponentRegistry.get('WebOSVideoSurface', () =>
  createViewConfig({
    uiViewClassName: 'WebOSVideoSurface',
    bubblingEventTypes: {},
    directEventTypes: {topVideoWindow: {registrationName: 'onVideoWindow'}},
    validAttributes: {sourceWidth: true, sourceHeight: true, mediaSlot: true, resizeMode: true},
  }),
);
