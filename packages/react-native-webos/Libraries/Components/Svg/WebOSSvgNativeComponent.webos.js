// Host components for react-native-svg on webOS (compat/react-native-svg.js; C++:
// ReactWebOS/src/components/svg): an <svg> root and the elements under it, each carrying its SVG
// tag and attribute text. The runtime rebuilds the document from them and ThorVG draws it.
import * as NativeComponentRegistry from '../../NativeComponent/NativeComponentRegistry';
import {createViewConfig} from '../../NativeComponent/ViewConfig';

export const SvgView = NativeComponentRegistry.get('WebOSSvgView', () =>
  createViewConfig({
    uiViewClassName: 'WebOSSvgView',
    bubblingEventTypes: {},
    directEventTypes: {},
    validAttributes: {svgAttrs: true, xml: true},
  }),
);

export const SvgNode = NativeComponentRegistry.get('WebOSSvgNode', () =>
  createViewConfig({
    uiViewClassName: 'WebOSSvgNode',
    bubblingEventTypes: {},
    directEventTypes: {},
    validAttributes: {svgTag: true, svgAttrs: true, svgText: true},
  }),
);
