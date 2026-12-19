import { useState } from 'react';
import { Link, useParams } from 'react-router';
import { useGapReport, useProject, useRunGapReport, useShotList } from '../api/queries';
import type { GapReport, ShotCategory, ShotItem } from '../api/types';
import { BackLink, Badge, EmptyState, ErrorMessage, Loading, PageHeader, Term } from '../components/ui';
import { useLiveEvents } from '../hooks/JobEventsContext';
import { categoryLabel } from '../shots';
import { ActiveJob, ProjectTabs } from './Pipeline';

function ItemList({
  title,
  ids,
  items,
  reason,
  tone,
}: {
  title: string;
  ids: string[];
  items: Map<string, ShotItem>;
  reason?: (id: string) => string | undefined;
  tone: 'good' | 'warn' | 'bad' | 'neutral';
}) {
  if (ids.length === 0) {
    return null;
  }
  return (
    <section className="card" aria-label={title}>
      <h2 className="mb-2 flex items-center gap-2 font-semibold">
        {title} <Badge tone={tone}>{ids.length}</Badge>
      </h2>
      <ul className="space-y-2 text-sm">
        {ids.map((id) => {
          const item = items.get(id);
          const why = reason?.(id);
          return (
            <li key={id}>
              <span className="font-medium">{item?.description ?? id}</span>
              {item && (
                <span className="text-muted">
                  {' '}
                  · hari ke-{item.day} · {categoryLabel[item.category]}
                  {item.priority === 'wajib' ? ' · wajib' : ''}
                </span>
              )}
              {why && <p className="text-muted">{why}</p>}
            </li>
          );
        })}
      </ul>
    </section>
  );
}

function Report({ report, items }: { report: GapReport; items: Map<string, ShotItem> }) {
  const stats = Object.entries(report.stats ?? {}).sort((a, b) => b[1].seconds - a[1].seconds);
  const imbalance = report.imbalance ?? [];
  const total = stats.reduce((sum, [, s]) => sum + s.seconds, 0);
  return (
    <div className="space-y-4">
      <section className="card space-y-2" aria-label="Ringkasan">
        <p className="text-xs text-muted">
          Dibuat {new Date(report.created_at).toLocaleString('id-ID')}
          {report.days_with_footage && report.days_with_footage.length > 0 &&
            ` · footage hari ke-${report.days_with_footage.join(', ')}`}
        </p>
        <p>{report.summary}</p>
      </section>
      <section className="card border-accent/40" aria-label="Saran">
        <h2 className="mb-2 font-semibold">{report.next_day ? `Saran untuk hari ke-${report.next_day}` : 'Saran'}</h2>
        <ol className="list-decimal space-y-1 pl-5">
          {report.suggestions.map((s) => (
            <li key={s}>{s}</li>
          ))}
        </ol>
      </section>
      <div className="grid gap-4 lg:grid-cols-2">
        <ItemList
          title="Perlu diulang"
          tone="bad"
          ids={report.retake.map((r) => r.item_id)}
          items={items}
          reason={(id) => report.retake.find((r) => r.item_id === id)?.reason}
        />
        <ItemList title="Belum ada" tone="warn" ids={report.missing} items={items} />
        <ItemList
          title="Dicentang di lokasi, belum ditemukan"
          tone="warn"
          ids={report.checked_not_found ?? []}
          items={items}
          reason={() => 'Cek apakah footage-nya sudah disalin dan dianalisis.'}
        />
        <ItemList title="Sudah ada" tone="good" ids={report.fulfilled} items={items} reason={(id) => items.get(id)?.match_reason} />
        <ItemList title="Untuk hari berikutnya" tone="neutral" ids={report.upcoming ?? []} items={items} />
      </div>
      {(imbalance.length > 0 || stats.length > 0) && (
        <section className="card" aria-label="Keseimbangan jenis shot">
          <h2 className="mb-2 font-semibold">Keseimbangan jenis shot</h2>
          {imbalance.length > 0 && (
            <ul className="mb-3 list-disc space-y-1 pl-5 text-sm text-warn">
              {imbalance.map((t) => (
                <li key={t}>{t}</li>
              ))}
            </ul>
          )}
          <table className="w-full text-sm">
            <thead>
              <tr className="text-left text-muted">
                <th className="py-1 font-medium">Jenis</th>
                <th className="py-1 font-medium">Scene</th>
                <th className="py-1 font-medium">Durasi</th>
              </tr>
            </thead>
            <tbody>
              {stats.map(([category, s]) => (
                <tr key={category} className="border-t border-line">
                  <td className="py-1">{categoryLabel[category as ShotCategory] ?? category}</td>
                  <td className="py-1">{s.count}</td>
                  <td className="py-1">
                    {Math.round(s.seconds)} dtk{total > 0 ? ` (${Math.round((100 * s.seconds) / total)}%)` : ''}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </section>
      )}
    </div>
  );
}

export function Evaluation() {
  const { id = '' } = useParams();
  const detail = useProject(id);
  const shots = detail.data?.shots;
  const report = useGapReport(id, !!shots?.gap_report_at);
  const shotlist = useShotList(id, !!shots?.has_shotlist);
  const run = useRunGapReport(id);
  const [noAi, setNoAi] = useState(false);
  const live = useLiveEvents().latest[id];

  if (detail.isPending) {
    return <Loading what="evaluasi footage" />;
  }
  if (detail.error || !detail.data) {
    return (
      <>
        <BackLink to="/">Semua proyek</BackLink>
        <ErrorMessage error={detail.error} />
      </>
    );
  }
  const { project, active_job: active, stages } = detail.data;
  const analyzed = stages?.find((s) => s.name === 'analyze')?.done ?? false;
  const items = new Map((shotlist.data?.shotlist.items ?? []).map((i) => [i.id, i]));
  return (
    <>
      <BackLink to="/">Semua proyek</BackLink>
      <PageHeader title={`Evaluasi Footage · ${project.name}`} page="evaluasi" />
      <ProjectTabs id={id} current="evaluasi" />
      {active && <ActiveJob job={active} event={live} />}
      {!shots?.has_shotlist ? (
        <EmptyState
          title="Belum ada shot list"
          action={
            <Link to={`/proyek/${id}/rencana`} className="btn btn-primary">
              Buat di Rencana Rekam
            </Link>
          }
        >
          Evaluasi membandingkan footage dengan <Term name="shot list" />. Buat shot list dulu sebelum berangkat.
        </EmptyState>
      ) : (
        <section className="card mb-5 space-y-2" aria-label="Jalankan evaluasi">
          <p className="text-sm text-muted">
            Malam hari: salin footage hari ini ke folder proyek, jalankan Pipeline sampai <strong>Analisis</strong>, lalu tekan
            Evaluasi. TravelCut mencocokkan scene dengan shot list dan menulis saran untuk besok.
          </p>
          {!analyzed && (
            <p role="note" className="rounded-lg bg-warn-soft p-2 text-sm text-warn">
              Footage belum dianalisis. Buka <Link to={`/proyek/${id}`} className="underline">Pipeline</Link> dan jalankan
              sampai tahap Analisis dulu.
            </p>
          )}
          <div className="flex flex-wrap items-center gap-3">
            <button type="button" className="btn btn-primary" disabled={!analyzed || !!active || run.isPending} onClick={() => run.mutate(noAi)}>
              {shots.gap_report_at ? 'Evaluasi ulang' : 'Evaluasi footage'}
            </button>
            <label className="flex items-center gap-2 text-sm">
              <input type="checkbox" checked={noAi} onChange={(e) => setNoAi(e.target.checked)} />
              Tanpa AI (lebih cepat, cocok berdasarkan jenis shot saja)
            </label>
          </div>
          {run.error && <ErrorMessage error={run.error} />}
        </section>
      )}
      {report.error && <ErrorMessage error={report.error} />}
      {report.data && <Report report={report.data.report} items={items} />}
      {shots?.has_shotlist && !shots.gap_report_at && (
        <EmptyState title="Belum ada laporan">Hasil evaluasi muncul di sini setelah Anda menekan Evaluasi footage.</EmptyState>
      )}
    </>
  );
}
