import { describe, expect, it } from 'vitest';
import { findGuide, glossary, guides, lookupTerm, pageHelp, parseGlossary, parseGuides, slugify } from './guides';

describe('guides', () => {
  it('bundles every docs/panduan file with its title', () => {
    expect(guides.length).toBeGreaterThanOrEqual(10);
    expect(findGuide('07b-gui.md')?.title).toBe('Memakai TravelCut dari browser');
    expect(findGuide('01-instalasi.md')).toBeDefined();
  });

  it('every page opens an existing guide section', () => {
    for (const topic of Object.values(pageHelp)) {
      const guide = findGuide(topic.file);
      expect(guide, topic.file).toBeDefined();
      if (topic.section) {
        expect(guide?.text, topic.section).toContain(`## ${topic.section}`);
      }
    }
  });

  it('parses titles and sorts by file', () => {
    const parsed = parseGuides({ '/x/02-b.md': '# 02 · Kedua\n', '/x/01-a.md': 'tanpa judul' });
    expect(parsed.map((g) => g.file)).toEqual(['01-a.md', '02-b.md']);
    expect(parsed[1]?.title).toBe('Kedua');
    expect(parsed[0]?.title).toBe('01-a.md');
  });

  it('slugs match heading ids', () => {
    expect(slugify('Klip & Scene')).toBe('klip-scene');
    expect(slugify('Tur pertama')).toBe('tur-pertama');
    expect(slugify('Ëxtra  spasi')).toBe('extra-spasi');
  });

  it('reads the glossary table', () => {
    expect(glossary.length).toBeGreaterThan(20);
    expect(lookupTerm('PROXY')?.meaning).toMatch(/Salinan kecil/);
    expect(lookupTerm('tidak ada')).toBeUndefined();
    expect(parseGlossary('| Istilah | Arti |\n| --- | --- |\n| **A** | satu |\nbukan tabel')).toEqual([
      { term: 'A', meaning: 'satu' },
    ]);
  });
});
