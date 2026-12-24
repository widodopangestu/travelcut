import { useState } from 'react';
import { useBrowse } from '../api/queries';
import { ErrorMessage, Loading } from './ui';

interface Props {
  onPick: (path: string) => void;
  onClose: () => void;
}

// Browses folders on the computer running travelcut-server (footage is read there).
export function FolderPicker({ onPick, onClose }: Props) {
  const [path, setPath] = useState('');
  const browse = useBrowse(path, true);
  const data = browse.data;
  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/40 p-4" onClick={onClose}>
      <div
        role="dialog"
        aria-modal="true"
        aria-label="Pilih folder footage"
        className="card flex max-h-[85vh] w-full max-w-lg flex-col"
        onClick={(e) => e.stopPropagation()}
      >
        <h2 className="mb-1 text-lg font-semibold">Pilih folder footage</h2>
        <p className="mb-3 text-sm text-muted">
          Folder di komputer yang menjalankan TravelCut. Isinya hanya dibaca, tidak pernah diubah.
        </p>
        {browse.isLoading && <Loading what="folder" />}
        {browse.error && <ErrorMessage error={browse.error} />}
        {data && (
          <>
            <p className="mb-2 rounded bg-surface-2 px-2 py-1 font-mono text-xs break-all" aria-live="polite">
              {data.path}
            </p>
            <p className="mb-2 text-sm">
              {data.videos > 0 ? `${data.videos} video di folder ini.` : 'Tidak ada video langsung di folder ini.'}
            </p>
            <ul className="mb-3 flex-1 overflow-y-auto rounded-lg border border-line" aria-label="Subfolder">
              {data.parent && (
                <li>
                  <button type="button" className="w-full px-3 py-2 text-left hover:bg-surface-2" onClick={() => setPath(data.parent ?? '')}>
                    ⬆ Folder di atasnya
                  </button>
                </li>
              )}
              {data.dirs.map((d) => (
                <li key={d.path}>
                  <button type="button" className="w-full px-3 py-2 text-left hover:bg-surface-2" onClick={() => setPath(d.path)}>
                    📁 {d.name}
                  </button>
                </li>
              ))}
              {data.dirs.length === 0 && <li className="px-3 py-2 text-sm text-muted">Tidak ada subfolder.</li>}
            </ul>
          </>
        )}
        <div className="flex justify-end gap-2">
          <button type="button" className="btn" onClick={onClose}>
            Batal
          </button>
          <button type="button" className="btn btn-primary" disabled={!data} onClick={() => data && onPick(data.path)}>
            Pakai folder ini
          </button>
        </div>
      </div>
    </div>
  );
}
