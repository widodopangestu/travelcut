import { useState } from 'react';
import { findGuide, glossary } from '../guide/guides';
import { Markdown } from '../guide/Markdown';
import { useHelp } from '../guide/HelpContext';
import { PageHeader } from '../components/ui';

export function Glossary() {
  const [query, setQuery] = useState('');
  const help = useHelp();
  const guide = findGuide('07b-glosarium.md');
  const q = query.trim().toLowerCase();
  const matches = q ? glossary.filter((e) => e.term.toLowerCase().includes(q) || e.meaning.toLowerCase().includes(q)) : [];
  return (
    <>
      <PageHeader title="Glosarium" page="glosarium" />
      <label className="label" htmlFor="glossary-search">
        Cari istilah
      </label>
      <input
        id="glossary-search"
        className="input mb-4 max-w-md"
        placeholder="misalnya proxy atau LUFS"
        value={query}
        onChange={(e) => setQuery(e.target.value)}
      />
      {q ? (
        matches.length > 0 ? (
          <dl className="card space-y-3">
            {matches.map((e) => (
              <div key={e.term}>
                <dt className="font-semibold">{e.term}</dt>
                <dd className="text-muted">{e.meaning}</dd>
              </div>
            ))}
          </dl>
        ) : (
          <p className="text-muted">Tidak ada istilah yang cocok. Coba kata lain, atau buka panduan dengan tombol ?.</p>
        )
      ) : (
        <div className="card">
          {guide && <Markdown text={guide.text} onGuideLink={(file, section) => help.open({ file, section })} />}
        </div>
      )}
    </>
  );
}

export function NotFound() {
  return (
    <div className="card py-10 text-center">
      <p className="mb-2 text-lg font-semibold">Halaman tidak ditemukan.</p>
      <a className="text-accent underline" href="/">
        Kembali ke daftar proyek
      </a>
    </div>
  );
}
