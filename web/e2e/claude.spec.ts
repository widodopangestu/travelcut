import { mkdirSync, mkdtempSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { expect, test, type Page } from '@playwright/test';
import { dataDirEnv } from './servers';

function watchConsole(page: Page) {
  const errors: string[] = [];
  page.on('console', (m) => {
    // The browser logs the refused answer (422) too; that refusal is part of this test.
    if (m.type() === 'error' && !m.text().includes('status of 422')) errors.push(m.text());
  });
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('response', (r) => {
    // A refused answer (422) is part of this test.
    if (r.status() >= 400 && r.status() !== 422) errors.push(`${r.status()} ${new URL(r.url()).pathname}`);
  });
  return errors;
}

async function noSideScroll(page: Page) {
  const wide = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(wide).toBeLessThanOrEqual(1);
}

test('mode tempel manual: salin paket prompt, tempel jawaban Claude, ubah penyedia premium', async ({ page, context, request }, info) => {
  const id = `claude-${info.project.name}`;
  const footage = mkdtempSync(join(tmpdir(), 'travelcut-e2e-footage-'));
  const created = await request.post('/api/projects', { data: { id, name: `Tempel ${info.project.name}`, inputs: [footage], theme: 'pantai' } });
  expect(created.status()).toBe(201);

  // A package as the pipeline leaves it when it stops for Claude (made here: no Ollama in tests).
  const data = process.env[dataDirEnv(info.project.name)];
  expect(data).toBeTruthy();
  const manual = join(data ?? '', 'work', id, 'manual');
  mkdirSync(manual, { recursive: true });
  const task = 'thumbnail_text-panduan_keluarga';
  writeFileSync(join(manual, `${task}.prompt.md`), 'Buat teks thumbnail untuk video Kakak dan Adik di pantai.\n');
  writeFileSync(
    join(manual, `${task}.schema.json`),
    JSON.stringify({ type: 'object', required: ['texts'], properties: { texts: { type: 'array', items: { type: 'string' } } } }),
  );

  await context.grantPermissions(['clipboard-read', 'clipboard-write']);
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  const errors = watchConsole(page);
  await page.goto(`/proyek/${id}`);
  const card = page.getByRole('region', { name: 'Menunggu jawaban Claude' });
  await expect(card).toBeVisible();
  await expect(page.getByRole('region', { name: 'Langkah berikutnya' })).toContainText('menunggu jawaban Claude (1 tugas)');
  const item = card.getByRole('listitem', { name: 'Teks thumbnail (panduan_keluarga)' });
  await item.getByRole('button', { name: 'Salin prompt' }).click();
  await expect(item.getByLabel(/Paket prompt/)).toContainText('Kakak dan Adik di pantai');
  await noSideScroll(page);

  const box = item.getByLabel(/Tempel seluruh jawaban Claude/);
  await box.fill('Tentu! {"teks": 1}');
  await item.getByRole('button', { name: 'Kirim jawaban' }).click();
  await expect(item.getByRole('alert')).toContainText('belum sesuai format');
  await expect(item.getByRole('alert')).toContainText('texts');
  await box.fill('Berikut jawabannya:\n```json\n{"texts": ["PANTAI SERU!"]}\n```\nSemoga cocok.');
  await item.getByRole('button', { name: 'Kirim jawaban' }).click();
  await expect(page.getByText(/Jawaban diterima/)).toBeVisible();
  await expect(page.getByRole('region', { name: 'Tugas Claude' })).toContainText('Dijawab Claude');
  await noSideScroll(page);

  // Settings: who does the premium tasks.
  await page.goto('/pengaturan');
  const premium = page.getByLabel(/Tugas premium dikerjakan oleh/);
  await expect(premium).toHaveValue('manual');
  await page.getByText('Model per tugas').click();
  await expect(page.getByRole('row', { name: /Rencana edit/ })).toContainText('Claude (tempel manual)');
  await premium.selectOption('none');
  await expect(page.getByRole('row', { name: /Rencana edit/ })).toContainText('Lokal:');
  await noSideScroll(page);

  expect(errors).toEqual([]);
});
