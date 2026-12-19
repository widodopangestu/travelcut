import type { WorkOverview, WorkStep } from '../api/types';
import { hoursText } from '../calendar';
import { statusLabel } from '../stages';

// Hours of manual work per video: one series (the accent colour), a dashed target line, and the
// same numbers as a table, so nothing depends on reading the bars.
export function WorkChart({ work, steps }: { work: WorkOverview; steps: WorkStep[] }) {
  const videos = work.videos.filter((v) => v.manual_min > 0).slice(0, 12);
  if (videos.length === 0) {
    return (
      <p className="text-sm text-muted">
        Belum ada waktu kerja yang tercatat. Waktu dicatat otomatis saat Anda membuka halaman proyek di TravelCut, atau
        tambahkan sendiri lewat formulir di bawah.
      </p>
    );
  }
  const hours = videos.map((v) => v.manual_min / 60);
  const max = Math.max(work.target_hours * 1.25, ...hours);
  const width = 640;
  const rowH = 30;
  const labelW = 150;
  const plotW = width - labelW - 70;
  const height = videos.length * rowH + 28;
  const x = (h: number) => labelW + (h / max) * plotW;
  const stepLabel = (id: string) => steps.find((s) => s.id === id)?.label ?? id;
  return (
    <figure className="space-y-3">
      <figcaption className="text-sm text-muted">
        Jam kerja manual per video (bukan waktu proses komputer). Garis putus-putus: target {work.target_hours} jam.
      </figcaption>
      <svg
        viewBox={`0 0 ${width} ${height}`}
        className="w-full"
        role="img"
        aria-label={`Grafik jam kerja per video, ${videos.length} video. Angka lengkap ada di tabel di bawahnya.`}
      >
        {videos.map((v, i) => {
          const y = i * rowH + 4;
          const h = hours[i] ?? 0;
          return (
            <g key={v.project} tabIndex={0} aria-label={`${v.name}: ${hoursText(v.manual_min)}`} className="focus:outline-none">
              <title>{`${v.name}: ${hoursText(v.manual_min)}${v.auto_min > 0 ? ` (${hoursText(v.auto_min)} otomatis)` : ''}`}</title>
              <text x={labelW - 8} y={y + 15} textAnchor="end" className="fill-muted text-[12px]">
                {v.name.length > 20 ? `${v.name.slice(0, 19)}…` : v.name}
              </text>
              <rect x={labelW} y={y} width={plotW} height={rowH - 8} fill="transparent" />
              <rect x={labelW} y={y + 3} width={Math.max(2, x(h) - labelW)} height={rowH - 14} rx={4} className="fill-accent" />
              <text x={x(h) + 6} y={y + 15} className="fill-ink text-[12px]">
                {hoursText(v.manual_min)}
              </text>
            </g>
          );
        })}
        <line
          x1={x(work.target_hours)}
          x2={x(work.target_hours)}
          y1={0}
          y2={videos.length * rowH + 4}
          strokeDasharray="4 4"
          strokeWidth={1.5}
          className="stroke-muted"
        />
        <text x={x(work.target_hours)} y={height - 6} textAnchor="middle" className="fill-muted text-[11px]">
          target {work.target_hours} jam
        </text>
      </svg>
      <details>
        <summary className="cursor-pointer text-sm font-medium">Lihat sebagai tabel</summary>
        <div className="mt-2 overflow-x-auto">
          <table className="w-full text-left text-sm">
            <thead>
              <tr className="border-b border-line">
                <th className="py-1 pr-3">Video</th>
                <th className="py-1 pr-3">Status</th>
                <th className="py-1 pr-3">Kerja manual</th>
                <th className="py-1 pr-3">Otomatis</th>
                <th className="py-1 pr-3">Proses komputer</th>
                <th className="py-1">Langkah terlama</th>
              </tr>
            </thead>
            <tbody>
              {videos.map((v) => {
                const top = Object.entries(v.steps).sort((a, b) => b[1] - a[1])[0];
                return (
                  <tr key={v.project} className="border-b border-line/60">
                    <td className="py-1 pr-3">{v.name}</td>
                    <td className="py-1 pr-3">{statusLabel[v.status]}</td>
                    <td className="py-1 pr-3">{hoursText(v.manual_min)}</td>
                    <td className="py-1 pr-3">{hoursText(v.auto_min)}</td>
                    <td className="py-1 pr-3">{hoursText(v.machine_min)}</td>
                    <td className="py-1">{top ? `${stepLabel(top[0])} (${hoursText(top[1])})` : '–'}</td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
      </details>
    </figure>
  );
}
