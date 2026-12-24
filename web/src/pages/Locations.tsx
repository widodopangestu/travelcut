import { useMemo, useState, type FormEvent } from 'react';
import { useLocations, useSaveLocations, useSun } from '../api/queries';
import type { SunTimes, Theme, TravelLocation } from '../api/types';
import { LocationMap } from '../components/LocationMap';
import { Badge, EmptyState, ErrorMessage, Loading, PageHeader, Term } from '../components/ui';

const themeLabel: Record<Theme, string> = { pantai: 'Pantai', pegunungan: 'Pegunungan', lainnya: 'Lainnya' };

// "Pantai Kukup Baru" -> "pantai-kukup-baru"; unique within the library.
export function locationId(name: string, taken: string[]): string {
  const base =
    name
      .toLowerCase()
      .normalize('NFD')
      .replace(/[\u0300-\u036f]/g, '')
      .replace(/[^a-z0-9]+/g, '-')
      .replace(/^-+|-+$/g, '')
      .slice(0, 50) || 'lokasi';
  let id = base;
  for (let n = 2; taken.includes(id); n++) {
    id = `${base}-${n}`;
  }
  return id;
}

const todayIso = () => new Date().toISOString().slice(0, 10);

const windowText = (w: SunTimes['golden_morning']) => (w ? `${w.start}–${w.end}` : '—');

export function SunPanel({ lat, lon, tz = 7 }: { lat?: number; lon?: number; tz?: number }) {
  const [date, setDate] = useState(todayIso);
  const sun = useSun(lat, lon, date, tz);
  if (lat === undefined || lon === undefined) {
    return <p className="text-sm text-muted">Isi lintang dan bujur untuk melihat jam matahari.</p>;
  }
  return (
    <section aria-label="Jam matahari" className="space-y-2">
      <div className="flex flex-wrap items-end gap-3">
        <h3 className="mr-auto font-semibold">
          Jam matahari <Term name="golden hour" />
        </h3>
        <label className="text-sm">
          Tanggal{' '}
          <input type="date" className="input" value={date} onChange={(e) => setDate(e.target.value)} />
        </label>
      </div>
      {sun.error && <ErrorMessage error={sun.error} />}
      {sun.data && (
        <dl className="grid grid-cols-2 gap-x-4 gap-y-1 text-sm sm:grid-cols-4">
          <dt className="text-muted">Terbit</dt>
          <dd>{sun.data.sunrise ?? 'tidak terbit'}</dd>
          <dt className="text-muted">Terbenam</dt>
          <dd>{sun.data.sunset ?? 'tidak terbenam'}</dd>
          <dt className="text-muted">Golden pagi</dt>
          <dd>{windowText(sun.data.golden_morning)}</dd>
          <dt className="text-muted">Golden sore</dt>
          <dd>{windowText(sun.data.golden_evening)}</dd>
          <dt className="text-muted">Blue pagi</dt>
          <dd>{windowText(sun.data.blue_morning)}</dd>
          <dt className="text-muted">Blue sore</dt>
          <dd>{windowText(sun.data.blue_evening)}</dd>
        </dl>
      )}
      <p className="text-xs text-muted">Dihitung di komputer ini (tanpa internet), perkiraan ±2 menit.</p>
    </section>
  );
}

const splitList = (text: string) =>
  text
    .split(',')
    .map((s) => s.trim())
    .filter(Boolean);

function LocationForm({
  location,
  onChange,
  onRemove,
}: {
  location: TravelLocation;
  onChange: (patch: Partial<TravelLocation>) => void;
  onRemove: () => void;
}) {
  const number = (text: string) => (text.trim() === '' ? undefined : Number(text));
  return (
    <div className="space-y-3">
      <div className="grid gap-3 sm:grid-cols-2">
        <label className="block text-sm font-medium">
          Nama tempat
          <input className="input mt-1 w-full" required maxLength={100} value={location.name} onChange={(e) => onChange({ name: e.target.value })} />
        </label>
        <label className="block text-sm font-medium">
          Tema
          <select className="input mt-1 w-full" value={location.theme} onChange={(e) => onChange({ theme: e.target.value as Theme })}>
            {Object.entries(themeLabel).map(([id, label]) => (
              <option key={id} value={id}>
                {label}
              </option>
            ))}
          </select>
        </label>
        <label className="block text-sm font-medium">
          Daerah
          <input className="input mt-1 w-full" maxLength={100} value={location.region ?? ''} onChange={(e) => onChange({ region: e.target.value })} />
        </label>
        <div className="grid grid-cols-2 gap-2">
          <label className="block text-sm font-medium">
            Lintang
            <input
              className="input mt-1 w-full"
              type="number"
              step="any"
              min={-90}
              max={90}
              value={location.latitude ?? ''}
              onChange={(e) => onChange({ latitude: number(e.target.value) })}
            />
          </label>
          <label className="block text-sm font-medium">
            Bujur
            <input
              className="input mt-1 w-full"
              type="number"
              step="any"
              min={-180}
              max={180}
              value={location.longitude ?? ''}
              onChange={(e) => onChange({ longitude: number(e.target.value) })}
            />
          </label>
        </div>
        <label className="block text-sm font-medium">
          Waktu tempuh
          <input
            className="input mt-1 w-full"
            maxLength={100}
            placeholder="2 jam dari rumah"
            value={location.travel_time ?? ''}
            onChange={(e) => onChange({ travel_time: e.target.value })}
          />
        </label>
        <label className="block text-sm font-medium">
          Tiket (catatan Anda)
          <input
            className="input mt-1 w-full"
            maxLength={200}
            placeholder="Rp10.000/orang, Juli 2026"
            value={location.ticket ?? ''}
            onChange={(e) => onChange({ ticket: e.target.value })}
          />
        </label>
      </div>
      <label className="block text-sm font-medium">
        Fasilitas
        <input
          className="input mt-1 w-full"
          placeholder="pisahkan dengan koma: toilet, mushola, warung"
          value={(location.facilities ?? []).join(', ')}
          onChange={(e) => onChange({ facilities: splitList(e.target.value) })}
        />
      </label>
      <div className="flex flex-wrap gap-4 text-sm">
        <label className="flex items-center gap-2">
          <input type="checkbox" checked={location.child_friendly ?? false} onChange={(e) => onChange({ child_friendly: e.target.checked })} />
          Ramah anak
        </label>
        <label className="flex items-center gap-2">
          <input type="checkbox" checked={location.stroller ?? false} onChange={(e) => onChange({ stroller: e.target.checked })} />
          Bisa stroller
        </label>
      </div>
      <label className="block text-sm font-medium">
        Catatan keamanan
        <textarea className="input mt-1 w-full" rows={2} maxLength={1000} value={location.safety_notes ?? ''} onChange={(e) => onChange({ safety_notes: e.target.value })} />
      </label>
      <label className="block text-sm font-medium">
        Catatan lain
        <textarea className="input mt-1 w-full" rows={2} maxLength={2000} value={location.notes ?? ''} onChange={(e) => onChange({ notes: e.target.value })} />
      </label>
      <button type="button" className="btn btn-danger" onClick={onRemove}>
        Hapus lokasi ini
      </button>
    </div>
  );
}

function clean(l: TravelLocation): TravelLocation {
  const out: TravelLocation = { ...l, name: l.name.trim() };
  for (const key of ['region', 'travel_time', 'ticket', 'safety_notes', 'weather_notes', 'notes', 'subtype'] as const) {
    if (!out[key]?.trim()) {
      delete out[key];
    }
  }
  if (out.latitude === undefined || Number.isNaN(out.latitude)) delete out.latitude;
  if (out.longitude === undefined || Number.isNaN(out.longitude)) delete out.longitude;
  delete out.updated_at;
  return out;
}

function Library({ initial }: { initial: TravelLocation[] }) {
  const [list, setList] = useState<TravelLocation[]>(initial);
  const [selected, setSelected] = useState<string | undefined>(initial[0]?.id);
  const [query, setQuery] = useState('');
  const save = useSaveLocations();
  const current = list.find((l) => l.id === selected);
  const update = (patch: Partial<TravelLocation>) =>
    setList((all) => all.map((l) => (l.id === selected ? { ...l, ...patch } : l)));
  const points = useMemo(
    () =>
      list
        .filter((l) => l.latitude !== undefined && l.longitude !== undefined)
        .map((l) => ({ id: l.id, name: l.name, lat: l.latitude as number, lon: l.longitude as number })),
    [list],
  );
  const shown = list.filter((l) => `${l.name} ${l.region ?? ''}`.toLowerCase().includes(query.toLowerCase()));

  const add = () => {
    const id = locationId('lokasi baru', list.map((l) => l.id));
    setList((all) => [...all, { id, name: 'Lokasi baru', theme: 'pantai' }]);
    setSelected(id);
  };
  const submit = (e: FormEvent) => {
    e.preventDefault();
    save.mutate({ locations: list.map(clean) });
  };

  return (
    <form onSubmit={submit} className="grid gap-5 lg:grid-cols-[18rem_minmax(0,1fr)]">
      <aside className="card space-y-3" aria-label="Daftar lokasi">
        <input className="input w-full" type="search" aria-label="Cari lokasi" placeholder="Cari nama atau daerah" value={query} onChange={(e) => setQuery(e.target.value)} />
        <ul className="max-h-96 space-y-1 overflow-y-auto">
          {shown.map((l) => (
            <li key={l.id}>
              <button
                type="button"
                aria-current={l.id === selected ? 'true' : undefined}
                className={`w-full rounded-lg px-3 py-2 text-left text-sm ${l.id === selected ? 'bg-accent-soft text-accent' : 'hover:bg-surface-2'}`}
                onClick={() => setSelected(l.id)}
              >
                <span className="font-medium">{l.name}</span>
                <span className="block text-xs text-muted">
                  {themeLabel[l.theme]}
                  {l.region ? ` · ${l.region}` : ''}
                  {l.latitude === undefined ? ' · belum ada titik' : ''}
                </span>
              </button>
            </li>
          ))}
        </ul>
        <button type="button" className="btn w-full" onClick={add}>
          + Lokasi
        </button>
      </aside>
      <div className="min-w-0 space-y-5">
        <LocationMap
          points={points}
          selected={selected}
          onSelect={setSelected}
          onPick={(lat, lon) => current && update({ latitude: lat, longitude: lon })}
        />
        {current ? (
          <section className="card space-y-4" aria-label={`Lokasi ${current.name}`}>
            <div className="flex flex-wrap items-center gap-2">
              <h2 className="mr-auto font-semibold">{current.name}</h2>
              {current.child_friendly && <Badge tone="good">Ramah anak</Badge>}
              {(current.projects ?? []).length > 0 && <Badge tone="neutral">{current.projects?.length} proyek</Badge>}
            </div>
            <LocationForm
              key={current.id}
              location={current}
              onChange={update}
              onRemove={() => {
                setList((all) => all.filter((l) => l.id !== current.id));
                setSelected(undefined);
              }}
            />
            <SunPanel lat={current.latitude} lon={current.longitude} />
          </section>
        ) : (
          <EmptyState title={list.length ? 'Pilih lokasi di daftar' : 'Belum ada lokasi'}>
            {list.length
              ? 'Klik nama lokasi di kiri atau titik di peta.'
              : 'Tambahkan tempat yang pernah atau akan dikunjungi. Lokasi bisa dipilih di brief trip agar jam matahari ikut di shot list.'}
          </EmptyState>
        )}
        {save.error && <ErrorMessage error={save.error} title="Lokasi belum tersimpan" />}
        {save.isSuccess && (
          <p role="status" className="text-sm text-good">
            Perpustakaan lokasi tersimpan.
          </p>
        )}
        <button type="submit" className="btn btn-primary" disabled={save.isPending}>
          {save.isPending ? 'Menyimpan…' : 'Simpan semua lokasi'}
        </button>
      </div>
    </form>
  );
}

export function Locations() {
  const library = useLocations();
  return (
    <>
      <PageHeader title="Perpustakaan Lokasi" page="lokasi-wisata" />
      <p className="mb-4 max-w-prose text-sm text-muted">
        Simpan catatan Anda tentang tempat wisata: titik di peta, tiket, fasilitas, dan keamanan. Hanya isi dari Anda yang
        dipakai; AI tidak menambah fakta lokasi. Peta butuh internet, sisanya tidak.
      </p>
      {library.isLoading && <Loading what="lokasi" />}
      {library.error && <ErrorMessage error={library.error} />}
      {library.data && <Library initial={library.data.locations} />}
    </>
  );
}
