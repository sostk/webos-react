// A PlayReadyInitiator message for LG's DRM service: where the player gets its licences, or the custom
// data sent with the requests. An empty value clears it.
const escapeXml = s => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');

export function playReadyInitiator({licenseServer, customData}) {
  const body = licenseServer != null
    ? `<LicenseServerUriOverride><LA_URL>${escapeXml(licenseServer)}</LA_URL></LicenseServerUriOverride>`
    : `<SetCustomData><CustomData>${escapeXml(customData)}</CustomData></SetCustomData>`;
  return `<?xml version="1.0" encoding="utf-8"?><PlayReadyInitiator xmlns="http://schemas.microsoft.com/DRM/2007/03/protocols/">${body}</PlayReadyInitiator>`;
}
