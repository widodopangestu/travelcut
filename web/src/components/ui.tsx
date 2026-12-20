import { useId, useState, type ReactNode } from 'react';
import { Link } from 'react-router';
import { ApiError } from '../api/client';
import { lookupTerm, pageHelp } from '../guide/guides';
import { useHelp } from '../guide/HelpContext';

// One-sentence explanation on hover and keyboard focus (also read by screen readers).
export function Tooltip({ text, children }: { text: string; children: ReactNode }) {
  const id = useId();
  const [shown, setShown] = useState(false);
  return (
    <span
      className="relative inline-flex"
      onMouseEnter={() => setShown(true)}
      onMouseLeave={() => setShown(false)}
      onFocus={() => setShown(true)}
      onBlur={() => setShown(false)}
      aria-describedby={id}
    >
      {children}
      <span
        id={id}
        role="tooltip"
        className={`pointer-events-none absolute bottom-full left-1/2 z-30 mb-2 w-max max-w-[min(16rem,calc(100vw-1rem))] -translate-x-1/2 rounded-md bg-ink px-2.5 py-1.5 text-xs font-normal text-bg shadow-lg ${
          shown ? 'block' : 'hidden'
        }`}
      >
        {text}
      </span>
    </span>
  );
}

// A glossary word: dotted underline, meaning in a tooltip, click opens the glossary.
export function Term({ name, children }: { name: string; children?: ReactNode }) {
  const entry = lookupTerm(name);
  const help = useHelp();
  if (!entry) {
    return <>{children ?? name}</>;
  }
  return (
    <Tooltip text={entry.meaning}>
      <button
        type="button"
        className="cursor-help underline decoration-dotted underline-offset-4"
        onClick={() => help.open({ file: '07b-glosarium.md' })}
      >
        {children ?? name}
      </button>
    </Tooltip>
  );
}

export function HelpButton({ page }: { page: string }) {
  const help = useHelp();
  return (
    <Tooltip text="Buka panduan untuk halaman ini">
      <button
        type="button"
        className="btn h-11 w-11 rounded-full p-0 text-lg font-bold"
        aria-label="Bantuan untuk halaman ini"
        onClick={() => help.open(pageHelp[page] ?? { file: '07b-gui.md' })}
      >
        ?
      </button>
    </Tooltip>
  );
}

// A text link that opens one part of the guide, for cards and sections inside a page.
export function GuideLink({ topic, children }: { topic: string; children: ReactNode }) {
  const help = useHelp();
  return (
    <button type="button" className="text-sm text-accent underline" onClick={() => help.open(pageHelp[topic] ?? { file: '07b-gui.md' })}>
      {children}
    </button>
  );
}

export function PageHeader({ title, page, children }: { title: string; page: string; children?: ReactNode }) {
  return (
    <div className="mb-5 flex flex-wrap items-center gap-3">
      <h1 className="mr-auto text-2xl font-bold">{title}</h1>
      {children}
      <HelpButton page={page} />
    </div>
  );
}

// Empty page: what is missing and the next step.
export function EmptyState({ title, children, action }: { title: string; children?: ReactNode; action?: ReactNode }) {
  return (
    <div className="card flex flex-col items-center gap-3 py-10 text-center">
      <p className="text-lg font-semibold">{title}</p>
      {children && <div className="max-w-prose text-muted">{children}</div>}
      {action}
    </div>
  );
}

// What happened and what to do: the server's own message, technical detail folded away.
export function ErrorMessage({ error, title }: { error: unknown; title?: string }) {
  const message =
    error instanceof ApiError
      ? error.message
      : error instanceof Error
        ? `Terjadi kesalahan: ${error.message}. Muat ulang halaman; jika masih terjadi, buat paket diagnosis.`
        : 'Terjadi kesalahan yang tidak dikenal. Muat ulang halaman.';
  const detail = error instanceof ApiError ? error.detail : undefined;
  return (
    <div role="alert" className="rounded-lg border border-bad bg-bad-soft p-3 text-sm text-ink">
      {title && <p className="font-semibold">{title}</p>}
      <p>{message}</p>
      {detail && (
        <details className="mt-1 text-muted">
          <summary className="cursor-pointer">Detail teknis</summary>
          <pre className="mt-1 whitespace-pre-wrap text-xs">{detail}</pre>
        </details>
      )}
    </div>
  );
}

export function Loading({ what = 'data' }: { what?: string }) {
  return (
    <p role="status" className="text-muted">
      Memuat {what}…
    </p>
  );
}

export function ProgressBar({ percent, label }: { percent: number; label: string }) {
  const value = Math.max(0, Math.min(100, percent));
  return (
    <div
      role="progressbar"
      aria-label={label}
      aria-valuemin={0}
      aria-valuemax={100}
      aria-valuenow={Math.round(value)}
      className="h-3 w-full overflow-hidden rounded-full bg-surface-2"
    >
      <div className="h-full rounded-full bg-accent transition-[width]" style={{ width: `${value}%` }} />
    </div>
  );
}

export function Badge({ tone, children }: { tone: 'good' | 'warn' | 'bad' | 'neutral' | 'accent'; children: ReactNode }) {
  const tones = {
    good: 'bg-good-soft text-good',
    warn: 'bg-warn-soft text-warn',
    bad: 'bg-bad-soft text-bad',
    neutral: 'bg-surface-2 text-muted',
    accent: 'bg-accent-soft text-accent',
  };
  return <span className={`badge ${tones[tone]}`}>{children}</span>;
}

export function ConfirmDialog({
  title,
  children,
  confirmLabel,
  danger,
  onConfirm,
  onCancel,
}: {
  title: string;
  children: ReactNode;
  confirmLabel: string;
  danger?: boolean;
  onConfirm: () => void;
  onCancel: () => void;
}) {
  const id = useId();
  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/40 p-4" onClick={onCancel}>
      <div
        role="alertdialog"
        aria-modal="true"
        aria-labelledby={id}
        className="card w-full max-w-md"
        onClick={(e) => e.stopPropagation()}
      >
        <h2 id={id} className="mb-2 text-lg font-semibold">
          {title}
        </h2>
        <div className="mb-4 text-sm text-muted">{children}</div>
        <div className="flex justify-end gap-2">
          <button type="button" className="btn" onClick={onCancel} autoFocus>
            Batal
          </button>
          <button type="button" className={`btn ${danger ? 'btn-danger' : 'btn-primary'}`} onClick={onConfirm}>
            {confirmLabel}
          </button>
        </div>
      </div>
    </div>
  );
}

export function BackLink({ to, children }: { to: string; children: ReactNode }) {
  return (
    <Link to={to} className="mb-2 inline-block text-sm text-accent underline">
      ← {children}
    </Link>
  );
}
