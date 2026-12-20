// The user guide is written once in docs/panduan/*.md and bundled here, so the help panel
// always shows the same text as the printed guide.
const files = import.meta.glob('../../../docs/panduan/*.md', {
  query: '?raw',
  import: 'default',
  eager: true,
}) as Record<string, string>;

export interface Guide {
  file: string; // "07b-gui.md"
  title: string; // first "# " heading without the number prefix
  text: string;
}

export function parseGuides(raw: Record<string, string>): Guide[] {
  return Object.entries(raw)
    .map(([path, text]) => {
      const file = path.split('/').pop() ?? path;
      const heading = /^#\s+(.+)$/m.exec(text)?.[1] ?? file;
      const title = heading.replace(/^[\d]+[a-c]?\s*·\s*/, '');
      return { file, title, text };
    })
    .sort((a, b) => a.file.localeCompare(b.file));
}

export const guides: Guide[] = parseGuides(files);

export const findGuide = (file: string) => guides.find((g) => g.file === file);

// Same ids as the help panel gives its headings.
export function slugify(text: string): string {
  return text
    .toLowerCase()
    .normalize('NFD')
    .replace(/[\u0300-\u036f]/g, '')
    .replace(/[^a-z0-9\s-]/g, '')
    .trim()
    .replace(/\s+/g, '-');
}

// Which part of the guide each page opens.
export interface HelpTopic {
  file: string;
  section?: string; // heading text inside the file
}

export const pageHelp: Record<string, HelpTopic> = {
  dashboard: { file: '07b-gui.md', section: 'Dashboard' },
  pipeline: { file: '07b-gui.md', section: 'Pipeline' },
  klip: { file: '07b-gui.md', section: 'Klip & Scene' },
  pengaturan: { file: '07b-gui.md', section: 'Pengaturan' },
  glosarium: { file: '07b-glosarium.md' },
  tur: { file: '07b-gui.md', section: 'Tur pertama' },
  rencana: { file: '08-saran-footage.md', section: 'Membuat shot list' },
  lokasi: { file: '08-saran-footage.md', section: 'Mode Di Lokasi' },
  evaluasi: { file: '08-saran-footage.md', section: 'Evaluasi malam hari' },
  biaya: { file: '09-format-tema.md', section: 'Biaya Perjalanan' },
  'nilai-anak': { file: '09-format-tema.md', section: 'Nilai dari Anak-Anak' },
  'lokasi-wisata': { file: '09-format-tema.md', section: 'Perpustakaan Lokasi' },
  format: { file: '09-format-tema.md', section: 'Template format' },
  kalender: { file: '10-kalender.md', section: 'Kalender konten' },
  'evaluasi-3-bulanan': { file: '10-kalender.md', section: 'Evaluasi 3 bulanan' },
  ritme: { file: '10-kalender.md', section: 'Mengatur ritme' },
  musik: { file: '11-bank-musik.md', section: 'Halaman Bank Musik' },
  'tempel-manual': { file: '12-pembagian-llm.md', section: 'Langkah demi langkah mode tempel manual ke chat Claude' },
  'model-ai': { file: '12-pembagian-llm.md', section: 'Siapa mengerjakan apa' },
  narasi: { file: '13-audio-warna-brand.md', section: 'Merekam narasi' },
  brand: { file: '13-audio-warna-brand.md', section: 'Folder brand' },
  'font-ofl': { file: '13-audio-warna-brand.md', section: 'Memilih font berlisensi bebas (OFL)' },
};

export interface GlossaryEntry {
  term: string;
  meaning: string;
}

// "| Istilah | Arti |" table rows of 07b-glosarium.md.
export function parseGlossary(text: string): GlossaryEntry[] {
  const entries: GlossaryEntry[] = [];
  for (const line of text.split('\n')) {
    const cells = line.split('|').map((c) => c.trim());
    if (cells.length < 4) {
      continue;
    }
    const term = cells[1]?.replace(/\*\*/g, '') ?? '';
    const meaning = cells[2] ?? '';
    if (!term || term === 'Istilah' || /^-+$/.test(term)) {
      continue;
    }
    entries.push({ term, meaning });
  }
  return entries;
}

export const glossary: GlossaryEntry[] = parseGlossary(findGuide('07b-glosarium.md')?.text ?? '');

export const lookupTerm = (term: string, list: GlossaryEntry[] = glossary) =>
  list.find((e) => e.term.toLowerCase() === term.toLowerCase());
