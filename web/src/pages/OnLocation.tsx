import { useCallback, useState } from 'react';
import { Link, Outlet, useParams } from 'react-router';
import type { ShotItem } from '../api/types';
import { HelpButton } from '../components/ui';
import { HelpContext } from '../guide/HelpContext';
import { HelpPanel } from '../guide/HelpPanel';
import type { HelpTopic } from '../guide/guides';
import { dismissConflict } from '../offline/sync';
import { useOfflineShotList, type SyncState } from '../offline/useOfflineShotList';
import { categoryLabel, dayDate, itemsByDay, longDate, progressOf, sunLine, tripDayOn } from '../shots';

// Mode Di Lokasi has its own, lighter frame: no menu and no live connection to the server, so it
// opens instantly on a phone and keeps working without signal.
export function LocationLayout() {
  const [topic, setTopic] = useState<HelpTopic | null>(null);
  const open = useCallback((t: HelpTopic) => setTopic(t), []);
  const close = useCallback(() => setTopic(null), []);
  return (
    <HelpContext.Provider value={{ open, close, topic }}>
      <main id="isi" className="mx-auto max-w-xl px-3 pb-24">
        <Outlet />
      </main>
      {topic && <HelpPanel topic={topic} onChange={setTopic} onClose={close} />}
    </HelpContext.Provider>
  );
}

const stateText: Record<SyncState, string> = {
  memuat: 'Memuat…',
  tersimpan: 'Tersimpan di server',
  menyinkronkan: 'Mengirim…',
  menunggu: 'Belum terkirim',
  offline: 'Offline · tersimpan di HP',
};

function SyncBar({ state, pending, onSync }: { state: SyncState; pending: number; onSync: () => void }) {
  const tone = state === 'tersimpan' ? 'bg-good-soft text-good' : state === 'menunggu' || state === 'offline' ? 'bg-warn-soft text-warn' : 'bg-surface-2';
  return (
    <div role="status" aria-live="polite" className={`flex items-center gap-2 rounded-lg px-3 py-2 text-sm font-medium ${tone}`}>
      <span className="mr-auto">
        {stateText[state]}
        {pending > 0 && state !== 'menyinkronkan' && ` · ${pending} perubahan menunggu sinyal`}
      </span>
      {pending > 0 && state !== 'menyinkronkan' && (
        <button type="button" className="btn px-3 py-1 text-sm" onClick={onSync}>
          Kirim sekarang
        </button>
      )}
    </div>
  );
}

function ShotRow({
  item,
  onToggle,
  onNote,
}: {
  item: ShotItem;
  onToggle: () => void;
  onNote: (note: string) => void;
}) {
  const [editing, setEditing] = useState(false);
  const [note, setNote] = useState(item.note ?? '');
  return (
    <li className={`rounded-xl border p-3 ${item.checked ? 'border-good/50 bg-good-soft/40' : 'border-line bg-surface'}`}>
      <label className="flex cursor-pointer items-start gap-3">
        <input
          type="checkbox"
          className="mt-1 h-7 w-7 shrink-0 accent-[var(--color-good)]"
          checked={item.checked ?? false}
          onChange={onToggle}
        />
        <span className="min-w-0 flex-1">
          <span className={`block text-base font-medium ${item.checked ? 'text-muted line-through' : ''}`}>{item.description}</span>
          <span className="mt-0.5 block text-xs text-muted">
            {item.priority === 'wajib' ? <strong className="text-accent">WAJIB</strong> : item.priority} · {categoryLabel[item.category]} · min.{' '}
            {item.min_duration_s} dtk{item.orientation === 'vertikal' ? ' · vertikal' : ''}
          </span>
        </span>
      </label>
      {item.tips && <p className="mt-2 pl-10 text-sm">{item.tips}</p>}
      {item.status === 'perlu_ulang' && item.match_reason && (
        <p className="mt-2 pl-10 text-sm text-bad">Perlu diulang: {item.match_reason}</p>
      )}
      <div className="mt-2 pl-10">
        {editing ? (
          <div className="flex gap-2">
            <input
              className="input min-w-0 flex-1"
              aria-label={`Catatan untuk ${item.description}`}
              maxLength={500}
              value={note}
              autoFocus
              onChange={(e) => setNote(e.target.value)}
            />
            <button
              type="button"
              className="btn"
              onClick={() => {
                onNote(note.trim());
                setEditing(false);
              }}
            >
              Simpan
            </button>
          </div>
        ) : (
          <button
            type="button"
            className="text-sm text-accent underline"
            aria-label={item.note ? `Catatan: ${item.note}. Ubah catatan untuk ${item.description}` : `Tambah catatan untuk ${item.description}`}
            onClick={() => setEditing(true)}
          >
            {item.note ? `Catatan: ${item.note}` : 'Tambah catatan'}
          </button>
        )}
      </div>
    </li>
  );
}

export function OnLocation({ today = new Date(), retryMs }: { today?: Date; retryMs?: number }) {
  const { id = '' } = useParams();
  const shots = useOfflineShotList(id, { retryMs });
  const [chosenDay, setChosenDay] = useState<number | null>(null);
  const { list, brief } = shots;

  const header = (
    <div className="sticky top-0 z-10 -mx-3 mb-3 space-y-2 border-b border-line bg-surface/95 px-3 py-2 backdrop-blur">
      <div className="flex items-center gap-2">
        <Link to={`/proyek/${id}/rencana`} className="btn px-3" aria-label="Kembali ke Rencana Rekam">
          ←
        </Link>
        <h1 className="mr-auto truncate text-lg font-bold">Di Lokasi{brief ? ` · ${brief.destination}` : ''}</h1>
        <HelpButton page="lokasi" />
      </div>
      <SyncBar state={shots.state} pending={shots.pending.length} onSync={() => void shots.syncNow()} />
    </div>
  );

  if (!list) {
    return (
      <>
        {header}
        {shots.state === 'memuat' ? (
          <p className="text-muted">Memuat shot list…</p>
        ) : (
          <div className="card space-y-2">
            <p className="font-semibold">Shot list belum ada di HP ini.</p>
            <p className="text-sm text-muted">
              {shots.error?.message ??
                'Buka halaman ini sekali saat ada sinyal (Wi-Fi rumah atau hotel) agar shot list tersimpan di HP. Setelah itu halaman ini bisa dibuka tanpa sinyal.'}
            </p>
            <Link to={`/proyek/${id}/rencana`} className="btn">
              Ke Rencana Rekam
            </Link>
          </div>
        )}
      </>
    );
  }

  const days = itemsByDay(list.items);
  const dayNumbers = [...days.keys()];
  const day = chosenDay ?? (dayNumbers.includes(tripDayOn(brief, today)) ? tripDayOn(brief, today) : (dayNumbers[0] ?? 1));
  const items = days.get(day) ?? [];
  const progress = progressOf(days.get(day) ?? []);

  return (
    <>
      {header}
      {shots.conflicts.length > 0 && (
        <ul className="mb-3 space-y-2" aria-label="Perubahan yang tidak dipakai">
          {shots.conflicts.map((c) => (
            <li key={c.id} role="alert" className="flex items-start gap-2 rounded-lg bg-warn-soft p-2 text-sm text-warn">
              <span className="flex-1">
                {list.items.find((i) => i.id === c.item_id)?.description ?? c.item_id}: {c.reason}
              </span>
              <button
                type="button"
                className="btn px-2 py-1 text-xs"
                onClick={() => void (c.id !== undefined && dismissConflict(c.id).then(shots.reload))}
              >
                Mengerti
              </button>
            </li>
          ))}
        </ul>
      )}
      <nav aria-label="Pilih hari" className="mb-3 flex gap-2 overflow-x-auto pb-1">
        {dayNumbers.map((d) => (
          <button
            key={d}
            type="button"
            aria-pressed={d === day}
            className={`btn shrink-0 ${d === day ? 'btn-primary' : ''}`}
            onClick={() => setChosenDay(d)}
          >
            Hari {d}
          </button>
        ))}
      </nav>
      <p className="mb-3 text-sm text-muted">
        {longDate(dayDate(brief, day))} · {progress.checked}/{progress.total} direkam · wajib {progress.requiredChecked}/
        {progress.requiredTotal}
      </p>
      {sunLine(list.sun?.find((x) => x.day === day)) && (
        <p className="-mt-2 mb-3 text-sm text-muted">☀ {sunLine(list.sun?.find((x) => x.day === day))}</p>
      )}
      <ul className="space-y-2">
        {items.map((item) => (
          <ShotRow
            key={item.id}
            item={item}
            onToggle={() => void shots.change({ item_id: item.id, checked: !item.checked })}
            onNote={(note) => void shots.change({ item_id: item.id, note })}
          />
        ))}
      </ul>
      {list.safety && list.safety.length > 0 && (
        <details className="card mt-4" open={day === dayNumbers[0]}>
          <summary className="cursor-pointer font-semibold">Keselamatan</summary>
          <ul className="mt-2 list-disc space-y-1 pl-5 text-sm">
            {list.safety.map((s) => (
              <li key={s}>{s}</li>
            ))}
          </ul>
        </details>
      )}
      {list.tech_tips && list.tech_tips.length > 0 && (
        <details className="card mt-3">
          <summary className="cursor-pointer font-semibold">Tips teknis</summary>
          <ul className="mt-2 list-disc space-y-1 pl-5 text-sm">
            {list.tech_tips.map((s) => (
              <li key={s}>{s}</li>
            ))}
          </ul>
        </details>
      )}
    </>
  );
}
