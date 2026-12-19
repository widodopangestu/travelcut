import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { expect, test, type Page } from '@playwright/test';

// Errors in the browser console fail the test (while the phone is online).
function watchConsole(page: Page) {
  const errors: string[] = [];
  page.on('console', (m) => {
    if (m.type() === 'error') errors.push(m.text());
  });
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('response', (r) => {
    if (r.status() >= 400) errors.push(`${r.status()} ${new URL(r.url()).pathname}`);
  });
  return errors;
}

test('rencana rekam, mode Di Lokasi offline, lalu sinkron', async ({ page, context, request }, info) => {
  const id = `rekam-${info.project.name}`;
  const footage = mkdtempSync(join(tmpdir(), 'travelcut-e2e-footage-'));
  info.annotations.push({ type: 'footage', description: footage });
  const created = await request.post('/api/projects', { data: { id, name: 'Pantai Rekam', inputs: [footage], theme: 'pantai', casual: false } });
  expect(created.status()).toBe(201);
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  const errors = watchConsole(page);

  // Brief → shot list (template only: no Ollama in tests).
  await page.goto(`/proyek/${id}/rencana`);
  const form = page.getByRole('form', { name: 'Brief trip' });
  await form.getByLabel('Tujuan').fill('Pantai Contoh Fiktif');
  await form.getByLabel('Tanggal mulai').fill('2026-07-10');
  await form.getByLabel('Lama (hari)').fill('2');
  await form.getByLabel('Nama anggota 1').fill('Ayah Contoh');
  await form.getByLabel('Peran anggota 1').fill('Ayah');
  await form.getByLabel('Aktivitas yang direncanakan').fill('main pasir, snorkeling');
  await form.getByRole('button', { name: 'Simpan brief' }).click();
  await expect(page.getByRole('button', { name: 'Ubah brief' })).toBeVisible();
  await page.getByLabel(/Tanpa AI/).check();
  await page.getByRole('button', { name: 'Buat shot list' }).click();
  const list = page.getByRole('region', { name: 'Shot list' });
  await expect(list).toBeVisible({ timeout: 60_000 });
  await expect(list.getByRole('heading', { name: /Hari ke-2/ })).toBeVisible();
  await expect(page.getByText('Keselamatan')).toBeVisible();
  const wide = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(wide).toBeLessThanOrEqual(1);

  // Evaluasi waits for analysed footage.
  await page.getByRole('navigation', { name: 'Bagian proyek' }).getByRole('link', { name: 'Evaluasi' }).click();
  await expect(page.getByRole('note')).toContainText('Footage belum dianalisis');

  // Open mode Di Lokasi once with signal: the app and the list are kept on the phone.
  await page.goto(`/proyek/${id}/rencana`);
  await page.getByRole('link', { name: 'Buka mode Di Lokasi' }).click();
  await expect(page.getByRole('heading', { name: /Di Lokasi · Pantai Contoh Fiktif/ })).toBeVisible();
  await expect(page.getByRole('status')).toContainText('Tersimpan di server');
  const ready = await page.evaluate(async () => {
    const reg = await navigator.serviceWorker.ready;
    return reg.active?.state;
  });
  expect(ready).toBe('activated');
  await page.reload(); // now controlled by the service worker
  await expect.poll(() => page.evaluate(() => !!navigator.serviceWorker.controller)).toBe(true);
  expect(errors).toEqual([]);
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(overflow).toBeLessThanOrEqual(1);

  // No signal at the beach: the page still opens and ticks are kept.
  await context.setOffline(true);
  await page.reload();
  await expect(page.getByRole('heading', { name: /Di Lokasi · Pantai Contoh Fiktif/ })).toBeVisible();
  await expect(page.getByRole('status')).toContainText('Offline');
  await page.getByRole('button', { name: 'Hari 1' }).click();
  const first = page.getByRole('checkbox').first();
  const name = (await first.locator('xpath=..').innerText()).split('\n')[0] ?? '';
  await first.check();
  await expect(page.getByRole('status')).toContainText('1 perubahan menunggu sinyal');
  await page.getByRole('button', { name: /^Tambah catatan untuk/ }).nth(1).click();
  await page.getByRole('textbox').fill('ombak besar, coba sore');
  await page.getByRole('button', { name: 'Simpan', exact: true }).click();
  await expect(page.getByRole('status')).toContainText('2 perubahan menunggu sinyal');

  // Signal again: the changes go to the server by themselves.
  await context.setOffline(false);
  await expect(page.getByRole('status')).toContainText('Tersimpan di server', { timeout: 40_000 });
  const saved = await (await request.get(`/api/projects/${id}/shotlist`)).json();
  const items = saved.shotlist.items as { description: string; checked?: boolean; note?: string }[];
  expect(items.find((i) => i.description === name)?.checked).toBe(true);
  expect(items.some((i) => i.note === 'ombak besar, coba sore')).toBe(true);
  expect(saved.shotlist.revision).toBeGreaterThan(0); // both changes may arrive in one batch
  rmSync(footage, { recursive: true, force: true });
});
