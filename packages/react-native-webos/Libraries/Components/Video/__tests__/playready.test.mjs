import assert from 'node:assert/strict';
import {test} from 'node:test';
import {playReadyInitiator} from '../playready.js';

test('licence server and custom data, escaped; empty clears', () => {
  assert.match(playReadyInitiator({licenseServer: 'https://a.b/c?d=1&e=2'}), /<LicenseServerUriOverride><LA_URL>https:\/\/a\.b\/c\?d=1&amp;e=2<\/LA_URL>/);
  assert.match(playReadyInitiator({licenseServer: ''}), /<LA_URL><\/LA_URL>/);
  assert.match(playReadyInitiator({customData: '<x>'}), /<SetCustomData><CustomData>&lt;x&gt;<\/CustomData>/);
});
