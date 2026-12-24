import { useCallback, useState } from 'react';
import { NavLink, Outlet } from 'react-router';
import { HelpPanel } from '../guide/HelpPanel';
import { HelpContext } from '../guide/HelpContext';
import type { HelpTopic } from '../guide/guides';
import { JobEventsContext } from '../hooks/JobEventsContext';
import { useGentleReminders } from '../hooks/useGentleReminders';
import { useJobEvents, type JobEventsOptions } from '../hooks/useJobEvents';
import { usePreferences } from '../hooks/usePreferences';
import { Tour } from '../pages/Tour';

const navClass = ({ isActive }: { isActive: boolean }) =>
  `rounded-lg px-3 py-2 text-sm font-medium whitespace-nowrap ${isActive ? 'bg-accent-soft text-accent' : 'hover:bg-surface-2'}`;

export function Layout({ events }: { events?: JobEventsOptions }) {
  const live = useJobEvents(events);
  const prefs = usePreferences();
  useGentleReminders();
  const [topic, setTopic] = useState<HelpTopic | null>(null);
  const open = useCallback((t: HelpTopic) => setTopic(t), []);
  const close = useCallback(() => setTopic(null), []);

  return (
    <HelpContext.Provider value={{ open, close, topic }}>
      <JobEventsContext.Provider value={live}>
        <a href="#isi" className="sr-only focus:not-sr-only focus:absolute focus:p-2">
          Lompat ke isi
        </a>
        <header className="sticky top-0 z-20 border-b border-line bg-surface/95 backdrop-blur">
          <div className="mx-auto flex max-w-6xl items-center gap-2 px-3 py-2">
            <NavLink to="/" className="mr-1 flex shrink-0 items-center gap-2 text-lg font-bold sm:mr-2" aria-label="TravelCut, ke daftar proyek">
              <img src="/favicon.svg" alt="" className="h-7 w-7" />
              <span className="hidden sm:inline">TravelCut</span>
            </NavLink>
            <nav aria-label="Menu utama" className="flex min-w-0 flex-1 gap-1 overflow-x-auto">
              <NavLink to="/" end className={navClass}>
                Proyek
              </NavLink>
              <NavLink to="/kalender" className={navClass}>
                Kalender
              </NavLink>
              <NavLink to="/musik" className={navClass}>
                Musik
              </NavLink>
              <NavLink to="/brand" className={navClass}>
                Brand
              </NavLink>
              <NavLink to="/lokasi-wisata" className={navClass}>
                Lokasi
              </NavLink>
              <NavLink to="/pengaturan" className={navClass}>
                Pengaturan
              </NavLink>
              <NavLink to="/glosarium" className={navClass}>
                Glosarium
              </NavLink>
            </nav>
            <span
              role="status"
              title="Sambungan progres langsung ke server"
              className={`hidden text-xs sm:inline ${live.state === 'tersambung' ? 'text-good' : 'text-warn'}`}
            >
              ● {live.state === 'tersambung' ? 'Tersambung' : live.state === 'terputus' ? 'Terputus, menyambung ulang…' : 'Menghubungkan…'}
            </span>
          </div>
          {live.state === 'terputus' && (
            <p role="alert" className="bg-warn-soft px-3 py-1 text-center text-sm text-warn sm:hidden">
              Sambungan ke server terputus. Menyambung ulang…
            </p>
          )}
        </header>
        <main id="isi" className="mx-auto max-w-6xl px-3 py-5 sm:px-5">
          <Outlet />
        </main>
        {!prefs.tourDone && <Tour onDone={() => prefs.update({ tourDone: true })} />}
        {topic && <HelpPanel topic={topic} onChange={setTopic} onClose={close} />}
      </JobEventsContext.Provider>
    </HelpContext.Provider>
  );
}
