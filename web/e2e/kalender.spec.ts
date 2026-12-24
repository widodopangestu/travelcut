import { mkdtempSync } from 'node:fs';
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

const pad = (n: number) => String(n).padStart(2, '0');
const day = (d: Date) => `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;

test('kalender, papan status, jam kerja, dan evaluasi keluarga', async ({ page, context, request }, info) => {
  const id = `kalender-${info.project.name}`;
  const name = `Kebun Teh ${info.project.name}`;
  const footage = mkdtempSync(join(tmpdir(), 'travelcut-e2e-footage-'));
  const created = await request.post('/api/projects', { data: { id, name, inputs: [footage], theme: 'pegunungan' } });
  expect(created.status()).toBe(201);
  const now = new Date();
  const tripStart = day(new Date(now.getFullYear(), now.getMonth(), 1));
  const patched = await request.patch(`/api/projects/${id}`, { data: { trip_start: tripStart, trip_end: tripStart } });
  expect(patched.status()).toBe(200);
  await context.addInitScript(() => localStorage.setItem('travelcut.preferences', JSON.stringify({ tourDone: true })));
  const errors = watchConsole(page);

  // Dashboard: the bank and the next upload day.
  await page.goto('/');
  const rhythm = page.getByRole('region', { name: 'Bank video dan jadwal tayang' });
  await expect(rhythm).toContainText('siap tayang');
  await expect(rhythm).toContainText('Jadwal tayang berikutnya');
  await noSideScroll(page);

  // Kalender: the month with the trip.
  await page.getByRole('navigation', { name: 'Menu utama' }).getByRole('link', { name: 'Kalender' }).click();
  await expect(page.getByRole('heading', { name: 'Kalender konten' })).toBeVisible();
  const month = page.getByRole('region', { name: 'Kalender bulanan' });
  await expect(month).toContainText(`Trip: ${name} (syuting penuh)`);
  await expect(month.getByText('(hari ini)')).toBeAttached();
  await noSideScroll(page);

  // Papan status: plan the trip type and move the card with its menu.
  await page.getByRole('tab', { name: 'Papan status' }).click();
  const card = page.getByRole('listitem').filter({ has: page.getByRole('link', { name }) });
  await card.getByRole('button', { name: 'Atur jadwal & tipe trip' }).click();
  await card.getByLabel('Tipe trip').selectOption('santai');
  await card.getByRole('button', { name: 'Simpan jadwal' }).click();
  await expect(card.getByText('Trip santai')).toBeVisible();
  await card.getByLabel('Status proyek').selectOption('direkam');
  await expect(page.getByRole('group', { name: /Sudah direkam/ }).getByRole('link', { name })).toBeVisible();
  // Terjadwal needs a date, then the quality check: the server explains what to do.
  const moved = page.getByRole('listitem').filter({ has: page.getByRole('link', { name }) });
  await moved.getByLabel('Status proyek').selectOption('terjadwal');
  await moved.getByRole('button', { name: 'Jadwalkan' }).click();
  await expect(moved.getByText(/pemeriksa kualitas/)).toBeVisible();
  errors.splice(0); // the 422 above is the expected answer
  await noSideScroll(page);

  // Jam kerja: manual work outside TravelCut.
  await page.getByRole('tab', { name: 'Jam kerja' }).click();
  const work = page.getByRole('region', { name: 'Jam kerja' });
  await work.getByLabel('Proyek').selectOption(id);
  await work.getByLabel('Langkah').selectOption('publikasi');
  await work.getByLabel('Menit', { exact: true }).fill('25');
  await work.getByRole('button', { name: 'Catat' }).click();
  await expect(work.getByText('25 menit dicatat.')).toBeVisible();
  await noSideScroll(page);

  // Active time on a project page is recorded under its step when the user leaves it.
  await page.goto(`/proyek/${id}/klip`);
  await expect(page.getByRole('navigation', { name: 'Bagian proyek' })).toBeVisible();
  await page.mouse.move(100, 200);
  await page.waitForTimeout(7_000);
  await page.getByRole('navigation', { name: 'Menu utama' }).getByRole('link', { name: 'Kalender' }).click();
  await expect
    .poll(async () => {
      const log = (await (await request.get(`/api/projects/${id}/worklog`)).json()) as {
        manual: { step: string; source?: string; minutes: number }[];
      };
      return log.manual.some((m) => m.step === 'klip_scene' && m.source === 'otomatis' && m.minutes > 0);
    })
    .toBe(true);

  // Evaluasi 3 bulanan.
  await page.getByRole('link', { name: 'Evaluasi 3 bulanan' }).click();
  await expect(page.getByRole('region', { name: 'Periode ini' })).toBeVisible();
  await page.getByLabel('Lumayan, ada yang melelahkan').check();
  await page.getByLabel('Apa yang mau diubah?').fill('kamera cukup 1 jam per hari');
  await page.getByRole('button', { name: 'Simpan evaluasi' }).click();
  await expect(page.getByText('Evaluasi tersimpan. Terima kasih sudah meluangkan waktu.')).toBeVisible();
  await expect(page.getByRole('region', { name: 'Evaluasi sebelumnya' })).toContainText('kamera cukup 1 jam per hari');
  await noSideScroll(page);

  expect(errors).toEqual([]);
});
