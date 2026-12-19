// Installs the service worker (offline app shell). Browsers only allow it in a secure context:
// http://localhost, or HTTPS in LAN mode once the phone trusts TravelCut's local CA
// (docs/panduan/07a-server.md). Elsewhere the app works, just not offline.
export async function registerServiceWorker(): Promise<void> {
  if (!('serviceWorker' in navigator) || !window.isSecureContext) {
    return;
  }
  try {
    const { registerSW } = await import('virtual:pwa-register');
    registerSW({ immediate: true });
  } catch (e) {
    console.warn('Service worker tidak terpasang; mode offline tidak tersedia.', e);
  }
}
