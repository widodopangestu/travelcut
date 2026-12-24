import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { expect, test, type Page } from '@playwright/test';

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

async function noSideScroll(page: Page) {
  const wide = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(wide).toBeLessThanOrEqual(1);
}

test('Shorts, biaya, nilai anak, lokasi, dan template format', async ({ page, context, request }, info) => {
  const id = `format-${info.project.name}`;
  const footage = mkdtempSync(join(tmpdir(), 'travelcut-e2e-footage-'));
  const created = await request.post('/api/projects', { data: { id, name: 'Pantai Format', inputs: [footage], theme: 'pantai' } });
  expect(created.status()).toBe(201);
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  // Map tiles come from the internet; tests never go there.
  await context.route('https://tile.openstreetmap.org/**', (r) => r.fulfill({ status: 200, contentType: 'image/png', body: '' }));
  const errors = watchConsole(page);

  // Pipeline: add Shorts as an extra format.
  await page.goto(`/proyek/${id}`);
  const videos = page.getByRole('region', { name: 'Video yang dibuat' });
  await expect(videos.getByText('Panduan Keluarga').first()).toBeVisible();
  const shorts = videos.getByRole('checkbox', { name: /Shorts/ });
  await shorts.click();
  await expect(shorts).toBeChecked();
  await expect(videos.getByText('Shorts 3')).toBeVisible();
  await expect(videos.getByText('belum ada rencana')).toHaveCount(4);
  await noSideScroll(page);

  // Biaya Perjalanan.
  await page.getByRole('navigation', { name: 'Bagian proyek' }).getByRole('link', { name: 'Biaya' }).click();
  await page.getByRole('button', { name: '+ Biaya' }).click();
  await page.getByLabel('Kategori biaya 1').selectOption('tiket');
  await page.getByLabel('Keterangan biaya 1').fill('Tiket masuk');
  await page.getByLabel('Jumlah biaya 1 (rupiah)').fill('40000');
  await page.getByLabel('Jumlah orang').fill('4');
  await expect(page.getByLabel('Pratinjau kartu')).toContainText('Rp 10.000/orang');
  await page.getByRole('button', { name: 'Simpan biaya' }).click();
  await expect(page.getByText('Tersimpan. Kartu ikut di render berikutnya.')).toBeVisible();
  await noSideScroll(page);

  // Nilai dari Anak-Anak.
  await page.getByRole('navigation', { name: 'Bagian proyek' }).getByRole('link', { name: 'Nilai Anak' }).click();
  const kid = page.getByRole('region', { name: 'Anak 1' });
  await kid.getByLabel('Panggilan').fill('Kakak');
  await kid.getByText('5', { exact: true }).first().click();
  await kid.getByLabel(/Kata mereka sendiri/).fill('Ombaknya kayak ngajak main!');
  await page.getByRole('button', { name: 'Simpan nilai' }).click();
  await expect(page.getByText('Tersimpan. Kartu ikut di render berikutnya.')).toBeVisible();
  await noSideScroll(page);

  // Perpustakaan Lokasi with sun times (computed offline).
  await page.goto('/lokasi-wisata');
  await expect(page.getByText('Belum ada lokasi')).toBeVisible();
  await page.getByRole('button', { name: '+ Lokasi' }).click();
  await page.getByRole('region', { name: /Lokasi Lokasi baru/ }).getByLabel('Nama tempat').fill('Pantai Contoh Fiktif');
  const place = page.getByRole('region', { name: 'Lokasi Pantai Contoh Fiktif' });
  await place.getByLabel('Lintang').fill('-8.02');
  await place.getByLabel('Bujur').fill('110.32');
  await expect(place.getByRole('region', { name: 'Jam matahari' })).toContainText('Terbit');
  await page.getByRole('button', { name: 'Simpan semua lokasi' }).click();
  await expect(page.getByText('Perpustakaan lokasi tersimpan.')).toBeVisible();
  await noSideScroll(page);

  // Template format in Pengaturan.
  await page.goto('/pengaturan');
  const editor = page.getByRole('region', { name: 'Template format video' });
  await editor.getByRole('tab', { name: /Sinematik/ }).click();
  await expect(editor.getByLabel('Nama', { exact: true })).toHaveValue('Sinematik');
  await expect(editor.getByText('Jumlah porsi: 100%')).toBeVisible();
  await noSideScroll(page);

  expect(errors).toEqual([]);
  await request.delete(`/api/projects/${id}`);
  rmSync(footage, { recursive: true, force: true });
});
