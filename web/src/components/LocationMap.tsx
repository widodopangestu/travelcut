import { useEffect, useRef, useState } from 'react';
import type { Map as LeafletMap, LayerGroup } from 'leaflet';
import 'leaflet/dist/leaflet.css';

export interface MapPoint {
  id: string;
  name: string;
  lat: number;
  lon: number;
}

const INDONESIA: [number, number] = [-2.5, 118];

// OpenStreetMap tiles: the map needs internet; everything else on the page works without it.
export function LocationMap({
  points,
  selected,
  onPick,
  onSelect,
}: {
  points: MapPoint[];
  selected?: string;
  onPick?: (lat: number, lon: number) => void; // click on the map
  onSelect?: (id: string) => void; // click on a marker
}) {
  const box = useRef<HTMLDivElement>(null);
  const map = useRef<LeafletMap | null>(null);
  const layer = useRef<LayerGroup | null>(null);
  const [failed, setFailed] = useState(false);
  const [ready, setReady] = useState(0);
  // Leaflet keeps its handlers; they read the latest callbacks through these refs.
  const pick = useRef(onPick);
  const choose = useRef(onSelect);
  useEffect(() => {
    pick.current = onPick;
    choose.current = onSelect;
  }, [onPick, onSelect]);

  useEffect(() => {
    let cancelled = false;
    void import('leaflet')
      .then((L) => {
        if (cancelled || !box.current || map.current) {
          return;
        }
        const m = L.map(box.current, { zoomControl: true }).setView(INDONESIA, 4);
        L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
          maxZoom: 18,
          attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a>',
        }).addTo(m);
        m.on('click', (e) => pick.current?.(Number(e.latlng.lat.toFixed(5)), Number(e.latlng.lng.toFixed(5))));
        layer.current = L.layerGroup().addTo(m);
        map.current = m;
        setReady((n) => n + 1);
      })
      .catch(() => setFailed(true));
    return () => {
      cancelled = true;
      map.current?.remove();
      map.current = null;
    };
  }, []);

  useEffect(() => {
    if (!map.current || !layer.current) {
      return;
    }
    void import('leaflet').then((L) => {
      layer.current?.clearLayers();
      for (const p of points) {
        const marker = L.circleMarker([p.lat, p.lon], {
          radius: p.id === selected ? 10 : 7,
          color: p.id === selected ? '#f59e0b' : '#0ea5e9',
          weight: 3,
          fillOpacity: 0.6,
        });
        marker.bindTooltip(p.name);
        marker.on('click', () => choose.current?.(p.id));
        layer.current?.addLayer(marker);
      }
      const chosen = points.find((p) => p.id === selected);
      if (chosen) {
        map.current?.setView([chosen.lat, chosen.lon], Math.max(map.current.getZoom(), 11));
      } else if (points.length > 0) {
        map.current?.fitBounds(
          points.map((p) => [p.lat, p.lon] as [number, number]),
          { padding: [30, 30], maxZoom: 11 },
        );
      }
    });
  }, [points, selected, ready]);

  if (failed) {
    return (
      <p role="alert" className="text-sm text-warn">
        Peta tidak bisa dimuat. Lintang dan bujur tetap bisa diisi manual.
      </p>
    );
  }
  return (
    <div
      ref={box}
      role="application"
      aria-label="Peta lokasi. Klik peta untuk mengisi lintang dan bujur lokasi yang sedang diubah."
      className="h-72 w-full overflow-hidden rounded-xl border border-line sm:h-96"
    />
  );
}
