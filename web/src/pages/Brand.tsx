import { useRef, useState, type ChangeEvent, type FormEvent } from 'react';
import { useBrand, useDeleteBrand, useSaveSettings, useUploadBrand } from '../api/queries';
import type { BrandFont, BrandInfo, BrandKind } from '../api/types';
import { Badge, ErrorMessage, GuideLink, Loading, PageHeader } from '../components/ui';
import { fontFileOk } from '../narration';

const fileExtension = (name: string) => (name.includes('.') ? (name.split('.').pop() ?? '').toLowerCase() : '');

export function BrandPage() {
  const brand = useBrand();
  return (
    <>
      <PageHeader title="Brand channel" page="brand" />
      <p className="mb-5 max-w-3xl text-sm text-muted">
        Logo, intro, outro, dan font channel dipakai di setiap render dan thumbnail, supaya video Anda langsung dikenali. Semua file disimpan di
        folder data TravelCut, bukan di footage. Hanya font berlisensi bebas yang boleh dipakai.{' '}
        <GuideLink topic="font-ofl">Cara memilih font OFL</GuideLink>
      </p>
      {brand.isLoading && <Loading what="folder brand" />}
      {brand.error && <ErrorMessage error={brand.error} />}
      {brand.data && (
        <>
          <section className="mb-5 grid gap-4 md:grid-cols-2" aria-label="Logo dan video brand">
            <AssetCard
              kind="logo"
              title="Logo"
              url={brand.data.logo}
              accept="image/png"
              hint="PNG dengan latar transparan, lebar ±600 px. Muncul ±2,5 detik di pojok kanan atas sesudah hook, dan di thumbnail."
            />
            <AssetCard
              kind="intro"
              title="Intro animasi"
              url={brand.data.intro}
              video
              accept="video/*,.mov,.webm,.mp4,.mkv"
              hint="Opsional, maksimal 3 detik, tanpa suara. Bila ada, dipakai menggantikan logo diam sesudah hook."
            />
            <AssetCard
              kind="outro"
              title="Outro (latar end screen)"
              url={brand.data.outro}
              video
              accept="video/*,.mov,.webm,.mp4,.mkv"
              hint="Video latar 20 detik terakhir, tempat YouTube menaruh kartu video berikutnya. Dipakai lebih dulu daripada gambar."
            />
            <AssetCard
              kind="end_screen"
              title="Gambar end screen"
              url={brand.data.end_screen}
              accept="image/png"
              hint="PNG 1920×1080. Dipakai bila tidak ada outro; tanpa keduanya, latar end screen berupa footage yang diburamkan."
            />
          </section>
          <Fonts brand={brand.data} />
          <Palette brand={brand.data} />
        </>
      )}
    </>
  );
}

function AssetCard({
  kind,
  title,
  url,
  hint,
  accept,
  video = false,
}: {
  kind: BrandKind;
  title: string;
  url: string | null;
  hint: string;
  accept: string;
  video?: boolean;
}) {
  const upload = useUploadBrand();
  const remove = useDeleteBrand();
  const input = useRef<HTMLInputElement>(null);
  const pick = (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = '';
    if (file) {
      upload.mutate({ kind, file, query: video ? { ext: fileExtension(file.name) } : undefined });
    }
  };
  const version = upload.data ? `?v=${upload.submittedAt}` : '';
  return (
    <div className="card" aria-label={title}>
      <div className="mb-1 flex items-center justify-between gap-2">
        <h2 className="font-semibold">{title}</h2>
        {url ? <Badge tone="good">Ada</Badge> : <Badge tone="neutral">Belum ada</Badge>}
      </div>
      <p className="mb-2 text-sm text-muted">{hint}</p>
      {url &&
        (video ? (
          <video src={url + version} controls muted className="mb-2 max-h-40 rounded" aria-label={`Pratinjau ${title}`} />
        ) : (
          <img src={url + version} alt={`Pratinjau ${title}`} className="mb-2 max-h-28 rounded bg-[repeating-conic-gradient(#ccc_0_25%,#fff_0_50%)] bg-[length:16px_16px] p-1" />
        ))}
      <div className="flex gap-2">
        <button type="button" className="btn" disabled={upload.isPending} onClick={() => input.current?.click()}>
          {upload.isPending ? 'Mengunggah…' : url ? 'Ganti' : 'Unggah'}
        </button>
        {url && (
          <button type="button" className="btn btn-danger" disabled={remove.isPending} onClick={() => remove.mutate({ kind })}>
            Hapus
          </button>
        )}
      </div>
      <input ref={input} type="file" accept={accept} className="hidden" onChange={pick} aria-label={`File ${title}`} />
      {[upload.error, remove.error].map((e, i) => e && <ErrorMessage key={i} error={e} />)}
    </div>
  );
}

function Fonts({ brand }: { brand: BrandInfo }) {
  const upload = useUploadBrand();
  const remove = useDeleteBrand();
  const save = useSaveSettings();
  const [font, setFont] = useState<File | null>(null);
  const [license, setLicense] = useState<File | null>(null);
  const [problem, setProblem] = useState('');
  const title = brand.style_fonts?.title ?? '';
  const body = brand.style_fonts?.body ?? '';

  const submit = async (e: FormEvent) => {
    e.preventDefault();
    setProblem('');
    if (!font || !fontFileOk(font.name)) {
      setProblem('Pilih file font .ttf atau .otf.');
      return;
    }
    if (!license) {
      setProblem('Font tanpa file lisensi ditolak. Pilih juga file OFL.txt (atau LICENSE.txt) yang ikut di unduhan font.');
      return;
    }
    try {
      // The licence first: the server refuses a font that has none.
      await upload.mutateAsync({ kind: 'font_license', file: license, query: { font: font.name } });
      await upload.mutateAsync({ kind: 'font', file: font, query: { name: font.name } });
      setFont(null);
      setLicense(null);
    } catch {
      // shown below through upload.error
    }
  };

  const use = (role: 'title' | 'body', name: string) => save.mutate({ style: { fonts: { [role]: name } } });
  return (
    <section className="card mb-5" aria-labelledby="font-judul">
      <h2 id="font-judul" className="mb-1 font-semibold">
        Font channel
      </h2>
      <p className="mb-3 text-sm text-muted">
        Font judul dipakai di thumbnail; font teks di teks lokasi dan kartu rekap. Kosong = font bawaan. Unduh font beserta file lisensinya,
        misalnya dari Google Fonts (semuanya berlisensi bebas).
      </p>
      {brand.fonts.length > 0 && (
        <ul className="mb-4 space-y-2" aria-label="Daftar font">
          {brand.fonts.map((f) => (
            <FontRow
              key={f.name}
              font={f}
              title={title === f.name}
              body={body === f.name}
              busy={save.isPending || remove.isPending}
              onUse={use}
              onDelete={() => remove.mutate({ kind: 'font', name: f.name })}
            />
          ))}
        </ul>
      )}
      {(title || body) && (
        <p className="mb-3 text-sm">
          Dipakai sekarang: judul <strong>{title || 'bawaan'}</strong>, teks <strong>{body || 'bawaan'}</strong>.{' '}
          <button type="button" className="text-accent underline" onClick={() => save.mutate({ style: { fonts: { title: '', body: '' } } })}>
            Kembali ke font bawaan
          </button>
        </p>
      )}
      <form onSubmit={(e) => void submit(e)} className="flex flex-wrap items-end gap-3" aria-label="Tambah font">
        <label className="text-sm">
          <span className="mb-1 block font-medium">File font (.ttf/.otf)</span>
          <input type="file" accept=".ttf,.otf" onChange={(e) => setFont(e.target.files?.[0] ?? null)} />
        </label>
        <label className="text-sm">
          <span className="mb-1 block font-medium">File lisensi (OFL.txt)</span>
          <input type="file" accept=".txt,.md,text/plain" onChange={(e) => setLicense(e.target.files?.[0] ?? null)} />
        </label>
        <button type="submit" className="btn btn-primary" disabled={upload.isPending}>
          {upload.isPending ? 'Menyimpan…' : 'Tambah font'}
        </button>
      </form>
      {problem && (
        <p className="mt-2 text-sm text-bad" role="alert">
          {problem}
        </p>
      )}
      {[upload.error, remove.error, save.error].map((e, i) => e && <ErrorMessage key={i} error={e} title="Font tidak bisa disimpan" />)}
    </section>
  );
}

function FontRow({
  font,
  title,
  body,
  busy,
  onUse,
  onDelete,
}: {
  font: BrandFont;
  title: boolean;
  body: boolean;
  busy: boolean;
  onUse: (role: 'title' | 'body', name: string) => void;
  onDelete: () => void;
}) {
  return (
    <li className="flex flex-wrap items-center gap-2 rounded-lg border border-line p-2" aria-label={`Font ${font.name}`}>
      <span className="font-medium">{font.name}</span>
      {font.usable ? <Badge tone="good">{font.license}</Badge> : <Badge tone="bad">Ditolak</Badge>}
      {title && <Badge tone="accent">Judul</Badge>}
      {body && <Badge tone="accent">Teks</Badge>}
      {!font.usable && <span className="w-full text-sm text-bad">{font.problem}</span>}
      <span className="ml-auto flex gap-2">
        {font.usable && !title && (
          <button type="button" className="btn" disabled={busy} onClick={() => onUse('title', font.name)}>
            Pakai untuk judul
          </button>
        )}
        {font.usable && !body && (
          <button type="button" className="btn" disabled={busy} onClick={() => onUse('body', font.name)}>
            Pakai untuk teks
          </button>
        )}
        <button type="button" className="btn btn-danger" disabled={busy} onClick={onDelete}>
          Hapus
        </button>
      </span>
    </li>
  );
}

function Palette({ brand }: { brand: BrandInfo }) {
  const colors = Object.entries(brand.colors ?? {});
  const names: Record<string, string> = { primary: 'Utama', accent: 'Aksen', text: 'Teks' };
  return (
    <section className="card mb-5" aria-labelledby="palet-judul">
      <h2 id="palet-judul" className="mb-1 font-semibold">
        Palet warna
      </h2>
      <p className="mb-3 text-sm text-muted">
        Dipakai untuk teks lokasi, kartu rekap, dan thumbnail. Ubah di Pengaturan → Gaya (bagian <code>colors</code>).
      </p>
      <ul className="flex flex-wrap gap-4">
        {colors.map(([key, value]) => (
          <li key={key} className="flex items-center gap-2 text-sm">
            <span className="inline-block h-8 w-8 rounded border border-line" style={{ background: value }} aria-hidden="true" />
            {names[key] ?? key}: <code>{value}</code>
          </li>
        ))}
      </ul>
    </section>
  );
}
