import { useState } from 'react';
import { todayLocal, useChangeStatus } from '../api/queries';
import type { ProjectStatus } from '../api/types';
import { statusLabel } from '../stages';
import { ErrorMessage, Tooltip } from './ui';

// Status select; "Terjadwal" first asks for the upload date.
export function StatusChanger({
  project,
  status,
  uploadDate,
  compact = false,
}: {
  project: string;
  status: ProjectStatus;
  uploadDate?: string;
  compact?: boolean;
}) {
  const change = useChangeStatus(project);
  const [asking, setAsking] = useState(false);
  const [date, setDate] = useState(uploadDate ?? todayLocal());
  const id = `status-${project}`;
  return (
    <div className={compact ? 'flex flex-col gap-1' : 'flex flex-col items-end'}>
      <label className={compact ? 'text-xs text-muted' : 'sr-only'} htmlFor={id}>
        Status proyek
      </label>
      <Tooltip text="Siap upload dan Terjadwal hanya bisa dipilih jika laporan kualitas terbaru tidak punya temuan merah. Terjadwal butuh tanggal tayang.">
        <select
          id={id}
          className="input w-auto"
          value={asking ? 'terjadwal' : status}
          disabled={change.isPending}
          onChange={(e) => {
            const next = e.target.value as ProjectStatus;
            if (next === 'terjadwal') {
              setAsking(true);
              return;
            }
            setAsking(false);
            change.mutate(next);
          }}
        >
          {Object.entries(statusLabel).map(([value, label]) => (
            <option key={value} value={value}>
              {label}
            </option>
          ))}
        </select>
      </Tooltip>
      {asking && (
        <form
          className="mt-2 flex flex-wrap items-end gap-2"
          onSubmit={(e) => {
            e.preventDefault();
            change.mutate({ status: 'terjadwal', upload_date: date }, { onSuccess: () => setAsking(false) });
          }}
        >
          <div>
            <label className="label" htmlFor={`${id}-date`}>
              Tanggal tayang
            </label>
            <input id={`${id}-date`} type="date" className="input" value={date} onChange={(e) => setDate(e.target.value)} required />
          </div>
          <button type="submit" className="btn btn-primary" disabled={change.isPending}>
            Jadwalkan
          </button>
          <button type="button" className="btn" onClick={() => setAsking(false)}>
            Batal
          </button>
        </form>
      )}
      {change.error && (
        <div className="mt-2 max-w-sm">
          <ErrorMessage error={change.error} />
        </div>
      )}
    </div>
  );
}
