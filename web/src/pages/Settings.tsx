import { useState, type ReactNode } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { enableReminders } from '../hooks/useGentleReminders';
import { keys, useDoctor, useSaveSettings, useServerInfo, useSettings } from '../api/queries';
import type { Config, DoctorReport } from '../api/types';
import { FormatEditor } from '../components/FormatEditor';
import { Badge, ErrorMessage, GuideLink, Loading, PageHeader, Term, Tooltip } from '../components/ui';
import { imageTasks, premiumLabel, routeOwner, taskLabel, type PremiumProvider } from '../llm';
import { usePreferences, type TextSize, type ThemeChoice } from '../hooks/usePreferences';

export function DoctorList({ report }: { report: DoctorReport }) {
  const color = { hijau: 'text-good', kuning: 'text-warn', merah: 'text-bad' } as const;
  const icon = { hijau: '✔', kuning: '!', merah: '✖' } as const;
  return (
    <ul className="space-y-2">
      {report.checks.map((c) => (
        <li key={c.id} className="flex gap-2 text-sm">
          <span aria-hidden="true" className={`w-5 shrink-0 text-center font-bold ${color[c.level]}`}>
            {icon[c.level]}
          </span>
          <div className="min-w-0">
            <p>
              <strong>{c.title}</strong> <span className="sr-only">({c.level})</span>
              <span className="text-muted">{c.detail}</span>
            </p>
            {c.fix && <p className={color[c.level]}>→ {c.fix}</p>}
          </div>
        </li>
      ))}
    </ul>
  );
}

function Section({ title, children, id }: { title: string; children: ReactNode; id?: string }) {
  return (
    <section className="card space-y-3" aria-labelledby={id}>
      <h2 id={id} className="text-lg font-semibold">
        {title}
      </h2>
      {children}
    </section>
  );
}

function Field({ label, help, children, htmlFor }: { label: string; help?: string; children: ReactNode; htmlFor: string }) {
  return (
    <div>
      <label className="label" htmlFor={htmlFor}>
        {label}
        {help && (
          <>
            {' '}
            <Tooltip text={help}>
              <span className="cursor-help text-muted" aria-hidden="true">
                ⓘ
              </span>
            </Tooltip>
          </>
        )}
      </label>
      {children}
      {help && <span className="sr-only">{help}</span>}
    </div>
  );
}

function Appearance() {
  const prefs = usePreferences();
  return (
    <Section title="Tampilan" id="set-tampilan">
      <div className="grid gap-4 sm:grid-cols-2">
        <Field label="Tema" htmlFor="pref-theme">
          <select id="pref-theme" className="input" value={prefs.theme} onChange={(e) => prefs.update({ theme: e.target.value as ThemeChoice })}>
            <option value="sistem">Ikuti sistem</option>
            <option value="terang">Terang</option>
            <option value="gelap">Gelap</option>
          </select>
        </Field>
        <Field label="Ukuran teks" htmlFor="pref-size">
          <select id="pref-size" className="input" value={prefs.textSize} onChange={(e) => prefs.update({ textSize: e.target.value as TextSize })}>
            <option value="normal">Normal</option>
            <option value="besar">Besar</option>
            <option value="sangat_besar">Sangat besar</option>
          </select>
        </Field>
      </div>
      <button type="button" className="btn" onClick={() => prefs.update({ tourDone: false })}>
        Buka tur pertama lagi
      </button>
    </Section>
  );
}

function WorkAndReminders() {
  const prefs = usePreferences();
  const [note, setNote] = useState('');
  return (
    <Section title="Waktu kerja & pengingat" id="set-pengingat">
      <label className="flex items-center gap-2 text-sm">
        <input
          type="checkbox"
          className="h-5 w-5"
          checked={prefs.trackWork}
          onChange={(e) => prefs.update({ trackWork: e.target.checked })}
        />
        Catat waktu kerja otomatis saat halaman proyek dibuka
      </label>
      <p className="text-xs text-muted">
        Hanya menit aktif yang dihitung (halaman terlihat dan dipakai dalam 2 menit terakhir, atau video sedang diputar).
        Datanya tersimpan di worklog.json proyek di komputer ini.
      </p>
      <label className="flex items-center gap-2 text-sm">
        <input
          type="checkbox"
          className="h-5 w-5"
          checked={prefs.reminders}
          onChange={(e) => {
            setNote('');
            if (!e.target.checked) {
              prefs.update({ reminders: false });
              return;
            }
            void enableReminders(prefs.update).then(setNote);
          }}
        />
        Notifikasi pengingat lembut (paling banyak 1 per hari, tidak di malam hari)
      </label>
      {note && (
        <p role="status" className="text-sm text-warn">
          {note}
        </p>
      )}
    </Section>
  );
}

function Phone() {
  const info = useServerInfo();
  if (info.isLoading) {
    return <Loading what="info server" />;
  }
  if (info.error || !info.data) {
    return <ErrorMessage error={info.error} />;
  }
  const s = info.data;
  const svg = (markup?: string) => (markup ? `data:image/svg+xml;charset=utf-8,${encodeURIComponent(markup)}` : '');
  return (
    <Section title="Buka dari HP" id="set-hp">
      {!s.lan ? (
        <p className="text-sm">
          Server berjalan dalam <strong>mode lokal</strong>: hanya bisa dibuka dari komputer ini. Untuk membuka dari HP di Wi-Fi yang
          sama, aktifkan <em>Mode LAN</em> di bagian Server di bawah, lalu jalankan ulang <code>travelcut-server</code>.
        </p>
      ) : (
        <div className="grid gap-4 sm:grid-cols-2">
          <div>
            <p className="mb-1 text-sm font-medium">1. Pasang sertifikat (sekali saja)</p>
            {s.ca?.qr_svg && <img src={svg(s.ca.qr_svg)} alt="QR untuk mengunduh sertifikat CA" className="w-40 rounded bg-white p-2" />}
            <p className="mt-1 text-xs break-all">{s.ca?.download_url}</p>
            <p className="mt-1 text-xs text-muted">Sidik jari: {s.ca?.fingerprint}</p>
          </div>
          <div>
            <p className="mb-1 text-sm font-medium">2. Buka TravelCut di HP</p>
            {s.open_qr_svg && <img src={svg(s.open_qr_svg)} alt="QR untuk membuka TravelCut di HP" className="w-40 rounded bg-white p-2" />}
            <p className="mt-1 text-xs text-muted">QR ini berisi token; jangan dibagikan ke orang lain.</p>
          </div>
        </div>
      )}
      <p className="text-xs text-muted">
        Alamat: {s.urls.join(', ')} · Folder data: <code>{s.data_dir}</code>
      </p>
    </Section>
  );
}

function SystemCheck() {
  const client = useQueryClient();
  const doctor = useDoctor();
  return (
    <Section title="Cek sistem" id="set-cek">
      {doctor.isFetching && <Loading what="hasil cek sistem" />}
      {doctor.error && <ErrorMessage error={doctor.error} />}
      {doctor.data && !doctor.isFetching && <DoctorList report={doctor.data} />}
      <button type="button" className="btn" onClick={() => void client.invalidateQueries({ queryKey: keys.doctor })}>
        Periksa ulang
      </button>
    </Section>
  );
}

type Draft = Config;

function set<T extends object>(obj: T, path: string[], value: unknown): T {
  const [head, ...rest] = path;
  if (head === undefined) {
    return obj;
  }
  const current = (obj as Record<string, unknown>)[head];
  return {
    ...obj,
    [head]: rest.length === 0 ? value : set((current ?? {}) as object, rest, value),
  } as T;
}

function ConfigForm({ config }: { config: Config }) {
  const [draft, setDraft] = useState<Draft>(config);
  const save = useSaveSettings();
  const [savedNote, setSavedNote] = useState('');
  const change = (path: string[], value: unknown) => {
    setSavedNote('');
    setDraft((d) => set(d, path, value));
  };
  const text = (path: string[], value: string | undefined, id: string) => (
    <input id={id} className="input" value={value ?? ''} onChange={(e) => change(path, e.target.value)} />
  );
  const number = (path: string[], value: number | undefined, id: string, step = 1) => (
    <input id={id} type="number" step={step} className="input" value={value ?? 0} onChange={(e) => change(path, Number(e.target.value))} />
  );
  const dirty = JSON.stringify(draft) !== JSON.stringify(config);
  const submit = () => {
    const rest: Partial<Config> = { ...draft };
    delete rest.schema_version;
    save.mutate(
      { config: rest },
      {
        onSuccess: (r) =>
          setSavedNote(r.restart_needed ? 'Tersimpan. Jalankan ulang travelcut-server agar pengaturan server berlaku.' : 'Tersimpan.'),
      },
    );
  };
  return (
    <>
      <Section title="Model AI" id="set-ai">
        <p className="text-sm text-muted">
          Tugas yang banyak dan berulang memakai model lokal lewat Ollama. Tugas bertanda <Term name="AI premium">premium</Term>{' '}
          (rencana edit, shot list, judul, teks thumbnail) menentukan kualitas cerita: bawaannya dikerjakan Claude lewat{' '}
          <Term name="Mode tempel manual">mode tempel manual</Term>, tanpa API key. Claude hanya menerima ringkasan teks, tidak
          pernah gambar atau video. <GuideLink topic="model-ai">Pembagian kerja AI</GuideLink>
        </p>
        <div className="grid gap-4 sm:grid-cols-2">
          <Field
            label="Tugas premium dikerjakan oleh"
            htmlFor="cfg-premium"
            help="Tempel manual: pipeline berhenti, Anda menyalin paket prompt ke chat Claude lalu menempel jawabannya. Model lokal: tanpa jeda, memakai model cadangan."
          >
            <select
              id="cfg-premium"
              className="input"
              value={draft.llm.premium_provider}
              onChange={(e) => change(['llm', 'premium_provider'], e.target.value)}
            >
              {(Object.keys(premiumLabel) as PremiumProvider[]).map((p) => (
                <option key={p} value={p}>
                  {premiumLabel[p]}
                </option>
              ))}
            </select>
          </Field>
          <Field label="Model cadangan" htmlFor="cfg-fallback" help="Dipakai saat tugas premium dilewati atau memakai model lokal, misalnya ollama:qwen2.5:7b.">
            {text(['llm', 'fallback'], draft.llm.fallback, 'cfg-fallback')}
          </Field>
          <Field label="Alamat Ollama" htmlFor="cfg-ollama" help="Biasanya http://127.0.0.1:11434. Di WSL dengan Ollama di Windows, pakai mode jaringan mirrored.">
            {text(['ollama', 'url'], draft.ollama.url, 'cfg-ollama')}
          </Field>
          <Field label="Batas waktu (detik)" htmlFor="cfg-timeout" help="Berapa lama menunggu jawaban model sebelum dianggap gagal.">
            {number(['ollama', 'timeout_s'], draft.ollama.timeout_s, 'cfg-timeout')}
          </Field>
          <label className="flex items-center gap-2 self-end pb-3 text-sm sm:col-span-2">
            <input type="checkbox" className="h-5 w-5" checked={draft.llm.anonymize_names} onChange={(e) => change(['llm', 'anonymize_names'], e.target.checked)} />
            Ganti nama keluarga dengan perannya (Kakak, Adik) sebelum dikirim ke Claude
          </label>
        </div>
        <details>
          <summary className="cursor-pointer text-sm font-medium">Model per tugas</summary>
          <p className="mt-2 text-sm text-muted">
            Tulis <code>premium</code> atau model lokal seperti <code>ollama:qwen2.5:7b</code>. Tugas yang membaca gambar tidak bisa
            diarahkan ke premium.
          </p>
          <div className="mt-2 overflow-x-auto">
            <table className="w-full min-w-[32rem] text-left text-sm">
              <thead>
                <tr className="border-b border-line">
                  <th className="py-1 pr-3">Tugas</th>
                  <th className="py-1 pr-3">Pengaturan</th>
                  <th className="py-1">Dikerjakan oleh</th>
                </tr>
              </thead>
              <tbody>
                {Object.entries(draft.llm.routing ?? {}).map(([task, model]) => (
                  <tr key={task} className="border-b border-line/60">
                    <td className="py-1 pr-3">
                      <label htmlFor={`route-${task}`}>{taskLabel[task] ?? task}</label>
                    </td>
                    <td className="py-1 pr-3">{text(['llm', 'routing', task], model, `route-${task}`)}</td>
                    <td className="py-1">
                      {imageTasks.has(task) && model === 'premium' ? (
                        <span className="text-bad">Tidak boleh premium (mengirim gambar)</span>
                      ) : (
                        routeOwner(model, draft.llm.premium_provider, draft.llm.fallback)
                      )}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </details>
      </Section>
      <Section title="Transkripsi" id="set-whisper">
        <div className="grid gap-4 sm:grid-cols-3">
          <Field label="File model whisper" htmlFor="cfg-wmodel" help="Nama file di folder models/ dalam folder data.">
            {text(['whisper', 'model'], draft.whisper.model, 'cfg-wmodel')}
          </Field>
          <Field label="Bahasa" htmlFor="cfg-wlang" help="Kode bahasa ucapan, misalnya id untuk bahasa Indonesia.">
            {text(['whisper', 'language'], draft.whisper.language, 'cfg-wlang')}
          </Field>
          <Field label="Jumlah thread" htmlFor="cfg-wthreads" help="0 = otomatis sesuai jumlah inti CPU.">
            {number(['whisper', 'threads'], draft.whisper.threads, 'cfg-wthreads')}
          </Field>
        </div>
      </Section>
      <Section title="Render" id="set-render">
        <div className="grid gap-4 sm:grid-cols-3">
          <Field label="Encoder video" htmlFor="cfg-encoder" help="Otomatis memakai GPU NVIDIA (NVENC) jika ada, selain itu CPU (libx264).">
            <select id="cfg-encoder" className="input" value={draft.render.encoder} onChange={(e) => change(['render', 'encoder'], e.target.value)}>
              <option value="auto">Otomatis</option>
              <option value="nvenc">NVIDIA (NVENC)</option>
              <option value="libx264">CPU (libx264)</option>
            </select>
          </Field>
          <Field label="Lama transisi (detik)" htmlFor="cfg-transition" help="Transisi antarbagian cerita; 0 = potong langsung.">
            {number(['render', 'transition_s'], draft.render.transition_s, 'cfg-transition', 0.1)}
          </Field>
          <label className="flex items-center gap-2 self-end pb-3 text-sm">
            <input type="checkbox" className="h-5 w-5" checked={draft.render.burn_subtitles} onChange={(e) => change(['render', 'burn_subtitles'], e.target.checked)} />
            Bakar subtitle ke video
          </label>
        </div>
      </Section>
      {draft.calendar && (
        <Section title="Ritme konten" id="set-ritme">
          <p className="text-sm text-muted">
            Target berupa proses (jumlah video), bukan jumlah subscriber. Pengingat di Dashboard dan Kalender mengikuti
            angka ini, dan bahasanya selalu santai.
          </p>
          <div className="grid gap-4 sm:grid-cols-3">
            <Field label="Satu video panjang tiap" htmlFor="cfg-cycle" help="Panjang satu siklus dalam hari.">
              <select
                id="cfg-cycle"
                className="input"
                value={draft.calendar.cycle_days}
                onChange={(e) => change(['calendar', 'cycle_days'], Number(e.target.value))}
              >
                <option value={7}>1 minggu</option>
                <option value={14}>2 minggu</option>
                <option value={21}>3 minggu</option>
                <option value={28}>4 minggu</option>
              </select>
            </Field>
            <Field label="Hari tayang" htmlFor="cfg-weekday" help="Hari video panjang tayang.">
              <select
                id="cfg-weekday"
                className="input"
                value={draft.calendar.upload_weekday}
                onChange={(e) => change(['calendar', 'upload_weekday'], Number(e.target.value))}
              >
                {['Minggu', 'Senin', 'Selasa', 'Rabu', 'Kamis', 'Jumat', 'Sabtu'].map((d, i) => (
                  <option key={d} value={i}>
                    {d}
                  </option>
                ))}
              </select>
            </Field>
            <Field label="Shorts per siklus" htmlFor="cfg-shorts">
              {number(['calendar', 'shorts_per_cycle'], draft.calendar.shorts_per_cycle, 'cfg-shorts')}
            </Field>
            <Field label="Target video setahun" htmlFor="cfg-yearly">
              {number(['calendar', 'yearly_target'], draft.calendar.yearly_target, 'cfg-yearly')}
            </Field>
            <Field label="Patokan bank video" htmlFor="cfg-bank" help="Pengingat lembut jika video siap tayang kurang dari angka ini.">
              {number(['calendar', 'min_bank'], draft.calendar.min_bank, 'cfg-bank')}
            </Field>
            <Field label="Target jam kerja per video" htmlFor="cfg-hours">
              {number(['calendar', 'target_hours_per_video'], draft.calendar.target_hours_per_video, 'cfg-hours', 0.5)}
            </Field>
          </div>
        </Section>
      )}
      <Section title="Server" id="set-server">
        <div className="grid gap-4 sm:grid-cols-2">
          <Field label="Port" htmlFor="cfg-port" help="Nomor port server, bawaan 8080.">
            {number(['server', 'port'], draft.server.port, 'cfg-port')}
          </Field>
          <label className="flex items-center gap-2 self-end pb-3 text-sm">
            <input type="checkbox" className="h-5 w-5" checked={draft.server.lan} onChange={(e) => change(['server', 'lan'], e.target.checked)} />
            Mode LAN (buka dari HP; HTTPS + token)
          </label>
        </div>
        <p className="text-xs text-muted">Perubahan bagian Server berlaku setelah travelcut-server dijalankan ulang.</p>
      </Section>
      <div className="sticky bottom-0 z-10 -mx-3 flex flex-wrap items-center gap-3 border-t border-line bg-bg/95 px-3 py-3 backdrop-blur">
        <button type="button" className="btn btn-primary" disabled={!dirty || save.isPending} onClick={submit}>
          Simpan pengaturan
        </button>
        <button type="button" className="btn" disabled={!dirty} onClick={() => setDraft(config)}>
          Batalkan perubahan
        </button>
        {savedNote && (
          <span role="status" className="text-sm text-good">
            {savedNote}
          </span>
        )}
        {dirty && !savedNote && <span className="text-sm text-muted">Ada perubahan yang belum disimpan.</span>}
        {save.error && (
          <div className="w-full">
            <ErrorMessage error={save.error} title="Pengaturan tidak disimpan" />
          </div>
        )}
      </div>
    </>
  );
}

function StyleEditor({ style }: { style: Record<string, unknown> }) {
  const [text, setText] = useState(() => JSON.stringify(style, null, 2));
  const [parseError, setParseError] = useState('');
  const save = useSaveSettings();
  const submit = () => {
    let parsed: Record<string, unknown>;
    try {
      parsed = JSON.parse(text) as Record<string, unknown>;
    } catch (e) {
      setParseError(`Bukan JSON yang valid: ${(e as Error).message}`);
      return;
    }
    setParseError('');
    save.mutate({ style: parsed });
  };
  return (
    <Section title="Lanjutan: gaya video (style.yaml)" id="set-style">
      <p className="text-sm text-muted">
        Warna, font, subtitle, thumbnail, dan <Term name="ducking" />. Ditulis sebagai JSON; disimpan ke <code>style.yaml</code> dan
        divalidasi dulu. Versi lama disimpan sebagai <code>style.yaml.bak</code>.
      </p>
      <label className="sr-only" htmlFor="style-json">
        Isi style.yaml dalam JSON
      </label>
      <textarea id="style-json" className="input min-h-64 py-2 font-mono text-xs" value={text} onChange={(e) => setText(e.target.value)} spellCheck={false} />
      {parseError && <p role="alert" className="text-sm text-bad">{parseError}</p>}
      {save.error && <ErrorMessage error={save.error} title="Gaya tidak disimpan" />}
      {save.isSuccess && <p role="status" className="text-sm text-good">Tersimpan.</p>}
      <button type="button" className="btn" onClick={submit} disabled={save.isPending}>
        Simpan gaya
      </button>
    </Section>
  );
}

export function Settings() {
  const settings = useSettings();
  return (
    <>
      <PageHeader title="Pengaturan" page="pengaturan">
        <Badge tone="neutral">config.yaml &amp; style.yaml</Badge>
      </PageHeader>
      <div className="space-y-5">
        <Appearance />
        <WorkAndReminders />
        <Phone />
        <SystemCheck />
        {settings.isLoading && <Loading what="pengaturan" />}
        {settings.error && <ErrorMessage error={settings.error} />}
        {settings.data && <ConfigForm key={JSON.stringify(settings.data.config)} config={settings.data.config} />}
        <FormatEditor />
        {settings.data && <StyleEditor style={settings.data.style as Record<string, unknown>} />}
      </div>
    </>
  );
}
