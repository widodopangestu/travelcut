import { expect, test, type Page } from '@playwright/test';

// Errors in the browser console fail the test.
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

test('tur pertama sampai pipeline berjalan dan klip tampil', async ({ page }) => {
  const errors = watchConsole(page);
  await page.goto('/');

  // Tour: welcome → system check → music → example project.
  const tour = page.getByRole('dialog');
  await expect(tour.getByRole('heading', { name: 'Selamat datang' })).toBeVisible();
  await tour.getByRole('button', { name: 'Lanjut' }).click();
  await expect(tour.getByText('FFmpeg', { exact: false }).first()).toBeVisible({ timeout: 60_000 });
  await tour.getByRole('button', { name: 'Lanjut' }).click();
  await expect(tour.getByText('music/library', { exact: false })).toBeVisible();
  await tour.getByRole('button', { name: 'Lanjut' }).click();
  await tour.getByRole('button', { name: 'Buat proyek contoh' }).click();

  // Lands on the project's Pipeline page.
  await expect(page.getByRole('heading', { name: 'Contoh: pantai (klip fiktif)' })).toBeVisible({ timeout: 60_000 });
  await expect(page.getByRole('dialog')).toHaveCount(0);
  const next = page.getByRole('region', { name: 'Langkah berikutnya' });
  await expect(next).toContainText('mengimpor footage');

  // Run only the import stage and watch it finish.
  const stages = page.getByRole('region', { name: 'Tahap pipeline' });
  const ingest = stages.getByRole('listitem').filter({ hasText: 'Impor footage' });
  await ingest.getByRole('button', { name: 'Jalankan' }).click();
  await expect(ingest.getByRole('button', { name: 'Ulangi' })).toBeVisible({ timeout: 120_000 });
  await expect(next).toContainText('Berikutnya: Transkripsi');
  await expect(page.getByRole('heading', { name: 'Pekerjaan terakhir' }).locator('..')).toContainText('Selesai');
  const log = page.locator('details').filter({ hasText: 'Log proses' });
  if (!(await log.evaluate((d) => (d as HTMLDetailsElement).open))) {
    await log.getByText('Log proses').click();
  }
  await expect(log).toContainText('ingest');

  // Clips & scenes: three fictional clips with their proxy video.
  await page.getByRole('navigation', { name: 'Bagian proyek' }).getByRole('link', { name: 'Klip & Scene' }).click();
  const clips = page.getByRole('navigation', { name: 'Daftar klip' });
  await expect(clips.getByRole('button')).toHaveCount(3);
  await expect(page.locator('video')).toHaveAttribute('src', /\/media\/contoh-pantai\/.+\.mp4$/);
  await expect(page.getByText(/Belum ditranskripsi/)).toBeVisible();

  // Help panel opens the guide for this page.
  await page.getByRole('button', { name: 'Bantuan untuk halaman ini' }).click();
  await expect(page.getByRole('dialog', { name: 'Bantuan' }).getByRole('heading', { name: 'Klip & Scene' })).toBeVisible();
  await page.keyboard.press('Escape');

  // Nothing wider than the screen (phone layout).
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(overflow).toBeLessThanOrEqual(1);
  expect(errors).toEqual([]);
});

test('pengaturan: tema gelap dan teks besar tersimpan', async ({ page }) => {
  await page.goto('/');
  await page.getByRole('button', { name: 'Lewati tur' }).click();
  await page.getByRole('link', { name: 'Pengaturan' }).first().click();
  await page.getByLabel('Tema').selectOption('gelap');
  await page.getByLabel('Ukuran teks').selectOption('besar');
  await page.reload();
  await expect(page.locator('html')).toHaveClass(/dark/);
  await expect(page.locator('html')).toHaveAttribute('style', /112\.5%/);
  await expect(page.getByRole('region', { name: 'Cek sistem' })).toBeVisible();
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
  expect(overflow).toBeLessThanOrEqual(1);
});
