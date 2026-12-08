// Protected video for Video.js: source.drm = {type: 'playready' | 'widevine', licenseServer, headers,
// customData (PlayReady)}, as react-native-video and expo-video take it.
//
// PlayReady: LG's DRM service (com.webos.service.drm) gets the licence. The app has one client there,
// which its players share; the licence server and custom data are set on it before the media loads.
// Widevine: the player gets the licence server with the load, as LG's Flutter video_player_drm does.
//
// Licence request headers: neither takes any, so with headers the licence server is the runtime's own
// on the loopback interface, which passes the request on with them (platform/HttpsBridge.cpp).
import {Platform, TurboModuleRegistry} from 'react-native';
import {Luna} from '../../../luna';
import {playReadyInitiator} from './playready';

const SERVICE = 'luna://com.webos.service.drm';
const DRM_SYSTEM = 'urn:dvb:casystemid:19219'; // PlayReady
const INITIATOR = 'application/vnd.ms-playready.initiator+xml';

const drmError = message => Object.assign(new Error(message), {errorCode: 'drm'});
const explain = e => drmError(/permission|denied/i.test(e.message)
  ? `${e.message}. Is "drm.operation" in appinfo.json's requiredPermissions?` : e.message);

let client = null; // {id: Promise<clientId>, users, stop()}
let turn = Promise.resolve(); // the service's calls, one at a time
const inTurn = work => {
  const done = turn.then(work);
  turn = done.catch(() => {});
  return done;
};

async function openClient() {
  const appId = Platform.constants.appId;
  const before = await Luna.call(`${SERVICE}/isLoaded`, {appId}).catch(() => ({}));
  if (before.loadStatus && before.clientId) // left by a run that didn't end well
    await Luna.call(`${SERVICE}/unload`, {clientId: before.clientId}).catch(() => {});
  const {clientId} = await Luna.call(`${SERVICE}/load`, {drmType: 'playready', appId});
  const unsubscribe = Luna.subscribe(`${SERVICE}/getRightsError`, {clientId, subscribe: true}, e => {
    if (e.errorState != null) for (const listener of rightsListeners) listener(e);
  });
  return {clientId, stop() {
    unsubscribe();
    return Luna.call(`${SERVICE}/unload`, {clientId}).catch(() => {});
  }};
}
const rightsListeners = new Set();

async function send(clientId, msg) {
  const r = await Luna.call(`${SERVICE}/sendDrmMessage`, {clientId, msgType: INITIATOR, drmSystemId: DRM_SYSTEM, msg});
  if (r.resultCode) throw new Error(`the DRM service refused the message (result ${r.resultCode})`);
}

function playReady(drm, licenseServer, onError) {
  const listener = e => onError(drmError(e.errorState === 1 ? 'PlayReady: invalid licence' : 'PlayReady: no licence'));
  return inTurn(async () => {
    client ??= {users: 0, ...(await openClient())};
    client.users++;
    rightsListeners.add(listener);
    const stop = () => {
      rightsListeners.delete(listener);
      return inTurn(async () => {
        if (!client || --client.users > 0) return;
        const c = client;
        client = null;
        await c.stop();
      });
    };
    try {
      // (the client keeps them: an empty one clears the last video's)
      if (licenseServer || client.licensed) await send(client.clientId, playReadyInitiator({licenseServer: licenseServer ?? ''}));
      client.licensed = !!licenseServer;
      if (drm.customData || client.custom) await send(client.clientId, playReadyInitiator({customData: drm.customData ?? ''}));
      client.custom = !!drm.customData;
    } catch (e) {
      stop();
      throw e;
    }
    return {option: {type: 'playready', clientId: client.clientId}, stop};
  });
}

/**
 * Gets the TV ready for a protected video. Resolves to {option (the load's option.drm), stop()}: stop when
 * the player is gone. onError(error) tells of a licence that fails later.
 */
export async function prepareDrm(drm, onError) {
  const type = String(drm.type ?? '').toLowerCase();
  if (type !== 'playready' && type !== 'widevine') throw drmError(`DRM type '${drm.type}' is not available on webOS (playready, widevine)`);
  let licenseServer = drm.licenseServer;
  if (licenseServer && Object.keys(drm.headers ?? {}).length) {
    const relay = TurboModuleRegistry.get('WebOSMediaPlayer')?.relayUrl?.(licenseServer,
      Object.entries(drm.headers).map(([k, v]) => `${k}: ${v}`));
    if (!relay) throw drmError('licence request headers are not available (update react-native-webos)');
    licenseServer = relay;
  }
  if (type === 'widevine') {
    return {option: {type: 'WIDEVINE', ...(licenseServer ? {licenseUrl: licenseServer} : {}), useLicenseCallback: false}, stop() {}};
  }
  return playReady(drm, licenseServer, onError).catch(e => { throw explain(e); });
}
