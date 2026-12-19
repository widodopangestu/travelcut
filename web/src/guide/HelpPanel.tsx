import { useEffect, useRef } from 'react';
import { findGuide, guides, slugify, type HelpTopic } from './guides';
import { Markdown } from './Markdown';

interface Props {
  topic: HelpTopic;
  onChange: (topic: HelpTopic) => void;
  onClose: () => void;
}

// Side panel with the guide for the current page (the "?" button).
export function HelpPanel({ topic, onChange, onClose }: Props) {
  const body = useRef<HTMLDivElement>(null);
  const guide = findGuide(topic.file);

  useEffect(() => {
    const target = topic.section ? body.current?.querySelector(`#${CSS.escape(slugify(topic.section))}`) : null;
    if (target && 'scrollIntoView' in target) {
      target.scrollIntoView({ block: 'start' });
    } else {
      body.current?.scrollTo?.({ top: 0 });
    }
  }, [topic]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose();
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onClose]);

  return (
    <aside
      role="dialog"
      aria-label="Bantuan"
      className="fixed inset-y-0 right-0 z-40 flex w-full max-w-xl flex-col border-l border-line bg-surface shadow-2xl"
    >
      <div className="flex items-center gap-2 border-b border-line p-3">
        <label className="sr-only" htmlFor="help-guide">
          Pilih panduan
        </label>
        <select
          id="help-guide"
          className="input flex-1"
          value={topic.file}
          onChange={(e) => onChange({ file: e.target.value })}
        >
          {guides.map((g) => (
            <option key={g.file} value={g.file}>
              {g.title}
            </option>
          ))}
        </select>
        <button type="button" className="btn" onClick={() => window.print()} title="Cetak panduan ini">
          Cetak
        </button>
        <button type="button" className="btn" onClick={onClose} aria-label="Tutup bantuan">
          ✕
        </button>
      </div>
      <div ref={body} className="flex-1 overflow-y-auto p-5 print:overflow-visible">
        {guide ? (
          <Markdown text={guide.text} onGuideLink={(file, section) => onChange({ file, section })} />
        ) : (
          <p>Panduan {topic.file} tidak ditemukan.</p>
        )}
      </div>
    </aside>
  );
}
