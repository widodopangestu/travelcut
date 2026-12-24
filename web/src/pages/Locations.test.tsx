import { screen, waitFor, within } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import { fakeServer, FakeSocket } from '../test/fakeServer';
import { renderApp } from '../test/render';
import { locationId } from './Locations';

// Leaflet needs a real browser; the page logic is tested with a stand-in map.
const clicks: ((e: { latlng: { lat: number; lng: number } }) => void)[] = [];
vi.mock('leaflet', () => {
  const layer = { addTo: () => layer, clearLayers: vi.fn(), addLayer: vi.fn() };
  const marker = { bindTooltip: vi.fn(), on: vi.fn() };
  const map = {
    setView: () => map,
    on: (_: string, f: (e: { latlng: { lat: number; lng: number } }) => void) => clicks.push(f),
    remove: vi.fn(),
    getZoom: () => 5,
    fitBounds: vi.fn(),
  };
  return {
    map: () => map,
    tileLayer: () => ({ addTo: vi.fn() }),
    layerGroup: () => layer,
    circleMarker: () => marker,
  };
});
vi.mock('leaflet/dist/leaflet.css', () => ({}));

const library = {
  schema_version: 1,
  locations: [
    { id: 'pantai-contoh', name: 'Pantai Contoh', theme: 'pantai', region: 'Kota Fiktif', latitude: -8.1, longitude: 110.5, child_friendly: true },
    { id: 'bukit', name: 'Bukit Contoh', theme: 'pegunungan' },
  ],
};

describe('Perpustakaan Lokasi', () => {
  beforeEach(() => {
    FakeSocket.reset();
    clicks.length = 0;
  });

  it('makes readable unique ids', () => {
    expect(locationId('Pantai Kukup Baru!', [])).toBe('pantai-kukup-baru');
    expect(locationId('Pantai', ['pantai', 'pantai-2'])).toBe('pantai-3');
    expect(locationId('***', [])).toBe('lokasi');
  });

  it('edits a place, picks it on the map, shows sun times and saves', async () => {
    const server = fakeServer({
      'GET /api/locations': library,
      'GET /api/sun': (c) => ({
        date: c.query.get('date'),
        utc_offset_h: 7,
        sunrise: '05:52',
        sunset: '17:41',
        solar_noon: '11:46',
        golden_morning: { start: '05:30', end: '06:20' },
        golden_evening: { start: '17:13', end: '18:03' },
        blue_morning: { start: '05:19', end: '05:30' },
        blue_evening: null,
      }),
      'PUT /api/locations': (c) => ({ schema_version: 1, ...(c.body as object) }),
    });
    renderApp('/lokasi-wisata');
    const place = await screen.findByRole('region', { name: 'Lokasi Pantai Contoh' });
    expect(within(place).getByRole('checkbox', { name: 'Ramah anak' })).toBeChecked();
    const sun = await within(place).findByRole('region', { name: 'Jam matahari' });
    expect(await within(sun).findByText('05:52')).toBeInTheDocument();
    expect(within(sun).getByText('05:30–06:20')).toBeInTheDocument();
    expect(server.find('GET', '/api/sun')[0]?.query.get('lat')).toBe('-8.1');

    // The second place has no point yet: a click on the map fills it in.
    await userEvent.click(screen.getByRole('button', { name: /Bukit Contoh/ }));
    const hill = screen.getByRole('region', { name: 'Lokasi Bukit Contoh' });
    expect(within(hill).getByText(/Isi lintang dan bujur/)).toBeInTheDocument();
    await waitFor(() => expect(clicks.length).toBeGreaterThan(0));
    clicks[0]?.({ latlng: { lat: -7.123456, lng: 110.654321 } });
    await waitFor(() => expect(within(hill).getByLabelText('Lintang')).toHaveValue(-7.12346));

    await userEvent.type(screen.getByRole('searchbox', { name: 'Cari lokasi' }), 'bukit');
    expect(screen.queryByRole('button', { name: /Pantai Contoh/ })).not.toBeInTheDocument();

    await userEvent.click(screen.getByRole('button', { name: '+ Lokasi' }));
    expect(screen.getByRole('region', { name: 'Lokasi Lokasi baru' })).toBeInTheDocument();
    await userEvent.click(screen.getByRole('button', { name: 'Hapus lokasi ini' }));
    expect(screen.getByText('Pilih lokasi di daftar')).toBeInTheDocument();

    await userEvent.click(screen.getByRole('button', { name: 'Simpan semua lokasi' }));
    await waitFor(() => expect(server.find('PUT', '/api/locations')).toHaveLength(1));
    const saved = server.find('PUT', '/api/locations')[0]?.body as { locations: { id: string; latitude?: number }[] };
    expect(saved.locations.map((l) => l.id)).toEqual(['pantai-contoh', 'bukit']);
    expect(saved.locations[1]?.latitude).toBe(-7.12346);
    expect(await screen.findByText('Perpustakaan lokasi tersimpan.')).toBeInTheDocument();
  });

  it('explains an empty library', async () => {
    fakeServer({ 'GET /api/locations': { schema_version: 1, locations: [] } });
    renderApp('/lokasi-wisata');
    expect(await screen.findByText('Belum ada lokasi')).toBeInTheDocument();
    expect(screen.getByRole('link', { name: 'Lokasi' })).toHaveAttribute('aria-current', 'page');
  });
});
